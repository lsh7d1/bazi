import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SAMPLE = '''enum TestGroup {
  TEST_GROUP_UNSPECIFIED = 0;
  TEST_GROUP_ONE = 1; // 时|時
  TEST_GROUP_TWO = 2; // 日
}
'''


class OfficialCatalogTest(unittest.TestCase):
    def test_checked_in_outputs(self):
        subprocess.run([sys.executable, '-I', ROOT / 'tools/catalog.py', '--check'], check=True)

    def test_day_rollover_and_notices(self):
        for locale, change in [('zh-Hans', '换日'), ('zh-Hant', '換日')]:
            with self.subTest(locale=locale):
                groups = json.loads((ROOT / 'catalog' / (locale + '.json')).read_bytes())
                for group, count in [('notice_code', 13), ('notice_severity', 3), ('notice_action', 6)]:
                    self.assertEqual(set(groups[group]), {str(i) for i in range(1, count + 1)})
                for group in ('day_rollover', 'day_rollover_description'):
                    self.assertEqual(set(groups[group]), {'1', '2'})
                    for number, time in [('1', '00:00'), ('2', '23:00')]:
                        self.assertIn(time, groups[group][number])
                        self.assertIn(change, groups[group][number])


class CatalogTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.catalog = root / 'catalog'
        self.catalog.mkdir()
        self.tool = root / 'tools/catalog.py'
        self.tool.parent.mkdir()
        shutil.copyfile(ROOT / 'tools/catalog.py', self.tool)
        proto = root / 'proto/bazi/v1'
        proto.mkdir(parents=True)
        for name in ('common.proto', 'rules.proto'):
            shutil.copyfile(ROOT / 'proto/bazi/v1' / name, proto / name)
        self.sample = proto / 'sample.proto'
        self.sample.write_text(SAMPLE, encoding='utf-8')
        self.shensha = self.catalog / 'shensha.json'
        self.shensha.write_text('{"shen_sha_id":{"1001":["华盖","華蓋"]},'
                                '"rule_id":{"100001":["神煞","神煞"]}}', encoding='utf-8')
        (self.catalog / 'relations.json').write_text(
            '{"relation_id":{"1001":["相冲","相沖"]},"rule_id":{"200001":["冲","沖"]}}',
            encoding='utf-8')

    def cli(self, *args, success=True):
        result = subprocess.run([sys.executable, '-I', self.tool, *args], capture_output=True)
        self.assertEqual(result.returncode, 0 if success else 2, result.stderr)

    def test_generate(self):
        self.cli()
        self.cli('--check')
        manifest = json.loads((self.catalog / 'manifest.json').read_bytes())
        self.assertEqual(manifest['version'], '1.1.0')
        self.assertEqual(manifest['locales'], ['zh-Hans', 'zh-Hant'])
        for locale, hour, star, clash in [('zh-Hans', '时', '华盖', '冲'), ('zh-Hant', '時', '華蓋', '沖')]:
            groups = json.loads((self.catalog / (locale + '.json')).read_bytes())
            self.assertEqual(manifest['counts'], {k: len(v) for k, v in groups.items()})
            self.assertTrue(all('0' not in values for values in groups.values()))
            self.assertEqual(groups['test_group'], {'1': hour, '2': '日'})
            self.assertEqual(groups['shen_sha_id']['1001'], star)
            self.assertEqual(groups['relation_id']['1001'], '相' + clash)
            self.assertEqual(groups['rule_id'], {'100001': '神煞', '200001': clash})
            self.assertEqual(groups['entity_slot']['13'], '胎息')
            self.assertEqual(groups['entity_part']['4'], '藏干')
            self.assertEqual(groups['solar_term']['1'], '小寒')
            self.assertEqual(groups['na_yin']['1'], '海中金')
            self.assertEqual(list(groups['five_element'].values()), list('木火土金水'))
            for i in range(60):
                self.assertEqual(groups['sexagenary_cycle'][str(i + 1)],
                                 '甲乙丙丁戊己庚辛壬癸'[i % 10] + '子丑寅卯辰巳午未申酉戌亥'[i % 12])

    def test_check_is_read_only(self):
        self.cli('--check', success=False)
        self.assertFalse((self.catalog / 'manifest.json').exists())
        self.cli()
        for name in ('manifest.json', 'zh-Hans.json', 'zh-Hant.json'):
            path = self.catalog / name
            content = path.read_bytes()
            path.write_bytes(b'{}')
            self.cli('--check', success=False)
            self.assertEqual(path.read_bytes(), b'{}')
            path.write_bytes(content)

    def test_invalid_enum(self):
        for old, new in [('UNSPECIFIED', 'NONE'), ('= 0', '= 1'), ('= 2', '= 1'), ('= 2', '= 3'),
                         ('TWO', 'ONE'), ('// 日', ''), ('时|時', '时|'), ('时|時', '时|日'),
                         ('TEST_GROUP_ONE', 'OTHER_ONE'), ('}', ''), ('}', '}\n' + SAMPLE)]:
            with self.subTest(old=old, new=new):
                self.sample.write_text(SAMPLE.replace(old, new), encoding='utf-8')
                self.cli(success=False)

    def test_invalid_external_ids_and_labels(self):
        source = self.shensha.read_text(encoding='utf-8')
        for old, new in [('1001', '0'), ('1001', '01'), ('1001', '4294967296'),
                         ('100001', '200001'), ('1001', '1001":[],"1001'),
                         ('华盖', ''), (',"華蓋"', ''), ('shen_sha_id', 'unknown')]:
            with self.subTest(old=old, new=new):
                self.shensha.write_text(source.replace(old, new), encoding='utf-8')
                self.cli(success=False)
        self.shensha.unlink()
        self.cli(success=False)


if __name__ == '__main__':
    unittest.main()
