"""Replay safeguards around HoloPatcher; no installed game or downloaded mods required."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

import replay


class FakePatcher:
    """A Popen stand-in that never finishes until it is killed."""

    def __init__(self, *args, **kwargs):
        self.args = args
        self.kwargs = kwargs
        self.pid = 4242
        self.returncode = None
        self.killed = False
        self.waits = []

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False

    def poll(self):
        return self.returncode

    def kill(self):
        self.killed = True
        self.returncode = 1

    def communicate(self, timeout=None):
        self.waits.append(timeout)
        if timeout is None:
            raise AssertionError("communicate() without a timeout can hang forever")
        # A surviving PyInstaller child keeps the output pipes open.
        raise subprocess.TimeoutExpired("HoloPatcher.exe", timeout)


class Clock:
    """time.monotonic that moves a minute on every reading."""

    def __init__(self):
        self.now = 0.0

    def __call__(self):
        self.now += 60
        return self.now


class PatcherTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.game = self.root / "game"
        self.extracted = self.root / "extracted"
        self.source = self.extracted / "SomeMod"
        for folder in (self.game, self.source):
            folder.mkdir(parents=True)
        self.patcher = self.extracted / "USG1.2" / "USG1.2" / "HoloPatcher.exe"
        self.lines = []

    def make_replay(self):
        return replay.Replay(self.game, self.extracted, self.patcher, log=self.lines.append)

    def test_timeout_kills_the_process_tree_and_does_not_hang(self):
        process = {}

        def popen(*args, **kwargs):
            process["fake"] = FakePatcher(*args, **kwargs)
            return process["fake"]

        runner = self.make_replay()
        runner.current_step = "Unique Sith Governor"
        with mock.patch.object(replay.subprocess, "Popen", side_effect=popen), \
                mock.patch.object(replay.subprocess, "run") as run, \
                mock.patch.object(replay.time, "monotonic", Clock()):
            with self.assertRaises(replay.ReplayError) as caught:
                runner.run_patcher(self.source)
        fake = process["fake"]
        self.assertIn("Unique Sith Governor", str(caught.exception))
        self.assertIn("SomeMod", str(caught.exception))
        self.assertTrue(all(wait is not None for wait in fake.waits))
        self.assertEqual(fake.waits[-1], 30)
        self.assertEqual(fake.kwargs["env"]["PYTHONIOENCODING"], "utf-8")
        if os.name == "nt":
            command = run.call_args.args[0]
            self.assertTrue(command[0].lower().endswith(os.path.join("system32", "taskkill.exe")))
            self.assertEqual(command[1:], ["/PID", "4242", "/T", "/F"])
            self.assertTrue(run.call_args.kwargs.get("creationflags"))
        else:
            self.assertTrue(fake.killed)

    @unittest.skipUnless(os.name == "nt", "taskkill is Windows-only")
    def test_timeout_ends_a_real_child_that_holds_the_pipes(self):
        pid_file = self.root / "child.pid"
        child = (
            "import os, subprocess, sys, time\n"
            "c = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(120)'])\n"
            f"open({str(pid_file)!r}, 'w').write(str(c.pid))\n"
            "time.sleep(120)\n"
        )
        script = self.root / "child.py"
        script.write_text(child, encoding="utf-8")
        self.patcher = self.root / "fake-patcher.cmd"
        self.patcher.write_text(f'@"{sys.executable}" "{script}"\r\n', encoding="utf-8")
        runner = self.make_replay()
        started = time.monotonic()
        with mock.patch.object(replay, "PATCHER_TIMEOUT", 5):
            with self.assertRaises(replay.ReplayError):
                runner.run_patcher(self.source)
        self.assertLess(time.monotonic() - started, 60)
        self.assertTrue(pid_file.is_file())
        pid = pid_file.read_text().strip()
        listing = subprocess.run(
            ["tasklist", "/FI", f"PID eq {pid}", "/NH"], capture_output=True, text=True,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        ).stdout
        self.assertNotIn(f" {pid} ", listing)

    def test_missing_patcher_names_the_archive_and_antivirus(self):
        with self.assertRaises(replay.ReplayError) as caught:
            replay.check_patcher(self.patcher)
        self.assertIn(replay.PATCHER_MISSING, str(caught.exception))
        self.assertIn("USG1.2.7z", str(caught.exception))
        self.assertIn("quarantine", str(caught.exception))

    def test_changed_patcher_is_reported_the_same_way(self):
        self.patcher.parent.mkdir(parents=True)
        self.patcher.write_bytes(b"not the recorded HoloPatcher")
        with self.assertRaises(replay.ReplayError) as caught:
            replay.check_patcher(self.patcher)
        self.assertIn(replay.PATCHER_MISSING, str(caught.exception))

    def test_matching_patcher_passes(self):
        self.patcher.parent.mkdir(parents=True)
        self.patcher.write_bytes(b"recorded")
        with mock.patch.object(replay, "PATCHER_SHA256", replay.file_hash(self.patcher)):
            replay.check_patcher(self.patcher)

    def test_preflight_checks_the_patcher_before_anything_is_applied(self):
        runner = self.make_replay()
        with mock.patch.object(replay, "validate_clean_game") as validate:
            with self.assertRaises(replay.ReplayError) as caught:
                runner.preflight()
        self.assertIn(replay.PATCHER_MISSING, str(caught.exception))
        validate.assert_not_called()
        self.assertFalse((self.game / replay.STAGED_COPY_MARKER).exists())


class ShadowedTextureTests(unittest.TestCase):
    """The recipe must stop Redrob and K1CP TPCs from hiding installed HD TGA reskins (#145)."""

    SHADOWED = (
        "lts_kataarn.tpc",
        "lts_swpg.tpc",
        "n_mandalorian02.tpc",
        "n_qarrenb01.tpc",
        "n_quarrenh01.tpc",
        "n_twilekf01.tpc",
        "n_twilekfa01.tpc",
        "p_carthba01.tpc",
        "pfbal01.tpc",
        "pfbam01.tpc",
        "pfbas01.tpc",
        "pmbala01.tpc",
        "pmbama01.tpc",
        "pmbasa01.tpc",
    )

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.game = self.root / "game"
        self.extracted = self.root / "extracted"
        self.game.mkdir()
        self.extracted.mkdir()
        (self.game / "Override").mkdir()

    def make_replay(self):
        return replay.Replay(
            self.game, self.extracted, self.root / "HoloPatcher.exe", log=lambda line: None
        )

    def shadowed_delete_steps(self, runner):
        return [
            (index, operation)
            for index, step in enumerate(runner.steps)
            for operation in step["operations"]
            if operation["action"] == "delete"
            and set(operation["names"]) & set(self.SHADOWED)
        ]

    def test_the_fourteen_shadowed_tpcs_are_removed(self):
        self.assertEqual(len(self.SHADOWED), 14)
        runner = self.make_replay()
        steps = self.shadowed_delete_steps(runner)
        self.assertEqual(len(steps), 1, "exactly one step should remove the shadowed TPCs")
        _, operation = steps[0]
        self.assertEqual(sorted(name.lower() for name in operation["names"]), sorted(self.SHADOWED))

        for name in self.SHADOWED:
            (runner.override / name).write_bytes(b"synthetic")
        runner.apply(operation)
        for name in self.SHADOWED:
            self.assertFalse((runner.override / name).exists(), f"{name} still shadows its TGA")

    def test_removal_runs_after_the_redrob_step(self):
        runner = self.make_replay()
        redrob = max(
            index
            for index, step in enumerate(runner.steps)
            for operation in step["operations"]
            if operation["action"] == "redrob"
        )
        removal = min(index for index, _ in self.shadowed_delete_steps(runner))
        self.assertGreater(removal, redrob)

    def test_no_high_resolution_tga_is_deleted(self):
        runner = self.make_replay()
        for _, operation in self.shadowed_delete_steps(runner):
            for name in operation["names"]:
                self.assertFalse(name.lower().endswith(".tga"), name)


if __name__ == "__main__":
    unittest.main()
