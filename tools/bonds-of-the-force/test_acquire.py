"""Offline archive regressions; no installed game or downloaded mods required."""

import hashlib
import os
from pathlib import Path, PurePosixPath
import queue
import struct
import subprocess
import tempfile
import unittest
import urllib.error
from unittest import mock
import zipfile

import acquire
import installer
import setup_progress


def seven_zip(payload):
    """A minimal 7z file: its start header records that its header ends at the file's end."""
    return bytes.fromhex("377abcaf271c") + bytes(6) + struct.pack("<QQ", len(payload), 0) + bytes(4) + payload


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
