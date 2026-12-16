"""Build the little-endian BZSCALE1 time-scale section of astropack."""

import argparse
from datetime import date
from pathlib import Path
import struct
from zlib import crc32

import erfa
import numpy as np
from skyfield.api import load


EPOCH = date(1970, 1, 1)
FIRST = date(1897, 1, 1)
UTC_START = date(1960, 1, 1)
CONFIRMED_BEFORE = date(2027, 1, 1)  # Exclusive, from the civil UTC bulletin horizon.
HOLD_LAST_TAI_UTC = 1
DAY_US = 86_400_000_000


def midnight(day):
    return (day - EPOCH).days * DAY_US


def build():
    # Sample on the UT1 axis, including the right endpoint for interpolation.
    ts = load.timescale(builtin=True)
    days = np.arange((FIRST - EPOCH).days, (UTC_START - EPOCH).days + 1, 7)
    delta_t = ts.ut1_jd(2440587.5 + days).delta_t
    if not np.all(np.isfinite(delta_t)) or np.max(np.abs(delta_t)) > 60:
        raise ValueError('invalid historical Delta T')
    samples = np.rint(delta_t * 1_000_000).astype('<i4')

    # ERFA's pre-1972 table gives reference offsets, not offsets at entry.
    # Evaluate each segment at its actual start and one day later.
    records = bytearray()
    changes = erfa.leap_seconds.get()
    for year, month, _ in changes:
        start = date(int(year), int(month), 1)
        if start >= CONFIRMED_BEFORE:
            raise ValueError('UTC bulletin horizon needs review')
        tai = erfa.dat(year, month, 1, 0.0)
        rate = erfa.dat(year, month, 2, 0.0) - tai
        records.extend(struct.pack('<qqq', midnight(start),
                                   round((32.184 + tai) * 1e9), round(rate * 1e9)))
    if (start, tai) != (date(2017, 1, 1), 37.0):
        raise ValueError('unexpected last confirmed TAI-UTC offset')

    header = struct.pack('<8sIIqI', b'BZSCALE1', HOLD_LAST_TAI_UTC, len(changes),
                         midnight(CONFIRMED_BEFORE), len(samples))
    payload = records + samples.tobytes()
    return header + struct.pack('<I', crc32(payload, crc32(header))) + payload


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    blob = build()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(blob)
    print(f'{args.output}: {len(blob)} bytes, predicted from {CONFIRMED_BEFORE}')
