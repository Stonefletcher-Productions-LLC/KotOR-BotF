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


class UpstreamDownloadTests(unittest.TestCase):
    """A pinned repack (JAO.7z) also takes the source's own download of it:
    another name, format and layout, accepted only by its recorded digest."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.download = self.root / "Mod Release.zip"
        with zipfile.ZipFile(self.download, "w") as archive:
            archive.writestr("tslpatchdata/changes.ini", b"[Settings]")
        self.entry = {
            "filename": "Mod.7z",
            "extract_root": "Mod",
            "members": ["Mod/Mod"],
            "upstream": {"filename": "Mod Release.zip",
                         "sha256": acquire.digest(self.download),
                         "prefix": "Mod/Mod"},
        }
        self.cache = self.root / "archives"

    def test_the_source_download_is_cached_under_the_pinned_name_and_laid_out_as_the_repack(self):
        self.assertTrue(acquire.names_entry("mod release.zip", self.entry))
        cached = acquire.import_archive(self.entry, self.download, self.cache)
        self.assertEqual(cached.name, "Mod.7z")
        self.assertEqual(acquire.inspect_archives([self.entry], self.cache), [])
        extracted = self.root / "extracted"
        acquire.unpack_archives([self.entry], self.cache, extracted, log=lambda _: None)
        self.assertEqual((extracted / "Mod/Mod/Mod/tslpatchdata/changes.ini").read_bytes(), b"[Settings]")

    def test_another_file_under_the_source_name_is_refused(self):
        with zipfile.ZipFile(self.download, "a") as archive:
            archive.writestr("extra.txt", b"changed upstream")
        with self.assertRaises(ValueError):
            acquire.import_archive(self.entry, self.download, self.cache)

    def test_the_pinned_repack_is_unpacked_as_before(self):
        repack = self.root / "Mod.7z"
        repack.write_bytes(bytes.fromhex("377abcaf271c") + b"payload")
        self.assertEqual(acquire._verify(self.entry, repack), ".7z")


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


class TarListingTests(unittest.TestCase):
    def extract_with_listing(self, names):
        calls = []
        def run(command):
            calls.append(command)
            if command[1] == "-tvf":
                stdout = "".join(f"-rw-r--r--  0 0 0 1 Jan 1 2020 {name}\n" for name in names)
            else:
                stdout = "".join(f"{name}\n" for name in names)
            return installer.subprocess.CompletedProcess(command, 0, stdout, "")
        with tempfile.TemporaryDirectory() as temporary, \
                mock.patch.object(acquire.shutil, "which", return_value="tar.exe"), \
                mock.patch.object(acquire, "extract_command", side_effect=run):
            acquire._extract_tar(Path(temporary) / "mod.7z", Path(temporary) / "out")
        return calls

    def test_case_only_duplicate_members_are_rejected_before_extraction(self):
        with self.assertRaises(ValueError) as caught:
            self.extract_with_listing(["Override/Data.tga", "override/data.TGA"])
        self.assertIn("Duplicate member", str(caught.exception))

    def test_distinct_members_are_extracted(self):
        calls = self.extract_with_listing(["Override/a.tga", "Override/b.tga"])
        self.assertEqual(calls[-1][1], "-xf")


class SteamLibraryTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.steam = Path(temporary.name) / "Steam"
        (self.steam / "steamapps").mkdir(parents=True)
        self.config = self.steam / "steamapps" / "libraryfolders.vdf"
        self.library = Path(temporary.name) / "Library"

    def test_non_utf8_library_file_falls_back_to_the_system_code_page(self):
        self.config.write_bytes(b'"libraryfolders"\n{\n "1"\n {\n  "path"  "'
                                + str(self.library).replace("\\", "\\\\").encode("ascii")
                                + b'"\n  "label"  "Spi\xe9le"\n }\n}\n')
        game = self.library / "steamapps" / "common" / "swkotor"
        game.mkdir(parents=True)
        (game / "swkotor.exe").write_bytes(b"")
        libraries = installer.steam_libraries(self.steam)
        self.assertEqual(libraries, [self.steam, self.library])
        self.assertEqual(installer.find_game(libraries), str(game))

    def test_byte_order_mark_is_accepted(self):
        self.config.write_bytes(b'\xef\xbb\xbf"path" "' + str(self.library).encode("ascii") + b'"')
        self.assertEqual(installer.steam_libraries(self.steam), [self.steam, self.library])

    def test_unreadable_library_file_means_no_extra_libraries(self):
        self.config.write_bytes(b'"path" "D:\\\\Games"')
        with mock.patch.object(installer.Path, "read_bytes", side_effect=PermissionError("denied")):
            self.assertEqual(installer.steam_libraries(self.steam), [self.steam])
            self.assertEqual(installer.find_game([self.steam]), "")


class SetupFixture(unittest.TestCase):
    """A synthetic verified setup in a temporary folder with a matching engine kit."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.kit = self.root / "kit"
        self.kit.mkdir()
        self.write_engine(b"exe")
        patcher = mock.patch.object(installer, "HERE", self.kit)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.home = self.root / "home"
        self.installed = self.home / "installed"
        self.game = self.make_game(self.installed / "game")
        self.engine = installer.extract_engine(self.installed / "runtime", self.game)
        (self.installed / "verified-engine.txt").write_text("runtime/engine", encoding="utf-8")
        self.write(self.engine / "saves" / "000001 - Game0" / "savegame.sav", b"save")

    def write_engine(self, executable):
        with zipfile.ZipFile(self.kit / "engine.zip", "w") as archive:
            archive.writestr("engine/engine.exe", executable)
            archive.writestr("engine/Play KotOR Co-op.cmd", b"@echo off")
        digest = hashlib.sha256((self.kit / "engine.zip").read_bytes()).hexdigest()
        (self.kit / "ENGINE-SHA256.txt").write_text(f"{digest}  engine.zip\n", encoding="ascii")

    @staticmethod
    def write(path, contents=b""):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(contents)
        return path

    def make_game(self, game):
        self.write(game / "chitin.key")
        self.write(game / "swkotor.exe")
        self.write(game / installer.replay.STAGED_COPY_MARKER)
        return game

    def make_backup(self, name, *, full=True):
        backup = self.home / name
        if full:
            self.write(backup / "verified-engine.txt", b"runtime/engine")
            self.write(backup / "runtime" / "engine" / "saves" / "000001 - Game0" / "savegame.sav", b"old")
        else:
            self.make_game(backup)
        return backup


class BackupCleanupTests(SetupFixture):
    def test_only_installer_backups_with_carried_forward_saves_are_removed(self):
        old = self.make_backup("backup-.b-old_0001")
        newest = self.make_backup("backup-.b-new_0001", full=False)
        unmarked = self.write(self.home / "backup-.b-unmarked" / "data.bin").parent
        foreign = self.make_backup("backup-mine")
        lost_save = self.make_backup("backup-.b-lost0001")
        self.write(lost_save / "runtime" / "engine" / "saves" / "000002 - Game1" / "savegame.sav", b"only here")
        removed, kept = installer.remove_backups(self.home, keep=newest)
        self.assertEqual(removed, [old])
        self.assertEqual([path for path, _ in kept], [lost_save])
        for path in (newest, unmarked, foreign, lost_save, self.engine / "saves"):
            self.assertTrue(path.is_dir(), path)

    def test_game_backup_with_saves_from_the_original_executable_is_kept(self):
        backup = self.make_backup("backup-.b-gamesave", full=False)
        self.write(backup / "saves" / "000009 - Vanilla" / "savegame.sav", b"vanilla")
        removed, kept = installer.remove_backups(self.home)
        self.assertEqual(removed, [])
        self.assertEqual(kept[0][0], backup)

    def test_nothing_is_removed_while_verification_has_failed(self):
        backup = self.make_backup("backup-.b-old_0001")
        (self.installed / "verification-failed.txt").write_text("log", encoding="utf-8")
        with self.assertRaises(RuntimeError):
            installer.remove_backups(self.home)
        self.assertTrue(backup.is_dir())

    def test_nothing_is_removed_when_the_runtime_is_not_ready(self):
        backup = self.make_backup("backup-.b-old_0001")
        (self.engine / "reone.cfg").write_text("game=elsewhere\n", encoding="utf-8")
        with self.assertRaises(RuntimeError):
            installer.remove_backups(self.home)
        self.assertTrue(backup.is_dir())

    def repair(self):
        """Run the repair task with the archive, replay and verify steps replaced."""
        source = self.make_game(self.root / "steam" / "swkotor")
        app = installer.Installer.__new__(installer.Installer)
        app.home = mock.Mock(get=lambda: str(self.home))
        app.game = mock.Mock(get=lambda: str(source))
        app.catalog = []
        app.get_available_archives = mock.Mock()
        tasks = []
        app.start = lambda task, **_: tasks.append(task)
        def stage(_source, destination):
            self.make_game(destination)
        def unpack(_catalog, _folder, extracted, log=None):
            extracted.mkdir()
        with mock.patch.object(installer.messagebox, "askyesno", return_value=True), \
                mock.patch.object(installer.replay, "validate_clean_game"), \
                mock.patch.object(installer.acquire, "inspect_archives", return_value=[]), \
                mock.patch.object(installer, "check_setup_space", return_value="space"), \
                mock.patch.object(installer, "stage_game", side_effect=stage), \
                mock.patch.object(installer.acquire, "unpack_archives", side_effect=unpack):
            app.install()
            return tasks[0](lambda _: None)

    def test_successful_repair_keeps_only_its_own_backup(self):
        old = self.make_backup("backup-.b-old_0001")
        with mock.patch.object(installer, "run_worker"):
            result = self.repair()
        self.assertFalse(old.exists())
        self.assertTrue(result.backup.is_dir())
        self.assertTrue(installer.BACKUP_NAME.fullmatch(result.backup.name))
        self.assertTrue((self.engine / "saves" / "000001 - Game0" / "savegame.sav").is_file())

    def work_folders(self):
        return [path for path in self.home.iterdir() if path.name.startswith(".b-")]

    def test_successful_repair_removes_its_working_files(self):
        with mock.patch.object(installer, "run_worker"):
            self.repair()
        self.assertEqual(self.work_folders(), [])

    def test_repair_succeeds_when_working_files_cannot_be_removed(self):
        remove_tree = installer._remove_tree
        def locked(path):
            if path.name.endswith("-mods"):
                raise PermissionError(13, "in use", str(path))
            remove_tree(path)
        with mock.patch.object(installer, "run_worker"), \
                mock.patch.object(installer, "_remove_tree", side_effect=locked):
            result = self.repair()
        self.assertTrue(result.backup.is_dir())
        self.assertFalse((self.installed / "verification-failed.txt").exists())
        self.assertTrue((self.installed / "game" / "chitin.key").is_file())
        leftover = self.work_folders()
        self.assertEqual(len(leftover), 1)
        self.assertIn(f"Some working files could not be removed: {leftover[0]}", result)

    def test_failed_verification_during_repair_removes_nothing(self):
        old = self.make_backup("backup-.b-old_0001")
        failure = installer.subprocess.CalledProcessError(1, "verify")
        with mock.patch.object(installer, "run_worker", side_effect=[None, failure]), \
                mock.patch.object(installer, "remove_backups") as remove:
            with self.assertRaises(RuntimeError):
                self.repair()
        remove.assert_not_called()
        self.assertTrue(old.is_dir())
        self.assertTrue((self.installed / "game" / "chitin.key").is_file())

    def test_rolled_back_swap_removes_nothing(self):
        old = self.make_backup("backup-.b-old_0001")
        with mock.patch.object(installer, "run_worker"), \
                mock.patch.object(installer, "replace_setup", side_effect=OSError("in use")), \
                mock.patch.object(installer, "remove_backups") as remove:
            with self.assertRaises(RuntimeError):
                self.repair()
        remove.assert_not_called()
        self.assertTrue(old.is_dir())

    def test_swap_rollback_restores_the_previous_setup(self):
        target = self.write(self.home / "target" / "file.txt").parent
        backup = self.home / "backup-.b-rollback"
        with self.assertRaises(OSError):
            installer.replace_setup(self.home / "missing", target, backup)
        self.assertTrue((target / "file.txt").is_file())
        self.assertFalse(backup.exists())


class RuntimeUpdateTests(SetupFixture):
    def stamped_runtime(self, name):
        runtime = self.installed / name
        self.write(runtime / "engine" / ".botf-engine-sha256", b"0" * 64)
        self.write(runtime / "engine" / "saves" / "000001 - Game0" / "savegame.sav", b"older")
        return runtime

    def test_update_keeps_current_and_previous_runtimes_only(self):
        stale = self.stamped_runtime("runtime-stale001")
        partial = self.write(self.installed / "runtime-partial1" / installer.RUNTIME_MARKER).parent
        unmarked = self.write(self.installed / "runtime-unmarked" / "notes.txt").parent
        other = self.stamped_runtime("runtime-mine")
        self.write_engine(b"new exe")
        engine = installer.update_runtime(self.installed, self.game)
        self.assertEqual(installer.runtime_from_marker(self.installed), engine)
        self.assertEqual((engine / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"save")
        self.assertTrue(self.engine.is_dir(), "previous runtime is kept")
        self.assertFalse(stale.exists())
        self.assertFalse(partial.exists())
        self.assertTrue(unmarked.is_dir())
        self.assertTrue(other.is_dir())

    def test_runtime_holding_a_save_missing_from_the_update_is_kept(self):
        stale = self.stamped_runtime("runtime-stale001")
        self.write(stale / "engine" / "saves" / "000005 - Lost" / "savegame.sav", b"only here")
        installer.update_runtime(self.installed, self.game)
        self.assertTrue(stale.is_dir())

    def test_third_update_removes_the_original_runtime(self):
        first = installer.update_runtime(self.installed, self.game)
        second = installer.update_runtime(self.installed, self.game)
        self.assertFalse(self.engine.exists())
        self.assertTrue(first.is_dir())
        self.assertEqual(installer.runtime_from_marker(self.installed), second)

    def test_failed_update_removes_its_partial_runtime(self):
        before = sorted(self.installed.iterdir())
        with mock.patch.object(installer, "preserve_runtime_data", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                installer.update_runtime(self.installed, self.game)
        self.assertEqual(sorted(self.installed.iterdir()), before)
        self.assertEqual(installer.runtime_from_marker(self.installed), self.engine)


if __name__ == "__main__":
    unittest.main()
