"""Offline archive regressions; no installed game or downloaded mods required."""

from pathlib import Path, PurePosixPath
import tempfile
import unittest
import zipfile

import acquire


class ZipExtractionTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.archive = self.root / "mod.zip"
        self.output = self.root / "output"

    def make_archive(self, entries):
        with zipfile.ZipFile(self.archive, "w") as archive:
            for name, contents in entries:
                archive.writestr(name, contents)

    def cancel_when(self, callback):
        token = acquire.cancel_requested.set(callback)
        self.addCleanup(acquire.cancel_requested.reset, token)

    def test_extracts_files_and_empty_directories_without_mac_metadata(self):
        self.make_archive([("mod/empty/", b""), ("mod/data.txt", b"data"),
                           ("__MACOSX/._data.txt", b"metadata")])
        acquire._extract_zip(self.archive, self.output)
        self.assertEqual((self.output / "mod/data.txt").read_bytes(), b"data")
        self.assertTrue((self.output / "mod/empty").is_dir())
        self.assertFalse((self.output / "__MACOSX").exists())

    def test_prefix_extracts_only_requested_subtree(self):
        self.make_archive([("mod/data.txt", b"data"), ("other.txt", b"other")])
        acquire._extract_zip(self.archive, self.output, PurePosixPath("mod"))
        self.assertEqual((self.output / "data.txt").read_bytes(), b"data")
        self.assertFalse((self.output / "other.txt").exists())

    def test_invalid_later_member_is_rejected_before_any_extraction(self):
        for invalid in ("../escape.txt", "DATA.txt", "NUL.txt"):
            with self.subTest(member=invalid):
                self.make_archive([("data.txt", b"data"), (invalid, b"bad")])
                with self.assertRaises(ValueError):
                    acquire._extract_zip(self.archive, self.output)
                self.assertFalse(self.output.exists())

    def test_cancellation_interrupts_a_large_member(self):
        payload = b"x" * (3 * 1024 * 1024)
        self.make_archive([("large.bin", payload), ("later.txt", b"later")])
        target = self.output / "large.bin"
        self.cancel_when(lambda: target.exists() and target.stat().st_size >= 1024 * 1024)
        with self.assertRaises(acquire.SetupCancelled):
            acquire._extract_zip(self.archive, self.output)
        self.assertLess(target.stat().st_size, len(payload))
        self.assertFalse((self.output / "later.txt").exists())

    def test_cancelled_unpack_preserves_cache_and_does_not_publish(self):
        self.make_archive([("large.bin", b"x" * (3 * 1024 * 1024))])
        original = self.archive.read_bytes()
        self.cancel_when(lambda: any(path.stat().st_size >= 1024 * 1024
                                    for path in self.root.glob("x*/mods/mod/large.bin")))
        with self.assertRaises(acquire.SetupCancelled):
            acquire.unpack_archives([{"filename": "mod.zip"}], self.root,
                                    self.output, log=lambda _: None)
        self.assertFalse(self.output.exists())
        self.assertEqual(self.archive.read_bytes(), original)
        self.assertEqual(list(self.root.iterdir()), [self.archive])


if __name__ == "__main__":
    unittest.main()
