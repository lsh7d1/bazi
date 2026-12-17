#!/usr/bin/env python3
"""Generate the official Simplified and Traditional Chinese dictionaries."""

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSION = '1.1.0'
LOCALES = ('zh-Hans', 'zh-Hant')
DAY_ROLLOVER_DESCRIPTION = {
    '1': [
        '按排盘时钟在 00:00 换日。23:00 至午夜前仍用当日日柱，时干按次日天干推算。',
        '按排盤時鐘在 00:00 換日。23:00 至午夜前仍用當日日柱，時干按次日天干推算。',
    ],
    '2': [
        '按排盘时钟在 23:00 换日。从子时开始就用次日日柱，时干按次日天干推算。',
        '按排盤時鐘在 23:00 換日。從子時開始就用次日日柱，時干按次日天干推算。',
    ],
}
COMMON = {
    'heavenly_stem': 10, 'earthly_branch': 12, 'five_element': 5, 'yin_yang': 2,
    'ten_god': 10, 'growth_stage': 12, 'na_yin': 30, 'solar_term': 24,
    'sexagenary_cycle': 60, 'entity_slot': 13, 'entity_part': 4,
}


def snake_case(name):
    name = re.sub(r'([A-Z]+)([A-Z][a-z])', r'\1_\2', name)
    return re.sub(r'([a-z0-9])([A-Z])', r'\1_\2', name).lower()


def read_enums(path, groups):
    group = None
    for line_no, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
        code, _, comment = line.partition('//')
        code = code.strip()
        if not code:
            continue
        where = f'{path}:{line_no}'
        if group is None:
            if not re.match(r'enum\b', code):
                continue
            match = re.fullmatch(r'enum\s+(\w+)\s*\{', code)
            if not match:
                raise ValueError(f'{where}: invalid enum declaration')
            group = snake_case(match[1])
            if group in groups:
                raise ValueError(f'{where}: duplicate enum {group}')
            groups[group] = {}
            prefix = group.upper() + '_'
            names = set()
        elif code == '}':
            if not groups[group]:
                raise ValueError(f'{where}: empty enum {group}')
            group = None
        else:
            match = re.fullmatch(r'([A-Z][A-Z0-9_]*)\s*=\s*(0|[1-9][0-9]*)\s*;', code)
            if not match or not match[1].startswith(prefix):
                raise ValueError(f'{where}: expected {prefix} enum value')
            name, number = match.groups()
            if name in names or int(number) != len(names):
                raise ValueError(f'{where}: duplicate name or expected number {len(names)}')
            if (number == '0') != (name == prefix + 'UNSPECIFIED'):
                raise ValueError(f'{where}: expected {prefix}UNSPECIFIED = 0')
            names.add(name)
            if number != '0':
                labels = [s.strip() for s in comment.split('|')]
                groups[group][number] = labels * 2 if len(labels) == 1 else labels
    if group is not None:
        raise ValueError(f'{path}: unterminated enum {group}')


def unique_keys(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'duplicate JSON key {key}')
        result[key] = value
    return result


def load_groups(root):
    groups = {}
    proto = root / 'proto/bazi/v1'
    read_enums(proto / 'common.proto', groups)
    for key, size in COMMON.items():
        if len(groups.get(key, {})) != size:
            raise ValueError(f'common.proto: expected {size} entries for {key}')
    for path in sorted(proto.glob('*.proto')):
        if path.name != 'common.proto':
            read_enums(path, groups)

    if groups.get('day_rollover', {}).keys() != DAY_ROLLOVER_DESCRIPTION.keys():
        raise ValueError('day_rollover_description IDs must match DayRollover')
    if 'day_rollover_description' in groups:
        raise ValueError('duplicate group day_rollover_description')
    groups['day_rollover_description'] = DAY_ROLLOVER_DESCRIPTION

    enums = set(groups)
    for filename, required in [('shensha.json', 'shen_sha_id'), ('relations.json', 'relation_id')]:
        source = (root / 'catalog' / filename).read_text(encoding='utf-8')
        extra = json.loads(source, object_pairs_hook=unique_keys)
        if not isinstance(extra, dict) or not {required, 'rule_id'} <= extra.keys():
            raise ValueError(f'{filename}: expected {required} and rule_id')
        for key, entries in extra.items():
            if key in enums or not re.fullmatch(r'[a-z][a-z0-9]*(?:_[a-z0-9]+)*', key):
                raise ValueError(f'{filename}: invalid or conflicting group {key}')
            if not isinstance(entries, dict) or not entries:
                raise ValueError(f'{filename}: expected entries for {key}')
            target = groups.setdefault(key, {})
            for number, labels in entries.items():
                if not re.fullmatch('[1-9][0-9]*', number) or int(number) > 0xffffffff:
                    raise ValueError(f'{filename}: invalid ID {key}.{number}')
                if number in target:
                    raise ValueError(f'{filename}: duplicate ID {key}.{number}')
                target[number] = labels
    return groups


def render(root):
    groups = load_groups(root)
    outputs = {}
    for index, locale in enumerate(LOCALES):
        catalog = {}
        for key, entries in sorted(groups.items()):
            catalog[key] = {}
            seen = set()
            for number in sorted(entries, key=int):
                pair = entries[number]
                if not isinstance(pair, list) or len(pair) != 2:
                    raise ValueError(f'{key}.{number}: expected two translations')
                label = pair[index]
                if not isinstance(label, str) or not label.strip() or label.strip() != label:
                    raise ValueError(f'{key}.{number}: missing or invalid {locale} label')
                if label in seen:
                    raise ValueError(f'{key}.{number}: duplicate {locale} label {label}')
                seen.add(label)
                catalog[key][number] = label
        outputs[locale + '.json'] = catalog
    outputs['manifest.json'] = {
        'version': VERSION,
        'locales': list(LOCALES),
        'counts': {key: len(groups[key]) for key in sorted(groups)},
    }
    return {name: (json.dumps(data, ensure_ascii=False, indent=2) + '\n').encode('utf-8')
            for name, data in outputs.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='fail on missing or stale outputs')
    args = parser.parse_args()
    try:
        for name, content in render(ROOT).items():
            path = ROOT / 'catalog' / name
            if args.check:
                if not path.is_file() or path.read_bytes() != content:
                    parser.error(f'{path}: missing or stale; regenerate with python3 -I tools/catalog.py')
            else:
                path.write_bytes(content)
    except (ValueError, OSError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
