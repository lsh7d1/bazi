"""python3.11 -I tests/test_business.py LIB TZ ASTRO PROTO_DIR [--bench]

Requires protoc 36.2 on PATH and protobuf 7.36.2. PROTO_DIR contains bazi/v1.
The benchmark includes ctypes, buffer copy and release, excluding protobuf in Python.
"""

from concurrent.futures import ThreadPoolExecutor
import ctypes as C
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile
from timeit import repeat
import unittest


P = C.c_void_p
OUT = C.POINTER(P)


def load(path):
    lib = C.CDLL(str(Path(path).resolve()))

    def bind(name, result, *args):
        fn = getattr(lib, 'bazi_' + name)
        fn.restype, fn.argtypes = result, args

    bind('abi_version', C.c_uint32)
    bind('create_v1', C.c_int32, C.c_char_p, C.c_char_p, OUT)
    bind('destroy', None, P)
    bind('engine_info_v1', C.c_int32, P, OUT)
    for name in ('compute_chart_v1', 'expand_luck_v1'):
        bind(name, C.c_int32, P, C.c_char_p, C.c_size_t, OUT)
    bind('buffer_data', P, P, C.POINTER(C.c_size_t))
    bind('buffer_destroy', None, P)
    return lib


def create():
    engine = P()
    status = lib.bazi_create_v1(os.fsencode(tz), os.fsencode(astro), C.byref(engine))
    if status or not engine:
        raise RuntimeError(f'bazi_create_v1: {status}')
    return engine


def copy_buffer(buffer):
    try:
        size = C.c_size_t()
        data = lib.bazi_buffer_data(buffer, C.byref(size))
        if not data or not size.value:
            raise AssertionError('empty response')
        return C.string_at(data, size.value)
    finally:
        lib.bazi_buffer_destroy(buffer)


def call(function, engine, data=None):
    buffer = P()
    args = () if data is None else (data, len(data))
    status = function(engine, *args, C.byref(buffer))
    if status or not buffer:
        raise AssertionError(f'{function.__name__}: {status}')
    return copy_buffer(buffer)


def birth(year=2024, month=2, day=10, hour=16, minute=0, second=0, **options):
    value = tm.ChartInput(solar=dict(year=year, month=month, day=day), hour=hour,
                          minute=minute, second=second, region=tm.REGION_MAINLAND, **options)
    value.precision = tm.TIME_PRECISION_MINUTE if second is None else tm.TIME_PRECISION_EXACT_SECOND
    return value


def query(kind, first, last=0, month=0, sex=1):
    return luck.ExpandLuckRequest(input=birth(sex=sex), query=dict(
        kind=kind, first=first, last=last, month=month))


class Business(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = create()
        cls.addClassCleanup(lib.bazi_destroy, cls.engine)
        cls.info = rules.EngineInfo.FromString(call(lib.bazi_engine_info_v1, cls.engine))

    def request(self, message, error=0):
        if isinstance(message, chart.ChartRequest):
            fn, response = lib.bazi_compute_chart_v1, chart.ChartResponse
        else:
            fn, response = lib.bazi_expand_luck_v1, luck.ExpandLuckResponse
        reply = response.FromString(call(fn, self.engine, message.SerializeToString()))
        self.assertEqual(reply.WhichOneof('outcome'), 'error' if error else 'result', message)
        self.assertEqual(reply.error.code, error, message)
        if not error:
            self.assertEqual(reply.metadata.versions, self.info)
        return reply

    def compute(self, value, error=0, **options):
        return self.request(chart.ChartRequest(input=value, rules=options), error)

    def test_versions_and_defaults(self):
        self.assertEqual(lib.bazi_abi_version(), 1)
        self.assertEqual(self.info.abi_version, 1)
        for field in self.info.DESCRIPTOR.fields:
            self.assertTrue(getattr(self.info, field.name), field.name)
        reply = self.request(chart.ChartRequest(input=birth()))
        defaults = {f.name: 1 for f in rules.BaziRuleOptions.DESCRIPTOR.fields}
        self.assertEqual(reply.metadata.resolved_rules, rules.BaziRuleOptions(**defaults))
        self.assertEqual(reply, self.compute(birth(), **defaults))
        self.assertFalse(reply.result.HasField('luck_start'))
        self.assertFalse(reply.result.major_luck)

    def test_calendar(self):
        for solar, lunar in [((2024, 2, 10), (2024, 1, 1, False)),
                             ((2033, 12, 22), (2033, 11, 1, True))]:
            value = birth(*solar)
            result = self.compute(value).result
            date = result.time.lunar
            self.assertEqual((date.year, date.month, date.day, date.leap), lunar)
            value.lunar.CopyFrom(date)
            self.assertEqual(self.compute(value).result, result)
        self.compute(birth(1900, 1, 1, 0))
        late = self.compute(birth(2100, 12, 31, 23, 59, 59, microsecond=999999))
        self.assertTrue(late.diagnostics.flags & 128)
        solar = self.compute(birth(2024, 1, 1, 0, clock=3, longitude_deg=116.4074)).result.time
        self.assertEqual(solar.chart_clock, solar.solar.apparent)
        self.assertEqual(solar.chart_clock.date.year, 2023)
        self.assertAlmostEqual(solar.solar.longitude_sec, 27937.776)
        self.assertTrue(-210 < solar.solar.eot_sec < -150)

    def test_timezone(self):
        gap = self.compute(birth(1986, 5, 4, 2, 30), diag.ERROR_CODE_GAP).diagnostics
        self.assertTrue(gap.flags & 16)
        r = gap.resolution
        self.assertFalse(r.candidates or r.HasField('selected'))
        self.assertEqual((r.transition_unix_sec, r.before_offset_sec, r.after_offset_sec),
                         (515527200, 28800, 32400))
        fixed = self.compute(birth(1986, 5, 4, 2, 30, policy=tm.TIME_POLICY_FIXED_UTC8))
        self.assertTrue(fixed.diagnostics.flags & 4)
        value = birth(1991, 9, 15, 1, 30)
        fold = self.compute(value, diag.ERROR_CODE_FOLD).diagnostics
        self.assertTrue(fold.flags & 8)
        self.assertFalse(fold.resolution.HasField('selected'))
        candidates = fold.resolution.candidates
        self.assertEqual([(c.unix_us, c.offset_sec, c.is_dst) for c in candidates],
                         [(684865800000000, 32400, True), (684869400000000, 28800, False)])
        for index, choice in enumerate([tm.FOLD_CHOICE_EARLIER, tm.FOLD_CHOICE_LATER]):
            value.fold = choice
            reply = self.compute(value)
            self.assertTrue(reply.diagnostics.resolution.HasField('selected'))
            self.assertEqual(reply.diagnostics.resolution.selected, index)
            self.assertEqual(reply.result.time.birth.unix_us, candidates[index].unix_us)
            self.assertEqual(reply.result.time.correction.utc_offset_sec, candidates[index].offset_sec)
            self.assertEqual(diag.NOTICE_CODE_DST_ADJUSTED in [n.code for n in reply.notices], index == 0)
        for region, offset in enumerate([28800, 32400, 32400, 28800], 1):
            value = birth(1979, 10, 15)
            value.region = region
            self.assertEqual(self.compute(value).diagnostics.resolution.candidates[0].offset_sec, offset)

    def test_boundaries(self):
        reply = self.compute(birth(2024, 2, 4, 16, 27, None))
        crossed = {b.type: b for b in reply.diagnostics.boundaries if b.crosses}
        for kind in (diag.BOUNDARY_TYPE_YEAR, diag.BOUNDARY_TYPE_MONTH):
            boundary = crossed[kind]
            self.assertEqual(boundary.term, 3)
            self.assertEqual(boundary.distance_us, reply.result.time.until_jie_us)
            self.assertTrue(reply.diagnostics.flags & (1 << (23 + kind)))
        term = reply.result.time.next_jie
        self.assertLess(abs(term.instant.unix_us - 1707035227592518), 2000)
        for delta, cycles in [(-1, [40, 2]), (0, [41, 3])]:
            value = birth(2024, 2, 4, 16, 27, 7, microsecond=term.instant.unix_us % 1000000 + delta)
            result = self.compute(value).result
            self.assertEqual([p.cycle for p in result.pillars[:2]], cycles)
            self.assertEqual(result.time.birth.tt_us, term.instant.tt_us + delta)
        value = birth(2000, 1, 1, 23)
        for rollover, day, other_day in [(1, 55, 56), (2, 56, 55)]:
            result = self.compute(value, day_rollover=rollover).result
            self.assertEqual([p.cycle for p in result.pillars[2:]], [day, 1])
            basis = result.time.day_decision
            self.assertTrue(basis.is_late_zi)
            self.assertEqual((basis.day_date.day, basis.hour_stem_date.day), (rollover, 2))
            alt = basis.alternative
            self.assertEqual((alt.day_rollover, alt.day_cycle, alt.hour_cycle), (3 - rollover, other_day, 1))

    def check_references(self, owner, natal, nodes):
        def resolve(ref):
            self.assertIn(ref.part, range(1, 5))
            self.assertEqual(ref.HasField('node_id'), ref.slot in range(5, 9))
            if ref.HasField('node_id'):
                pillar = nodes[ref.node_id].pillar
            else:
                self.assertIn(ref.slot, range(1, 5))
                pillar = natal[ref.slot - 1]
            self.assertEqual(pillar.slot, ref.slot)
            self.assertEqual(ref.HasField('hidden_index'), ref.part == 4)
            return pillar.hidden[ref.hidden_index] if ref.part == 4 else pillar.stem

        for hit in owner.hits:
            self.assertTrue(hit.rule_id and hit.shen_sha_id and hit.evidence)
            resolve(hit.target)
            if nodes:
                self.assertEqual(hit.target.node_id, owner.node_id)
            for ref in hit.evidence:
                resolve(ref)
        for relation in owner.relations:
            self.assertTrue(relation.rule_id and relation.relation_id and relation.scope)
            self.assertIn(len(relation.participants), (2, 3))
            dynamic = []
            stems = {}
            for part in relation.participants:
                self.assertTrue(part.role)
                ref = part.entity
                stems[ref.part] = resolve(ref)
                if ref.HasField('node_id'):
                    dynamic.append(nodes[ref.node_id])
            if relation.relation_id == 1014:
                self.assertEqual(stems[2].stem, stems[4].stem)
            if relation.relation_id == 1015:
                self.assertEqual(stems[2].element, stems[4].element)
            if nodes:
                self.assertIn(owner.node_id, [n.node_id for n in dynamic])
                self.assertLess(max(n.start.tt_us for n in dynamic), min(n.end.tt_us for n in dynamic))
            else:
                self.assertEqual(relation.scope, 1)

    def test_natal(self):
        result = self.compute(birth()).result
        pillars = [*result.pillars, result.fetal_origin, result.life_palace,
                   result.body_palace, result.fetal_breath]
        self.assertEqual([p.slot for p in pillars], [1, 2, 3, 4, 10, 11, 12, 13])
        self.assertEqual([(p.stem.stem, p.branch) for p in pillars],
                         [(1, 5), (3, 3), (1, 5), (9, 9), (4, 6), (8, 8), (2, 12), (6, 10)])
        self.assertEqual([p.stem.day_master for p in result.pillars], [False, False, True, False])
        for p in pillars:
            self.assertEqual((p.cycle - 1) % 10 + 1, p.stem.stem)
            self.assertEqual((p.cycle - 1) % 12 + 1, p.branch)
            self.assertEqual(p.na_yin, (p.cycle + 1) // 2)
            self.assertEqual(len(p.void_branches), 2)
            self.assertTrue(p.day_growth and p.self_growth and p.hidden)
            self.assertTrue(all(h.ten_god and h.element and h.polarity for h in p.hidden))
        self.assertEqual([h.stem for h in result.pillars[3].hidden], [7, 9, 5])
        self.assertTrue(any(r.relation_id == 1014 for r in result.relations))
        self.assertTrue(any(h.shen_sha_id == 1011 and h.target.slot == 2 and h.target.part == 3
                            and h.evidence[0].slot == 1 and h.evidence[0].part == 3 for h in result.hits))
        self.check_references(result, result.pillars, {})
        alt = self.compute(birth(), hidden_order=2, shen_sha=2).result
        self.assertFalse(alt.hits)
        self.assertEqual([h.stem for h in alt.pillars[3].hidden], [7, 5, 9])
        self.check_references(alt, alt.pillars, {})

    def test_luck(self):
        chart_result = self.compute(birth(sex=1)).result
        self.assertEqual(chart_result.luck_start.direction, 1)
        self.assertEqual(self.compute(birth(sex=2)).result.luck_start.direction, 2)
        self.assertEqual(len(chart_result.major_luck), 10)
        self.assertEqual(chart_result.major_luck[0].start, chart_result.luck_start.instant)
        layers = set()
        for kind, first, last, count in [(1, 1, 10, 10), (2, 1, 3, 3),
                                         (3, 2034, 2035, 2), (4, 2034, 0, 12)]:
            result = self.request(query(kind, first, last)).result
            self.assertEqual(result.natal, chart_result.pillars)
            self.assertEqual(len(result.nodes), count)
            nodes = {n.node_id: n for n in [*result.nodes, *result.context]}
            self.assertEqual(len(nodes), count + len(result.context))
            self.assertNotIn(0, nodes)
            self.assertTrue(any(n.hits for n in result.nodes))
            for i, node in enumerate(result.nodes):
                self.assertEqual(node.pillar.slot, kind + 4)
                self.assertLess(node.start.tt_us, node.end.tt_us)
                if i:
                    self.assertEqual(result.nodes[i - 1].end, node.start)
                if kind == 1:
                    overview = chart_result.major_luck[i]
                    self.assertEqual((node.pillar, node.start, node.end, node.step),
                                     (overview.pillar, overview.start, overview.end, i + 1))
                elif kind == 2:
                    self.assertEqual((node.step, node.year), (i + 1, 2024 + i))
                elif kind == 3:
                    self.assertEqual((node.year, node.pillar.cycle), (2034 + i, 51 + i))
                else:
                    self.assertEqual((node.year, node.month), (2034, i + 1))
                    for r in node.relations:
                        layers.add(tuple(sorted(p.entity.slot for p in r.participants)))
                self.check_references(node, result.natal, nodes)
        for combination in [(5, 8), (7, 8), (5, 7, 8)]:
            self.assertIn(combination, layers)
        single = self.request(query(4, 2034, month=3)).result
        self.assertEqual(len(single.nodes), 1)
        self.assertEqual(single.nodes[0].start, result.nodes[2].start)

    def test_full_year_and_handover(self):
        request = query(4, 2024, sex=0)
        request.input.CopyFrom(birth(2024, 10, 10))
        full = self.request(request).result
        self.assertEqual([n.month for n in full.nodes], list(range(1, 13)))
        request.query.month = 1
        self.assertEqual(self.request(request).result.nodes[0].start, full.nodes[0].start)
        request = query(4, 2220)
        request.input.CopyFrom(birth(2024, 10, 10, sex=1))
        result = self.request(request).result
        steps = [n for n in result.context if n.pillar.slot == 5]
        self.assertTrue(steps)
        self.assertLessEqual(steps[0].start.tt_us, result.nodes[0].start.tt_us)
        self.assertGreaterEqual(steps[-1].end.tt_us, result.nodes[-1].end.tt_us)
        years = self.request(query(3, 2025, 2144)).result
        self.assertEqual(len(years.nodes), 120)
        context = {n.node_id: n for n in [*years.context, *years.nodes]}
        for node in years.nodes:
            for link in node.relations:
                ids = {p.entity.node_id for p in link.participants if p.entity.node_id}
                self.assertIn(node.node_id, ids)
                self.assertLess(max(context[i].start.tt_us for i in ids),
                                min(context[i].end.tt_us for i in ids))
        self.request(query(3, 2025, 2145), diag.ERROR_CODE_QUERY)
        self.request(query(4, 2025, 2035), diag.ERROR_CODE_QUERY)

    def test_errors(self):
        for field in ('solar', 'hour', 'minute', 'second', 'region', 'precision'):
            value = birth(hour=0)
            value.ClearField(field)
            self.compute(value, diag.ERROR_CODE_INPUT)
        self.compute(birth(1900, 2, 29), diag.ERROR_CODE_INPUT)
        self.compute(birth(2101), diag.ERROR_CODE_RANGE)
        self.compute(birth(clock=2), diag.ERROR_CODE_LONGITUDE)
        self.compute(birth(), diag.ERROR_CODE_RULE, rule_set_id=99)
        self.request(query(1, 1, sex=0), diag.ERROR_CODE_DIRECTION)
        self.request(query(4, 2034, month=13), diag.ERROR_CODE_QUERY)
        for fn in (lib.bazi_compute_chart_v1, lib.bazi_expand_luck_v1):
            buffer = P()
            self.assertEqual(fn(self.engine, b'\x0a\x02\xff', 3, C.byref(buffer)), -9)
            self.assertFalse(buffer)

    def test_lifetime_and_concurrency(self):
        jobs = [(lib.bazi_compute_chart_v1, chart.ChartRequest(input=birth(sex=1)).SerializeToString()),
                (lib.bazi_expand_luck_v1, query(4, 2034).SerializeToString()),
                (lib.bazi_engine_info_v1, None)]
        expected = [call(fn, self.engine, data) for fn, data in jobs]
        with ThreadPoolExecutor(max_workers=6) as pool:
            futures = [pool.submit(call, fn, self.engine, data) for fn, data in jobs * 16]
            for future, wanted in zip(futures, expected * 16, strict=True):
                self.assertEqual(future.result(), wanted)
        engine, buffer = create(), P()
        fn, data = jobs[0]
        try:
            self.assertEqual(fn(engine, data, len(data), C.byref(buffer)), 0)
        finally:
            lib.bazi_destroy(engine)
        self.assertEqual(copy_buffer(buffer), expected[0])

    def test_benchmark(self):
        if not benchmark:
            return
        for name, fn, message in [
            ('chart', lib.bazi_compute_chart_v1, chart.ChartRequest(input=birth(sex=1))),
            ('annual-10', lib.bazi_expand_luck_v1, query(3, 2034, 2043)),
            ('monthly-12', lib.bazi_expand_luck_v1, query(4, 2034)),
        ]:
            self.request(message)
            data = message.SerializeToString()
            size = len(call(fn, self.engine, data))
            times = repeat(lambda: call(fn, self.engine, data), repeat=5, number=100)
            print(f'{name}: {size} bytes, median of 5 x 100 calls: {median(times)*1e4:.2f} us/call')


if __name__ == '__main__':
    benchmark = sys.argv[-1] == '--bench'
    if benchmark:
        sys.argv.pop()
    _, library, tz, astro, proto_dir = sys.argv
    root = Path(proto_dir).resolve()
    with tempfile.TemporaryDirectory() as out:
        subprocess.run(['protoc', f'-I{root}', f'--python_out={out}',
                        *sorted((root / 'bazi/v1').glob('*.proto'))], check=True)
        sys.path.insert(0, out)
        from bazi.v1 import chart_pb2 as chart, diagnostic_pb2 as diag, luck_pb2 as luck
        from bazi.v1 import rules_pb2 as rules, time_pb2 as tm
        sys.path.pop(0)
    lib = load(library)
    unittest.main(argv=sys.argv[:1], verbosity=2)
