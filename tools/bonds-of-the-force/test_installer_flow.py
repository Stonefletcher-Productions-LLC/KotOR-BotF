"""Tests for the installer's setup flow: crash recovery, publishing a verified
build, worker errors, the window's busy state, kit and folder checks."""
import contextlib
import hashlib
import io
import json
import shutil
import os
from pathlib import Path
import queue
import runpy
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
import uuid
from unittest import mock
import zipfile

import installer

_record_folder = None


def setUpModule():
    # Tests never write this PC's real setup-folder record.
    global _record_folder
    _record_folder = tempfile.TemporaryDirectory()
    installer.LAST_SETUP_RECORD = Path(_record_folder.name) / "last-setup.txt"
    # Nor do they find shortcuts on this PC's Desktop or Start menu.
    installer.desktop_folder = lambda: Path(_record_folder.name) / "Desktop"
    installer.start_menu_folder = lambda: None


def tearDownModule():
    _record_folder.cleanup()


class TextureUpgradeTests(unittest.TestCase):
    def test_custom_texture_keeps_source_and_existing_setup(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            home = root / "setup"
            installed = home / "installed"
            installed.mkdir(parents=True)
            marker = installed / "external-game.txt"
            game = root / "external"
            override = game / "Override"
            override.mkdir(parents=True)
            marker.write_text(str(game))
            texture = override / next(iter(installer.LEGACY_TEXTURES))
            texture.write_bytes(b"custom replacement")
            with self.assertRaisesRegex(installer.VerificationFailed, "Custom texture"):
                installer.upgrade_legacy_textures(home, game, home / "log", lambda _: None)
            self.assertEqual(texture.read_bytes(), b"custom replacement")
            self.assertEqual(installer.setup_game(installed), game)
            self.assertEqual(list(home.glob(".b-*")), [])
            self.assertEqual(list(home.glob(".legacy-tex-*")), [])

    def test_in_place_upgrade_moves_only_legacy_textures_and_keeps_external_game(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            home = root / "setup"
            installed = home / "installed"
            installed.mkdir(parents=True)
            game = root / "external"
            override = game / "Override"
            override.mkdir(parents=True)
            (installed / "external-game.txt").write_text(str(game), encoding="utf-8")
            name = next(iter(installer.LEGACY_TEXTURES))
            payload = b"legacy texture payload"
            expected = hashlib.sha256(payload).hexdigest()
            texture = override / name
            texture.write_bytes(payload)
            keep = override / "keep_me.tga"
            keep.write_bytes(b"keep")
            verified_paths = []
            def fake_worker(_log, cmd, target, *_args, progress=None):
                verified_paths.append((cmd, Path(target)))
                self.assertFalse(texture.exists())
                self.assertTrue(keep.is_file())
            with mock.patch.dict(installer.LEGACY_TEXTURES, {name: expected}, clear=True), \
                    mock.patch.object(installer, "run_worker", side_effect=fake_worker), \
                    mock.patch.object(installer, "copy_game", side_effect=AssertionError("copied whole game")):
                backup = installer.upgrade_legacy_textures(home, game, home / "log", lambda _: None)
            self.assertEqual(verified_paths, [("verify", game)])
            self.assertFalse(texture.exists())
            self.assertEqual(keep.read_bytes(), b"keep")
            self.assertEqual(backup, home / installer.LEGACY_TEXTURES_BACKUP)
            self.assertEqual((backup / name).read_bytes(), payload)
            self.assertEqual(installer.setup_game(installed), game)
            self.assertFalse((installed / "game").exists())
            self.assertEqual(list(home.glob(".legacy-tex-*")), [])

    def test_failed_verification_restores_moved_textures_and_marks_failure(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            home = root / "setup"
            installed = home / "installed"
            installed.mkdir(parents=True)
            game = root / "external"
            override = game / "Override"
            override.mkdir(parents=True)
            items = list(installer.LEGACY_TEXTURES)[:2]
            patched = {}
            for index, name in enumerate(items):
                data = f"legacy-{index}".encode()
                (override / name).write_bytes(data)
                patched[name] = hashlib.sha256(data).hexdigest()
            failure = installer.WorkerFailed(installer.VERIFY_MISMATCH)
            with mock.patch.dict(installer.LEGACY_TEXTURES, patched, clear=True), \
                    mock.patch.object(installer, "run_worker", side_effect=failure):
                with self.assertRaises(installer.VerificationFailed) as caught:
                    installer.upgrade_legacy_textures(home, game, home / "verify.log", lambda _: None)
            self.assertIn(installer.REPAIR_HINT, str(caught.exception))
            self.assertTrue((installed / "verification-failed.txt").is_file())
            for index, name in enumerate(items):
                self.assertEqual((override / name).read_bytes(), f"legacy-{index}".encode())
            self.assertEqual(list(home.glob(".legacy-tex-*")), [])
            self.assertFalse((home / installer.LEGACY_TEXTURES_BACKUP).exists())

    def test_cancelled_verification_restores_moved_textures_without_marking_failure(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            home = root / "setup"
            installed = home / "installed"
            installed.mkdir(parents=True)
            game = root / "external"
            override = game / "Override"
            override.mkdir(parents=True)
            name = next(iter(installer.LEGACY_TEXTURES))
            payload = b"cancel-me"
            (override / name).write_bytes(payload)
            with mock.patch.dict(installer.LEGACY_TEXTURES, {name: hashlib.sha256(payload).hexdigest()}, clear=True), \
                    mock.patch.object(installer, "run_worker", side_effect=installer.acquire.SetupCancelled()):
                with self.assertRaises(installer.acquire.SetupCancelled):
                    installer.upgrade_legacy_textures(home, game, home / "verify.log", lambda _: None)
            self.assertEqual((override / name).read_bytes(), payload)
            self.assertFalse((installed / "verification-failed.txt").exists())
            self.assertEqual(list(home.glob(".legacy-tex-*")), [])

    def test_cross_volume_move_falls_back_to_copy_and_unlink(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "src" / "tex.tpc"
            destination = root / "dst" / "tex.tpc"
            source.parent.mkdir()
            source.write_bytes(b"cross-drive")
            os.chmod(source, 0o444)
            exdev = OSError(18, "Invalid cross-device link")
            exdev.winerror = 17
            with mock.patch.object(installer, "rename_with_retry", side_effect=exdev):
                installer._move_file(source, destination)
            self.assertFalse(source.exists())
            self.assertEqual(destination.read_bytes(), b"cross-drive")


class CoopCacheCarryTests(unittest.TestCase):
    """Players were asked to wait for the co-op file check again after
    every update: its digest cache lived in the replaced runtime folder."""

    def test_an_update_carries_the_coop_file_check_cache(self):
        with tempfile.TemporaryDirectory() as temporary:
            old, new = Path(temporary) / "old", Path(temporary) / "new"
            old.mkdir()
            new.mkdir()
            (old / "coop-fingerprint-k1.cache").write_text("reone-fp-cache-v2\nroot\n")
            (new / "reone.cfg").write_text("game=x\n")
            installer.preserve_runtime_data(old, new)
            self.assertEqual((new / "coop-fingerprint-k1.cache").read_text(), "reone-fp-cache-v2\nroot\n")
            self.assertFalse((new / "coop-fingerprint-k2.cache").exists())

    def test_an_update_carries_guest_characters_and_the_rejoin_record(self):
        with tempfile.TemporaryDirectory() as temporary:
            old, new = Path(temporary) / "old", Path(temporary) / "new"
            old.mkdir()
            new.mkdir()
            (old / "coop_guest_Ani.bin").write_bytes(b"guest")
            (old / "coop_paired_guest_Ani.bin").write_bytes(b"paired")
            (old / "coop_rejoin.json").write_text("{}")
            (old / "coop-defaults.cfg").write_text("packaged")
            (new / "reone.cfg").write_text("game=x\n")
            installer.preserve_runtime_data(old, new)
            self.assertEqual((new / "coop_guest_Ani.bin").read_bytes(), b"guest")
            self.assertEqual((new / "coop_paired_guest_Ani.bin").read_bytes(), b"paired")
            self.assertTrue((new / "coop_rejoin.json").is_file())
            self.assertFalse((new / "coop-defaults.cfg").exists())
import replay
import setup_progress


def write(path, contents=b""):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(contents)
    return path


class Fixture(unittest.TestCase):
    """A kit with a synthetic engine and a verified setup in a temporary folder."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.kit = self.root / "kit"
        self.kit.mkdir()
        with zipfile.ZipFile(self.kit / "engine.zip", "w") as archive:
            archive.writestr("engine/engine.exe", b"exe")
            archive.writestr("engine/Play KotOR Co-op.cmd", b"@echo off")
        digest = hashlib.sha256((self.kit / "engine.zip").read_bytes()).hexdigest()
        (self.kit / "ENGINE-SHA256.txt").write_text(f"{digest}  engine.zip\n", encoding="ascii")
        (self.kit / "mod-stack-manifest.json").write_text(
            '{"receipts": [{"role": "source", "files": 21398}]}', encoding="utf-8")
        patcher = mock.patch.object(installer, "HERE", self.kit)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.home = self.root / "home"
        self.installed = self.home / "installed"

    def make_game(self, game):
        write(game / "chitin.key")
        write(game / "swkotor.exe")
        write(game / replay.STAGED_COPY_MARKER)
        return game

    def make_setup(self):
        game = self.make_game(self.installed / "game")
        engine = installer.extract_engine(self.installed / "runtime", game)
        (self.installed / "verified-engine.txt").write_text("runtime/engine", encoding="utf-8")
        write(engine / "saves" / "000001 - Game0" / "savegame.sav", b"save")
        return engine

    def make_full_stage(self, name=".b-abcd1234"):
        stage = self.home / name
        self.make_game(stage / "game")
        engine = installer.extract_engine(stage / "runtime", self.installed / "game")
        (stage / "verified-engine.txt").write_text(str(engine.relative_to(stage)), encoding="utf-8")
        return stage


class StaleWorkTests(Fixture):
    def test_crash_leftovers_are_removed_and_everything_else_kept(self):
        self.make_setup()
        stage = write(self.home / ".b-abcd1234" / "game" / "chitin.key", b"x" * 1000).parent.parent
        mods = write(self.home / ".b-abcd1234-mods" / "mod" / "a.tga", b"y" * 500).parent.parent
        scratch = write(self.home / "xq1w2e3r4" / "mods" / "a" / "b.tga", b"z" * 24).parent.parent.parent
        backup = write(self.home / "backup-.b-old_0001" / "verified-engine.txt", b"runtime/engine").parent
        user_folder = write(self.home / "xboxgames" / "notes.txt").parent
        other = write(self.home / ".b-short" / "file").parent
        reclaimed = installer.clean_stale_work(self.home)
        self.assertEqual(reclaimed, 1524)
        for path in (stage, mods, scratch):
            self.assertFalse(path.exists(), path)
        for path in (backup, user_folder, other, self.installed):
            self.assertTrue(path.is_dir(), path)
        self.assertIn("GiB reclaimed", installer.reclaimed_message(reclaimed))
        self.assertEqual(installer.reclaimed_message(0), "")

    def test_a_verified_stage_waiting_to_be_published_is_kept(self):
        self.make_setup()
        stage = self.make_full_stage()
        installer.mark_verified_stage(stage, "full")
        mods = write(self.home / f"{stage.name}-mods" / "a").parent
        installer.clean_stale_work(self.home)
        self.assertTrue(stage.is_dir())
        self.assertFalse(mods.exists())

    def test_a_stage_marked_for_another_mod_stack_is_not_kept(self):
        stage = self.make_full_stage()
        (stage / installer.VERIFIED_STAGE_MARKER).write_text("full\n" + "0" * 64, encoding="utf-8")
        self.assertIsNone(installer.verified_stage(self.home))
        installer.clean_stale_work(self.home)
        self.assertFalse(stage.exists())


class RenameRetryTests(unittest.TestCase):
    def test_a_locked_folder_is_retried_until_it_moves(self):
        calls = []
        def rename(_self, target):
            calls.append(target)
            if len(calls) < 3:
                raise PermissionError(13, "in use")
        with mock.patch.object(installer.Path, "rename", rename), \
                mock.patch.object(installer, "_sleep") as sleep:
            installer.rename_with_retry(Path("a"), Path("b"))
        self.assertEqual(len(calls), 3)
        self.assertEqual([call.args[0] for call in sleep.call_args_list], [1, 2])

    def test_sharing_violations_are_retried_about_thirty_seconds_then_raised(self):
        error = OSError(32, "used by another process")
        error.winerror = 32
        with mock.patch.object(installer.Path, "rename", side_effect=error) as rename, \
                mock.patch.object(installer, "_sleep") as sleep:
            with self.assertRaises(OSError):
                installer.rename_with_retry(Path("a"), Path("b"))
        self.assertEqual(rename.call_count, 6)
        self.assertTrue(25 <= sum(call.args[0] for call in sleep.call_args_list) <= 35)

    def test_other_errors_are_not_retried(self):
        with mock.patch.object(installer.Path, "rename", side_effect=FileNotFoundError(2, "gone")) as rename, \
                mock.patch.object(installer, "_sleep"):
            with self.assertRaises(FileNotFoundError):
                installer.rename_with_retry(Path("a"), Path("b"))
        self.assertEqual(rename.call_count, 1)


class PublishTests(Fixture):
    def test_a_verified_stage_that_cannot_be_moved_is_kept_and_published_next_time(self):
        engine = self.make_setup()
        stage = self.make_full_stage()
        mods = write(self.home / f"{stage.name}-mods" / "a").parent
        with mock.patch.object(installer, "replace_setup", side_effect=PermissionError(13, "Access is denied")):
            with self.assertRaises(installer.PublishPending) as caught:
                installer.publish_stage(self.home, stage, "full", lambda _: None)
        self.assertIn("run setup again", str(caught.exception))
        self.assertTrue((stage / installer.VERIFIED_STAGE_MARKER).is_file())
        self.assertFalse(mods.exists())
        self.assertEqual(installer.verified_stage(self.home), (stage, "full"))
        # A save made while waiting goes with the published stage.
        write(engine / "saves" / "000002 - Later" / "savegame.sav", b"later")
        result = installer.publish_stage(self.home, stage, "full", lambda _: None, resumed=True)
        self.assertIn("Repair passed verification", result)
        self.assertFalse(stage.exists())
        self.assertFalse((self.installed / installer.VERIFIED_STAGE_MARKER).exists())
        current = installer.runtime_from_marker(self.installed)
        self.assertTrue((current / "saves" / "000002 - Later" / "savegame.sav").is_file())
        self.assertTrue(result.backup.is_dir())

    def app(self, source):
        app = installer.Installer.__new__(installer.Installer)
        app.home = mock.Mock(get=lambda: str(self.home))
        app.game = mock.Mock(get=lambda: str(source))
        app.catalog = []
        app.get_available_archives = mock.Mock()
        app.tasks = []
        app.start = lambda task, **options: app.tasks.append((task, options))
        return app

    def run_install(self, app, **patches):
        def stage(_source, destination):
            self.make_game(destination)
        def unpack(_catalog, _folder, extracted, log=None):
            extracted.mkdir()
        with mock.patch.object(installer.messagebox, "askyesno", return_value=True), \
                mock.patch.object(installer, "running_engines", return_value=[]), \
                mock.patch.object(installer.replay, "validate_clean_game"), \
                mock.patch.object(installer.acquire, "inspect_archives", return_value=[]), \
                mock.patch.object(installer, "check_setup_space", return_value="space"), \
                mock.patch.object(installer, "stage_game", side_effect=patches.get("stage", stage)) as staged, \
                mock.patch.object(installer.acquire, "unpack_archives", side_effect=unpack) as unpacked, \
                mock.patch.object(installer, "run_worker", side_effect=patches.get("worker")) as worker:
            app.install()
            task, options = app.tasks[0]
            self.calls = (staged, unpacked, worker)
            return task(lambda _: None), options

    def test_install_publishes_a_waiting_stage_without_redoing_the_work(self):
        self.make_setup()
        stage = self.make_full_stage()
        installer.mark_verified_stage(stage, "full")
        source = self.make_game(self.root / "steam" / "swkotor")
        result, _ = self.run_install(self.app(source), stage=AssertionError("copied the game again"))
        staged, unpacked, worker = self.calls
        staged.assert_not_called()
        unpacked.assert_not_called()
        worker.assert_not_called()
        self.assertIn("passed verification", result)
        self.assertFalse(stage.exists())

    def test_a_repair_writes_the_launcher_and_its_last_steps_to_the_install_log(self):
        self.make_setup()
        source = self.make_game(self.root / "steam" / "swkotor")
        with mock.patch.object(installer, "prewarm_coop", return_value=True):
            result, _ = self.run_install(self.app(source))
        self.assertIn("passed verification", result)
        self.assertTrue((self.home / installer.LAUNCHER_NAME).is_file())
        [log] = self.home.glob("install-work-*.log")
        text = log.read_text(encoding="utf-8")
        self.assertIn("Setup passed verification and is in place", text)
        self.assertIn("Wrote the setup folder's launcher", text)

    def test_a_failed_publish_after_verification_keeps_the_stage(self):
        self.make_setup()
        source = self.make_game(self.root / "steam" / "swkotor")
        with mock.patch.object(installer, "replace_setup", side_effect=PermissionError(13, "denied")):
            with self.assertRaises(installer.PublishPending):
                self.run_install(self.app(source))
        waiting = installer.verified_stage(self.home)
        self.assertIsNotNone(waiting)
        self.assertEqual(waiting[1], "game")
        self.assertTrue((waiting[0] / "game" / "chitin.key").is_file())

    def test_archives_are_unpacked_before_the_game_is_copied(self):
        self.make_setup()
        source = self.make_game(self.root / "steam" / "swkotor")
        order = []
        def stage(_source, destination):
            order.append("copy")
            self.make_game(destination)
        def unpack(_catalog, _folder, extracted, log=None):
            order.append("unpack")
            extracted.mkdir()
        with mock.patch.object(installer.acquire, "unpack_archives", side_effect=unpack):
            app = self.app(source)
            with mock.patch.object(installer.messagebox, "askyesno", return_value=True), \
                    mock.patch.object(installer, "running_engines", return_value=[]), \
                    mock.patch.object(installer.replay, "validate_clean_game"), \
                    mock.patch.object(installer.acquire, "inspect_archives", return_value=[]), \
                    mock.patch.object(installer, "check_setup_space", return_value="space"), \
                    mock.patch.object(installer, "stage_game", side_effect=stage), \
                    mock.patch.object(installer, "run_worker"):
                app.install()
                app.tasks[0][0](lambda _: None)
        self.assertEqual(order, ["unpack", "copy"])

    def test_a_failed_staged_verification_does_not_mark_the_setup_failed(self):
        self.make_setup()
        source = self.make_game(self.root / "steam" / "swkotor")
        failure = installer.WorkerFailed("differs")
        with self.assertRaises(RuntimeError) as caught:
            self.run_install(self.app(source), worker=[None, failure])
        self.assertNotIsInstance(caught.exception, installer.VerificationFailed)
        self.assertIn("did not pass verification: differs", str(caught.exception))

    def test_steam_updating_the_game_is_refused(self):
        self.make_setup()
        library = self.root / "library" / "steamapps"
        source = self.make_game(library / "common" / "swkotor")
        (library / "appmanifest_32370.acf").write_text('"AppState"\n{\n "StateFlags" "1026"\n}', encoding="utf-8")
        with mock.patch.object(installer.replay, "validate_clean_game"):
            with self.assertRaises(ValueError) as caught:
                self.run_install(self.app(source))
        self.assertEqual(str(caught.exception), installer.STEAM_UPDATING)


class VerifyTests(Fixture):
    def app(self):
        app = installer.Installer.__new__(installer.Installer)
        app.home = mock.Mock(get=lambda: str(self.home))
        app.game = mock.Mock(get=lambda: "")
        app.catalog = []
        app.tasks = []
        app.start = lambda task, **options: app.tasks.append((task, options))
        return app

    def test_a_failed_check_is_a_verification_failure_that_offers_repair(self):
        self.make_setup()
        app = self.app()
        with mock.patch.object(installer, "running_engines", return_value=[]):
            app.verify_existing()
        task, options = app.tasks[0]
        self.assertEqual(options["track"], "verify")
        failure = installer.WorkerFailed(installer.VERIFY_MISMATCH)
        with mock.patch.object(installer, "run_worker", side_effect=failure):
            with self.assertRaises(installer.VerificationFailed) as caught:
                task(lambda _: None)
        self.assertIn(installer.REPAIR_HINT, str(caught.exception))
        self.assertIn(installer.VERIFY_MISMATCH, str(caught.exception))
        self.assertTrue((self.installed / "verification-failed.txt").is_file())

    def test_an_update_writes_an_install_log_and_retires_the_old_runtime(self):
        """The v0.2.9 update wrote only the verify log."""
        old = self.make_setup()
        stale = write(self.installed / "runtime-ch6ytag9" / "engine" / ".botf-engine-sha256", b"0" * 64).parent.parent
        write(stale / "engine" / "saves" / "000004 - Game3" / "savegame.sav", b"made with the old shortcut")
        with zipfile.ZipFile(self.kit / "engine.zip", "w") as archive:
            archive.writestr("engine/engine.exe", b"new exe")
            archive.writestr("engine/Play KotOR Co-op.cmd", b"@echo off")
        digest = hashlib.sha256((self.kit / "engine.zip").read_bytes()).hexdigest()
        (self.kit / "ENGINE-SHA256.txt").write_text(f"{digest}  engine.zip\n", encoding="ascii")
        app = self.app()
        with mock.patch.object(installer, "running_engines", return_value=[]):
            app.verify_existing()
        task, _ = app.tasks[0]
        with mock.patch.object(installer, "run_worker"), \
                mock.patch.object(installer, "prewarm_coop", return_value=True), \
                mock.patch.object(installer, "create_shortcuts", return_value=[]) as shortcuts:
            result = task(lambda _: None)
        self.assertIn("passed verification", result)
        engine = installer.runtime_from_marker(self.installed)
        self.assertEqual(engine, old)
        self.assertEqual((engine / "engine.exe").read_bytes(), b"new exe")
        self.assertEqual([path.name for path in self.installed.iterdir() if path.name.startswith("runtime")],
                         ["runtime"])
        self.assertEqual((engine / "saves" / "000004 - Game3" / "savegame.sav").read_bytes(),
                         b"made with the old shortcut")
        self.assertTrue((self.home / installer.LAUNCHER_NAME).is_file())
        shortcuts.assert_called_once_with(self.home, engine)
        [log] = self.home.glob("install-work-update-*.log")
        text = log.read_text(encoding="utf-8")
        for line in (f"Installed the bundled engine ({digest}) in {engine}", f"Removed older engine runtime {stale}",
                     f"Wrote the setup folder's launcher {self.home / installer.LAUNCHER_NAME}",
                     "Update finished"):
            self.assertIn(line, text)
        [verify_log] = self.home.glob("verify-*.log")
        self.assertIn(str(verify_log), text)

    def test_after_a_failed_verification_the_primary_button_repairs(self):
        app = self.app()
        app.refresh = lambda *, check_downloads=False: None
        app.ready_engine = None
        app.verification_failed = True
        app.install = mock.Mock()
        app.verify_existing = mock.Mock()
        self.make_setup()
        app.continue_setup()
        app.install.assert_called_once_with(launch_after=True)
        app.verify_existing.assert_not_called()

    def test_subsequent_update_cleans_up_previous_legacy_texture_backup(self):
        self.make_setup()
        old_backup = write(self.home / installer.LEGACY_TEXTURES_BACKUP / "lts_kataarn.tpc", b"old").parent
        app = self.app()
        with mock.patch.object(installer, "running_engines", return_value=[]):
            app.verify_existing()
        task, _ = app.tasks[0]
        with mock.patch.object(installer, "run_worker"), \
                mock.patch.object(installer, "prewarm_coop", return_value=True), \
                mock.patch.object(installer, "create_shortcuts", return_value=[]):
            result = task(lambda _: None)
        self.assertIn("passed verification", result)
        self.assertFalse(old_backup.exists())


class RunTaskTests(unittest.TestCase):
    def app(self):
        app = installer.Installer.__new__(installer.Installer)
        app.events = queue.Queue()
        app.cancel_event = mock.Mock(is_set=lambda: False)
        return app

    def end_event(self, task, home=None):
        app = self.app()
        with mock.patch.object(installer, "setup_lock", mock.MagicMock()):
            app.run_task(task, home, False, False, None)
        return app.events.get_nowait()

    def test_only_a_verification_failure_marks_the_setup(self):
        home = Path("C:/setup")
        def failed(_):
            raise installer.VerificationFailed("differs")
        def locked(_):
            raise installer.SetupLocked(installer.SETUP_LOCKED)
        self.assertEqual(self.end_event(failed, home)[1][0], home)
        kind, (marked, message, *_) = self.end_event(locked, home)
        self.assertEqual((kind, marked, message), ("error", None, installer.SETUP_LOCKED))

    def test_any_exception_still_ends_the_task(self):
        def broken(_):
            raise SystemExit(3)
        kind, (_, message, *_) = self.end_event(broken)
        self.assertEqual(kind, "error")
        self.assertTrue(message)

    @unittest.skipUnless(os.name == "nt", "Windows file locking")
    def test_a_second_installer_window_is_told_to_close(self):
        with tempfile.TemporaryDirectory() as temporary:
            home = Path(temporary)
            with installer.setup_lock(home):
                with self.assertRaises(installer.SetupLocked) as caught:
                    with installer.setup_lock(home):
                        pass
        self.assertEqual(str(caught.exception), installer.SETUP_LOCKED)


class HandleEventsTests(unittest.TestCase):
    def app(self):
        app = installer.Installer.__new__(installer.Installer)
        app.root = mock.Mock()
        app.events = queue.Queue()
        app.busy = True
        app.cancel_event = mock.Mock(is_set=lambda: False)
        app.cancel_button = mock.Mock()
        app.buttons = [mock.Mock(), mock.Mock()]
        app.status = mock.Mock()
        app.missing = []
        app.refresh = lambda *, check_downloads=False: None
        app.ready_engine = None
        return app

    def test_buttons_come_back_even_when_the_progress_view_fails(self):
        app = self.app()
        app.progress_model = mock.Mock()
        app.track_progress = mock.Mock(side_effect=RuntimeError("view broke"))
        app.events.put(("progress", "Extracting [1/2] a.zip"))
        app.events.put(("done", (None, "Installation passed verification.", False, False, None)))
        app.handle_events()
        self.assertFalse(app.busy)
        for button in app.buttons:
            button.configure.assert_called_with(state="normal")

    def test_closing_during_setup_closes_once_setup_has_stopped(self):
        app = self.app()
        app.cancel_setup = mock.Mock()
        app.close()
        app.cancel_setup.assert_called_once()
        app.root.destroy.assert_not_called()
        app.events.put(("cancelled", (None, "Setup cancelled.", False, False, None)))
        with mock.patch.object(installer.messagebox, "showinfo") as shown:
            app.poll()
        app.root.destroy.assert_called_once()
        app.root.after.assert_not_called()
        shown.assert_not_called()


class WorkerTests(unittest.TestCase):
    def test_a_failed_worker_reports_its_reason(self):
        with tempfile.TemporaryDirectory() as temporary:
            log = Path(temporary) / "work.log"
            missing = Path(temporary) / "missing"
            with self.assertRaises(installer.WorkerFailed) as caught:
                installer.run_worker(log, "replay", "--game", missing, "--extracted", missing)
            text = log.read_text(encoding="utf-8")
        self.assertIn("Install error: ", text)
        self.assertNotIn("returned non-zero exit status", str(caught.exception))
        self.assertIn("missing", str(caught.exception))  # replay's own reason names the folder

    @unittest.skipUnless(os.name == "nt", "Windows job objects")
    def test_a_worker_dies_with_its_job(self):
        job = installer.create_kill_on_close_job()
        self.assertTrue(job)
        process = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"],
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            self.assertTrue(installer.assign_to_job(job, process))
            installer.close_job(job)
            self.assertIsNotNone(process.wait(timeout=10))
        finally:
            if process.poll() is None:
                process.kill()


class KitTests(Fixture):
    def setUp(self):
        super().setUp()
        (self.kit / "verify-mod-stack.py").write_text("# fixture", encoding="utf-8")
        (self.kit / "permissions.json").write_text(
            '{"archives": [{"filename": "a.zip", "status": "cleared"}, {"filename": "b.zip", "status": "restricted"},'
            ' {"filename": "gone.zip", "status": "cleared"}]}', encoding="utf-8")
        for name in installer.LAUNCHER_FILES:
            write(self.kit / "launcher" / name, b"launcher fixture")
        self.catalog = [{"filename": "a.zip"}, {"filename": "b.zip"}]

    def test_home_does_not_open_the_engine_or_visit_bundled_archives(self):
        with mock.patch.object(installer, "kit_inventory", wraps=installer.kit_inventory) as inventory, \
                mock.patch.object(Path, "open", side_effect=AssertionError("content read during inventory")):
            self.assertEqual(installer.kit_problems(self.catalog, inventory_only=True), [])
            self.assertEqual(inventory.call_args_list, [mock.call(self.kit), mock.call(self.kit / "launcher")])

    def test_worker_still_rejects_damaged_engine_and_empty_archive(self):
        write(self.kit / "bundled-archives" / "a.zip", b"")
        (self.kit / "engine.zip").write_bytes(b"changed")
        with mock.patch.dict(os.environ, BOTF_CHECK_KIT="1"), self.assertRaises(ValueError) as failure:
            installer.verify_kit(self.catalog, lambda _: None)
        self.assertIn("engine.zip", str(failure.exception))
        self.assertIn("bundled-archives/a.zip", str(failure.exception))

    def test_a_whole_kit_passes(self):
        write(self.kit / "bundled-archives" / "a.zip", b"zip")
        self.assertEqual(installer.kit_problems(self.catalog), [])

    def test_missing_pieces_are_named(self):
        (self.kit / "verify-mod-stack.py").unlink()
        (self.kit / "engine.zip").write_bytes(b"tampered")
        problems = installer.kit_problems(self.catalog)
        self.assertEqual(len(problems), 3)
        self.assertTrue(any("engine.zip" in problem for problem in problems))
        self.assertIn("verify-mod-stack.py", problems)
        self.assertIn("bundled-archives/a.zip", problems)
        self.assertTrue(installer.kit_message(problems).startswith(installer.KIT_MISSING))


class GameAndFolderTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()

    def test_steam_manifest_state(self):
        apps = self.root / "steamapps"
        game = apps / "common" / "swkotor"
        game.mkdir(parents=True)
        self.assertFalse(installer.steam_update_in_progress(game))
        manifest = apps / "appmanifest_32370.acf"
        manifest.write_text('"AppState" { "StateFlags"\t\t"4" }', encoding="utf-8")
        self.assertFalse(installer.steam_update_in_progress(game))
        manifest.write_text('"AppState" { "StateFlags"\t\t"6" }', encoding="utf-8")
        self.assertTrue(installer.steam_update_in_progress(game))
        self.assertFalse(installer.steam_update_in_progress(self.root / "GOG" / "kotor"))

    def test_override_mods_and_other_versions_get_their_own_advice(self):
        game = self.root / "swkotor"
        write(game / "Override" / "mod.tga")
        with self.assertRaises(replay.ReplayError) as caught:
            replay.validate_clean_game(game)
        self.assertTrue(str(caught.exception).startswith("Your KotOR folder has mods in Override."))
        self.assertIn("Verify integrity", str(caught.exception))
        (game / "Override" / "mod.tga").unlink()
        write(game / "dialog.tlk", b"other language")
        with self.assertRaises(replay.ReplayError) as caught:
            replay.validate_clean_game(game)
        message = str(caught.exception)
        self.assertIn("not the clean English Steam KotOR 1 (build 4143502", message)
        self.assertIn("GOG and other versions aren't supported yet", message)

    def test_the_staged_copy_is_described_as_a_copy(self):
        game = write(self.root / ".b-abcd1234" / "game" / "Override" / "mod.tga").parent.parent
        with self.assertRaises(replay.ReplayError) as caught:
            replay.validate_clean_game(game)
        self.assertTrue(str(caught.exception).startswith("The copy setup made of your KotOR folder has mods"))

    def test_an_unwritable_or_fat32_setup_folder_is_refused(self):
        with mock.patch.object(installer.Path, "mkdir", side_effect=PermissionError(5, "Access is denied")):
            with self.assertRaises(ValueError) as caught:
                installer.check_setup_folder(self.root / "setup")
        self.assertIn(installer.FOLDER_NOT_WRITABLE, str(caught.exception))
        self.assertIn(r"D:\Bonds of the Force", installer.FOLDER_NOT_WRITABLE)
        with mock.patch.object(installer, "volume_filesystem", return_value="FAT32"):
            with self.assertRaises(ValueError) as caught:
                installer.check_setup_folder(self.root / "setup")
        self.assertEqual(str(caught.exception), installer.FAT_DRIVE)
        with mock.patch.object(installer, "volume_filesystem", return_value="exFAT"):
            installer.check_setup_folder(self.root / "setup")

    @unittest.skipUnless(os.name == "nt", "Windows volumes")
    def test_the_system_drive_reports_its_file_system(self):
        self.assertIn(installer.volume_filesystem(Path(os.environ.get("SystemDrive", "C:") + "\\")),
                      ("NTFS", "ReFS", "exFAT", "FAT32"))

    def test_the_setup_folder_follows_the_chosen_game_until_changed(self):
        app = installer.Installer.__new__(installer.Installer)
        app.automatic_home = str(installer.default_home(""))
        app.home = mock.Mock(get=lambda: app.automatic_home)
        with mock.patch.object(installer, "default_home", return_value=Path("D:/Bonds of the Force")):
            app.game_chosen("D:/SteamLibrary/steamapps/common/swkotor")
        app.home.set.assert_called_once_with(str(Path("D:/Bonds of the Force")))
        app.home = mock.Mock(get=lambda: "E:/Mine")
        app.game_chosen("D:/Games/swkotor")
        app.home.set.assert_not_called()

    def test_running_engines_from_this_setup(self):
        home = self.root / "Bonds of the Force"
        engine = str(home / "installed" / "runtime" / "engine" / "engine.exe")
        programs = [engine.upper(), str(self.root / "other" / "engine.exe"), str(home / "notepad.exe")]
        self.assertEqual(installer.running_engines(home, programs), [engine.upper()])

    @unittest.skipUnless(os.name == "nt", "Windows processes")
    def test_this_python_is_among_running_programs(self):
        programs = installer.running_programs()
        self.assertTrue(any(os.path.basename(path).lower().startswith("python") for path in programs))


class StageGameTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.source = Path(temporary.name).resolve() / "swkotor"
        write(self.source / "chitin.key", b"k" * 3000)
        write(self.source / "data" / "a.bif", b"b" * 5000)
        write(self.source / "saves" / "s.sav", b"s")
        self.destination = Path(temporary.name).resolve() / "setup" / "game"
        patcher = mock.patch.object(installer.replay, "validate_clean_game")
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_copy_reports_bytes_and_skips_saves(self):
        messages = []
        installer.stage_game(self.source, self.destination, progress=messages.append)
        self.assertTrue((self.destination / "data" / "a.bif").is_file())
        self.assertFalse((self.destination / "saves").exists())
        self.assertTrue(all(message.startswith("Copying your game: ") for message in messages))
        self.assertTrue(messages[-1].endswith("0.0 of 0.0 GB"))

    def test_the_first_unreadable_file_stops_the_copy_and_is_named(self):
        real_open = open
        def locked(path, mode="r", *args, **kwargs):
            if Path(path).name == "a.bif" and "r" in mode:
                raise PermissionError(13, "The process cannot access the file")
            return real_open(path, mode, *args, **kwargs)
        with mock.patch("builtins.open", side_effect=locked):
            with self.assertRaises(installer.GameCopyError) as caught:
                installer.stage_game(self.source, self.destination)
        self.assertTrue(str(caught.exception).startswith(installer.GAME_IN_USE))
        self.assertIn("a.bif", str(caught.exception))


class ProgressViewTests(unittest.TestCase):
    catalog = [{"filename": "a.7z", "steps": ["Mod A"]}, {"filename": "b.zip", "steps": ["Mod B"]}]

    def test_verifying_an_existing_setup_finishes_and_shows_no_archives(self):
        model = setup_progress.SetupProgress(self.catalog, [self.catalog[0]], verify_only=True, verify_total=1000)
        self.assertEqual(model.rows, {})
        model.update("Checking existing game resources against the recorded baseline")
        model.update("Checked 500 files")
        self.assertAlmostEqual(model.overall_fraction(), 0.5)
        self.assertEqual(model.stage_text(), "Verifying the game: 500 of 1,000 files checked")
        model.update("Existing setup passed verification. Co-op is ready to launch.")
        self.assertTrue(model.finished)
        self.assertEqual(model.overall_fraction(), 1.0)

    def test_verify_bar_follows_bytes_when_the_size_is_known(self):
        model = setup_progress.SetupProgress(self.catalog, verify_only=True, verify_total=21398,
                                             verify_bytes=26_400_000_000)
        model.update("Checking existing game resources against the recorded baseline")
        # The first folders are a few huge files: 87 files are half the bytes.
        model.update("Checked 87 files, 13200000000 bytes")
        self.assertAlmostEqual(model.overall_fraction(), 0.5)
        self.assertEqual(model.stage_text(), "Verifying the game: 13.2 of 26.4 GB checked (87 files)")

    def test_full_install_does_not_sit_at_the_verify_threshold(self):
        model = setup_progress.SetupProgress(self.catalog, verify_total=21398, verify_bytes=26_400_000_000)
        model.update("Applying the recorded mods. See Open log for details after this step.")
        model.update("[203/203] Last step")
        model.update("Verifying the installed game against the recorded baseline")
        start = model.overall_fraction()
        model.update("Checked 61 files, 6600000000 bytes")
        self.assertGreater(model.overall_fraction(), start + 0.02)
        self.assertLessEqual(start, 0.9)

    def test_verifier_reports_progress_inside_a_large_first_file(self):
        verifier = runpy.run_path(str(Path(installer.__file__).with_name("verify-mod-stack.py")))
        with tempfile.TemporaryDirectory() as folder:
            game = Path(folder)
            (game / "movies").mkdir()
            (game / "movies" / "big.bik").write_bytes(b"x" * (3 * 1024 * 1024))
            clock = iter(range(0, 1000, 2))
            output = io.StringIO()
            with mock.patch.dict(verifier["audit"].__globals__,
                                 {"time": SimpleNamespace(monotonic=lambda: next(clock), time_ns=time.time_ns)}), \
                    contextlib.redirect_stdout(output):
                verifier["audit"](game, ["movies"])
        lines = output.getvalue().splitlines()
        self.assertGreaterEqual(len(lines), 3, lines)
        self.assertEqual(lines[0], "Checked 0 files, 1048576 bytes")
        self.assertEqual(lines[-1], f"Checked 1 files, {3 * 1024 * 1024} bytes")

    def test_returning_for_downloads_is_a_wait_not_a_failure(self):
        model = setup_progress.SetupProgress(self.catalog, [self.catalog[0]])
        model.update("Downloading a.7z")
        model.update("1 archives still need attention. Select an archive to see which file to download.")
        self.assertEqual(model.stopped, "Waiting for downloads")
        self.assertFalse(model.finished)

    def test_unpacking_then_copying_only_rises(self):
        model = setup_progress.SetupProgress(self.catalog)
        seen = []
        for message in ("Extracting [1/2] a.7z", "Extracting [2/2] b.zip",
                        "Checking and copying your clean Steam install",
                        "Copying your game: 13.2 of 26.4 GB", "Copying your game: 26.4 of 26.4 GB",
                        "[1/2] Mod A", "Verifying the installed game against the recorded baseline"):
            model.update(message)
            seen.append(model.overall_fraction())
            if message.startswith("Copying your game: 13"):
                self.assertEqual(model.stage_text(), "Copying your game: 13.2 of 26.4 GB")
        self.assertEqual(seen, sorted(seen))
        self.assertEqual(model.rows["a.7z"].status, "Installed")
        self.assertEqual(model.rows["b.zip"].status, "Unpacked")


class ShortcutAndSupportTests(Fixture):
    @unittest.skipUnless(os.name == "nt", "Windows desktop launcher")
    def test_compiled_launcher_policy_and_game_arguments(self):
        source = Path(installer.__file__).resolve().parent
        compiler = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / "LauncherTests.exe"
            subprocess.run([str(compiler), "/nologo", "/main:LauncherTests", "/out:" + str(binary),
                            "/r:System.Runtime.Serialization.dll,System.IO.Compression.dll,System.IO.Compression.FileSystem.dll",
                            str(source / "Updates.cs"), str(source / "Launcher.cs"), str(source / "LauncherTests.cs"),
                            str(source.parent / "package/files/scripts/PlayerInstance.cs")], check=True)
            subprocess.run([str(binary), folder], check=True, timeout=30)
            name = "Local\\BotF.Test." + uuid.uuid4().hex
            with installer.player_instance(name) as handle:
                with self.assertRaisesRegex(installer.SetupLocked, "already open"):
                    with installer.player_instance(name):
                        self.fail("Second installer admitted")
                with installer.start_launcher([str(binary), "--handoff", name], folder, handle) as child:
                    self.assertFalse(os.get_handle_inheritable(handle))
                    self.assertEqual(child.wait(timeout=20), 0)
            with installer.player_instance(name):
                pass  # The entire process chain released the session.

    def test_launcher_refresh_leaves_identical_files_in_place(self):
        self.make_setup()
        for name in installer.LAUNCHER_FILES:
            write(self.kit / "launcher" / name, b"unchanged")
        installer.write_launcher(self.home)
        write(self.kit / "launcher" / "common.ps1", b"changed")
        with mock.patch.object(shutil, "copyfile", wraps=shutil.copyfile) as copy:
            installer.write_launcher(self.home)
        copy.assert_called_once_with(self.kit / "launcher" / "common.ps1",
                                     self.home / "launcher-ui" / "common.ps1.tmp")

    @unittest.skipUnless(os.name == "nt", "Windows file sharing")
    def test_upgrading_a_locked_banner_keeps_the_original_and_can_retry(self):
        engine = self.make_setup()
        for name in installer.LAUNCHER_FILES:
            write(self.kit / "launcher" / name, b"original")
        installer.write_launcher(self.home)
        banner = self.home / "launcher-ui" / "orbital-dock.jpg"
        write(self.kit / "launcher" / banner.name, b"replacement")
        app = mock.Mock(busy=False, handoff=None, instance=None, ready_engine=engine,
                        kit_problems=[], buttons=[], paths=lambda: (self.home, None))
        with banner.open("rb"), mock.patch.object(installer, "running_programs", return_value=[]), \
                mock.patch.object(subprocess, "Popen") as start:
            installer.Installer.launch(app)
            start.assert_not_called()
        self.assertIn("Close the other launcher", app.status.set.call_args.args[0])
        self.assertEqual(banner.read_bytes(), b"original")
        self.assertFalse(list(banner.parent.glob("*.tmp")))
        installer.write_launcher(self.home)
        self.assertEqual(banner.read_bytes(), b"replacement")

    def test_launcher_detects_a_pre_mutex_version_before_touching_its_files(self):
        engine = self.make_setup()
        (self.kit / "launcher").mkdir()
        app = mock.Mock(busy=False, handoff=None, instance=None, ready_engine=engine,
                        kit_problems=[], buttons=[], paths=lambda: (self.home, None))
        for program in (self.home / "launcher-ui" / "BotFLauncher.exe", engine / "engine.exe"):
            with mock.patch.object(installer, "running_programs", return_value=[str(program)]), \
                    mock.patch.object(subprocess, "Popen") as start:
                installer.Installer.launch(app)
                start.assert_not_called()
                app.status.set.assert_called_with(installer.ALREADY_OPEN)

    @unittest.skipUnless(os.name == "nt", "Windows launcher dispatch")
    def test_installed_frontend_survives_removing_the_kit(self):
        engine = self.make_setup()
        source = self.kit / "launcher"
        for name in installer.LAUNCHER_FILES:
            write(source / name, b"fixture")
        compiler = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
        # Record the arguments the shortcut passes without opening any windows.
        stub = self.home / "stub.cs"
        stub.write_text('class Stub { static void Main(string[] a) { if (a[1] == "Home") '
                        'System.IO.File.WriteAllText("selected.txt", a[0]); } }')
        subprocess.run([str(compiler), "/nologo", "/target:winexe", "/out:" + str(source / "BotFLauncher.exe"),
                        str(stub)], check=True)
        launcher = installer.write_launcher(self.home)
        shutil.rmtree(source)
        subprocess.run(["cmd.exe", "/d", "/c", str(launcher)], cwd=self.home, check=True,
                       creationflags=subprocess.CREATE_NO_WINDOW, timeout=30)
        receipt = engine / "selected.txt"
        self.assertEqual(Path(receipt.read_text()), engine)

    def test_shortcuts_run_the_setup_folder_launcher_and_never_fail_setup(self):
        engine = self.make_setup()
        launcher = installer.write_launcher(self.home)
        result = subprocess.CompletedProcess([], 0, stdout=b"repointed C:\\Desktop\\Play KotOR Co-op.lnk\r\n")
        with mock.patch.object(installer, "shortcuts_enabled", return_value=True), \
                mock.patch.object(installer, "_run_hidden", return_value=result) as run:
            self.assertEqual(installer.create_shortcuts(self.home, engine), ["C:\\Desktop\\Play KotOR Co-op.lnk"])
            notes = installer.finish_setup(self.home, engine, self.installed / "game")
        self.assertIn(installer.SHORTCUT_NAME, notes)
        self.assertIn("Updated 1 older shortcut", notes)
        environment = run.call_args.kwargs["env"]
        self.assertEqual(environment["BOTF_TARGET"], str(launcher))
        self.assertEqual(environment["BOTF_DIRECTORY"], str(self.home))
        self.assertEqual(environment["BOTF_INSTALLED"], str(self.installed))
        self.assertEqual(environment["BOTF_ICON"], f"{engine / 'engine.exe'},0")
        with mock.patch.object(installer, "shortcuts_enabled", return_value=True), \
                mock.patch.object(installer, "_run_hidden", side_effect=subprocess.TimeoutExpired("ps", 60)):
            self.assertIsNone(installer.create_shortcuts(self.home, engine))
            self.assertNotIn(installer.SHORTCUT_NAME, installer.finish_setup(self.home, engine, self.installed / "game"))

    def test_update_hands_the_existing_home_to_the_checker_without_replacing_the_launcher(self):
        engine = self.make_setup()
        app = mock.Mock(busy=False, handoff=None, instance=None, ready_engine=engine,
                        kit_problems=[], buttons=[], paths=lambda: (self.home, None))
        with mock.patch.object(installer, "start_launcher") as start, mock.patch.object(installer, "write_launcher") as write_ui:
            installer.Installer.launch(app, "Update")
            self.assertEqual(start.call_args.args[0][1:], [str(engine), "Update", str(self.home)])
            write_ui.assert_not_called()
            start.return_value.poll.return_value = 3
            app.root.after.call_args.args[1]()
            app.close.assert_not_called()

    def test_update_does_not_replace_a_newer_installed_engine(self):
        engine = self.make_setup()
        (engine / installer.RELEASE_FILE).write_text("release v0.2.100", encoding="ascii")
        with mock.patch.object(installer, "release_name", return_value="v0.2.25"):
            self.assertTrue(installer.newer_setup(self.home))

    def test_cancel_host_keeps_installer_open(self):
        app = mock.Mock(busy=False, handoff=None, instance=None, ready_engine=self.make_setup(),
                        kit_problems=[], buttons=[mock.Mock()])
        with mock.patch.object(sys, "frozen", True, create=True), \
                mock.patch.object(subprocess, "Popen") as start:
            start.return_value.poll.return_value = 2
            installer.Installer.launch(app)
            self.assertEqual(start.call_args.args[0], [
                str(self.kit / "launcher" / "BotFLauncher.exe"), str(app.ready_engine), "Host"])
            app.root.after.call_args.args[1]()
        self.assertIsNone(app.handoff)
        app.close.assert_not_called()
        app.buttons[0].configure.assert_called_with(state="normal")
        app.status.set.assert_called_with("Hosting cancelled.")

    def test_launch_refreshes_launcher_and_release_file_when_packaged_release_changes(self):
        engine = self.make_setup()
        for name in installer.LAUNCHER_FILES:
            write(self.kit / "launcher" / name, b"v24")
        (engine / installer.RELEASE_FILE).write_text("release v0.2.23\n", encoding="ascii")
        app = mock.Mock(busy=False, handoff=None, instance=None, ready_engine=engine,
                        kit_problems=[], buttons=[mock.Mock()],
                        paths=lambda: (self.home, self.home / "archives"))
        with mock.patch.object(sys, "frozen", True, create=True), \
                mock.patch.object(installer, "release_name", return_value="v0.2.24"), \
                mock.patch.object(subprocess, "Popen") as start:
            start.return_value.poll.return_value = 0
            installer.Installer.launch(app)
        self.assertEqual((engine / installer.RELEASE_FILE).read_text(encoding="ascii"), "release v0.2.24\n")
        self.assertEqual((self.home / "launcher-ui" / "BotFLauncher.exe").read_bytes(), b"v24")

    def test_setup_only_requests_shortcut_creation(self):
        engine = self.make_setup()
        with mock.patch.object(installer, "shortcuts_enabled", return_value=True), \
                mock.patch.object(installer, "_run_hidden") as run:
            installer.finish_setup(self.home, engine, self.installed / "game")
        run.assert_called_once()
        self.assertEqual(run.call_args.args[0][1:], ["-NoProfile", "-NonInteractive", "-Command",
                                                     installer.SHORTCUT_SCRIPT])

    def test_shortcuts_are_left_alone_when_run_from_source(self):
        with mock.patch.dict(os.environ, {"BOTF_SHORTCUTS": ""}), \
                mock.patch.object(installer, "_run_hidden") as run:
            installer.create_shortcuts(self.home, self.make_setup())
        run.assert_not_called()

    def runtime_launcher(self, engine):
        """A runtime launcher that records which runtime ran it."""
        write(engine / installer.RUNTIME_LAUNCHER, b'@echo off\r\necho %~dp0>"%~dp0..\\..\\ran.txt"\r\n')

    def run_launcher(self):
        ran = self.installed / "ran.txt"
        ran.unlink(missing_ok=True)
        subprocess.run(["cmd.exe", "/d", "/c", str(self.home / installer.LAUNCHER_NAME)], check=False,
                       stdin=subprocess.DEVNULL, capture_output=True, timeout=60)
        return Path(ran.read_text(encoding="mbcs").strip()) if ran.is_file() else None

    @unittest.skipUnless(os.name == "nt", "the launcher is a Windows command script")
    def test_the_setup_folder_launcher_starts_the_runtime_setup_last_verified(self):
        """Its path never changes, unlike a runtime's own launcher."""
        old = self.make_setup()
        self.runtime_launcher(old)
        installer.write_launcher(self.home)
        self.assertEqual(self.run_launcher(), old)
        # An update that could not move the engine to installed/runtime runs it from its own folder.
        new = installer.extract_engine(self.installed / "runtime-b68iom4c", self.installed / "game")
        self.runtime_launcher(new)
        (self.installed / "verified-engine.txt").write_text("runtime-b68iom4c\\engine", encoding="utf-8")
        self.assertEqual(self.run_launcher(), new)
        (self.installed / "verified-engine.txt").unlink()
        self.assertEqual(self.run_launcher(), old)

    @unittest.skipUnless(os.name == "nt", "shortcuts are Windows shell links")
    def test_older_shortcuts_to_a_runtime_launcher_are_repointed(self):
        """The guest's desktop shortcut kept starting the engine an update had replaced."""
        engine = self.make_setup()
        desktop, programs = self.root / "Desktop", self.root / "Programs"
        (programs / "Games").mkdir(parents=True)
        desktop.mkdir()
        stale_target = self.installed / "runtime" / "KotOR-Coop-BoTF-Windows-0492bf2" / installer.RUNTIME_LAUNCHER
        elsewhere = self.root / "Downloads" / "KotOR-Coop-BoTF-Windows-0492bf2" / installer.RUNTIME_LAUNCHER
        links = {desktop / "Play KotOR Co-op.cmd - Shortcut.lnk": stale_target,
                 programs / "Games" / "KotOR Co-op.lnk": stale_target,
                 desktop / "Portable co-op.lnk": elsewhere}
        powershell = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32" / "WindowsPowerShell" / "v1.0" / "powershell.exe"
        def shell(script, **environment):
            return subprocess.run([str(powershell), "-NoProfile", "-NonInteractive", "-Command", script],
                                  env=dict(os.environ, **environment), capture_output=True, timeout=120,
                                  check=True).stdout.decode("utf-8", errors="replace")
        for link, target in links.items():
            shell("$l = (New-Object -ComObject WScript.Shell).CreateShortcut($env:L); "
                  "$l.TargetPath = $env:T; $l.Save()", L=str(link), T=str(target))
        installer.write_launcher(self.home)
        with mock.patch.object(installer, "shortcuts_enabled", return_value=True), \
                mock.patch.dict(os.environ, {"BOTF_SHORTCUT_FOLDERS": f"{desktop};{programs}"}):
            repointed = installer.create_shortcuts(self.home, engine)
        self.assertEqual(sorted(repointed), sorted(str(link) for link, target in links.items() if target == stale_target))
        links[desktop / f"{installer.SHORTCUT_NAME}.lnk"] = None
        links[programs / f"{installer.SHORTCUT_NAME}.lnk"] = None
        # The older shortcut beside the new one on the Desktop is a duplicate: removed.
        duplicate = desktop / "Play KotOR Co-op.cmd - Shortcut.lnk"
        self.assertFalse(duplicate.exists())
        del links[duplicate]
        for link, target in links.items():
            found = shell("$l = (New-Object -ComObject WScript.Shell).CreateShortcut($env:L); "
                          "[Console]::Out.Write($l.TargetPath + '|' + $l.WorkingDirectory)", L=str(link))
            expected = (f"{elsewhere}|" if target == elsewhere
                        else f"{self.home / installer.LAUNCHER_NAME}|{self.home}")
            self.assertEqual(found.lower(), expected.lower(), link)

    def test_support_bundle_holds_logs_and_a_system_summary(self):
        write(self.home / "install-work-abc.log", b"Install error: boom")
        for index in range(5):
            log = write(self.home / f"verify-{index}.log", b"checked")
            os.utime(log, (time.time() + index, time.time() + index))
        write(self.home / "download-errors.txt", b"a.zip: 404")
        desktop = self.root / "Desktop"
        path = installer.support_bundle(self.home, "D:/Games/swkotor", desktop)
        self.assertTrue(path.name.startswith("BotF-support-"))
        with zipfile.ZipFile(path) as archive:
            names = set(archive.namelist())
            summary = archive.read("system.txt").decode("utf-8")
        self.assertIn("logs/install-work-abc.log", names)
        self.assertIn("logs/download-errors.txt", names)
        self.assertEqual(len([name for name in names if name.startswith("logs/verify-")]), 3)
        self.assertIn("logs/verify-4.log", names)
        for field in ("Installer version", "Windows", "Free space", "Game folder: D:/Games/swkotor",
                      f"Setup folder: {self.home}"):
            self.assertIn(field, summary)
        self.assertNotEqual(installer.support_bundle(self.home, "", desktop), path)


class WindowIconTests(unittest.TestCase):
    """The installer's window and taskbar button showed Tk's feather."""

    def test_the_icon_is_in_the_source_folder_and_in_the_package(self):
        source = Path(installer.__file__).resolve().parent
        self.assertEqual(installer.window_icons()[0], source / "installer.ico")
        self.assertTrue((source / "installer.ico").is_file())
        # PyInstaller's --icon only sets the program file's icon: the window
        # reads installer.ico from the data files.
        self.assertIn("--add-data',\"$(Join-Path $source 'installer.ico');.\"",
                      (source / "build.ps1").read_text(encoding="utf-8"))

    @unittest.skipUnless(os.name == "nt", "the icon is set on Windows")
    def test_the_window_takes_the_first_icon_tk_accepts(self):
        root = mock.Mock()
        self.assertEqual(installer.set_window_icon(root), installer.window_icons()[0])
        root.iconbitmap.assert_called_once_with(default=str(installer.window_icons()[0]))
        # A package without installer.ico falls back to the program's own icon.
        program = Path(sys.executable)
        root = mock.Mock()
        root.iconbitmap.side_effect = [installer.tk.TclError("no such file"), None]
        with mock.patch.object(installer.sys, "frozen", True, create=True):
            self.assertEqual(installer.set_window_icon(root), program)
        self.assertEqual(root.iconbitmap.call_args, mock.call(default=str(program)))
        # No usable icon leaves Tk's own; the installer still opens.
        root = mock.Mock()
        root.iconbitmap.side_effect = installer.tk.TclError("no such file")
        self.assertIsNone(installer.set_window_icon(root))

    @unittest.skipUnless(os.name == "nt", "the icon is set on Windows")
    def test_tk_accepts_the_icon_file(self):
        try:
            root = installer.tk.Tk()
        except installer.tk.TclError:
            self.skipTest("no display")
        try:
            root.withdraw()
            self.assertEqual(installer.set_window_icon(root), installer.window_icons()[0])
        finally:
            root.destroy()


class ReadinessTests(Fixture):
    def test_home_skips_cache_hashes_but_download_list_still_checks(self):
        engine = self.make_setup()
        app = mock.Mock(advanced_open=False, catalog=[], kit_problems=[],
                        paths=lambda: (self.home, self.home / "archives"))
        with mock.patch.object(installer.acquire, "inspect_archives", return_value=[]) as scan:
            installer.Installer.refresh(app)
            scan.assert_not_called()
            self.assertEqual(app.ready_engine, engine)
            installer.Installer.refresh(app, check_downloads=True)
            scan.assert_called_once()
            app.advanced_open = True
            installer.Installer.refresh(app)
            self.assertEqual(scan.call_count, 2)


    def test_a_k2_hud_choice_keeps_the_setup_ready(self):
        engine = self.make_setup()
        config = engine / "reone.cfg"
        self.assertIn("hud=k1", config.read_text(encoding="mbcs" if os.name == "nt" else "utf-8"))
        config.write_text(f"game={self.installed / 'game'}\nk2merge=0\nhud=k2\n",
                          encoding="mbcs" if os.name == "nt" else "utf-8")
        self.assertEqual(installer.ready_engine(self.installed, self.installed / "game"), engine)


class CoopPrewarmTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        root = Path(folder.name)
        self.engine, self.game, self.kit = root / "engine", root / "game", root / "kit"
        for path in (self.engine, self.game, self.kit):
            path.mkdir()
        (self.engine / "engine.exe").write_bytes(b"exe")
        (self.game / "chitin.key").write_bytes(b"key")
        (self.kit / "ENGINE-SHA256.txt").write_text("ab" * 32 + "  engine.zip\n", encoding="ascii")
        (self.engine / ".botf-engine-sha256").write_text("ab" * 32, encoding="ascii")
        patcher = mock.patch.object(installer, "HERE", self.kit)
        patcher.start()
        self.addCleanup(patcher.stop)

    def fake_engine(self, code):
        process = mock.Mock()
        process.wait.return_value = code
        process.poll.return_value = code
        return process

    def test_builds_the_cache_with_the_bundled_engine(self):
        messages = []
        with mock.patch.object(installer.subprocess, "Popen", return_value=self.fake_engine(0)) as popen, \
                mock.patch.object(installer, "contain_worker"):
            self.assertTrue(installer.prewarm_coop(self.engine, self.game, messages.append))
        command = popen.call_args.args[0]
        self.assertEqual(command, [str(self.engine / "engine.exe"), "--coop-prewarm", str(self.game)])
        self.assertEqual(popen.call_args.kwargs["cwd"], self.engine)
        self.assertEqual(len(messages), 1)

    def test_an_engine_from_another_build_is_never_started(self):
        (self.engine / ".botf-engine-sha256").write_text("cd" * 32, encoding="ascii")
        with mock.patch.object(installer.subprocess, "Popen") as popen:
            self.assertFalse(installer.prewarm_coop(self.engine, self.game))
        popen.assert_not_called()

    def test_a_failure_only_leaves_the_work_to_co_op(self):
        with mock.patch.object(installer.subprocess, "Popen", return_value=self.fake_engine(6)), \
                mock.patch.object(installer, "contain_worker"):
            self.assertFalse(installer.prewarm_coop(self.engine, self.game))
        with mock.patch.object(installer.subprocess, "Popen", side_effect=OSError("blocked")):
            self.assertFalse(installer.prewarm_coop(self.engine, self.game))


class RememberedSetupFolderTests(unittest.TestCase):
    """An update finds a setup the player put somewhere other than the default."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.home = self.root / "My Games" / "BoTF setup"
        (self.home / "installed").mkdir(parents=True)
        self.desktop = self.root / "Desktop"
        self.desktop.mkdir()
        for patcher in (mock.patch.object(installer, "LAST_SETUP_RECORD", self.root / "state" / "last-setup.txt"),
                        mock.patch.object(installer, "LEGACY_HOME", self.root / "legacy"),
                        mock.patch.object(installer, "desktop_folder", return_value=self.desktop),
                        mock.patch.object(installer, "start_menu_folder", return_value=None)):
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_the_folder_the_last_setup_finished_in_is_offered(self):
        with mock.patch.object(installer, "shortcuts_enabled", return_value=True):
            installer.remember_home(self.home)
        self.assertEqual(installer.default_home(r"D:\Steam\KotOR"), self.home)

    def test_a_run_from_source_records_nothing(self):
        with mock.patch.object(installer, "shortcuts_enabled", return_value=False):
            installer.remember_home(self.home)
        self.assertFalse(installer.LAST_SETUP_RECORD.exists())

    def test_an_older_installers_shortcut_names_the_setup_folder(self):
        target = str(self.home / installer.LAUNCHER_NAME)
        # A shortcut stores its target as ANSI in the link info and as UTF-16
        # in its string data; either is enough.
        link = b"L\x00\x00\x00" + b"\x00" * 40 + target.encode("utf-16-le") + b"\x00\x00"
        (self.desktop / f"{installer.SHORTCUT_NAME}.lnk").write_bytes(link)
        self.assertEqual(installer.remembered_home(), self.home)
        (self.desktop / f"{installer.SHORTCUT_NAME}.lnk").write_bytes(b"\x00" * 7 + target.encode("latin-1") + b"\x00")
        self.assertEqual(installer.remembered_home(), self.home)

    def test_a_folder_without_a_setup_is_not_offered(self):
        installer.LAST_SETUP_RECORD.parent.mkdir(parents=True)
        installer.LAST_SETUP_RECORD.write_text(str(self.root / "gone"), encoding="utf-8")
        self.assertIsNone(installer.remembered_home())
        self.assertEqual(installer.default_home(r"D:\Steam\KotOR"), Path("D:\\") / installer.SETUP_FOLDER_NAME)


class PrewarmCancelTests(CoopPrewarmTests):
    def test_cancelling_during_the_prewarm_stops_setup_and_the_engine(self):
        process = mock.Mock()
        process.wait.side_effect = subprocess.TimeoutExpired("engine.exe", 1)
        process.poll.return_value = None
        with mock.patch.object(installer.subprocess, "Popen", return_value=process), \
                mock.patch.object(installer, "contain_worker"), \
                mock.patch.object(installer.acquire, "check_cancelled", side_effect=installer.acquire.SetupCancelled()):
            with self.assertRaises(installer.acquire.SetupCancelled):
                installer.prewarm_coop(self.engine, self.game)
        process.kill.assert_called_once()


class VerifyCacheTests(unittest.TestCase):
    """The verifier skips files unchanged since the last matching check."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.game = self.root / "game"
        for name, data in (("chitin.key", b"key"), ("dialog.tlk", b"tlk"), ("override/a.tga", b"a" * 5000),
                           ("override/b.utc", b"b" * 300)):
            (self.game / name).parent.mkdir(parents=True, exist_ok=True)
            (self.game / name).write_bytes(data)
        self.verifier = runpy.run_path(str(Path(installer.__file__).with_name("verify-mod-stack.py")))
        self.scope = ["chitin.key", "dialog.tlk", "override"]
        # The scan is told it starts later, so files written just now are not "recent".
        self.later = time.time_ns() + 10_000_000_000

    def audit(self, cache=None):
        reads = []
        real_open = Path.open

        def counting(path, mode="r", *args, **kwargs):
            if "b" in mode:
                reads.append(path.name)
            return real_open(path, mode, *args, **kwargs)

        stamps = {}
        with mock.patch.object(Path, "open", counting), \
                mock.patch.dict(self.verifier["audit"].__globals__,
                                {"time": SimpleNamespace(time_ns=lambda: self.later, monotonic=time.monotonic)}), \
                contextlib.redirect_stdout(io.StringIO()):
            result = self.verifier["audit"](self.game, self.scope, cache=cache, stamps=stamps)
        return result, stamps, sorted(reads)

    def test_a_second_check_reads_nothing_and_gives_the_same_digest(self):
        first, stamps, reads = self.audit()
        self.assertEqual(len(reads), 4)
        second, _, reads = self.audit(cache=stamps)
        self.assertEqual(second, first)
        self.assertEqual(reads, [])

    def test_an_edit_that_keeps_size_and_write_time_is_read_again(self):
        first, stamps, _ = self.audit()
        edited = self.game / "override" / "b.utc"
        written = edited.stat().st_mtime_ns
        time.sleep(0.05)
        edited.write_bytes(b"c" * 300)
        os.utime(edited, ns=(written, written))
        second, _, reads = self.audit(cache=stamps)
        self.assertEqual(reads, ["b.utc"])
        self.assertNotEqual(second, first)

    def test_a_file_changed_just_before_the_check_is_read(self):
        _, stamps, _ = self.audit()
        self.later = time.time_ns()  # the files were written moments ago
        _, fresh, reads = self.audit(cache=stamps)
        self.assertEqual(len(reads), 4)
        self.assertEqual(fresh, {}, "recently changed files are not remembered")

    def test_the_cache_file_round_trips_and_ignores_damage(self):
        _, stamps, _ = self.audit()
        path = self.root / "verify-cache.tsv"
        self.verifier["save_cache"](path, stamps)
        self.assertEqual(self.verifier["load_cache"](path), stamps)
        path.write_text("not a cache\n", encoding="utf-8")
        self.assertEqual(self.verifier["load_cache"](path), {})
        self.assertEqual(self.verifier["load_cache"](self.root / "missing.tsv"), {})

    def test_only_a_matching_check_is_remembered_and_full_reads_everything(self):
        kit = self.root / "kit"
        kit.mkdir()
        shutil.copy2(Path(installer.__file__).with_name("verify-mod-stack.py"), kit)
        with contextlib.redirect_stdout(io.StringIO()):
            count, digest = self.verifier["audit"](self.game, self.scope)
        manifest = {"scope": self.scope, "receipts": [{"role": "source", "files": count, "manifest_sha256": digest}]}
        (kit / "mod-stack-manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
        cache = self.root / "verify-cache.tsv"
        verify = [sys.executable, str(kit / "verify-mod-stack.py"), str(self.game), "--cache", str(cache)]
        time.sleep(2.1)  # past the recent-change window, with the real clock
        first = subprocess.run(verify, capture_output=True, text=True)
        self.assertEqual(first.returncode, 0, first.stdout + first.stderr)
        self.assertIn(f"Matches the recorded reference ({count} files).", first.stdout)
        self.assertTrue(cache.is_file())
        second = subprocess.run(verify, capture_output=True, text=True)
        self.assertIn(f"{count} unchanged files were not read again.", second.stdout)
        full = subprocess.run(verify + ["--full"], capture_output=True, text=True)
        self.assertEqual(full.returncode, 0)
        self.assertNotIn("not read again", full.stdout)
        # A check that does not match leaves the cache as it was.
        before = cache.read_bytes()
        (self.game / "override" / "a.tga").write_bytes(b"x")
        mismatch = subprocess.run(verify, capture_output=True, text=True)
        self.assertEqual(mismatch.returncode, 1)
        self.assertEqual(cache.read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
