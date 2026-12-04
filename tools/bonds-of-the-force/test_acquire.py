"""Offline archive regressions; no installed game or downloaded mods required."""

import hashlib
import os
from pathlib import Path, PurePosixPath
import queue
import tempfile
import unittest
from unittest import mock
import zipfile

import acquire
import installer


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


class EscapedFilenameTests(unittest.TestCase):
    """The handoff recorded two archive names with &#39; for the apostrophe."""

    entry = {"filename": "Ajunta&#39;s Swords.7z"}

    def test_decoded_download_name_is_accepted(self):
        self.assertEqual(acquire.archive_names(self.entry),
                         ["Ajunta&#39;s Swords.7z", "Ajunta's Swords.7z"])
        self.assertTrue(acquire.names_entry("ajunta's swords.7z", self.entry))
        self.assertTrue(acquire.names_entry("Ajunta&#39;s Swords.7z", self.entry))
        self.assertFalse(acquire.names_entry("Ajunta Swords.7z", self.entry))

    def test_import_accepts_the_decoded_name_and_caches_under_the_catalog_name(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            download = root / "Ajunta's Swords.7z"
            download.write_bytes(bytes.fromhex("377abcaf271c") + b"payload")
            cached = acquire.import_archive(self.entry, download, root / "archives")
            self.assertEqual(cached.name, "Ajunta&#39;s Swords.7z")
            self.assertEqual(acquire.inspect_archives([self.entry], root / "archives"), [])


class ArchiveCacheTests(unittest.TestCase):
    """The archive cache may live on a drive without hard links, such as exFAT."""

    entry = {"filename": "mod.7z"}
    payload = bytes.fromhex("377abcaf271c") + b"payload"

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.download = self.root / "mod.7z"
        self.download.write_bytes(self.payload)
        self.cache = self.root / "archives"

    def without_hard_links(self):
        # CreateHardLinkW fails with ERROR_INVALID_FUNCTION on FAT and exFAT volumes.
        error = OSError(22, "Incorrect function", None, 1)
        patcher = mock.patch.object(acquire.os, "link", side_effect=error)
        patcher.start()
        self.addCleanup(patcher.stop)

    @unittest.skipUnless(os.name == "nt", "the installer runs on Windows")
    def test_import_works_on_a_drive_without_hard_links(self):
        self.without_hard_links()
        cached = acquire.import_archive(self.entry, self.download, self.cache)
        self.assertEqual(cached.read_bytes(), self.payload)
        self.assertEqual([path.name for path in self.cache.iterdir()], ["mod.7z"])

    @unittest.skipUnless(os.name == "nt", "the installer runs on Windows")
    def test_publish_keeps_a_copy_another_installer_finished_first(self):
        self.without_hard_links()
        other = bytes.fromhex("377abcaf271c") + b"other installer"
        def write(stream):
            stream.write(self.payload)
            (self.cache / "mod.7z").write_bytes(other)
        cached = acquire._commit(self.entry, self.cache, write)
        self.assertEqual(cached.read_bytes(), other)
        self.assertEqual([path.name for path in self.cache.iterdir()], ["mod.7z"])


class EngineBundleTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.kit = Path(temporary.name) / "kit"
        self.kit.mkdir()
        with zipfile.ZipFile(self.kit / "engine.zip", "w") as archive:
            archive.writestr("engine/engine.exe", b"exe")
        self.output = Path(temporary.name) / "out"
        patcher = mock.patch.object(installer, "HERE", self.kit)
        patcher.start()
        self.addCleanup(patcher.stop)

    def write_digest(self, value):
        (self.kit / "ENGINE-SHA256.txt").write_text(f"{value}  engine.zip\n", encoding="ascii")

    def test_mismatched_engine_bundle_is_rejected_before_extraction(self):
        self.write_digest("0" * 64)
        with self.assertRaises(ValueError):
            installer.extract_engine(self.output, self.output / "game")
        self.assertFalse(self.output.exists())

    def test_verified_engine_bundle_is_extracted_and_stamped(self):
        digest = hashlib.sha256((self.kit / "engine.zip").read_bytes()).hexdigest()
        self.write_digest(digest)
        engine = installer.extract_engine(self.output, self.output / "game")
        self.assertEqual((engine / ".botf-engine-sha256").read_text(encoding="ascii"), digest)


class PollTests(unittest.TestCase):
    def test_poll_keeps_running_after_a_completion_handler_fails(self):
        app = installer.Installer.__new__(installer.Installer)
        app.root = mock.Mock()
        app.events = queue.Queue()
        app.events.put(("done", (None, "Ready", True, False, None)))
        app.busy = True
        app.cancel_event = mock.Mock(is_set=lambda: False)
        app.cancel_button = mock.Mock()
        app.buttons = []
        app.status = mock.Mock()
        app.missing = []
        app.refresh = lambda: None
        app.ready_engine = Path("engine")
        app.launch = mock.Mock(side_effect=OSError("blocked"))
        with self.assertRaises(OSError):
            app.poll()
        app.root.after.assert_called_once_with(120, app.poll)
        self.assertFalse(app.busy)


if __name__ == "__main__":
    unittest.main()
