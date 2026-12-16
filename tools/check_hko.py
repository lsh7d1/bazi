#!/usr/bin/env python3
"""Compare the lunar API with local HKO Gregorian-to-lunar calendar tables."""

import argparse
import ctypes as ct
import datetime as dt
import os
from pathlib import Path
import re


class BaziLunar(ct.Structure):
    _fields_ = [(name, ct.c_int32) for name in ("year", "month", "day", "leap")]


ROW = re.compile(r"\s*(\d{4})年\s*(\d{1,2})月\s*(\d{1,2})日\s*(\S+)")
MONTHS = "正 二 三 四 五 六 七 八 九 十 十一 十二".split()
DAYS = ("初一 初二 初三 初四 初五 初六 初七 初八 初九 初十 "
        "十一 十二 十三 十四 十五 十六 十七 十八 十九 二十 "
        "廿一 廿二 廿三 廿四 廿五 廿六 廿七 廿八 廿九 三十").split()
DAY_NUMBER = {name: i for i, name in enumerate(DAYS, 1)}
MONTH_NUMBER = {prefix + name + "月": (i, leap)
                for leap, prefix in enumerate(("", "閏"))
                for i, name in enumerate(MONTHS, 1)}


def calendar_rows(directory):
    # The first file starts on 1900 lunar month 11, day 11. Only day 1 names a month.
    lunar_year, month, leap = 1900, 11, 0
    expected = dt.date(1901, 1, 1)
    for year in range(1901, 2027):
        path = directory / f"T{year}c.txt"
        for line in path.read_text(encoding="utf-8-sig").splitlines():
            match = ROW.match(line)
            if not match:
                continue
            date = dt.date(*map(int, match.groups()[:3]))
            if date.year != year or date != expected:
                raise ValueError(f"{path}: expected {expected}, found {date}")
            cell = match[4]
            if cell in MONTH_NUMBER:
                month, leap = MONTH_NUMBER[cell]
                if month == 1 and not leap:
                    lunar_year = year
                day = 1
            elif cell in DAY_NUMBER:
                day = DAY_NUMBER[cell]
            else:
                raise ValueError(f"{path}: {date}: unknown lunar date {cell!r}")
            yield date, (lunar_year, month, day, leap)
            expected += dt.timedelta(days=1)
        if expected != dt.date(year + 1, 1, 1):
            raise ValueError(f"{path}: missing {expected}")


def compare(lib, engine, directory):
    checked = [0, 0]
    differences = [0, 0]
    lunar = BaziLunar()
    for date, expected in calendar_rows(directory):
        status = lib.bazi_lunar_from_day_v1(engine, date.year, date.month, date.day,
                                            ct.byref(lunar))
        if status:
            raise RuntimeError(f"{date}: bazi_lunar_from_day_v1 returned {status}")
        actual = (lunar.year, lunar.month, lunar.day, lunar.leap)
        period = int(date.year >= 1949)
        checked[period] += 1
        if actual != expected:
            differences[period] += 1
            print(f"{date}: HKO={expected} bazi={actual}")
    for i, label in enumerate(("1901-1948 (report only)", "1949-2026")):
        print(f"{label}: {checked[i]} days, {differences[i]} differences")
    return int(differences[1] != 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", type=Path, required=True)
    parser.add_argument("--tz", type=Path, required=True)
    parser.add_argument("--astro", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True, help="directory of TYYYYc.txt files")
    args = parser.parse_args()

    lib = ct.CDLL(str(args.library.resolve()))
    lib.bazi_create_v1.argtypes = [ct.c_char_p, ct.c_char_p, ct.POINTER(ct.c_void_p)]
    lib.bazi_create_v1.restype = ct.c_int32
    lib.bazi_lunar_from_day_v1.argtypes = [ct.c_void_p, ct.c_int32, ct.c_int32, ct.c_int32,
                                           ct.POINTER(BaziLunar)]
    lib.bazi_lunar_from_day_v1.restype = ct.c_int32
    lib.bazi_destroy.argtypes = [ct.c_void_p]
    lib.bazi_destroy.restype = None

    engine = ct.c_void_p()
    status = lib.bazi_create_v1(os.fsencode(args.tz), os.fsencode(args.astro), ct.byref(engine))
    if status or not engine:
        raise RuntimeError(f"bazi_create_v1 failed (status {status})")
    try:
        return compare(lib, engine, args.directory)
    finally:
        lib.bazi_destroy(engine)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, ValueError) as exc:
        raise SystemExit(str(exc)) from exc
