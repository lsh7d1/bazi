"""Build astro-v1.astropack offline from JPL DE440 and a binary time scale."""

import argparse
import hashlib
import os
import struct
from contextlib import closing
from datetime import date
from pathlib import Path
from tempfile import NamedTemporaryFile

import erfa
import numpy as np
from skyfield.api import load
from skyfield.jpllib import SpiceKernel


DE440_SHA256 = 'a4ce9bf9b3282becc9f4b2ac3cebe03a2ae7599981aabd7265fd8482fff7c4b5'
HEADER = struct.Struct('<8sIIiiIIqqIIQ')
FIRST_YEAR, LAST_YEAR = 1898, 2225
EPOCH = date(2000, 1, 1)  # J2000.0 is noon TT.
J2000 = 2451545.0
DAY_US = 86_400_000_000
LIGHT_KM_DAY = 299792.458 * 86400
AU_KM = 149597870.7
EOT_START = (date(1899, 12, 29) - EPOCH).days
EOT_COUNT = (date(2101, 1, 3) - EPOCH).days - EOT_START + 1
BATCH = 1024


def phase_error(spk, jd, tt, target):
    """Signed degrees to a solar term, or to conjunction if target is None."""
    tdb = tt + erfa.dtdb(jd, tt, 0., 0., 0., 0.) / 86400
    emb, emb_v = spk[0, 3].compute_and_differentiate(jd, tdb)
    earth, earth_v = spk[3, 399].compute_and_differentiate(jd, tdb)
    observer = emb + earth
    beta = np.ascontiguousarray((emb_v + earth_v).T / LIGHT_KM_DAY)
    inv_gamma = np.sqrt(1.0 - np.sum(beta * beta, axis=1))
    sun_au = np.linalg.norm(spk[0, 10].compute(jd, tdb) - observer, axis=0) / AU_KM
    ecliptic = erfa.ecm06(jd, tt)

    def longitude(moon):
        # Retard the barycentric source only; Earth stays at reception time.
        emission = tdb
        for _ in range(4):
            if moon:
                source = spk[0, 3].compute(jd, emission) + spk[3, 301].compute(jd, emission)
            else:
                source = spk[0, 10].compute(jd, emission)
            ray = source - observer
            distance = np.linalg.norm(ray, axis=0)
            emission = tdb - distance / LIGHT_KM_DAY
        direction = np.ascontiguousarray((ray / distance).T)
        apparent = erfa.ab(direction, beta, sun_au, inv_gamma)
        x, y, _ = erfa.rxp(ecliptic, apparent).T
        return np.degrees(np.arctan2(y, x))

    sun = longitude(False)
    if target is None:
        error = longitude(True) - sun  # Nutation in longitude cancels.
    else:
        error = sun + np.degrees(erfa.nut06a(jd, tt)[0]) - target
    return (error + 180) % 360 - 180


def solve(spk, estimates, target=None):
    """Solve nearby roots by secant iteration, keeping split Julian dates."""
    rate = 360 / (29.530588853 if target is None else 365.2422)
    events = np.empty(len(estimates), dtype='<i8')
    for i in range(0, len(estimates), BATCH):
        sl = slice(i, i + BATCH)
        days = np.rint(estimates[sl]).astype(np.int64)
        jd = J2000 + days
        angle = None if target is None else target[sl]
        t = estimates[sl] - days
        f = phase_error(spk, jd, t, angle)
        step = f / rate
        for _ in range(6):
            t -= step
            g = phase_error(spk, jd, t, angle)
            step = np.divide(g * step, f - g, out=g / rate, where=f != g)
            f = g
            if np.all(np.abs(step) * DAY_US < 0.1):
                break
        micros = np.rint(t * DAY_US).astype(np.int64)
        residual = phase_error(spk, jd, micros / DAY_US, angle)
        if not np.all(np.abs(residual) < 1e-9):
            raise ValueError(f'event residual exceeds tolerance in batch {i}')
        events[sl] = days * DAY_US + micros
    return events


def solar_terms(spk):
    # Minor Cold at 285 degrees, followed by 23 successive 15-degree steps.
    years = range(FIRST_YEAR, LAST_YEAR + 1)
    jan6 = np.array([(date(y, 1, 6) - EPOCH).days for y in years])
    index = np.arange(24)
    estimates = (jan6[:, None] + index * (365.2422 / 24)).ravel()
    terms = solve(spk, estimates, np.tile((285 + 15 * index) % 360, len(years)))
    if (len(terms) != 7872 or np.any(np.abs(terms[::24] / DAY_US - jan6) > 3)
            or not np.all((14 * DAY_US < np.diff(terms)) & (np.diff(terms) < 16 * DAY_US))):
        raise ValueError('invalid solar term sequence')
    return terms


def new_moons(spk):
    start = (date(FIRST_YEAR, 1, 1) - EPOCH).days - 0.5
    end = (date(LAST_YEAR + 1, 1, 1) - EPOCH).days - 0.5
    # Mean conjunction near J2000; include a lunation beyond each boundary.
    month = 29.530588853
    k = np.arange(np.floor((start - 5.26) / month), np.ceil((end - 5.26) / month) + 1)
    moons = solve(spk, 5.26 + k * month)
    gaps = np.diff(moons) / DAY_US
    if (moons[0] >= start * DAY_US or moons[-1] < end * DAY_US
            or not np.all((29 < gaps) & (gaps < 30))):
        raise ValueError('invalid conjunction sequence')
    return moons[(moons >= start * DAY_US) & (moons < end * DAY_US)]


def equation_of_time(kernel):
    """Apparent minus mean solar time, sampled at TT noon in 0.1 seconds."""
    ts = load.timescale(builtin=True)
    earth, sun = kernel['earth'], kernel['sun']
    samples = np.empty(EOT_COUNT, dtype='<i2')
    for i in range(0, EOT_COUNT, BATCH):
        stop = min(i + BATCH, EOT_COUNT)
        t = ts.tt_jd(J2000 + EOT_START + np.arange(i, stop))
        ra, _, _ = earth.at(t).observe(sun).apparent().radec(epoch='date')
        # Julian days start at noon, so UT1 fraction gives the mean hour angle.
        hours = t.gast - ra.hours - 24 * t.ut1_fraction
        seconds = ((hours + 12) % 24 - 12) * 3600
        if not np.all(np.abs(seconds) < 1100):
            raise ValueError(f'invalid equation of time in batch {i}')
        samples[i:stop] = np.rint(seconds * 10)
    if not (samples.min() < -8000 and samples.max() > 9500 and np.max(np.abs(np.diff(samples))) < 350):
        raise ValueError('invalid daily equation of time sequence')
    return samples


def publish(path, terms, moons, eot, scale):
    payload = terms.tobytes() + moons.tobytes() + eot.tobytes() + scale
    size = HEADER.size + len(payload)
    header = HEADER.pack(b'BAZIASTR', 1, 1, FIRST_YEAR, LAST_YEAR, len(terms),
                         len(moons), EOT_START * DAY_US, DAY_US, len(eot), len(scale), size)
    path.parent.mkdir(parents=True, exist_ok=True)
    with NamedTemporaryFile(dir=path.parent, delete=False) as output:
        tmp = Path(output.name)
        try:
            output.write(header + payload)
            output.flush()
            os.fchmod(output.fileno(), 0o644)
            os.fsync(output.fileno())
            if tmp.stat().st_size != size:
                raise OSError('incomplete astropack')
            os.replace(tmp, path)
        finally:
            tmp.unlink(missing_ok=True)
    print(f'{path}: {size} bytes; terms={len(terms)} moons={len(moons)} '
          f'eot={len(eot)} scale={len(scale)} bytes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--de440', required=True, type=Path)
    parser.add_argument('--scale', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    with args.de440.open('rb') as source:
        if hashlib.file_digest(source, 'sha256').hexdigest() != DE440_SHA256:
            parser.error('DE440 SHA-256 mismatch')
    scale = args.scale.read_bytes()
    if not scale:
        parser.error('empty time scale')
    with closing(SpiceKernel(str(args.de440))) as kernel:
        terms = solar_terms(kernel.spk)
        moons = new_moons(kernel.spk)
        eot = equation_of_time(kernel)
    publish(args.output, terms, moons, eot, scale)


if __name__ == '__main__':
    main()
