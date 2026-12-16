"""Offline tzpack builder tests. Run with python3 -I."""

from __future__ import annotations

import hashlib
import io
from pathlib import Path
import runpy
import struct
import tarfile
import tempfile
import unittest


BUILDER = runpy.run_path(str(Path(__file__).with_name("build_tzpack.py")))
build_pack = BUILDER["build_pack"]
write_pack = BUILDER["write_pack"]


def fixed_tzif(offset: int) -> bytes:
    header = b"TZif2" + bytes(15)
    slim = header + struct.pack(">6I", 0, 0, 0, 0, 1, 1) + bytes(7)
    full = header + struct.pack(">6I", 0, 0, 0, 0, 1, 4)
    return slim + full + struct.pack(">iBB", offset, 0, 0) + b"FIX\0\n\n"


def archive_with(*members: tarfile.TarInfo) -> bytes:
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w:gz") as archive:
        for member in members:
            archive.addfile(member, io.BytesIO(b"x" * member.size))
    return buffer.getvalue()


class WriterTest(unittest.TestCase):
    def test_wire_format(self):
        east, west = fixed_tzif(3600), fixed_tzif(-7200)
        zones = {"Z/W_est-1": west, "E+1": east}
        aliases = {"a": "E+1", "M": "A.1", "A.1": "Z/W_est-1"}
        index_end = 48 + 5 * 12 + sum(map(len, [*zones, *aliases]))
        total = index_end + len(east) + len(west)
        header = b"ASTRTZPK" + struct.pack("<6I", 1, 1, 5, 2, total, index_end) + b"2026f" + bytes(11)
        index = (
            struct.pack("<HHII", 3, 1, 3, 0) + b"A.1"
            + struct.pack("<HHII", 3, 0, index_end, len(east)) + b"E+1"
            + struct.pack("<HHII", 1, 1, 3, 0) + b"M"
            + struct.pack("<HHII", 9, 0, index_end + len(east), len(west)) + b"Z/W_est-1"
            + struct.pack("<HHII", 1, 1, 1, 0) + b"a"
        )
        self.assertEqual(build_pack("2026f", zones, aliases), header + index + east + west)
        self.assertEqual(build_pack("2026f", dict(reversed(list(zones.items()))),
                                    dict(reversed(list(aliases.items())))), header + index + east + west)

    def test_validation(self):
        for version in ("2026", "2026F", "٢٠٢٦f", "2026abcdefghijkz", "2026f\n"):
            with self.subTest(version=version), self.assertRaisesRegex(ValueError, "version"):
                build_pack(version, {}, {})
        for name in ("", "/Z", "Z/", "Z//B", "Z/./B", "Z/..", ".", "..", "x\\y", "É", "x\x00y", "x" * 128):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "TZID"):
                build_pack("2026f", {name: fixed_tzif(0)}, {})
        self.assertEqual(build_pack("2026abcdefghijk", {"x" * 127: fixed_tzif(0)}, {})[32:48],
                         b"2026abcdefghijk\0")
        with self.assertRaisesRegex(ValueError, "at least one Zone"):
            build_pack("2026f", {}, {})
        zones = {"Zone": fixed_tzif(0)}
        for aliases, reason in (({"Zone": "Zone"}, "both"), ({"A": "A"}, "cycle"),
                                ({"A": "B", "B": "A"}, "cycle"), ({"A": "NoZone"}, "target"),
                                ({"A": "X/.."}, "TZID")):
            with self.subTest(aliases=aliases), self.assertRaisesRegex(ValueError, reason):
                build_pack("2026f", zones, aliases)
        for payload in (b"", b"not TZif", b"TZif" + bytes(256 * 1024)):
            with self.assertRaisesRegex(ValueError, "payload"):
                build_pack("2026f", {"Zone": payload}, {})

    def test_pack_limits(self):
        zones = {"Zone": fixed_tzif(0)}
        aliases = {f"Alias/{i}": "Zone" for i in range(4095)}
        self.assertEqual(struct.unpack_from("<I", build_pack("2026f", zones, aliases), 16)[0], 4096)
        with self.assertRaisesRegex(ValueError, "records"):
            build_pack("2026f", zones, dict(aliases, Extra="Zone"))
        large_tzif = b"TZif" + bytes(256 * 1024 - 4)
        self.assertEqual(len(build_pack("2026f", {"Z": large_tzif}, {})), 48 + 13 + len(large_tzif))
        with self.assertRaisesRegex(ValueError, "exceeds"):
            build_pack("2026f", {f"Z{i}": large_tzif for i in range(64)}, {})

    def test_write_pack(self):
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "test.tzpack"
            zones = {"Zone": fixed_tzif(0)}
            write_pack(output, "2026f", zones, {})
            expected = build_pack("2026f", zones, {})
            self.assertEqual(output.read_bytes(), expected)
            with self.assertRaisesRegex(ValueError, "target"):
                write_pack(output, "2026f", zones, {"Alias": "not-present"})
            self.assertEqual(output.read_bytes(), expected)
            self.assertEqual(list(output.parent.iterdir()), [output])


class ReleaseTest(unittest.TestCase):
    def test_archive_verification_and_extraction(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            member = tarfile.TarInfo("version")
            member.size = 1
            contents = archive_with(member)
            archive = root / "archive.tar.gz"
            archive.write_bytes(contents)
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                BUILDER["_verified_archive"](archive, "0" * 64)
            verified = BUILDER["_verified_archive"](archive, hashlib.sha256(contents).hexdigest())
            BUILDER["_extract_archive"](verified, root / "extract")
            self.assertEqual((root / "extract" / "version").read_bytes(), b"x")

    def test_unsafe_archive_members(self):
        for name, kind in (("../escape", tarfile.REGTYPE), ("/absolute", tarfile.REGTYPE),
                           ("subdir/child", tarfile.REGTYPE), ("link", tarfile.SYMTYPE),
                           ("link", tarfile.LNKTYPE), ("device", tarfile.CHRTYPE)):
            with self.subTest(name=name, kind=kind), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                member = tarfile.TarInfo(name)
                member.type = kind
                member.linkname = "../escape"
                with self.assertRaisesRegex(ValueError, "unsafe archive member"):
                    BUILDER["_extract_archive"](archive_with(member), root / "extract")
                self.assertFalse((root / "escape").exists())

    def test_verify_zones_and_links(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "test-source"
            source.write_text("# Zone Ignored 0 - FIX\nZone Z1 1:00 - FIX\n"
                              "Zone Z2 1:00 - FIX\nLink Z1 L1\nLink L1 L2 # final target is Z1\n",
                              encoding="ascii")
            zones, aliases = BUILDER["_read_records"]([source])
            self.assertEqual((zones, aliases), ({"Z1", "Z2"}, {"L1": "Z1", "L2": "Z1"}))
            compiled = root / "compiled"
            compiled.mkdir()
            payload = fixed_tzif(3600)
            for name in ("Z1", "Z2", "L1"):
                (compiled / name).write_bytes(payload)
            verify = BUILDER["_verify_output"]
            with self.assertRaisesRegex(ValueError, "missing"):
                verify(compiled, zones, aliases)
            link = compiled / "L2"
            link.symlink_to("Z2")
            with self.assertRaisesRegex(ValueError, "does not resolve"):
                verify(compiled, zones, aliases)
            link.unlink()
            link.symlink_to("Z1")
            self.assertEqual(verify(compiled, zones, aliases), {"Z1": payload, "Z2": payload})
            (compiled / "L1").write_bytes(fixed_tzif(0))
            with self.assertRaisesRegex(ValueError, "differs"):
                verify(compiled, zones, aliases)

    def test_slim_tzif_profile(self):
        payload = fixed_tzif(0)
        check = BUILDER["_check_slim_tzif"]
        check(payload, "Z")
        for offset in (28, 79):  # 32-bit and 64-bit leap counts, respectively.
            corrupted = bytearray(payload)
            struct.pack_into(">I", corrupted, offset, 1)
            with self.assertRaisesRegex(ValueError, "TZif"):
                check(bytes(corrupted), "Z")
        with self.assertRaisesRegex(ValueError, "footer"):
            check(payload + b"unexpected", "Z")


if __name__ == "__main__":
    unittest.main()
