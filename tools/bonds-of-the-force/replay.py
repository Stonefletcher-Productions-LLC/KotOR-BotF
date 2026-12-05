"""Apply the recorded Bonds of the Force profile to a fresh, staged KotOR copy."""

import argparse
import configparser
import fnmatch
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import time


HERE = Path(__file__).resolve().parent
STAGED_COPY_MARKER = ".botf-replay-started"
# HoloPatcher.exe shipped by the author inside Unique Sith Governor 1.2.0.
PATCHER_SHA256 = "2a108d0ba866867da4726dedf6b17efdb23db4cbf3809856adbadf4a366cecb6"
CLEAN_BASE = {
    "dialog.tlk": "85092f38c3d70592c3d58e6494c1d08b8c3bde436df08a06f927e6bcea094212",
    "chitin.key": "2029ec1ee3f0e78a951320a7d9e3cfd0c21fc7ad6ec875e5de59a75f1c62df98",
    "swkotor.exe": "34e6d971c034222a417995d8e1e8fdd9f8781795c9c289bd86c499a439f34c88",
}
SKIP_EXTENSIONS = frozenset({
    "", ".txt", ".rtf", ".jpg", ".jpeg", ".png", ".docx", ".doc", ".md",
    ".db", ".ini", ".xlsx", ".pdf", ".tif", ".ds_store", ".exe", ".nss",
})
REPUBLIC_SOLDIER = Path("KOTOR1-Republic-Soldier_v1.4.0", "Override")
UCO_KEEP = ("n_repsold*", "pfbbl*", "pmbbl*")
PATCH_ERRORS = re.compile(r"\[error\]|^error\b|Traceback|\bException\b", re.I)
PATCH_COMPLETION = re.compile(
    r"(?:installation is complete with|install complete!|successfully completed \d+ total patches)",
    re.I,
)


class ReplayError(Exception):
    """A failure that can be explained without showing a traceback."""


PATCHER_MISSING = (
    "HoloPatcher.exe from Unique Sith Governor (USG1.2.7z) is missing or changed. "
    "Antivirus often quarantines it: restore it from quarantine or add an exclusion "
    "for the setup folder, then run setup again."
)
PATCHER_TIMEOUT = 900


def file_hash(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def reject_link(path):
    info = path.lstat()
    attributes = getattr(info, "st_file_attributes", 0)
    if stat.S_ISLNK(info.st_mode) or attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise ReplayError(f"Linked files or folders are unsupported in the install stage: {path}")


def inspect_tree(root):
    def raise_scan_error(error):
        raise error

    for directory, children, files in os.walk(root, onerror=raise_scan_error):
        for name in children + files:
            reject_link(Path(directory, name))


def matches(name, patterns):
    return any(fnmatch.fnmatchcase(name.lower(), pattern.lower()) for pattern in patterns)


STAGE_FOLDER = re.compile(r"\.b-[a-z0-9_]{8}")


def _is_staged_copy(game):
    """The installer's copy of the player's game: <setup>/.b-xxxxxxxx/game."""
    return game.name == "game" and bool(STAGE_FOLDER.fullmatch(game.parent.name))


def validate_clean_game(game, *, staged=None):
    """Refuse a game that is not the clean English Steam KotOR 1, saying what to do.

    The installer checks the player's folder, and the replay checks the copy
    made from it; both messages point the player at their own KotOR folder,
    the one they can fix."""
    if staged is None:
        staged = _is_staged_copy(game)
    if (game / STAGED_COPY_MARKER).exists():
        raise ReplayError("This copy already started a replay. Create a fresh copy to retry.")
    where = "The copy setup made of your KotOR folder" if staged else "Your KotOR folder"
    override = game / "Override"
    if override.is_dir() and any(override.iterdir()):
        raise ReplayError(
            f"{where} has mods in Override. Move the Override folder's contents elsewhere, "
            "then use Steam > Properties > Installed Files > Verify integrity."
        )
    for name, expected in CLEAN_BASE.items():
        path = game / name
        if not path.is_file() or file_hash(path) != expected:
            state = "is missing" if not path.is_file() else "differs"
            raise ReplayError(
                f"{where} is not the clean English Steam KotOR 1 (build 4143502; {name} {state}): "
                "set the game language to English in Steam and verify game files. "
                "GOG and other versions aren't supported yet."
            )


def folder_files(folder, *, only=(), exclude=(), raw=False):
    return [
        file for file in folder.iterdir()
        if file.is_file()
        and (raw or (file.suffix.lower() not in SKIP_EXTENSIONS and not file.name.startswith("._")))
        and (not only or matches(file.name, only))
        and not matches(file.name, exclude)
    ]


def file_index(folder):
    return {file.name.lower(): file for file in folder.iterdir() if file.is_file()}


def read_patcher_text(path):
    data = path.read_bytes()
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16", errors="replace")
    return data.decode("utf-8-sig", errors="replace")


def patch_changes(data, namespace):
    namespaces = data / "namespaces.ini"
    if not namespaces.is_file():
        if namespace not in (None, 0):
            raise ReplayError("recorded patcher options are missing")
        return data / "changes.ini"
    config = configparser.ConfigParser(interpolation=None, strict=False)
    try:
        config.read_string(read_patcher_text(namespaces))
        selected = list(config["Namespaces"].values())[namespace or 0]
        option = config[selected]
    except (configparser.Error, IndexError, KeyError) as error:
        raise ReplayError("recorded patcher namespace is missing or unreadable") from error
    changes = (data / option.get("DataPath", "") / option.get("IniName", "changes.ini")).resolve()
    if not changes.is_relative_to(data.resolve()):
        raise ReplayError("patcher namespace refers outside its data folder")
    return changes


def check_patcher(patcher):
    """HoloPatcher comes from the player's own USG1.2.7z. Antivirus often
    quarantines it, so say what to do rather than which hash differs."""
    try:
        present = patcher.is_file()
        if present:
            reject_link(patcher)
            present = file_hash(patcher) == PATCHER_SHA256
    except OSError:
        present = False
    if not present:
        raise ReplayError(f"{PATCHER_MISSING}\nExpected at: {patcher}")


def kill_tree(process):
    """HoloPatcher.exe is a one-file PyInstaller program: the process started
    is only its bootloader, so end the whole tree."""
    if os.name == "nt":
        taskkill = Path(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "taskkill.exe")
        try:
            subprocess.run([str(taskkill), "/PID", str(process.pid), "/T", "/F"],
                           capture_output=True, timeout=30,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        except (OSError, subprocess.SubprocessError):
            pass
    if process.poll() is None:
        process.kill()


class Replay:
    def __init__(self, game, extracted, patcher, *, log=print):
        self.game = game
        self.extracted = extracted
        self.patcher = patcher
        self.log = log
        self.override = game / "Override"
        self.steps = json.loads((HERE / "replay-recipe.json").read_text(encoding="utf-8"))
        self.later_winners = set()
        self.current_step = None

    def preflight(self):
        for root in (self.game, self.extracted):
            if not root.is_dir():
                raise ReplayError(f"Folder does not exist: {root}")
            inspect_tree(root)
        if self.game == self.extracted or (
            self.game.is_relative_to(self.extracted) or self.extracted.is_relative_to(self.game)
        ):
            raise ReplayError("Choose separate folders for the staged game and extracted downloads.")
        check_patcher(self.patcher)
        validate_clean_game(self.game)

        problems = []
        for step in self.steps:
            for operation in step["operations"]:
                if "source" not in operation:
                    continue
                source = self.extracted / operation["source"]
                try:
                    self.validate_source(source, operation)
                except (OSError, ReplayError) as error:
                    problems.append(f'{step["name"]}: {operation["source"]} ({error})')
        if problems:
            raise ReplayError("Missing or unsuitable mod inputs:\n" + "\n".join(problems))

        redrob = next(
            operation for step in self.steps for operation in step["operations"]
            if operation["action"] == "redrob"
        )
        self.later_winners = {
            file.name.lower() for file in (self.extracted / redrob["source"]).iterdir()
            if file.name.lower() not in redrob["exclude"]
        } | {file.name.lower() for file in (self.extracted / REPUBLIC_SOLDIER).iterdir()}

    def validate_source(self, source, operation):
        action = operation["action"]
        if action == "file":
            if not source.is_file():
                raise ReplayError("file missing")
            return
        if not source.is_dir():
            raise ReplayError("folder missing")
        if action in {"patch", "hqb"}:
            data = source / "tslpatchdata"
            if not data.is_dir() or not patch_changes(data, operation.get("namespace")).is_file():
                raise ReplayError("patcher data missing")
            if action == "hqb" and not (data / "keblastore.utm").is_file():
                raise ReplayError("the unmodified High Quality Blasters source is required")
        if action == "copy" and not folder_files(
            source, only=operation.get("only", ()), exclude=operation.get("exclude", ()),
            raw=operation.get("raw", False),
        ):
            raise ReplayError("no matching files")

    def copy_files(self, operation, source, *, exclude=(), allow_empty=False):
        dest = self.game / operation.get("dest", "Override")
        files = folder_files(source, only=operation.get("only", ()), exclude=exclude,
                             raw=operation.get("raw", False))
        existing = file_index(dest)
        kept = 0
        for file in files:
            old = existing.get(file.name.lower())
            if old and not operation.get("overwrite", True):
                kept += 1
                continue
            if old and old.name != file.name:
                old.unlink()
            shutil.copy2(file, dest / file.name)
        if not files and not allow_empty:
            raise ReplayError(f"No matching files in {source}")
        self.log(f"  Copied {len(files) - kept} files; kept {kept} existing")

    def run_patcher(self, source, namespace=None, *, skipped_store=False):
        # A mod may have been patched before. Exclude stale install logs from the result.
        for old_log in source.glob("installlog.*"):
            if old_log.is_file():
                old_log.unlink()
        command = [
            str(self.patcher), "--game-dir", str(self.game), "--tslpatchdata",
            str(source), "--install",
        ]
        if namespace is not None:
            command += ["--namespace-option-index", str(namespace)]
        environment = dict(os.environ, PYTHONIOENCODING="utf-8")
        with subprocess.Popen(
            command, cwd=self.game, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, errors="replace", env=environment,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        ) as result:
            deadline = time.monotonic() + PATCHER_TIMEOUT
            previous = ""
            while True:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    kill_tree(result)
                    try:
                        result.communicate(timeout=30)
                    except subprocess.TimeoutExpired:
                        pass
                    step = self.current_step or source.name
                    raise ReplayError(
                        f"HoloPatcher did not finish step '{step}' ({source.name}) within "
                        f"{PATCHER_TIMEOUT // 60} minutes and was stopped. Antivirus scanning "
                        "can slow it down: add an exclusion for the setup folder, then run "
                        "setup again."
                    )
                try:
                    stdout, stderr = result.communicate(timeout=min(10, remaining))
                    break
                except subprocess.TimeoutExpired:
                    path = next(source.glob("installlog.*"), None)
                    if path and path.is_file():
                        try:
                            lines = read_patcher_text(path).splitlines()
                        except OSError:
                            continue
                        latest = lines[-1].strip() if lines else ""
                        if latest and latest != previous:
                            self.log(f"HoloPatcher: {latest}")
                            previous = latest
        files = [path for path in source.glob("installlog.*") if path.is_file()]
        logs = "\n".join(read_patcher_text(path) for path in sorted(files))
        output = stdout + "\n" + stderr
        report = logs if logs else output
        errors = [line for line in report.splitlines() if PATCH_ERRORS.search(line)]
        warning_count = sum("[warning]" in line.lower() for line in report.splitlines())
        self.log(f"  HoloPatcher exit {result.returncode}, {len(errors)} errors, {warning_count} warnings")
        if skipped_store:
            # The historical HQB run removed this input, logged these two errors, then
            # renamed the ion rifle resources and removed incompatible replacements.
            expected = ("could not load source file to patch:", "could not locate resource to patch: 'keblastore.utm'")
            if result.returncode == 8 and len(errors) == 2 and all(
                text in line.lower() for text, line in zip(expected, errors)
            ):
                return
        if result.returncode or errors or not PATCH_COMPLETION.search(report + "\n" + output):
            raise ReplayError(f"HoloPatcher could not confirm completion for {source.name}:\n{report[-2500:]}")

    def apply_hqb(self, source):
        store = source / "tslpatchdata" / "keblastore.utm"
        with tempfile.TemporaryDirectory(prefix="botf-hqb-", dir=source) as scratch:
            saved = Path(scratch) / store.name
            store.rename(saved)
            try:
                self.run_patcher(source, skipped_store=True)
            finally:
                saved.rename(store)
        for extension in (".mdl", ".mdx"):
            existing = file_index(self.override)
            old = existing.get("w_ionrfl_04" + extension)
            if old is None:
                raise ReplayError("High Quality Blasters did not install the ion-rifle resource to repair.")
            old.replace(self.override / ("w_ionrfl_004" + extension))
        self.delete_override(
            "w_rptnblstr_004.mdl", "w_rptnblstr_004.mdx",
            "w_blstrpstl_006.mdl", "w_blstrpstl_006.mdx", "g1_w_rptnblstr01.uti",
        )

    def delete_override(self, *names):
        existing = file_index(self.override)
        for name in names:
            file = existing.get(name.lower())
            if file is not None:
                file.unlink()

    def apply(self, operation):
        action = operation["action"]
        source = self.extracted / operation.get("source", "")
        if action == "copy":
            self.copy_files(operation, source, exclude=operation.get("exclude", ()))
        elif action == "file":
            target = self.game / operation["target"]
            existing = file_index(target.parent).get(target.name.lower())
            if existing and existing.name != target.name:
                existing.unlink()
            shutil.copy2(source, target)
        elif action == "patch":
            if operation.get("standalone_option"):
                changes = patch_changes(source / "tslpatchdata", operation["namespace"])
                with tempfile.TemporaryDirectory(prefix="botf-option-", dir=self.extracted) as scratch:
                    patch = Path(scratch)
                    shutil.copytree(changes.parent, patch / "tslpatchdata")
                    self.run_patcher(patch)
            else:
                self.run_patcher(source, operation["namespace"])
        elif action == "delete":
            self.delete_override(*operation["names"])
        elif action == "redrob":
            self.copy_files(operation, source, exclude=(*operation["exclude"], "desktop.ini"))
        elif action == "uco":
            excluded = [
                *operation["exclude"], *UCO_KEEP,
                *(file.name for file in source.iterdir() if file.name.lower() in self.later_winners),
            ]
            self.copy_files(operation, source, exclude=excluded, allow_empty=True)
        elif action == "dedupe":
            existing = file_index(self.override)
            names = [
                name for name in existing if name.endswith(".tpc") and name[:-4] + ".tga" in existing
            ]
            if not names:
                raise ReplayError("No duplicate TPC resources found at the recorded cleanup step.")
            self.delete_override(*names)
            self.log(f"  Removed {len(names)} duplicate TPC resources")
        elif action == "hqb":
            self.apply_hqb(source)
        else:
            raise ReplayError(f"Unknown install operation: {action}")

    def run(self):
        with (self.game / STAGED_COPY_MARKER).open("x", encoding="utf-8") as marker:
            marker.write("If installation stops before verification, create a fresh staged copy.\n")
        self.override.mkdir(exist_ok=True)
        for index, step in enumerate(self.steps, 1):
            self.log(f'[{index}/{len(self.steps)}] {step["name"]}')
            self.current_step = step["name"]
            for operation in step["operations"]:
                self.apply(operation)
        self.log("Replay completed. Run the included resource verifier before joining co-op.")


def absolute_folder(path):
    path = path.absolute()
    reject_link(path)
    return path.resolve()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, type=Path, help="Fresh staged copy of KotOR 1")
    parser.add_argument("--extracted", required=True, type=Path, help="Directory of extracted archives")
    parser.add_argument("--patcher", type=Path, help="Alternate location of the recorded HoloPatcher")
    parser.add_argument("--check", action="store_true", help="Validate the inputs without applying mods")
    args = parser.parse_args()
    try:
        game = absolute_folder(args.game)
        extracted = absolute_folder(args.extracted)
        patcher = args.patcher or extracted / "USG1.2" / "USG1.2" / "HoloPatcher.exe"
        replay = Replay(game, extracted, patcher.absolute(), log=lambda line: print(line, flush=True))
        replay.preflight()
        if args.check:
            print(f"Preflight passed for {len(replay.steps)} ordered steps.", flush=True)
        else:
            replay.run()
    except (ReplayError, OSError, subprocess.SubprocessError) as error:
        print(f"Install error: {error}", file=sys.stderr, flush=True)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
