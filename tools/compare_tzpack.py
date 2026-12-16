"""Compare the four regional TZif histories in two independently built TZPACKs."""

import argparse
import datetime as dt
import io
from pathlib import Path
import struct
from zoneinfo import ZoneInfo

REGIONS = ('Asia/Shanghai', 'Asia/Hong_Kong', 'Asia/Macau', 'Asia/Taipei')
EPOCH = dt.datetime(1970, 1, 1, tzinfo=dt.timezone.utc)
BEGIN = int((dt.datetime(1900, 1, 1, tzinfo=dt.timezone.utc) - EPOCH).total_seconds()) - 86400
END = int((dt.datetime(2101, 1, 1, tzinfo=dt.timezone.utc) - EPOCH).total_seconds())


def regions(path):
    data = path.read_bytes()
    magic, version, profile, count, _, size, end, release = struct.unpack_from('<8s6I16s', data)
    if (magic, version, profile, size) != (b'ASTRTZPK', 1, 1, len(data)):
        raise ValueError(f'{path}: invalid tzpack')
    offset, result = 48, {}
    for _ in range(count):
        length, kind, pos, n = struct.unpack_from('<HHII', data, offset)
        offset += 12
        name = data[offset:offset+length].decode('ascii')
        offset += length
        if name in REGIONS and kind == 0:
            result[name] = data[pos:pos+n]
    if offset != end or set(result) != set(REGIONS):
        raise ValueError(f'{path}: missing or invalid region index')
    return release.rstrip(b'\0').decode('ascii'), result


def history(tzif):
    # Skip the TZif v1 block by its counts, then read all signed 64-bit transitions.
    ut, std, leap, n, types, chars = struct.unpack_from('>6I', tzif, 20)
    h = 44 + ut + std + leap * 8 + n * 5 + types * 6 + chars
    if tzif[h:h+4] != b'TZif':
        raise ValueError('missing TZif 64-bit block')
    n, = struct.unpack_from('>I', tzif, h + 32)
    times = struct.unpack_from(f'>{n}q', tzif, h + 44)
    zone = ZoneInfo.from_file(io.BytesIO(tzif))
    def state(t):
        local = (EPOCH + dt.timedelta(seconds=t)).astimezone(zone)
        return int(local.utcoffset().total_seconds()), bool(local.dst()), local.tzname()
    records = {BEGIN: state(BEGIN)}
    for t in times:
        if BEGIN < t < END and state(t-1) != state(t):
            records[t] = state(t)
    # Footer changes can affect recurring future transitions absent from the explicit table.
    return records, tzif.rsplit(b'\n', 2)[-2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('old', type=Path)
    parser.add_argument('new', type=Path)
    args = parser.parse_args()
    old_id, old = regions(args.old)
    new_id, new = regions(args.new)
    print(f'{old_id} -> {new_id}: UTC transition, (offset seconds, DST, abbreviation)')
    changed = False
    for name in REGIONS:
        a, fa = history(old[name])
        b, fb = history(new[name])
        changes = [t for t in sorted(a.keys() | b.keys()) if a.get(t) != b.get(t)]
        print(f'{name}: {len(changes)} transition differences')
        for t in changes:
            print(EPOCH + dt.timedelta(seconds=t), a.get(t), '->', b.get(t))
        if fa != fb:
            print('POSIX recurrence:', fa, '->', fb)
        changed |= bool(changes) or fa != fb
    return int(changed)


if __name__ == '__main__':
    raise SystemExit(main())
