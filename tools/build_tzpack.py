"""Build an ASTRTZPK v1 pack from the local archives in tzdb.lock.json.

Run with python3 -I. The release build needs a POSIX host with make and cc;
it does not download anything or use an installed zic or zoneinfo directory.
"""

from __future__ import annotations

import argparse
from collections.abc import Collection, Mapping
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile


LOCK_PATH = Path(__file__).resolve().with_name("tzdb.lock.json")
# IANA Makefile's default TDATA (main form with backward, without backzone).
DATA_FILES = (
    "africa", "antarctica", "asia", "australasia", "europe", "northamerica",
    "southamerica", "etcetera", "factory", "backward",
)
CODE_FILES = ("Makefile", "private.h", "tzfile.h", "version", "zic.c")

MAGIC = b"ASTRTZPK"
FORMAT = 1
PROFILE = 1  # Named main + backward; slim TZif, no leaps or range cutoff.
MAX_ENTRIES = 4096
MAX_PACK_BYTES = 16 * 1024 * 1024
MAX_TZIF_BYTES = 256 * 1024
MAX_ARCHIVE_BYTES = 16 * 1024 * 1024
HEADER = struct.Struct("<8s6I16s")
ENTRY = struct.Struct("<HHII")
TZIF_HEADER = struct.Struct(">4sc15s6I")  # TZif itself uses big-endian fields.
COMPONENT = re.compile(r"[A-Za-z0-9_+.-]+")


def _version_bytes(version: str) -> bytes:
    if not isinstance(version, str) or not re.fullmatch(r"[0-9]{4}[a-z]{1,11}", version):
        raise ValueError(f"invalid tzdb version: {version!r}")
    return version.encode("ascii")


def _id_bytes(name: str) -> bytes:
    if not isinstance(name, str) or not 1 <= len(name) <= 127 or any(
        part in {".", ".."} or not COMPONENT.fullmatch(part) for part in name.split("/")
    ):
        raise ValueError(f"invalid TZID: {name!r}")
    return name.encode("ascii")


def _resolve_aliases(zones: Collection[str], aliases: Mapping[str, str]) -> dict[str, str]:
    resolved = {}
    for name in aliases:
        target = name
        chain = set()
        while target not in zones and target not in resolved:
            if target in chain:
                raise ValueError(f"Link cycle involving {target!r}")
            if target not in aliases:
                raise ValueError(f"Link {name!r} has no Zone or Link target {target!r}")
            chain.add(target)
            target = aliases[target]
            _id_bytes(target)
        resolved.update(dict.fromkeys(chain, resolved.get(target, target)))
    return resolved


def build_pack(version: str, zones: Mapping[str, bytes], aliases: Mapping[str, str]) -> bytes:
    """Serialize Zone IDs -> TZif bytes and Link IDs -> Zone or Link IDs.

    The caller supplies TZif payloads; the CLI separately checks that real zic
    output is slim and has no leap records. This function also supports fixtures.
    """
    version_field = _version_bytes(version)
    if not zones:
        raise ValueError("a tzpack requires at least one Zone record")
    if len(zones) + len(aliases) > MAX_ENTRIES:
        raise ValueError(f"too many tzpack records (maximum {MAX_ENTRIES})")
    if zones.keys() & aliases.keys():
        raise ValueError("an ID cannot be both a Zone and a Link")
    ids = sorted((_id_bytes(name), name) for name in (*zones, *aliases))
    canonical = _resolve_aliases(zones, aliases)
    record_index = {name: i for i, (_, name) in enumerate(ids)}
    index_end = HEADER.size + sum(ENTRY.size + len(encoded) for encoded, _ in ids)
    offset = index_end
    index = bytearray()
    payloads = []
    for encoded, name in ids:
        if name in zones:
            payload = zones[name]
            if (not isinstance(payload, bytes) or not payload.startswith(b"TZif")
                    or len(payload) > MAX_TZIF_BYTES):
                raise ValueError(f"invalid TZif payload for {name!r}")
            index.extend(ENTRY.pack(len(encoded), 0, offset, len(payload)))
            offset += len(payload)
            if offset > MAX_PACK_BYTES:
                raise ValueError(f"tzpack exceeds {MAX_PACK_BYTES} bytes")
            payloads.append(payload)
        else:
            index.extend(ENTRY.pack(len(encoded), 1, record_index[canonical[name]], 0))
        index.extend(encoded)
    header = HEADER.pack(MAGIC, FORMAT, PROFILE, len(ids), len(zones), offset,
                         index_end, version_field)
    return b"".join((header, index, *payloads))


def write_pack(output: os.PathLike[str] | str, version: str, zones: Mapping[str, bytes],
               aliases: Mapping[str, str]) -> None:
    """Atomically write build_pack(version, zones, aliases) to the given file path."""
    data = build_pack(version, zones, aliases)
    destination = Path(output)
    with tempfile.TemporaryDirectory(prefix=".tzpack-", dir=destination.parent) as work:
        candidate = Path(work) / "pack"
        candidate.write_bytes(data)
        os.replace(candidate, destination)


def _read_lock() -> tuple[str, dict[str, str]]:
    lock = json.loads(LOCK_PATH.read_text(encoding="ascii"))
    try:
        version = lock["version"]
        _version_bytes(version)
        hashes = {}
        for kind in ("tzcode", "tzdata"):
            url = f"https://data.iana.org/time-zones/releases/{kind}{version}.tar.gz"
            pin = lock[kind]
            digest = pin["sha256"]
            if pin["url"] != url or not isinstance(digest, str) or not re.fullmatch(r"[0-9a-f]{64}", digest):
                raise ValueError(f"invalid {kind} URL or SHA-256 in {LOCK_PATH.name}")
            hashes[kind] = digest
        return version, hashes
    except (KeyError, TypeError) as error:
        raise ValueError(f"invalid {LOCK_PATH.name}") from error


def _verified_archive(path: Path, digest: str) -> bytes:
    # Extract from these exact bytes, not by reopening the path after hashing.
    with path.open("rb") as archive:
        data = archive.read(MAX_ARCHIVE_BYTES + 1)
    if len(data) > MAX_ARCHIVE_BYTES:
        raise ValueError(f"archive exceeds {MAX_ARCHIVE_BYTES} bytes: {path}")
    actual = hashlib.sha256(data).hexdigest()
    if actual != digest:
        raise ValueError(f"SHA-256 mismatch for {path}: expected {digest}, got {actual}")
    return data


def _extract_archive(data: bytes, destination: Path) -> None:
    # IANA's separate release tarballs contain only flat, regular files.
    # Do not use extractall or preserve archive paths, modes, links, or metadata.
    destination.mkdir()
    total = 0
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        for member in archive:
            if (not 1 <= len(member.name) <= 127 or member.name in {".", ".."}
                    or not COMPONENT.fullmatch(member.name)
                    or member.type not in (tarfile.REGTYPE, tarfile.AREGTYPE)
                    or member.issparse() or member.size < 0):
                raise ValueError(f"unsafe archive member: {member.name!r}")
            total += member.size
            if total > MAX_ARCHIVE_BYTES:
                raise ValueError(f"extracted archive exceeds {MAX_ARCHIVE_BYTES} bytes")
            source = archive.extractfile(member)
            if source is None:
                raise ValueError(f"cannot read archive member: {member.name!r}")
            with source, (destination / member.name).open("xb") as output:
                shutil.copyfileobj(source, output)


def _read_records(sources: list[Path]) -> tuple[set[str], dict[str, str]]:
    zones: set[str] = set()
    aliases: dict[str, str] = {}
    for source in sources:
        with source.open(encoding="utf-8") as file:
            for number, line in enumerate(file, 1):
                fields = line.partition("#")[0].split()
                if not fields or fields[0] not in ("Zone", "Link"):
                    continue  # Rule, continuation, comment, or blank line.
                is_zone = fields[0] == "Zone"
                if (is_zone and len(fields) < 5) or (not is_zone and len(fields) != 3):
                    raise ValueError(f"invalid {fields[0]} record in {source.name}:{number}")
                name = fields[1] if is_zone else fields[2]
                _id_bytes(name)
                if name in zones or name in aliases:
                    raise ValueError(f"duplicate TZID {name!r} in {source.name}:{number}")
                if is_zone:
                    zones.add(name)
                else:
                    aliases[name] = fields[1]
    return zones, _resolve_aliases(zones, aliases)


def _check_slim_tzif(data: bytes, name: str) -> None:
    # Verify both TZif headers, the slim placeholder, and the 64-bit data
    # block/footer boundary. Both leap counters must be zero.
    first_end = TZIF_HEADER.size + 7
    if len(data) < first_end + TZIF_HEADER.size:
        raise ValueError(f"truncated TZif for {name!r}")
    magic, version, reserved, *counts = TZIF_HEADER.unpack_from(data)
    if (magic != b"TZif" or version not in (b"2", b"3", b"4") or reserved != bytes(15)
            or counts != [0, 0, 0, 0, 1, 1] or data[TZIF_HEADER.size:first_end] != bytes(7)):
        raise ValueError(f"invalid slim TZif compatibility block for {name!r}")
    magic2, version2, reserved2, ut, std, leaps, times, types, chars = TZIF_HEADER.unpack_from(data, first_end)
    if ((magic2, version2, reserved2) != (magic, version, reserved)
            or ut or std or leaps or not 1 <= types <= 256 or not chars):
        raise ValueError(f"invalid slim, no-leap TZif header for {name!r}")
    # Each transition is an eight-byte time plus a one-byte type index;
    # each type is six bytes, followed by the abbreviation table.
    end = first_end + TZIF_HEADER.size + 9 * times + 6 * types + chars
    footer = data[end:]
    if not re.fullmatch(rb"\n[!-~]*\n", footer):
        raise ValueError(f"invalid TZif block or footer length for {name!r}")


def _read_tzif(path: Path) -> bytes:
    with path.open("rb") as file:
        data = file.read(MAX_TZIF_BYTES + 1)
    if len(data) > MAX_TZIF_BYTES:
        raise ValueError(f"oversized zic output: {path}")
    return data


def _verify_output(root: Path, zones: Collection[str], aliases: Mapping[str, str]) -> dict[str, bytes]:
    pending = [root]
    files = {}
    while pending:
        for path in pending.pop().iterdir():
            mode = path.lstat().st_mode
            if stat.S_ISDIR(mode):
                pending.append(path)
            elif stat.S_ISREG(mode) or stat.S_ISLNK(mode):
                files[path.relative_to(root).as_posix()] = path
            else:
                raise ValueError(f"unexpected non-file zic output: {path}")
    expected = set(zones) | aliases.keys()
    if files.keys() != expected:
        missing = sorted(expected - files.keys())
        unexpected = sorted(files.keys() - expected)
        raise ValueError(f"zic output and source IDs differ: missing {missing[:5]}, unexpected {unexpected[:5]}")

    payloads = {}
    for name in sorted(zones):
        path = files[name]
        if not stat.S_ISREG(path.lstat().st_mode):
            raise ValueError(f"Zone {name!r} is not a regular zic output file")
        payloads[name] = _read_tzif(path)
        _check_slim_tzif(payloads[name], name)
    for name, target in sorted(aliases.items()):
        path = files[name]
        # zic may use hard links, symlinks, or copies. The source record, not
        # the filesystem representation, determines the canonical target.
        if path.is_symlink() and path.resolve(strict=True) != files[target].resolve(strict=True):
            raise ValueError(f"zic symlink for {name!r} does not resolve to {target!r}")
        if _read_tzif(path) != payloads[target]:
            raise ValueError(f"zic output for Link {name!r} differs from {target!r}")
    return payloads


def _build_release(tzcode: Path, tzdata: Path) -> tuple[str, dict[str, bytes], dict[str, str]]:
    version, hashes = _read_lock()
    code_archive = _verified_archive(tzcode, hashes["tzcode"])
    data_archive = _verified_archive(tzdata, hashes["tzdata"])
    with tempfile.TemporaryDirectory(prefix="iana-tzpack-") as work:
        root = Path(work).resolve()
        code, data, build, compiled = (root / name for name in ("code", "data", "build", "compiled"))
        _extract_archive(code_archive, code)
        _extract_archive(data_archive, data)
        for archive in (code, data):
            if (archive / "version").read_bytes() != _version_bytes(version) + b"\n":
                raise ValueError(f"{archive.name} archive does not declare version {version}")
        build.mkdir()
        compiled.mkdir()
        for directory, members in ((code, CODE_FILES), (data, DATA_FILES)):
            for member in members:
                shutil.copyfile(directory / member, build / member)
        sources = [build / name for name in DATA_FILES]
        zones, aliases = _read_records(sources)
        if not zones:
            raise ValueError("no Zone records in tzdata")

        # Keep make/compiler overrides, locale, and TZDIR out of the toolchain.
        search_path = os.environ.get("PATH", os.defpath).split(os.pathsep)
        env = {
            "PATH": os.pathsep.join(path for path in search_path if os.path.isabs(path)) or os.defpath,
            "LC_ALL": "C",
            "TZ": "UTC0",
        }
        # Use the verified version file instead of the release machinery that
        # tries to derive a version from Git and a full combined source tree.
        subprocess.run(["make", "-C", str(build), "CC=cc", "VERSION_DEPS=", "zic"],
                       cwd=root, check=True, env=env)
        zic = str(build / "zic")
        built_version = subprocess.check_output([zic, "--version"], cwd=root, env=env)
        if built_version != f"zic (tzcode) {version}\n".encode("ascii"):
            raise ValueError(f"built zic does not report tzcode {version}")
        # No -L, -r, or -R: no leap records or explicit time range limits.
        subprocess.run([zic, "-b", "slim", "-d", str(compiled), *(str(path) for path in sources)],
                       cwd=root, check=True, env=env)
        return version, _verify_output(compiled, zones, aliases), aliases


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tzcode", type=Path, required=True, help="local pinned tzcode tar.gz")
    parser.add_argument("--tzdata", type=Path, required=True, help="local pinned tzdata tar.gz")
    parser.add_argument("--output", type=Path, required=True, help="destination .tzpack file")
    args = parser.parse_args()
    if not sys.flags.isolated:
        parser.error("run with python3 -I")
    try:
        if args.output.resolve() in (args.tzcode.resolve(), args.tzdata.resolve(), LOCK_PATH):
            raise ValueError("the output must not overwrite a source archive or the lock")
        version, zones, aliases = _build_release(args.tzcode, args.tzdata)
        write_pack(args.output, version, zones, aliases)
    except (OSError, ValueError, tarfile.TarError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")
    print(f"{args.output}: tzdb {version}, {len(zones)} zones and {len(aliases)} aliases")
    return 0


if __name__ == "__main__":
    sys.exit(main())
