"""Offline archive regressions; no installed game or downloaded mods required."""

import hashlib
import os
from pathlib import Path, PurePosixPath
import queue
import re
import struct
import subprocess
import tempfile
import unittest
import urllib.error
from unittest import mock
import zipfile

import acquire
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
import setup_progress


def seven_zip(payload):
    """A minimal 7z file: its start header records that its header ends at the file's end."""
    return bytes.fromhex("377abcaf271c") + bytes(6) + struct.pack("<QQ", len(payload), 0) + bytes(4) + payload


class UserAgentTests(unittest.TestCase):
    def test_the_request_names_the_release_being_built(self):
        """A version left behind by a release is caught before the ZIP ships."""
        info = Path(acquire.__file__).with_name("windows-version.txt").read_text(encoding="utf-8")
        version = re.search(r"StringStruct\('FileVersion', '([^']+)'\)", info).group(1)
        self.assertIn(f"/{version} ", acquire.USER_AGENT)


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
            download.write_bytes(seven_zip(b"payload"))
            cached = acquire.import_archive(self.entry, download, root / "archives")
            self.assertEqual(cached.name, "Ajunta&#39;s Swords.7z")
            self.assertEqual(acquire.inspect_archives([self.entry], root / "archives"), [])


class WrongArchiveTests(unittest.TestCase):
    """DESKTOP-EH736B8: the main Czerka mod's zip sat in the cache as its
    Ithorian compatch, and replay failed at the end with no matching files."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.cache = self.root / "archives"
        self.bundled = self.root / "bundled-archives"
        self.bundled.mkdir()
        self.main = self.bundled / "JC's Czerka - Business Attire for K1.zip"
        with zipfile.ZipFile(self.main, "w") as archive:
            archive.writestr("tslpatchdata/JC_IthorianCz01.tpc", b"main mod texture")
        self.compatch = {"filename": "Czerka Business Attire - Dark Hope Ithorian Compatch.zip",
                         "extract_root": "Czerka Business Attire - Dark Hope Ithorian Compatch",
                         "members": ["JC_IthorianCz01.tpc"], "flexible_format": True}
        patcher = mock.patch.object(acquire, "REFERENCE_DIRS", [self.bundled])
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_another_mods_archive_under_the_name_is_refused(self):
        renamed = self.root / self.compatch["filename"]
        renamed.write_bytes(self.main.read_bytes())
        with self.assertRaises(ValueError) as caught:
            acquire.import_archive(self.compatch, renamed, self.cache)
        self.assertIn("same file as JC's Czerka", str(caught.exception))
        self.assertFalse((self.cache / self.compatch["filename"]).exists())

    def test_the_fingerprint_refuses_an_archive_without_the_patch_file(self):
        other = self.root / "other.zip"
        with zipfile.ZipFile(other, "w") as archive:
            archive.writestr("tslpatchdata/JC_IthorianCz01.tpc", b"a different build of the main mod")
        with self.assertRaises(ValueError):
            acquire.import_archive(self.compatch, other, self.cache)

    def test_the_real_patch_is_accepted(self):
        patch = self.root / "patch.zip"
        with zipfile.ZipFile(patch, "w") as archive:
            archive.writestr("JC_IthorianCz01.tpc", b"Dark Hope Ithorian texture")
        acquire.import_archive(self.compatch, patch, self.cache)
        self.assertTrue((self.cache / self.compatch["filename"]).is_file())


class SetupProgressTests(unittest.TestCase):
    """The installer's mod-by-mod view, read from its progress messages."""

    catalog = [
        {"filename": "a.7z", "steps": ["Mod A"]},
        {"filename": "b.rar", "steps": ["Mod B", "Mod B patch"]},
        {"filename": "c.zip", "steps": ["Mod C"]},
    ]

    def model(self, missing=()):
        return setup_progress.SetupProgress(self.catalog, [e for e in self.catalog if e["filename"] in missing])

    def test_a_full_setup_walks_every_archive_to_installed(self):
        model = self.model(missing={"c.zip"})
        self.assertEqual(model.rows["c.zip"].group, setup_progress.NEEDED)
        model.update("Downloading c.zip")
        self.assertEqual((model.rows["c.zip"].status, model.active), ("Downloading", ["c.zip"]))
        model.update("Checking and copying your clean Steam install")
        self.assertEqual(model.rows["c.zip"].status, "Downloaded")
        self.assertAlmostEqual(model.overall_fraction(), 0.15)
        model.update("Extracting [1/3] a.7z")
        model.update("Extracting [2/3] b.rar (316 MB, this can take a few minutes)")
        self.assertEqual(model.rows["a.7z"].status, "Unpacked")
        self.assertEqual(model.rows["b.rar"].status, "Unpacking")
        self.assertEqual(model.stage_text(), "Unpacking archives: 2 of 3")
        model.update("Extracting [3/3] c.zip")
        model.update("Applying the recorded mods. See Open log for details after this step.")
        model.update("[1/4] Mod A")
        model.update("[2/4] Mod B")
        model.update("[2/4] Mod B\nHoloPatcher: [Note] patching")  # the patcher's lines repeat the step
        self.assertEqual(model.rows["b.rar"].status, "Installing")
        self.assertEqual(model.rows["a.7z"].status, "Installed")
        model.update("[3/4] Mod B patch")
        model.update("[4/4] Mod C")
        model.update("Verifying the installed game against the recorded baseline")
        model.update("Checked 21398 files")
        self.assertEqual(model.stage_text(), "Verifying the game: 21,398 files checked")
        model.update("Installation passed verification. Co-op is ready to launch.")
        self.assertTrue(model.finished)
        self.assertEqual(model.overall_fraction(), 1.0)
        self.assertEqual({row.status for row in model.rows.values()}, {"Installed"})

    def test_progress_only_rises_through_the_stages(self):
        model = self.model()
        seen = []
        for message in ("Checking and copying your clean Steam install", "Extracting [1/3] a.7z",
                        "Extracting [3/3] c.zip", "[1/4] Mod A", "[4/4] Mod C", "Verifying the installed game"):
            model.update(message)
            seen.append(model.overall_fraction())
        self.assertEqual(seen, sorted(seen))

    def test_a_failure_marks_the_archive_it_was_on(self):
        model = self.model()
        model.update("Extracting [2/3] b.rar")
        model.fail("Could not extract b.rar: tar exited with -1073741510 (0xC000013A)\nCommand: tar")
        row = model.rows["b.rar"]
        self.assertEqual((row.status, row.group), ("Failed", setup_progress.FAILED))
        self.assertIn("0xC000013A", row.detail)
        self.assertNotIn("Command", row.detail)
        self.assertTrue(model.stopped)

    def test_a_cancellation_stops_without_failing_anything(self):
        model = self.model()
        model.update("Extracting [1/3] a.7z")
        model.cancel()
        self.assertEqual(model.rows["a.7z"].status, "Stopped")
        self.assertEqual(model.summary().get(setup_progress.FAILED), None)


class TarReliabilityTests(unittest.TestCase):
    """v0.2.6 on DESKTOP-EH736B8: tar failed with no output at a random
    archive, while the same command run without a console always worked."""

    def completed(self, code, stdout="", stderr=""):
        return subprocess.CompletedProcess(["tar", "-xf", "a b.rar"], code, stdout, stderr)

    def test_tar_runs_without_a_console(self):
        with mock.patch.object(acquire.subprocess, "Popen") as popen:
            process = popen.return_value.__enter__.return_value
            process.communicate.return_value = ("", "")
            process.returncode = 0
            acquire.extract_command(["tar", "-tf", "x"])
        kwargs = popen.call_args.kwargs
        self.assertEqual(kwargs["creationflags"], getattr(subprocess, "CREATE_NO_WINDOW", 0))
        self.assertIs(kwargs["stdin"], subprocess.DEVNULL)

    def test_a_silent_failure_is_retried_and_a_reported_one_is_not(self):
        cleared = []
        runs = [self.completed(-1073741502), self.completed(0)]
        with mock.patch.object(acquire, "extract_command", side_effect=runs), \
                mock.patch.object(acquire.time, "sleep"):
            acquire._run_tar(["tar"], "extract a", before_retry=lambda: cleared.append(1))
        self.assertEqual(cleared, [1])
        with mock.patch.object(acquire, "extract_command", return_value=self.completed(1, stderr="Truncated RAR")), \
                self.assertRaises(ValueError) as caught:
            acquire._run_tar(["tar"], "extract a")
        self.assertIn("Truncated RAR", str(caught.exception))

    def test_a_failure_reports_code_command_and_output(self):
        with mock.patch.object(acquire, "extract_command", return_value=self.completed(-1073741502)), \
                mock.patch.object(acquire.time, "sleep"), self.assertRaises(ValueError) as caught:
            acquire._run_tar(["tar", "-xf", "a b.rar"], "extract a b.rar")
        message = str(caught.exception)
        self.assertIn("0xC0000142", message)
        self.assertIn('Command: tar -xf "a b.rar"', message)

    def test_a_failed_extraction_is_kept_on_request(self):
        with tempfile.TemporaryDirectory() as temporary:
            extracted = Path(temporary) / "out"
            logged = []
            with mock.patch.dict(os.environ, {"BOTF_KEEP_WORK": "1"}), self.assertRaises(RuntimeError):
                with acquire._work_directory(extracted, logged.append) as work:
                    (work / "partial.txt").write_text("x")
                    raise RuntimeError("tar failed")
            kept = [p for p in Path(temporary).iterdir() if p.name.startswith("out-failed-")]
            self.assertEqual(len(kept), 1)
            self.assertTrue((kept[0] / "partial.txt").is_file())
            self.assertIn("Kept the failed extraction", logged[0])


class IssueReportTests(unittest.TestCase):
    """Problems a friend's v0.2.5 install hit (DESKTOP-EH736B8, 2026-12-04)."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def test_a_truncated_7z_is_refused_at_once(self):
        # A browser's partial copy of the 16.6 GB cutscene archive stood in the cache.
        whole = seven_zip(b"x" * 100)
        complete = self.root / "k1rs.7z"
        complete.write_bytes(whole)
        acquire._verify({"filename": "k1rs.7z"}, complete)
        partial = self.root / "partial.7z"
        partial.write_bytes(whole[:80])
        with self.assertRaises(ValueError) as caught:
            acquire._verify({"filename": "partial.7z"}, partial)
        self.assertIn("incomplete", str(caught.exception))
        self.assertEqual(acquire.inspect_archives([{"filename": "partial.7z"}], self.root),
                         [{"filename": "partial.7z"}])

    def test_a_nexus_repack_is_accepted_by_the_files_the_build_uses(self):
        # Nexus serves DantTrainingLS-66-1-0.zip with no DTL/ folder, in place of DTL.rar.
        def nexus_zip(name, changes):
            path = self.root / name
            with zipfile.ZipFile(path, "w") as archive:
                archive.writestr("tslpatchdata/changes.ini", changes)
                archive.writestr("ReadMe.txt", b"different read-me")
            return path
        good = hashlib.sha256(b"[Settings]").hexdigest()
        entry = {"filename": "DTL.rar", "extract_root": "DTL", "members": ["DTL"],
                 "upstream": {"filename": "DantTrainingLS-66-1-0.zip",
                              "files": {"tslpatchdata/changes.ini": good},
                              "layout": [{"from": "", "to": "DTL"}]}}
        right = nexus_zip("DantTrainingLS-66-1-0.zip", b"[Settings]")
        cache = self.root / "archives"
        acquire.import_archive(entry, right, cache)
        out = self.root / "out"
        acquire.unpack_archives([entry], cache, out, log=lambda _: None)
        self.assertEqual((out / "DTL/DTL/tslpatchdata/changes.ini").read_bytes(), b"[Settings]")
        wrong = nexus_zip("other.zip", b"[Settings] changed")
        wrong = wrong.rename(self.root / "x" / "DantTrainingLS-66-1-0.zip") if (self.root / "x").mkdir() is None else wrong
        with self.assertRaises(ValueError):
            acquire.import_archive(entry, wrong, self.root / "archives2")

    def test_download_messages_name_the_file_to_get(self):
        entry = {"filename": "LDD.rar", "upstream": {"filename": "Leviathan Differentiated Dialogue.7z"}}
        self.assertEqual(acquire.wanted_download(entry), "Leviathan Differentiated Dialogue.7z")
        self.assertEqual(acquire.wanted_download({"filename": "a.zip"}), "a.zip")

    def test_a_new_setup_goes_beside_the_game_and_an_old_one_stays(self):
        legacy = self.root / "AppData" / "Bonds of the Force"
        with mock.patch.object(installer, "LEGACY_HOME", legacy):
            self.assertEqual(installer.default_home(r"D:\SteamLibrary\steamapps\common\swkotor"),
                             Path("D:\\") / "Bonds of the Force")
            (legacy / "installed").mkdir(parents=True)
            self.assertEqual(installer.default_home(r"D:\SteamLibrary\steamapps\common\swkotor"), legacy)

    def test_a_busy_source_is_retried(self):
        busy = urllib.error.HTTPError("https://deadlystream.com/x", 503, "busy", {}, None)
        opener = mock.Mock()
        opener.open.side_effect = [busy, "page"]
        with mock.patch.object(acquire.time, "sleep"):
            self.assertEqual(acquire._request(opener, "https://deadlystream.com/x"), "page")
        opener.open.side_effect = urllib.error.HTTPError("https://deadlystream.com/x", 404, "gone", {}, None)
        with self.assertRaises(urllib.error.HTTPError):
            acquire._request(opener, "https://deadlystream.com/x")


class DeadlyStreamPageTests(unittest.TestCase):
    def test_a_renamed_page_is_the_same_file(self):
        old = "https://deadlystream.com/files/file/1006-bastilas-dark-bodysuit-by-quanon-revanator/"
        renamed = ("https://deadlystream.com/files/file/1006-bastilas-dark-bodysuit-by-revanator-quanon-a-future-pilot/"
                   "?do=download&csrfKey=abc")
        self.assertTrue(acquire._same_deadly_stream_page(renamed, old))
        other = "https://deadlystream.com/files/file/1007-something-else/?do=download"
        self.assertFalse(acquire._same_deadly_stream_page(other, old))
        offsite = "https://example.com/files/file/1006-x/?do=download"
        self.assertFalse(acquire._same_deadly_stream_page(offsite, old))

    def test_a_flexible_entry_is_fetched_only_with_a_pinned_alternative(self):
        page = "https://deadlystream.com/files/file/1234-mod/"
        self.assertIsNone(acquire._deadly_stream_page({"filename": "m.zip", "source_url": page, "flexible_format": True}))
        pinned = {"filename": "m.zip", "source_url": page, "flexible_format": True,
                  "upstream": {"filename": "m.7z", "sha256": "0" * 64, "prefix": "m"}}
        self.assertEqual(acquire._deadly_stream_page(pinned), page)


class WrongVariantTests(unittest.TestCase):
    """A download of the wrong option has no recorded digest to catch it."""

    entry = {"filename": "Mod.zip", "extract_root": "Mod", "members": ["Mod/Override"]}

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.cache = self.root / "archives"

    def zip(self, name, member):
        path = self.root / name
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr(member, b"data")
        return path

    def test_import_refuses_an_archive_without_the_recipe_folders(self):
        wrong = self.zip("Mod.zip", "Mod/Optional/readme.txt")
        with self.assertRaises(ValueError):
            acquire.import_archive(self.entry, wrong, self.cache)
        self.assertFalse((self.cache / "Mod.zip").exists())
        right = self.zip("Mod.zip", "Mod/Override/a.tga")
        acquire.import_archive(self.entry, right, self.cache)
        self.assertTrue((self.cache / "Mod.zip").is_file())

    def test_a_cached_wrong_download_is_set_aside_and_asked_for_again(self):
        self.cache.mkdir()
        with zipfile.ZipFile(self.cache / "Mod.zip", "w") as archive:
            archive.writestr("Mod/Optional/readme.txt", b"data")
        with self.assertRaises(ValueError):
            acquire.unpack_archives([self.entry], self.cache, self.root / "out", log=lambda _: None)
        self.assertTrue((self.cache / "Mod.zip.wrong-download").is_file())
        self.assertEqual(acquire.inspect_archives([self.entry], self.cache), [self.entry])


class FlexibleFormatNameTests(unittest.TestCase):
    """Nexus serves the UCO compatibility patches as .rar; the catalog records .zip."""

    entry = {"filename": "JC's Minor Fixes - Compatibility Patch-1282-4-1-1629713341.zip", "flexible_format": True}

    def test_the_same_name_in_another_archive_format_is_found(self):
        stem = "JC's Minor Fixes - Compatibility Patch-1282-4-1-1629713341"
        self.assertTrue(acquire.names_entry(stem + ".rar", self.entry))
        self.assertTrue(acquire.names_entry(stem + ".7z", self.entry))
        self.assertFalse(acquire.names_entry(stem + ".txt", self.entry))
        self.assertFalse(acquire.names_entry("JC's Minor Fixes.rar", self.entry))
        self.assertFalse(acquire.names_entry(stem + ".rar", {"filename": stem + ".zip"}))

    def test_folder_import_and_downloads_scan_find_the_rar(self):
        with tempfile.TemporaryDirectory() as temporary:
            downloads = Path(temporary)
            rar = downloads / "JC's Minor Fixes - Compatibility Patch-1282-4-1-1629713341.rar"
            rar.write_bytes(b"Rar!\x1a\x07\x01\x00payload")
            found = [downloads / name for name in acquire.archive_names(self.entry)
                     if (downloads / name).is_file()]
            self.assertEqual(found, [rar])
            cached = acquire.import_archive(self.entry, rar, downloads / "archives")
            self.assertEqual(cached.name, self.entry["filename"])

    def test_a_bad_zip_beside_a_good_rar_does_not_hide_it(self):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            stem = "JC's Minor Fixes - Compatibility Patch-1282-4-1-1629713341"
            (folder / (stem + ".zip")).write_bytes(b"not an archive")
            (folder / (stem + ".rar")).write_bytes(b"Rar!\x1a\x07\x01\x00payload")
            cache = folder / "archives"
            paths = [folder / name for name in acquire.archive_names(self.entry)]
            self.assertEqual(acquire.import_first(self.entry, paths, cache), [])
            self.assertTrue((cache / self.entry["filename"]).read_bytes().startswith(b"Rar!"))
            (folder / (stem + ".rar")).write_bytes(b"also not an archive")
            (cache / self.entry["filename"]).unlink()
            self.assertEqual(len(acquire.import_first(self.entry, paths, cache)), 2)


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

    def test_a_layout_moves_each_used_folder_and_drops_the_rest(self):
        download = self.root / "Release v2.zip"
        with zipfile.ZipFile(download, "w") as archive:
            archive.writestr("Release/Installation/tslpatchdata/changes.ini", b"[Settings]")
            archive.writestr("Release/Optional/Override/extra.tga", b"tga")
            archive.writestr("Release/Readme.txt", b"read me")
        entry = {
            "filename": "Pinned.7z",
            "extract_root": "Pinned",
            "members": ["Pinned/Installation", "Pinned/Override"],
            "upstream": {"filename": "Release v2.zip", "sha256": acquire.digest(download),
                         "layout": [{"from": "Release/Installation", "to": "Pinned/Installation"},
                                    {"from": "Release/Optional/Override", "to": "Pinned/Override"}]},
        }
        acquire.import_archive(entry, download, self.cache)
        extracted = self.root / "laid-out"
        acquire.unpack_archives([entry], self.cache, extracted, log=lambda _: None)
        self.assertEqual((extracted / "Pinned/Pinned/Installation/tslpatchdata/changes.ini").read_bytes(), b"[Settings]")
        self.assertEqual((extracted / "Pinned/Pinned/Override/extra.tga").read_bytes(), b"tga")
        self.assertFalse((extracted / "Pinned/Release").exists())

    def lay_out(self, files, layout):
        folder = self.root / "Pinned"
        for name, data in files.items():
            (folder / name).parent.mkdir(parents=True, exist_ok=True)
            (folder / name).write_bytes(data)
        acquire._lay_out_upstream(folder, {"layout": layout})
        return folder

    def test_a_wrapper_folder_can_be_stripped_to_the_root(self):
        folder = self.lay_out({"Release/Override/a.tga": b"a"}, [{"from": "Release", "to": ""}])
        self.assertEqual((folder / "Override/a.tga").read_bytes(), b"a")
        self.assertFalse((folder / "Release").exists())

    def test_two_folders_merge_into_one_target_and_collisions_are_refused(self):
        folder = self.lay_out({"A/Override/a.tga": b"a", "B/Override/b.tga": b"b"},
                              [{"from": "A", "to": "Mod"}, {"from": "B", "to": "Mod"}])
        self.assertEqual(sorted(p.name for p in (folder / "Mod/Override").iterdir()), ["a.tga", "b.tga"])
        with self.assertRaises(ValueError):
            self.lay_out({"C/Override/x.tga": b"1", "D/Override/x.tga": b"2"},
                         [{"from": "C", "to": "Other"}, {"from": "D", "to": "Other"}])

    def test_a_saved_web_page_or_wrong_file_is_refused_as_a_single_file(self):
        entry = {"filename": "tar02_duelorg021.dlg"}
        page = self.root / "tar02_duelorg021.dlg"
        page.write_bytes(b"\r\n<!DOCTYPE html><html>Google Drive sign in</html>")
        with self.assertRaises(ValueError):
            acquire._verify(entry, page)
        page.write_bytes(b"GFF V3.2 truncated")
        with self.assertRaises(ValueError):
            acquire._verify(entry, page)
        page.write_bytes(b"DLG V3.2" + bytes(64))
        acquire._verify(entry, page)

    def test_the_pinned_repack_is_unpacked_as_before(self):
        repack = self.root / "Mod.7z"
        repack.write_bytes(seven_zip(b"payload"))
        self.assertEqual(acquire._verify(self.entry, repack), ".7z")


class ArchiveCacheTests(unittest.TestCase):
    """The archive cache may live on a drive without hard links, such as exFAT."""

    entry = {"filename": "mod.7z"}
    payload = seven_zip(b"payload")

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
        other = seven_zip(b"other installer")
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

    def test_build_named_engine_folder_is_extracted_as_engine(self):
        with zipfile.ZipFile(self.kit / "engine.zip", "w") as archive:
            archive.writestr("KotOR-Coop-BoTF-Windows-0123/engine.exe", b"exe")
        self.write_digest(hashlib.sha256((self.kit / "engine.zip").read_bytes()).hexdigest())
        engine = installer.extract_engine(self.output, self.output / "game")
        self.assertEqual(engine, self.output / "engine")
        self.assertEqual(sorted(p.name for p in self.output.iterdir()), ["engine"])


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
        app.refresh = lambda *, check_downloads=False: None
        app.ready_engine = Path("engine")
        app.progress_frame = mock.Mock()
        app.progress_frame.grid_remove.side_effect = OSError("blocked")
        with self.assertRaisesRegex(OSError, "blocked"):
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

    def update(self):
        """An update as the installer runs it: switch runtimes, then finish the setup."""
        engine = installer.update_runtime(self.installed, self.game)
        self.notes = installer.finish_setup(self.home, engine, self.game, self.home / "install.log")
        return engine

    def test_a_runtime_the_game_is_running_from_is_kept(self):
        older = self.stamped_runtime("runtime-older001")
        running = [str(older / "engine" / "engine.exe")]
        self.write_engine(b"new exe")
        with mock.patch.object(installer, "running_programs", return_value=running):
            self.update()
        self.assertTrue((older / "engine" / "saves" / "000001 - Game0" / "savegame.sav").is_file())
        self.assertIn("the game was running from it", self.notes)

    def test_runtimes_are_kept_when_windows_cannot_list_programs(self):
        older = self.stamped_runtime("runtime-older001")
        with mock.patch.object(installer, "running_programs", side_effect=OSError("denied")):
            self.update()
        self.assertTrue(older.is_dir())

    def test_older_runtimes_stay_until_the_shortcuts_are_repointed(self):
        older = self.stamped_runtime("runtime-older001")
        with mock.patch.object(installer, "shortcuts_enabled", return_value=True), \
                mock.patch.object(installer, "create_shortcuts", return_value=None), \
                mock.patch.object(installer, "remember_home"):
            self.update()
        self.assertTrue(older.is_dir())

    def test_the_players_hud_choice_survives_an_update(self):
        with (self.engine / "reone.cfg").open("a", encoding="mbcs" if os.name == "nt" else "utf-8") as config:
            config.write("hud=k2\nwidth=2560")
        self.write_engine(b"new exe")
        engine = self.update()
        text = (engine / "reone.cfg").read_text(encoding="mbcs" if os.name == "nt" else "utf-8")
        self.assertEqual(text.count("hud="), 1, text)
        self.assertIn("hud=k2", text)
        self.assertIn("width=2560\n", text)
        self.assertIsNotNone(installer.ready_engine(self.installed, self.game))

    def test_the_hud_line_stays_above_the_players_sections(self):
        """v0.2.11 appended it after them, inside [Movies Shown]; that copy is repaired."""
        encoding = "mbcs" if os.name == "nt" else "utf-8"
        (self.engine / "reone.cfg").write_text(
            f"game={self.game}\nk2merge=0\nhud=k2\nwidth=2560\n[Movies Shown]\n01a=1\nhud=k1\n", encoding=encoding)
        self.write_engine(b"new exe")
        engine = self.update()
        text = (engine / "reone.cfg").read_text(encoding=encoding)
        top, sections = text.split("[Movies Shown]")
        self.assertEqual(text.count("hud="), 1, text)
        self.assertIn("hud=k2\n", top)
        self.assertIn("01a=1", sections)
        self.assertIsNotNone(installer.ready_engine(self.installed, self.game))

    def test_the_release_is_named_beside_the_engine(self):
        with mock.patch.object(installer, "installer_version", return_value="0.2.11.0"):
            self.write_engine(b"new exe")
            engine = self.update()
        self.assertEqual((engine / installer.RELEASE_FILE).read_text(encoding="ascii"), "release v0.2.11\n")
        with mock.patch.object(installer, "installer_version", return_value="source"):
            self.assertIsNone(installer.release_name())

    def test_finishing_an_update_retires_every_older_installer_runtime(self):
        stale = self.stamped_runtime("runtime-stale001")
        partial = self.write(self.installed / "runtime-partial1" / installer.RUNTIME_MARKER).parent
        unstamped = self.installed / "runtime-0492bf2a" / "KotOR-Coop-BoTF-Windows-0492bf2"
        self.write(unstamped / "engine.exe", b"v0.2.6")
        self.write(unstamped / "Play KotOR Co-op.cmd", b"@echo off")
        unmarked = self.write(self.installed / "runtime-unmarked" / "notes.txt").parent
        other = self.stamped_runtime("runtime-mine")
        self.write_engine(b"new exe")
        engine = self.update()
        self.assertEqual(engine, self.engine)
        self.assertEqual(installer.runtime_from_marker(self.installed), engine)
        self.assertEqual((engine / "engine.exe").read_bytes(), b"new exe")
        self.assertEqual((engine / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"save")
        self.assertEqual(self.spare_runtimes(), ["runtime-mine", "runtime-unmarked"])
        for path in (stale, partial, unstamped.parent):
            self.assertFalse(path.exists(), path)
        self.assertTrue(unmarked.is_dir())
        self.assertTrue(other.is_dir())
        self.assertTrue(self.game.joinpath("chitin.key").is_file())
        # The one this update replaced goes too: nothing starts it any more.
        self.assertIn("Removed 4 older engine folders", self.notes)
        log = (self.home / "install.log").read_text(encoding="utf-8")
        self.assertIn(f"Removed older engine runtime {stale}", log)

    def test_a_save_made_with_an_older_engine_is_carried_into_the_current_one(self):
        stale = self.stamped_runtime("runtime-stale001")
        self.write(stale / "engine" / "saves" / "000005 - Later" / "savegame.sav", b"only here")
        engine = self.update()
        self.assertFalse(stale.exists())
        self.assertEqual((engine / "saves" / "000005 - Later" / "savegame.sav").read_bytes(), b"only here")
        # The current engine's own save in the same slot stays; the old one is kept aside.
        self.assertEqual((engine / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"save")
        [archive] = (self.installed / installer.RETIRED_DATA).glob("runtime-stale001-*")
        self.assertEqual((archive / "engine" / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"older")

    def test_guest_pc_update_from_a_build_named_runtime_beside_an_older_runtime(self):
        """The guest's v0.2.9 update left v0.2.6 in installed/runtime, and a
        desktop shortcut kept starting it: the player saved and played co-op there."""
        old = self.installed / "runtime" / "KotOR-Coop-BoTF-Windows-0492bf2"
        self.engine.rename(old)
        self.write(old / ".botf-engine-sha256", b"0" * 64)
        self.write(old / "saves" / "000003 - Game2" / "savegame.sav", b"played after the update")
        self.write(old / "saves" / "000001 - Game0" / "savegame.sav", b"overwritten with v0.2.6")
        self.write(old / "coop_guest_Ani.bin", b"guest character")
        self.write(old / "logs" / "join_20261205_200000.jsonl", b"{}")
        self.write(old / "engine.log", b"v0.2.6 log")
        self.write(old / "reone.cfg", b"game=x\nwidth=2560\n")
        current = installer.extract_engine(self.installed / "runtime-b68iom4c", self.game)
        current = current.rename(current.with_name("KotOR-Coop-BoTF-Windows-6aa8f9be"))
        self.write(current / "saves" / "000001 - Game0" / "savegame.sav", b"save")
        self.write(current / "engine.log", b"v0.2.9 log")
        (self.installed / "verified-engine.txt").write_text(
            str(current.relative_to(self.installed)), encoding="utf-8")
        self.write_engine(b"v0.2.10 exe")
        engine = self.update()
        self.assertEqual(engine, self.installed / "runtime" / "engine")
        self.assertEqual(self.spare_runtimes(), [])
        self.assertEqual({path.name for path in self.installed.iterdir()},
                         {installer.RETIRED_DATA, "game", "runtime", "verified-engine.txt"})
        self.assertFalse((engine / "engine.log").exists(), "an old engine's log is not the current one's")
        self.assertEqual((engine / "saves" / "000003 - Game2" / "savegame.sav").read_bytes(),
                         b"played after the update")
        self.assertEqual((engine / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"save")
        self.assertEqual((engine / "coop_guest_Ani.bin").read_bytes(), b"guest character")
        self.assertTrue((engine / "logs" / "join_20261205_200000.jsonl").is_file())
        retired = self.installed / installer.RETIRED_DATA
        kept = {path.relative_to(retired).as_posix().split("/", 1)[1]: path.read_bytes()
                for path in retired.rglob("*") if path.is_file()}
        self.assertEqual(kept["KotOR-Coop-BoTF-Windows-0492bf2/saves/000001 - Game0/savegame.sav"],
                         b"overwritten with v0.2.6")
        self.assertEqual(kept["KotOR-Coop-BoTF-Windows-0492bf2/engine.log"], b"v0.2.6 log")
        self.assertEqual(kept["KotOR-Coop-BoTF-Windows-6aa8f9be/engine.log"], b"v0.2.9 log")
        self.assertIn("KotOR-Coop-BoTF-Windows-0492bf2/reone.cfg", kept)
        self.assertIn(str(retired), self.notes)

    def test_a_runtime_whose_saves_cannot_be_copied_is_kept(self):
        stale = self.stamped_runtime("runtime-stale001")
        self.write(stale / "engine" / "saves" / "000005 - Later" / "savegame.sav", b"only here")
        engine = installer.update_runtime(self.installed, self.game)
        with mock.patch.object(installer.shutil, "copy2", side_effect=PermissionError(13, "denied")):
            removed, kept, _ = installer.retire_runtimes(self.installed, engine, self.game)
        self.assertNotIn(stale, removed)
        self.assertIn(stale, [path for path, _ in kept])
        self.assertTrue((stale / "engine" / "saves" / "000005 - Later" / "savegame.sav").is_file())

    def test_a_runtime_windows_will_not_remove_is_kept_and_named(self):
        stale = self.stamped_runtime("runtime-stale001")
        with mock.patch.object(installer, "_remove_tree", side_effect=PermissionError(13, "in use")):
            notes = installer.finish_setup(self.home, self.engine, self.game)
        self.assertTrue(stale.is_dir())
        self.assertIn(f"Kept the older engine in {stale}", notes)

    def test_player_files_are_told_apart_from_engine_files(self):
        player = installer.player_file
        self.assertEqual(player(Path("engine/saves/000001 - Game0/savegame.sav")),
                         Path("saves/000001 - Game0/savegame.sav"))
        self.assertEqual(player(Path("KotOR-Coop-X/logs/host_1.jsonl")), Path("logs/host_1.jsonl"))
        for name in ("reone.cfg", "engine.log", "launcher.log", "coop_guest_Ani.bin",
                     "coop_rejoin.json", "coop-fingerprint-k1.cache", "reone_settings.ini"):
            self.assertEqual(player(Path("engine") / name), Path(name), name)
        for name in ("engine.exe", "SDL3.dll", "shaderpack.erf", "coop-defaults.cfg", "Play KotOR Co-op.cmd",
                     "scripts/launcher.ps1", "licenses/glm-copying.txt", "VERSION.txt"):
            self.assertIsNone(player(Path("engine") / name), name)

    def spare_runtimes(self):
        return sorted(p.name for p in self.installed.iterdir() if p.name.startswith("runtime-"))

    def test_update_runs_the_engine_from_the_same_path(self):
        self.write_engine(b"new exe")
        engine = installer.update_runtime(self.installed, self.game)
        self.assertEqual(engine, self.engine)
        self.assertEqual(installer.runtime_from_marker(self.installed), self.engine)
        self.assertEqual((self.installed / "verified-engine.txt").read_text(encoding="utf-8"), "runtime\\engine"
                         if os.name == "nt" else "runtime/engine")
        self.assertEqual((engine / "engine.exe").read_bytes(), b"new exe")
        [previous] = self.spare_runtimes()
        self.assertEqual((self.installed / previous / "engine" / "engine.exe").read_bytes(), b"exe")
        self.assertEqual((engine / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"save")

    def test_each_update_leaves_only_the_current_runtime(self):
        self.update()
        self.assertEqual(self.spare_runtimes(), [])
        second = self.update()
        self.assertEqual(second, self.engine)
        self.assertEqual(self.spare_runtimes(), [])
        self.assertEqual(installer.runtime_from_marker(self.installed), second)
        self.assertEqual((second / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"save")

    def test_update_from_a_build_named_runtime_moves_it_to_the_stable_path(self):
        old = self.installed / "runtime-ab12cd34" / "KotOR-Coop-BoTF-Windows-0123"
        old.parent.mkdir()
        self.engine.rename(old)
        (self.installed / "runtime").rmdir()
        (self.installed / "verified-engine.txt").write_text(str(old.relative_to(self.installed)), encoding="utf-8")
        engine = installer.update_runtime(self.installed, self.game)
        self.assertEqual(engine, self.installed / "runtime" / "engine")
        self.assertEqual((engine / "saves" / "000001 - Game0" / "savegame.sav").read_bytes(), b"save")
        self.assertTrue(old.is_dir(), "previous runtime is kept")

    def test_engine_in_use_keeps_running_from_the_new_folder(self):
        real_rename = Path.rename

        def locked(path, target):
            if path == self.installed / "runtime":
                raise PermissionError("in use")
            return real_rename(path, target)

        with mock.patch.object(Path, "rename", locked), mock.patch.object(installer, "_sleep"):
            engine = installer.update_runtime(self.installed, self.game)
        self.assertNotEqual(engine, self.engine)
        self.assertTrue(engine.parent.name.startswith("runtime-"))
        self.assertEqual(installer.runtime_from_marker(self.installed), engine)
        self.assertTrue((self.engine / "engine.exe").is_file())
        # The next update moves it into place.
        self.assertEqual(installer.update_runtime(self.installed, self.game), self.engine)

    def test_marker_left_behind_by_an_interrupted_move_still_finds_the_engine(self):
        (self.installed / "verified-engine.txt").write_text("runtime-ab12cd34/engine", encoding="utf-8")
        self.assertEqual(installer.runtime_from_marker(self.installed), self.engine)

    def test_failed_update_removes_its_partial_runtime(self):
        before = sorted(self.installed.iterdir())
        with mock.patch.object(installer, "preserve_runtime_data", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                installer.update_runtime(self.installed, self.game)
        self.assertEqual(sorted(self.installed.iterdir()), before)
        self.assertEqual(installer.runtime_from_marker(self.installed), self.engine)


def sha(data):
    return hashlib.sha256(data).hexdigest()


class TempTestCase(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def zip(self, path, members, *, compression=zipfile.ZIP_DEFLATED):
        path = Path(path)
        path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(path, "w", compression) as archive:
            for name, data in members.items():
                archive.writestr(name, data)
        return path


class DownloadFolderTests(TempTestCase):
    """v0.2.10: a Downloads folder moved to another drive was never scanned."""

    def test_every_distinct_downloads_folder_is_scanned(self):
        moved = self.root / "D" / "Downloads"
        home = self.root / "home"
        moved.mkdir(parents=True)
        (home / "Downloads").mkdir(parents=True)
        with mock.patch.object(acquire, "_known_folder_downloads", return_value=str(moved)), \
                mock.patch.object(acquire, "_registry_downloads", return_value=str(moved)), \
                mock.patch.object(acquire.Path, "home", return_value=home):
            self.assertEqual(acquire.download_folders(), [moved, home / "Downloads"])

    def test_a_failing_lookup_falls_back_to_the_next(self):
        registry = self.root / "Registry Downloads"
        registry.mkdir()
        with mock.patch.object(acquire, "_known_folder_downloads", side_effect=OSError("no shell")), \
                mock.patch.object(acquire, "_registry_downloads", return_value=str(registry)), \
                mock.patch.object(acquire.Path, "home", return_value=self.root / "nobody"):
            self.assertEqual(acquire.download_folders(), [registry])

    def test_the_registry_value_has_its_variables_expanded(self):
        if os.name != "nt":
            self.skipTest("Windows registry")
        with mock.patch("winreg.OpenKey"), \
                mock.patch("winreg.QueryValueEx", return_value=("%BOTF_TEST_DRIVE%\\Downloads", 2)), \
                mock.patch.dict(os.environ, {"BOTF_TEST_DRIVE": "E:"}):
            self.assertEqual(acquire._registry_downloads(), "E:\\Downloads")


class LooseCandidateTests(TempTestCase):
    """Browsers save "name (1).zip"; sites vary dashes, underscores and formats."""

    entry = {"filename": "JC's Fashion Line \u2013 Robes_v1.4.zip", "files": {"robe.uti": sha(b"robe")}}

    def test_browser_and_site_variants_of_the_name_match(self):
        for name in ("JC's Fashion Line \u2013 Robes_v1.4 (1).zip", "JC&#39;s Fashion Line - Robes v1.4.rar",
                     "jc's fashion line \u2014 robes_v1.4.7z", "JC's Fashion Line - Robes_v1.4 (12).ZIP"):
            self.assertTrue(acquire.loosely_names_entry(name, self.entry), name)
        for name in ("JC's Fashion Line - Robes_v1.5.zip", "JC's Fashion Line - Robes_v1.4.txt"):
            self.assertFalse(acquire.loosely_names_entry(name, self.entry), name)
        self.assertFalse(acquire.loosely_names_entry("a.txt", {"filename": "a.tga"}))
        self.assertTrue(acquire.loosely_names_entry("a (1).tga", {"filename": "a.tga"}))

    def test_candidates_are_tried_newest_first_and_content_decides(self):
        older = self.zip(self.root / "JC's Fashion Line - Robes_v1.4.zip", {"robe.uti": b"old build"})
        newer = self.zip(self.root / "JC's Fashion Line \u2013 Robes_v1.4 (1).zip", {"robe.uti": b"robe"})
        os.utime(older, (1_000_000, 1_000_000))
        self.zip(self.root / "unrelated.zip", {"robe.uti": b"robe"})
        found = acquire.candidate_files(self.entry, [self.root])
        self.assertEqual(found, [newer, older])
        cache = self.root / "archives"
        self.assertEqual(acquire.import_first(self.entry, list(reversed(found)), cache), [])
        self.assertEqual(acquire.inspect_archives([self.entry], cache), [])

    def test_another_name_needs_content_proof_or_is_refused_with_the_name_to_use(self):
        proven = self.zip(self.root / "renamed.zip", {"robe.uti": b"robe"})
        acquire.import_archive(self.entry, proven, self.root / "a")
        plain = {"filename": "Mod.zip"}
        with self.assertRaises(ValueError) as caught:
            acquire.import_archive(plain, self.zip(self.root / "Mod (1).zip", {"x": b"x"}), self.root / "b")
        self.assertIn("rename it to Mod.zip", str(caught.exception))


class FileDigestTests(TempTestCase):
    """v0.2.10: inputs without a SHA-256 are known by the digests of the files
    the recipe installs from them."""

    def entry(self, **extra):
        return {"filename": "Mod.zip", "extract_root": "Mod", "members": [],
                "files": {"Override/a.tga": sha(b"texture"), "Override/b.txi": sha(b"envmap")}, **extra}

    def test_a_zip_with_the_recorded_files_is_accepted(self):
        good = self.zip(self.root / "Mod.zip", {"Override/a.tga": b"texture", "Override/b.txi": b"envmap"})
        acquire.import_archive(self.entry(), good, self.root / "cache")

    def test_another_version_or_a_missing_file_is_refused(self):
        changed = self.zip(self.root / "x" / "Mod.zip", {"Override/a.tga": b"retexture", "Override/b.txi": b"envmap"})
        with self.assertRaises(ValueError) as caught:
            acquire.import_archive(self.entry(), changed, self.root / "cache")
        self.assertIn("differs from the verified", str(caught.exception))
        missing = self.zip(self.root / "y" / "Mod.zip", {"Override/a.tga": b"texture"})
        with self.assertRaises(ValueError) as caught:
            acquire.import_archive(self.entry(), missing, self.root / "cache")
        self.assertIn("does not contain Override/b.txi", str(caught.exception))
        self.assertFalse((self.root / "cache" / "Mod.zip").exists())

    def test_an_entry_with_a_sha256_or_an_upstream_download_skips_the_files(self):
        data = self.zip(self.root / "Mod.zip", {"other": b"x"}).read_bytes()
        pinned = self.entry(sha256=sha(data))
        acquire.import_archive(pinned, self.root / "Mod.zip", self.root / "a")
        upstream = self.zip(self.root / "Source.zip", {"tslpatchdata/changes.ini": b"[Settings]"})
        entry = self.entry(upstream={"filename": "Source.zip", "sha256": sha(upstream.read_bytes()), "prefix": "Mod"})
        acquire.import_archive(entry, upstream, self.root / "b")

    def test_rar_and_7z_members_are_read_through_tar(self):
        entry = self.entry(filename="Mod.rar")
        rar = self.root / "Mod.rar"
        rar.write_bytes(b"Rar!\x1a\x07\x01\x00payload")
        listing = subprocess.CompletedProcess([], 0, "Override/\nOverride/a.tga\nOverride/b.txi\n", "")
        digests = {"Override/a.tga": sha(b"texture"), "Override/b.txi": sha(b"envmap")}
        with mock.patch.object(acquire, "extract_command", return_value=listing), \
                mock.patch.object(acquire, "_tar_member_digest", side_effect=lambda _f, m: digests[m]) as read:
            acquire.import_archive(entry, rar, self.root / "cache")
        self.assertEqual(sorted(call.args[1] for call in read.call_args_list), sorted(digests))

    @unittest.skipUnless(acquire.tar_path(), "needs tar")
    def test_a_real_7z_member_is_hashed_by_its_exact_name(self):
        source = self.root / "src"
        (source / "[K1]_Mod").mkdir(parents=True)
        (source / "[K1]_Mod" / "a[1].tga").write_bytes(b"bracketed")
        archive = self.root / "mod.7z"
        created = subprocess.run([acquire.tar_path(), "-a", "-cf", str(archive), "-C", str(source), "[K1]_Mod"],
                                 capture_output=True)
        if created.returncode:
            self.skipTest("this tar cannot write 7z")
        self.assertEqual(acquire._tar_member_digest(archive, "[K1]_Mod/a[1].tga"), sha(b"bracketed"))
        self.assertIsNone(acquire._tar_member_digest(archive, "[K1]_Mod/other.tga"))

    def test_the_shipped_catalog_has_digests_for_every_input_without_a_sha256(self):
        catalog = acquire.load_catalog()
        without = [entry["filename"] for entry in catalog if not entry.get("sha256") and not entry.get("files")]
        self.assertEqual(without, [])
        for entry in catalog:
            for path, value in (entry.get("files") or {}).items():
                self.assertRegex(value, r"^[0-9a-f]{64}$")
                self.assertFalse(path.startswith("/") or "\\" in path, path)


class DamagedArchiveTests(TempTestCase):
    def test_an_archive_tar_cannot_list_is_refused_at_import(self):
        entry = {"filename": "Mod.rar", "files": {"a.tga": sha(b"a")}}
        rar = self.root / "Mod.rar"
        rar.write_bytes(b"Rar!\x1a\x07\x01\x00truncated")
        failed = subprocess.CompletedProcess([], 1, "a.tga\n", "Truncated RAR archive")
        with mock.patch.object(acquire, "extract_command", return_value=failed), \
                self.assertRaises(ValueError) as caught:
            acquire.import_archive(entry, rar, self.root / "cache")
        self.assertIn("damaged or incomplete, download it again", str(caught.exception))

    def test_an_archive_that_fails_to_extract_is_set_aside_with_what_to_get(self):
        cache = self.root / "cache"
        archive = self.zip(cache / "Mod.zip", {"Override/a.tga": b"texture" * 100}, compression=zipfile.ZIP_STORED)
        data = archive.read_bytes()
        archive.write_bytes(data.replace(b"texture" * 100, b"texturX" + b"texture" * 99))
        entry = {"filename": "Mod.zip", "extract_root": "Mod", "members": [],
                 "source_url": "https://deadlystream.com/files/file/1-mod/",
                 "upstream": {"filename": "Mod v2.7z", "sha256": "0" * 64, "prefix": "Mod"}}
        with self.assertRaises(ValueError) as caught:
            acquire.unpack_archives([entry], cache, self.root / "out", log=lambda _: None)
        message = str(caught.exception)
        for part in ("Mod.zip", "Mod v2.7z", "https://deadlystream.com/files/file/1-mod/", "again"):
            self.assertIn(part, message)
        self.assertTrue((cache / "Mod.zip.wrong-download").is_file())
        self.assertFalse((self.root / "out").exists())

    def test_a_tar_extraction_error_also_sets_the_file_aside(self):
        cache = self.root / "cache"
        cache.mkdir()
        (cache / "Mod.rar").write_bytes(b"Rar!\x1a\x07\x01\x00payload")
        entry = {"filename": "Mod.rar", "extract_root": "Mod", "members": [], "source_url": "https://example.com/mod"}
        with mock.patch.object(acquire, "_extract_tar", side_effect=acquire.TarError("Could not extract: CRC failed")), \
                self.assertRaises(ValueError) as caught:
            acquire.unpack_archives([entry], cache, self.root / "out", log=lambda _: None)
        self.assertIn("https://example.com/mod", str(caught.exception))
        self.assertTrue((cache / "Mod.rar.wrong-download").is_file())


class SystemTarTests(TempTestCase):
    def test_windows_tar_is_preferred_over_one_on_path(self):
        system = self.root / "System32"
        system.mkdir()
        (system / "tar.exe").write_bytes(b"")
        with mock.patch.dict(os.environ, {"SystemRoot": str(self.root)}), \
                mock.patch.object(acquire.shutil, "which", return_value=r"C:\Program Files\Git\usr\bin\tar.exe"):
            self.assertEqual(acquire.tar_path(), str(system / "tar.exe"))
        with mock.patch.dict(os.environ, {"SystemRoot": str(self.root / "none")}), \
                mock.patch.object(acquire.shutil, "which", return_value="gnu-tar"):
            self.assertEqual(acquire.tar_path(), "gnu-tar")


class InProgressDownloadTests(TempTestCase):
    entry = {"filename": "Mod.zip", "files": {"a": sha(b"a")}}

    def test_empty_or_partnered_files_are_still_downloading(self):
        empty = self.root / "Mod.zip"
        empty.write_bytes(b"")
        self.assertTrue(acquire.still_downloading(empty))
        empty.write_bytes(b"PK")
        self.assertFalse(acquire.still_downloading(empty))
        (self.root / "Mod.zip.part").write_bytes(b"")
        self.assertTrue(acquire.still_downloading(empty))
        chrome = self.root / "Mod (1).zip.crdownload"
        chrome.write_bytes(b"PK")
        self.assertIn(chrome, acquire.candidate_files(self.entry, [self.root]))
        self.assertTrue(acquire.still_downloading(chrome))

    def test_import_skips_them_with_that_reason(self):
        empty = self.root / "Mod.zip"
        empty.write_bytes(b"")
        self.assertEqual(acquire.import_first(self.entry, [empty], self.root / "cache"), ["Mod.zip: still downloading"])
        with self.assertRaises(ValueError) as caught:
            acquire.import_archive(self.entry, empty, self.root / "cache")
        self.assertIn("still downloading", str(caught.exception))
        self.assertNotIn("unrecognized", str(caught.exception))


class FakeResponse:
    """A urllib response: \\p chunks are read in turn; an exception in them
    is raised at that point, as a dropped connection is."""

    def __init__(self, status, chunks, headers=None, url="https://deadlystream.com/x"):
        self.status = status
        self.chunks = list(chunks)
        self.headers = headers or {}
        self.url = url
        self.closed = False

    def read(self, _size=-1):
        if not self.chunks:
            return b""
        chunk = self.chunks.pop(0)
        if isinstance(chunk, BaseException):
            raise chunk
        return chunk

    def getcode(self):
        return self.status

    def geturl(self):
        return self.url

    def close(self):
        self.closed = True

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


class ResumableDownloadTests(TempTestCase):
    """The 15.4 GiB cutscene archive: a dropped connection must not start over."""

    def setUp(self):
        super().setUp()
        patcher = mock.patch.object(acquire.time, "sleep")
        patcher.start()
        self.addCleanup(patcher.stop)
        self.partial = self.root / "k1rs.7z.partial"

    def test_a_dropped_connection_resumes_with_a_range_request(self):
        offsets = []
        responses = [FakeResponse(200, [b"abc", ConnectionResetError("reset")], {"Content-Length": "6"}),
                     FakeResponse(206, [b"def"], {"Content-Range": "bytes 3-5/6"})]
        def open_from(offset):
            offsets.append(offset)
            return responses.pop(0)
        acquire.download_resumable(self.partial, open_from, "k1rs.7z")
        self.assertEqual(offsets, [0, 3])
        self.assertEqual(self.partial.read_bytes(), b"abcdef")

    def test_a_server_ignoring_the_range_starts_over(self):
        self.partial.write_bytes(b"stale")
        acquire.download_resumable(self.partial, lambda offset: FakeResponse(200, [b"whole"], {"Content-Length": "5"}), "x")
        self.assertEqual(self.partial.read_bytes(), b"whole")

    def test_the_partial_file_is_kept_after_the_retries_and_on_cancel(self):
        def failing(offset):
            return FakeResponse(200, [b"ab", TimeoutError("timed out")], {"Content-Length": "9"})
        with self.assertRaises(TimeoutError):
            acquire.download_resumable(self.partial, lambda o: FakeResponse(206, [b"x", TimeoutError("t")],
                                                                           {"Content-Range": f"bytes {o}-9/10"})
                                       if o else failing(o), "x")
        self.assertTrue(self.partial.is_file())
        self.partial.unlink()
        token = acquire.cancel_requested.set(lambda: self.partial.exists())
        try:
            with self.assertRaises(acquire.SetupCancelled):
                acquire.download_resumable(self.partial, lambda o: FakeResponse(200, [b"ab", b"cd"]), "x")
        finally:
            acquire.cancel_requested.reset(token)
        self.assertTrue(self.partial.is_file())

    def test_progress_is_reported_every_50_mb(self):
        block = b"x" * (1024 * 1024)
        total = 120 * len(block)
        messages = []
        with mock.patch.object(acquire, "PROGRESS_STEP", 50 * len(block)):
            acquire.download_resumable(self.partial, lambda o: FakeResponse(200, [block] * 120,
                                                                            {"Content-Length": str(total)}),
                                       "k1rs.7z", messages.append)
        self.assertEqual(messages, ["Downloading k1rs.7z: 0.0 of 0.1 GB", "Downloading k1rs.7z: 0.1 of 0.1 GB"])

    def test_fetch_keeps_a_wrong_download_out_and_deletes_its_partial(self):
        entry = {"filename": "Mod.zip", "files": {"a": sha(b"a")},
                 "source_url": "https://deadlystream.com/files/file/1-mod/"}
        body = (self.root / "x.zip")
        self.zip(body, {"a": b"not a"})
        payload = body.read_bytes()
        with mock.patch.object(acquire, "_open_deadly_stream",
                               side_effect=lambda page, entry, offset: FakeResponse(200, [payload])):
            with self.assertRaises(ValueError) as caught:
                acquire.fetch_archive(entry, self.root / "cache", progress=lambda _: None)
        self.assertIn("https://deadlystream.com/files/file/1-mod/", str(caught.exception))
        self.assertFalse((self.root / "cache" / "Mod.zip.partial").exists())
        self.assertFalse((self.root / "cache" / "Mod.zip").exists())
        good = self.zip(self.root / "y.zip", {"a": b"a"}).read_bytes()
        with mock.patch.object(acquire, "_open_deadly_stream",
                               side_effect=lambda page, entry, offset: FakeResponse(200, [good])):
            acquire.fetch_archive(entry, self.root / "cache")
        self.assertEqual((self.root / "cache" / "Mod.zip").read_bytes(), good)
        self.assertFalse((self.root / "cache" / "Mod.zip.partial").exists())

    def test_stale_temporary_copies_are_removed(self):
        stale = self.root / ".download-abc"
        stale.write_bytes(b"x")
        os.utime(stale, (1_000_000, 1_000_000))
        fresh = self.root / ".download-new"
        fresh.write_bytes(b"x")
        acquire.remove_stale_temporaries(self.root)
        self.assertFalse(stale.exists())
        self.assertTrue(fresh.exists())


class DeadlyStreamBlockingTests(unittest.TestCase):
    def http_error(self, code, headers, body=b""):
        import email.message
        import io
        message = email.message.Message()
        for key, value in headers.items():
            message[key] = value
        return urllib.error.HTTPError("https://deadlystream.com/x", code, "blocked", message, io.BytesIO(body))

    def test_requests_name_the_installer(self):
        opener = mock.Mock()
        opener.open.return_value = "page"
        acquire._request(opener, "https://deadlystream.com/x", offset=10)
        request = opener.open.call_args.args[0]
        self.assertTrue(request.get_header("User-agent").startswith("BondsOfTheForceInstaller/"))
        self.assertEqual(request.get_header("Range"), "bytes=10-")

    def test_retry_after_is_respected(self):
        opener = mock.Mock()
        opener.open.side_effect = [self.http_error(429, {"Retry-After": "7"}), "page"]
        with mock.patch.object(acquire.time, "sleep") as sleep:
            self.assertEqual(acquire._request(opener, "https://deadlystream.com/x"), "page")
        self.assertEqual(sum(call.args[0] for call in sleep.call_args_list), 7)

    def test_a_cloudflare_check_or_sign_in_page_is_reported_as_a_browser_check(self):
        for error in (self.http_error(403, {"cf-mitigated": "challenge"}),
                      self.http_error(503, {"Server": "cloudflare"}, b"<title>Just a moment...</title>")):
            opener = mock.Mock()
            opener.open.side_effect = error
            with self.assertRaises(acquire.SourceBlocked) as caught:
                acquire._request(opener, "https://deadlystream.com/x")
            self.assertIn("browser check", str(caught.exception))
        sign_in = FakeResponse(200, [b"<html><title>Sign In - Deadly Stream</title>"],
                               url="https://deadlystream.com/login/")
        with self.assertRaises(acquire.SourceBlocked):
            acquire._read_page(sign_in)

    def test_fetch_errors_name_the_page(self):
        entry = {"filename": "Mod.zip", "source_url": "https://deadlystream.com/files/file/1-mod/"}
        with mock.patch.object(acquire, "_open_deadly_stream", side_effect=acquire.SourceBlocked(acquire.BROWSER_CHECK)), \
                tempfile.TemporaryDirectory() as temporary, self.assertRaises(acquire.SourceBlocked) as caught:
            acquire.fetch_archive(entry, temporary)
        self.assertIn("https://deadlystream.com/files/file/1-mod/", str(caught.exception))


class DownloadsNeededTests(TempTestCase):
    """v0.2.10: download-errors.txt says what to get for every missing input."""

    catalog = [
        {"filename": "A.7z", "steps": ["A"], "source_url": "https://deadlystream.com/files/file/1-a/"},
        {"filename": "B.7z", "steps": ["B"], "source_url": "https://deadlystream.com/files/file/2-b/"},
        {"filename": "C.zip", "steps": ["C"], "source_url": "https://www.nexusmods.com/kotor/mods/3",
         "files": {"c": sha(b"c")}},
        {"filename": "D.rar", "steps": ["D"], "source_url": "https://mega.nz/file/d",
         "upstream": {"filename": "D source.7z", "sha256": "0" * 64, "prefix": "D"}},
    ]

    def app(self):
        app = installer.Installer.__new__(installer.Installer)
        app.catalog = self.catalog
        return app

    def run_fetch(self, downloads, fetch):
        home = self.root / "setup"
        app = self.app()
        with mock.patch.object(installer, "check_setup_space", return_value="space"), \
                mock.patch.object(installer, "HERE", self.root / "app"), \
                mock.patch.object(acquire, "download_folders", return_value=[downloads]), \
                mock.patch.object(acquire, "fetch_archive", side_effect=fetch) as fetched:
            app.get_available_archives(home, home / "archives", lambda _: None)
        return (home / "download-errors.txt").read_text(encoding="utf-8"), fetched

    def test_each_missing_input_gets_a_block_and_one_browser_check_stops_deadly_stream(self):
        downloads = self.root / "Downloads"
        self.zip(downloads / "C (1).zip", {"c": b"wrong"})
        (downloads / "D source.7z").write_bytes(b"")
        text, fetched = self.run_fetch(downloads, acquire.SourceBlocked(acquire.BROWSER_CHECK))
        self.assertEqual(fetched.call_count, 1)
        self.assertTrue(text.startswith("Downloads needed"))
        blocks = text.split("\n\n")
        a = next(block for block in blocks if block.startswith("A.7z"))
        b = next(block for block in blocks if block.startswith("B.7z"))
        c = next(block for block in blocks if block.startswith("C.zip"))
        d = next(block for block in blocks if block.startswith("D source.7z"))
        self.assertIn(f"not found in {downloads}", a)
        self.assertIn("https://deadlystream.com/files/file/1-a/", a)
        self.assertIn("browser check", b)
        self.assertIn("rejected", c)
        self.assertIn("Manual download (a free Nexus account is needed)", c)
        self.assertIn("still downloading", d)
        self.assertIn("Setup keeps it as D.rar", d)

    def test_an_input_found_later_drops_out_of_the_list(self):
        downloads = self.root / "Downloads"
        downloads.mkdir()
        self.run_fetch(downloads, ValueError("offline"))
        self.zip(downloads / "C.zip", {"c": b"c"})
        text, _ = self.run_fetch(downloads, ValueError("offline"))
        self.assertNotIn("C.zip", text)
        self.assertIn("fetch failed: offline", text)

    def test_folder_import_reports_what_is_left_and_rewrites_the_list(self):
        folder = self.root / "saved"
        self.zip(folder / "C.zip", {"c": b"c"})
        home = self.root / "setup"
        app = self.app()
        app.home = mock.Mock(get=lambda: str(home))
        app.missing = list(self.catalog)
        tasks = []
        app.start = lambda task, **_: tasks.append(task)
        with mock.patch.object(installer.filedialog, "askdirectory", return_value=str(folder)):
            app.import_folder()
        self.assertEqual(tasks[0](lambda _: None), "Imported 1; 3 still need downloading.")
        text = (home / "download-errors.txt").read_text(encoding="utf-8")
        self.assertIn(f"not found in {folder}", text)
        self.assertNotIn("C.zip", text)

    def test_the_selected_entry_names_the_file_and_its_page(self):
        app = self.app()
        app.files = mock.Mock(curselection=lambda: (0,))
        app.visible_files = [self.catalog[3]]
        app.detail = mock.Mock()
        app.select()
        text = app.detail.configure.call_args.kwargs["text"]
        self.assertIn("Download D source.7z", text)
        self.assertIn("https://mega.nz/file/d", text)


class CatalogSourceTests(unittest.TestCase):
    def test_a_confirmed_source_page_has_no_other_candidates(self):
        for entry in acquire.load_catalog():
            if entry.get("source_url"):
                self.assertTrue(all(candidate["url"] == entry["source_url"]
                                    for candidate in entry.get("source_candidates", [])), entry["filename"])

    def test_flexible_format_notes_name_the_file_and_any_format(self):
        import build_catalog
        for entry in acquire.load_catalog():
            if entry.get("flexible_format") and not entry.get("upstream"):
                stem = Path(entry["filename"]).stem
                self.assertIn(f"Download {stem}", entry["note"])
                self.assertIn(".zip, .rar or .7z", entry["note"])
        candidates = [{"url": "https://a"}, {"url": "https://b"}]
        entry = {"source_url": "https://b", "source_candidates": candidates}
        build_catalog.apply_source_candidates(entry)
        self.assertEqual(entry["source_candidates"], [{"url": "https://b"}])

    def test_fingerprints_prefer_the_largest_small_files(self):
        import build_catalog
        mib = 2 ** 20
        used = {"big.tga": 40 * mib, "a.tga": 3 * mib, "b.tga": 9 * mib, "c.txi": 10}
        self.assertEqual(build_catalog.pick_fingerprint_files(used), ["b.tga", "a.tga", "c.txi"])
        self.assertEqual(build_catalog.pick_fingerprint_files({"a.tga": mib, "huge.bik": 30 * mib}),
                         ["a.tga", "huge.bik"])
        self.assertEqual(build_catalog.pick_fingerprint_files({"a.tga": mib, "huge.bik": 30 * mib}, top_up=False),
                         ["a.tga"])
        self.assertEqual(build_catalog.pick_fingerprint_files({"x": 90 * mib, "y": 70 * mib}), ["y", "x"])


if __name__ == "__main__":
    unittest.main()
