"""Python 3.11 示例：从本地公历时间排盘，输出四柱和大运。

依赖：PATH 中的 protoc 36.2，以及当前 Python 环境中的 protobuf 7.36.2。
python3.11 -m pip install protobuf==7.36.2
assets=build/install/share/bazi
python3.11 -I examples/chart.py build/install/lib/libbazi.so "$assets/tzdb-2026f.tzpack" "$assets/astro-v1.astropack" "$assets/proto" 2024-02-10T16:00:00
"""

import argparse
import ctypes as C
from datetime import datetime
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def compute(lib, tz, astro, request):
    ptr = C.c_void_p
    lib.bazi_create_v1.argtypes = [C.c_char_p, C.c_char_p, C.POINTER(ptr)]
    lib.bazi_create_v1.restype = C.c_int32
    lib.bazi_compute_chart_v1.argtypes = [ptr, C.c_char_p, C.c_size_t, C.POINTER(ptr)]
    lib.bazi_compute_chart_v1.restype = C.c_int32
    lib.bazi_buffer_data.argtypes = [ptr, C.POINTER(C.c_size_t)]
    lib.bazi_buffer_data.restype = ptr  # protobuf 可含 NUL，必须按长度复制
    lib.bazi_buffer_destroy.argtypes = [ptr]
    lib.bazi_buffer_destroy.restype = None
    lib.bazi_destroy.argtypes = [ptr]
    lib.bazi_destroy.restype = None

    engine, buffer = ptr(), ptr()
    status = lib.bazi_create_v1(os.fsencode(tz), os.fsencode(astro), C.byref(engine))
    if status:
        raise SystemExit(f'bazi_create_v1: {status}')
    try:
        data = request.SerializeToString()
        status = lib.bazi_compute_chart_v1(engine, data, len(data), C.byref(buffer))
        if status:
            raise SystemExit(f'bazi_compute_chart_v1: {status}')
        try:
            size = C.c_size_t()
            address = lib.bazi_buffer_data(buffer, C.byref(size))
            return C.string_at(address, size.value)
        finally:
            lib.bazi_buffer_destroy(buffer)
    finally:
        lib.bazi_destroy(engine)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lib', type=Path)
    parser.add_argument('tz')
    parser.add_argument('astro')
    parser.add_argument('proto_dir', type=Path, help='包含 bazi/v1 的目录')
    parser.add_argument('birth', type=lambda s: datetime.strptime(s, '%Y-%m-%dT%H:%M:%S'))
    parser.add_argument('--sex', choices=['male', 'female', 'omit'], default='male')
    args = parser.parse_args()
    root = args.proto_dir.resolve()
    with tempfile.TemporaryDirectory() as out:
        subprocess.run(['protoc', f'-I{root}', f'--python_out={out}',
                        *sorted((root / 'bazi/v1').glob('*.proto'))], check=True)
        sys.path.insert(0, out)
        from bazi.v1 import chart_pb2, diagnostic_pb2, time_pb2
        sys.path.pop(0)

    birth = args.birth
    request = chart_pb2.ChartRequest()
    value = request.input
    value.solar.year, value.solar.month, value.solar.day = birth.year, birth.month, birth.day
    value.hour, value.minute, value.second = birth.hour, birth.minute, birth.second
    value.region = time_pb2.REGION_MAINLAND
    value.precision = time_pb2.TIME_PRECISION_EXACT_SECOND
    if args.sex != 'omit':
        value.sex = time_pb2.SEX_MALE if args.sex == 'male' else time_pb2.SEX_FEMALE
    raw = compute(C.CDLL(str(args.lib.resolve())), args.tz, args.astro, request)
    reply = chart_pb2.ChartResponse.FromString(raw)
    if reply.HasField('error'):
        raise SystemExit(diagnostic_pb2.ErrorCode.Name(reply.error.code))

    catalog = root.parent / 'catalog'
    manifest = json.loads((catalog / 'manifest.json').read_text(encoding='utf-8'))
    if manifest['version'] != reply.metadata.versions.catalog_version:
        raise SystemExit('词典版本与计算结果不符')
    labels = json.loads((catalog / 'zh-Hans.json').read_text(encoding='utf-8'))

    def name(pillar):
        return labels['sexagenary_cycle'][str(pillar.cycle)]

    print('四柱', *(name(p) for p in reply.result.pillars))
    if reply.result.major_luck:
        print('大运', *(name(node.pillar) for node in reply.result.major_luck))


if __name__ == '__main__':
    main()
