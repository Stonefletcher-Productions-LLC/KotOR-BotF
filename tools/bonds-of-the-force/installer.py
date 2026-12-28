"""Windows setup for the recorded Bonds of the Force playtest."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
from contextvars import ContextVar
import ctypes
import errno
import filecmp
import hashlib
import json
import os
from pathlib import Path
import queue
import re
import runpy
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import time
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
import webbrowser
from zipfile import ZIP_DEFLATED, ZipFile

import acquire
import replay
import setup_progress

TITLE = "Bonds of the Force Installer"
HERE = Path(sys.executable if getattr(sys, "frozen", False) else __file__).resolve().parent
# Earlier installers set up here; a setup or download cache found here stays.
LEGACY_HOME = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Bonds of the Force"
DEFAULT_HOME = LEGACY_HOME
SETUP_FOLDER_NAME = "Bonds of the Force"


# The setup folder of the last setup that finished on this PC, so an update
# finds a setup the player put somewhere other than the default.
LAST_SETUP_RECORD = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Bonds of the Force Installer" / "last-setup.txt"
# The setup folder's launcher as a shortcut stores it (ANSI or UTF-16 text).
_SHORTCUT_TARGET = re.compile(r'([A-Za-z]:\\[^\x00-\x1f<>"|?*]*?)\\Launch Co-op\.cmd', re.IGNORECASE)


def is_setup_folder(path):
    try:
        return path is not None and (path / "installed").is_dir()
    except OSError:
        return False


def remembered_home():
    """The setup folder an earlier setup on this PC finished in, or None: the
    record this installer keeps, else the folder an existing "Bonds of the
    Force Co-op" shortcut starts co-op from (installers before the record)."""
    try:
        recorded = Path(LAST_SETUP_RECORD.read_text(encoding="utf-8").strip())
        if recorded.is_absolute() and is_setup_folder(recorded):
            return recorded
    except (OSError, ValueError):
        pass
    for folder in (desktop_folder(), start_menu_folder()):
        if folder is None:
            continue
        try:
            data = (folder / f"{SHORTCUT_NAME}.lnk").read_bytes()
        except OSError:
            continue
        texts = (data.decode("utf-16-le", errors="ignore"), data[1:].decode("utf-16-le", errors="ignore"),
                 data.decode("latin-1"))
        for text in texts:
            for match in _SHORTCUT_TARGET.finditer(text):
                home = Path(match.group(1))
                if is_setup_folder(home):
                    return home
    return None


def remember_home(home):
    """Record the setup folder for the next installer. Optional. Like the
    shortcuts, only the packaged installer (or BOTF_SHORTCUTS=1) records it."""
    if not shortcuts_enabled():
        return
    try:
        LAST_SETUP_RECORD.parent.mkdir(parents=True, exist_ok=True)
        LAST_SETUP_RECORD.write_text(str(home), encoding="utf-8")
    except OSError:
        pass


def default_home(game=""):
    """Where a new setup goes: beside the game, at the root of its drive,
    not in AppData. The game copy and mod cache take tens of gigabytes, and
    the game's drive is the one the player chose for games. An existing setup
    in the earlier default folder, or the folder the last setup on this PC
    finished in, keeps being used, so an update never starts a second setup."""
    if any((LEGACY_HOME / name).exists() for name in ("installed", "archives")):
        return LEGACY_HOME
    remembered = remembered_home()
    if remembered is not None:
        return remembered
    anchor = Path(game).anchor if game else ""
    if not anchor:
        anchor = os.environ.get("SystemDrive", "C:") + "\\"
    return Path(anchor) / SETUP_FOLDER_NAME


BACKUP_NAME = re.compile(r"backup-\.b-[a-z0-9_]{8}")
RUNTIME_NAME = re.compile(r"runtime(?:-[a-z0-9_]{8})?")
RUNTIME_MARKER = ".botf-runtime"
# The engine always runs from installed/runtime/engine.
STABLE_RUNTIME = "runtime"
ENGINE_FOLDER = "engine"
# Working folders a setup makes in the setup folder: its stage, the stage's
# extracted mods and the extraction scratch folder. A crash leaves them behind.
STAGE_NAME = re.compile(r"\.b-[a-z0-9_]{8}")
STALE_WORK = re.compile(r"\.b-[a-z0-9_]{8}(?:-mods)?|x[a-z0-9_]{8}")
# A stage that passed verification but could not be moved into place.
VERIFIED_STAGE_MARKER = "verified-stage.txt"
SHORTCUT_NAME = "Bonds of the Force Co-op"
# The setup folder's launcher. It starts whichever runtime installed/verified-engine.txt
# names, so it and the shortcuts to it stay valid when an update moves the engine.
LAUNCHER_NAME = "Launch Co-op.cmd"
# What a runtime's own launcher is called; shortcuts to it go stale after an update.
RUNTIME_LAUNCHER = "Play KotOR Co-op.cmd"
# Player files the engine and its launcher write beside engine.exe. Folders
# with these names hold player data wherever they are in a runtime.
PLAYER_FOLDERS = ("saves", "logs", "reports", "enhanced_textures")
PLAYER_FILE = re.compile(r"(?i)reone\.cfg|reone_settings\.ini|.*\.log|coop[-_].*\.(?:bin|json|cache)")
# Player files the current engine rebuilds; its own copy is newer than an old runtime's.
REBUILT_PLAYER_FILE = re.compile(r"(?i)enhanced_textures[\\/].*|coop-fingerprint-.*\.cache")
# Where retiring an old runtime keeps its player files that differ from the
# current engine's (its logs, its reone.cfg, a save the current engine also has).
RETIRED_DATA = "retired-runtime-data"

KIT_MISSING = ("Part of the installer is missing. Extract the whole zip again; "
               "if it keeps disappearing, your antivirus removed it.")
GAME_NOT_FOUND = "Steam KotOR 1 (English) wasn't found. Choose your KotOR 1 folder."
FOLDER_NOT_WRITABLE = "Choose a folder you can write to, e.g. D:\\Bonds of the Force."
FAT_DRIVE = "Choose an NTFS or exFAT drive (FAT32 can't hold the 15 GB archive)."
STEAM_UPDATING = "Steam is updating KotOR. Wait for it to finish."
GAME_IN_USE = "A game file is in use: close KotOR and Steam, then try again."
SETUP_LOCKED = "Another Bonds of the Force installer window is working on this setup; close it."
REPAIR_HINT = "Select Repair setup to rebuild from your clean Steam game; your saves are kept."
ENGINE_RUNNING = "Bonds of the Force is running from this setup. Close the game, then select Retry."


class VerificationFailed(RuntimeError):
    """The verifier ran and the existing setup did not match the recorded mod stack."""


class WorkerFailed(RuntimeError):
    """The worker process stopped with an error; the message is its reason."""

    def __init__(self, reason, *, code=1, log=None):
        super().__init__(reason)
        self.code = code
        self.log = log


class SetupLocked(RuntimeError):
    """Another installer holds this setup folder."""


INSTANCE_NAME = r"Local\Stonefletcher.BondsOfTheForce"
ALREADY_OPEN = "Bonds of the Force is already open. Switch to the existing installer, launcher or game."


@contextmanager
def player_instance(name=INSTANCE_NAME):
    """Keep one Windows session open through the installer, launcher and game."""
    if os.name != "nt":
        yield None
        return
    from ctypes import wintypes
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateMutexW.argtypes = (ctypes.c_void_p, wintypes.BOOL, wintypes.LPCWSTR)
    kernel.CreateMutexW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    handle = kernel.CreateMutexW(None, False, name)
    status = ctypes.get_last_error()
    if not handle:
        raise ctypes.WinError(status)
    try:
        if status == 183:  # ERROR_ALREADY_EXISTS
            raise SetupLocked(ALREADY_OPEN)
        yield handle
    finally:
        kernel.CloseHandle(handle)


def start_launcher(command, directory, instance):
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    if instance is None:
        return subprocess.Popen(command, cwd=directory, creationflags=flags)
    startup = subprocess.STARTUPINFO()
    startup.lpAttributeList = {"handle_list": [instance]}
    os.set_handle_inheritable(instance, True)
    try:
        return subprocess.Popen(command, cwd=directory, creationflags=flags, startupinfo=startup,
                                env=dict(os.environ, BOTF_INSTANCE_HANDLE=str(instance)))
    finally:
        os.set_handle_inheritable(instance, False)


class PublishPending(RuntimeError):
    """Setup passed verification but could not be moved into place; the stage is kept."""


class GameCopyError(RuntimeError):
    """Copying the game stopped at a file. Not an OSError, so copytree stops at once."""


def read_steam_text(path):
    """Steam usually writes UTF-8, but older files can use the system code page."""
    data = path.read_bytes()
    try:
        return data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return data.decode("mbcs" if os.name == "nt" else "latin-1", errors="replace")


def steam_libraries(steam):
    libraries = [steam]
    config = steam / "steamapps" / "libraryfolders.vdf"
    try:
        text = read_steam_text(config) if config.is_file() else ""
    except (OSError, ValueError):
        text = ""
    libraries.extend(Path(path.replace("\\\\", "\\")) for path in re.findall(r'"path"\s+"([^"]+)"', text))
    return libraries


def find_game(libraries):
    for library in libraries:
        try:
            apps = library / "steamapps"
            manifest = apps / "appmanifest_32370.acf"
            name = "swkotor"
            if manifest.is_file():
                match = re.search(r'"installdir"\s+"([^"\\/:]+)"', read_steam_text(manifest))
                if match and match[1] not in (".", ".."):
                    name = match[1]
            game = apps / "common" / name
            if (game / "swkotor.exe").is_file():
                return str(game)
        except (OSError, ValueError):
            continue
    return ""


def steam_game():
    steam = Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)")) / "Steam"
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
            steam = Path(winreg.QueryValueEx(key, "SteamPath")[0])
    except (ImportError, OSError):
        pass
    return find_game(steam_libraries(steam))


def steam_update_in_progress(game):
    """Whether Steam's manifest for KotOR says the game is not fully installed:
    StateFlags 4 means up to date; anything else is an update or download."""
    game = Path(game)
    if game.parent.name.casefold() != "common":
        return False
    manifest = game.parent.parent / "appmanifest_32370.acf"
    try:
        text = read_steam_text(manifest) if manifest.is_file() else ""
    except (OSError, ValueError):
        return False
    match = re.search(r'"StateFlags"\s+"(\d+)"', text)
    return bool(match) and match[1] != "4"


def _tree_size(path, *, skip_top=()):
    total = 0
    for root, children, files in os.walk(path):
        if Path(root) == Path(path):
            children[:] = [name for name in children if name not in skip_top]
        for name in files:
            try:
                total += os.lstat(os.path.join(root, name)).st_size
            except OSError:
                pass
    return total


# The twelve original TPCs absent from the verified clean replay.
LEGACY_TEXTURES_BACKUP = "legacy-textures-backup"
LEGACY_TEXTURES = {
    "lts_kataarn.tpc": "63e382d96914e85e1108adbb924d9e21bde81e510f3a0808255af34bf289ace8",
    "lts_swpg.tpc": "4cba353c5c241358e5811b0fe77765054454e9f8affa642d03a56b646c503b18",
    "n_mandalorian02.tpc": "d4e0ca8a0bbf50e4e62159d326411f42ef9746bec53ccdc2ce86daa3b674cf77",
    "n_twilekf01.tpc": "c40addda5476027860210997b98fcf224b5177a85bbeb5d2e07fbbc5ba1a0b24",
    "n_twilekfa01.tpc": "ea77bbf84aec5e639daed43cef9d2294c20ab065135bd4aa337d8c381656f8c5",
    "p_carthba01.tpc": "1626d4048f1b19e0a8128e207c90cb88b9eead14d7dd3ef41dd2dca2b5c48093",
    "pfbal01.tpc": "3f8805175cd5f36d28f8bd32dbee6a232f868310cf56318a90d4d94e2d4f572e",
    "pfbam01.tpc": "ecb9ea35688f47081ba53f294c222ce422ff294b5142812a794a8bb62f35a242",
    "pfbas01.tpc": "f652ac13d7bf6423df24d748f72cd3198811a3ece549c2a8b36457594d39bf0c",
    "pmbala01.tpc": "efa8f815061dd951fe63d1142f5c2bede2bc28fafe78f9a419623071ff3f1f65",
    "pmbama01.tpc": "609567c7188625192ff255f01a9ebd0ff669b583f61782e142692d06a7482858",
    "pmbasa01.tpc": "ecd9845f4d970d1457021bbc03a322559d6515e10a6287275b04549b3b443559"
}

GAME_SKIPPED = {"saves", "logs"}
# The running setup task's progress callback, for steps deep in the work.
progress_reporter = ContextVar("progress_reporter", default=None)


def stage_game(source, destination, progress=None):
    """Copy the clean game, reporting bytes copied. Stops at the first file that
    cannot be copied and names it."""
    replay.validate_clean_game(source)
    copy_game(source, destination, GAME_SKIPPED, progress)


def copy_game(source, destination, skipped, progress):
    progress = progress or progress_reporter.get()
    replay.reject_link(source)
    if destination.is_relative_to(source) or source.is_relative_to(destination):
        raise ValueError("Choose a setup folder separate from the original game.")
    total = _tree_size(source, skip_top=skipped) if progress else 0
    copied = 0
    reported = 0.0
    def report(force=False):
        nonlocal reported
        now = time.monotonic()
        if progress and (force or now - reported >= 0.5):
            reported = now
            progress(f"Copying your game: {copied / 1e9:.1f} of {max(total, copied) / 1e9:.1f} GB")
    # Refuse junctions and symlinks before copying files into the writable staging tree.
    def validate(current, names):
        for name in names:
            path = Path(current) / name
            info = path.lstat()
            if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
                raise ValueError(f"Game folder contains a linked item: {path}")
        return skipped.intersection(names) if Path(current) == source else set()
    def copy_file(src, dest):
        nonlocal copied
        try:
            input_file = open(src, "rb")
        except OSError as error:
            raise GameCopyError(f"{GAME_IN_USE}\n{src}: {error.strerror or error}") from error
        with input_file:
            try:
                output_file = open(dest, "wb")
            except OSError as error:
                raise GameCopyError(f"Could not write {dest}: {error.strerror or error}") from error
            with output_file:
                while True:
                    acquire.check_cancelled()
                    try:
                        block = input_file.read(1024 * 1024)
                    except OSError as error:
                        raise GameCopyError(f"{GAME_IN_USE}\n{src}: {error.strerror or error}") from error
                    if not block:
                        break
                    try:
                        output_file.write(block)
                    except OSError as error:
                        raise GameCopyError(f"Could not write {dest}: {error.strerror or error}") from error
                    copied += len(block)
                    report()
        try:
            shutil.copystat(src, dest)
        except OSError as error:
            raise GameCopyError(f"{GAME_IN_USE}\n{src}: {error.strerror or error}") from error
    report(force=True)
    shutil.copytree(source, destination, ignore=validate, copy_function=copy_file)
    report(force=True)


def extract_engine(destination, staged_game):
    bundle = HERE / "engine.zip"
    if not bundle.is_file():
        raise FileNotFoundError("The kit is missing engine.zip. Extract the entire kit again.")
    with bundle.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != engine_package_digest():
            raise ValueError("engine.zip does not match ENGINE-SHA256.txt. Extract the entire kit again.")
    with ZipFile(bundle) as archive:
        roots = {acquire._safe_member(name).parts[0] for name in archive.namelist()}
        if len(roots) != 1:
            raise ValueError("Engine ZIP must have one top-level directory.")
        root = roots.pop()
        engine = destination / ENGINE_FOLDER
        if root.casefold() != ENGINE_FOLDER and engine.exists():
            raise FileExistsError(f"{engine} already exists.")
        archive.extractall(destination)
    if root.casefold() != ENGINE_FOLDER:
        # The bundle's folder is named after its build. A fixed name keeps the
        # engine's path the same across updates, so Windows Firewall's
        # permission for engine.exe and the shortcuts stay valid.
        # Antivirus may still be scanning the files just extracted.
        rename_with_retry(destination / root, engine)
    if not (engine / "engine.exe").is_file():
        raise ValueError("Engine ZIP is missing engine.exe.")
    (engine / "reone.cfg").write_text(
        f"game={staged_game}\nk2merge=0\nhud=k1\n",
        encoding="mbcs" if os.name == "nt" else "utf-8",
    )
    (engine / ".botf-engine-sha256").write_text(engine_package_digest(), encoding="ascii")
    write_release_name(engine)
    return engine


RELEASE_FILE = "INSTALLER-RELEASE.txt"


def release_name():
    """This installer's release, such as "v0.2.11"; None when run from source."""
    parts = installer_version().split(".")
    if len(parts) < 3 or not all(part.isdigit() for part in parts):
        return None
    return "v" + ".".join(parts[:3])


def write_release_name(engine):
    """Name the release beside the engine: the launcher shows it in its title,
    so two players can compare releases when co-op reports a version mismatch.
    A separate file, as the engine bundle's own files stay exactly as packaged."""
    name = release_name()
    if name:
        try:
            (engine / RELEASE_FILE).write_text(f"release {name}\n", encoding="ascii")
        except OSError:
            pass


def validate_runtime_path(game):
    if "#" in str(game):
        raise ValueError("Choose a setup folder without a # character.")
    if os.name == "nt":
        try:
            str(game).encode("mbcs")
        except UnicodeEncodeError as error:
            raise ValueError("Choose a setup folder whose name uses your Windows system code page.") from error


def setup_game(installed):
    external = installed / "external-game.txt"
    if external.is_file():
        game = Path(external.read_text(encoding="utf-8").strip())
        if not game.is_absolute():
            raise ValueError("The saved game path is invalid. Repair this setup using your clean game folder.")
        return game
    return installed / "game"


def ready_engine(installed, game):
    engine = runtime_from_marker(installed)
    if engine is None or not (game / "chitin.key").is_file():
        return None
    if not all((engine / name).is_file() for name in ("engine.exe", "Play KotOR Co-op.cmd", "reone.cfg")):
        return None
    settings = (engine / "reone.cfg").read_text(encoding="mbcs" if os.name == "nt" else "utf-8")
    entries = dict(re.findall(r"(?m)^([\w]+)[ \t]*=[ \t]*(.*?)[ \t]*$", settings))
    # hud is the player's choice (the launcher offers K2 owners the k2 HUD); setup writes k1 as the default.
    if Path(entries.get("game", "")) != game or entries.get("k2merge") != "0":
        return None
    return engine


def engine_package_digest():
    return (HERE / "ENGINE-SHA256.txt").read_text(encoding="ascii").split()[0].lower()


def installed_release(engine):
    marker = engine / RELEASE_FILE if engine else None
    if marker and marker.is_file():
        match = re.fullmatch(r"release v([0-9]+[.][0-9]+[.][0-9]+)", marker.read_text(encoding="ascii", errors="replace").strip())
        if match:
            return tuple(map(int, match[1].split(".")))
    return ()


def newer_setup(home):
    bundled = release_name()
    return bool(bundled and installed_release(runtime_from_marker(home / "installed")) >
                tuple(map(int, bundled[1:].split("."))))


def installed_engine_is_current(engine):
    if engine is None:
        return False
    stamp = engine / ".botf-engine-sha256"
    return stamp.is_file() and stamp.read_text(encoding="ascii").strip() == engine_package_digest()


def runtime_matches(engine):
    if engine is None:
        return False
    with ZipFile(HERE / "engine.zip") as archive:
        for entry in archive.infolist():
            if entry.is_dir():
                continue
            relative = Path(*Path(entry.filename).parts[1:])
            path = engine / relative
            if not path.is_file() or path.stat().st_size != entry.file_size:
                return False
            with path.open("rb") as local, archive.open(entry) as bundled:
                if hashlib.file_digest(local, "sha256").digest() != hashlib.file_digest(bundled, "sha256").digest():
                    return False
    return True


# Waits between rename attempts: about 30 seconds in all for an antivirus scan,
# the search indexer or an Explorer window to let go of the folder.
RENAME_DELAYS = (1, 2, 4, 8, 15)
_sleep = time.sleep


def _transient_lock(error):
    return isinstance(error, PermissionError) or getattr(error, "winerror", None) in (5, 32)


def rename_with_retry(source, target):
    for delay in (*RENAME_DELAYS, None):
        try:
            return source.rename(target)
        except OSError as error:
            if delay is None or not _transient_lock(error):
                raise
            acquire.check_cancelled()
            _sleep(delay)


def replace_setup(source, target, backup=None):
    replacing = backup is not None and target.exists()
    if replacing:
        rename_with_retry(target, backup)
    try:
        rename_with_retry(source, target)
    except OSError:
        if replacing:
            rename_with_retry(backup, target)
        raise
    return backup if replacing else None


@contextmanager
def setup_lock(home):
    import msvcrt
    try:
        home.mkdir(parents=True, exist_ok=True)
        handle = (home / ".setup.lock").open("a+b")
    except PermissionError as error:
        raise ValueError(f"{FOLDER_NOT_WRITABLE}\n{home}: {error.strerror or error}") from error
    with handle:
        try:
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as error:
            raise SetupLocked(SETUP_LOCKED) from error
        yield


def volume_filesystem(path):
    """The file system name of the drive holding path, such as NTFS or FAT32; "" if unknown."""
    if os.name != "nt":
        return ""
    root = Path(path).anchor
    if not root:
        return ""
    if not root.endswith("\\"):
        root += "\\"
    name = ctypes.create_unicode_buffer(64)
    try:
        ok = ctypes.windll.kernel32.GetVolumeInformationW(
            ctypes.c_wchar_p(root), None, 0, None, None, None, name, len(name))
    except (AttributeError, OSError):
        return ""
    return name.value if ok else ""


def check_setup_folder(home):
    """A setup folder setup can write to, on a drive that can hold the archives."""
    try:
        home.mkdir(parents=True, exist_ok=True)
        probe = home / f".write-test-{os.getpid()}"
        probe.write_bytes(b"")
        probe.unlink()
    except PermissionError as error:
        raise ValueError(f"{FOLDER_NOT_WRITABLE}\n{home}: {error.strerror or error}") from error
    if volume_filesystem(home).upper() in ("FAT", "FAT32"):
        raise ValueError(FAT_DRIVE)


def preserve_runtime_data(old, engine):
    if old is None:
        return
    for name in ("saves", "enhanced_textures", "logs", "reports"):
        if (old / name).is_dir():
            shutil.copytree(old / name, engine / name, dirs_exist_ok=True)
    if (old / "reone_settings.ini").is_file():
        shutil.copy2(old / "reone_settings.ini", engine / "reone_settings.ini")
    # The co-op file check caches each game file's digest by its identity
    # (file id, size, time). An engine update leaves the game files as they
    # are, so the cache stays valid; without it the first Co-op after every
    # update re-reads the whole game. A repair rebuilds the game files, whose
    # new identities make the cache re-read them. A guest's character
    # (coop_guest_*.bin) and the rejoin record (coop_rejoin.json) are
    # beside engine.exe too.
    for path in old.iterdir():
        if path.is_file() and re.fullmatch(r"(?i)coop[-_].*\.(?:bin|json|cache)", path.name):
            shutil.copy2(path, engine / path.name)
    encoding = "mbcs" if os.name == "nt" else "utf-8"
    if (old / "reone.cfg").is_file():
        current = (engine / "reone.cfg").read_text(encoding=encoding)
        previous = (old / "reone.cfg").read_text(encoding=encoding)
        # game and k2merge belong to this setup. The HUD is the player's choice
        # (the launcher offers KotOR II owners its look), so it carries over.
        # The setting in effect is the last hud line above the first [Section];
        # v0.2.11 wrote one inside the last section, so that is the fallback.
        pattern = r"(?im)^[ \t]*hud[ \t]*=[ \t]*(k1|k2)[ \t]*$"
        top = re.split(r"(?m)^[ \t]*\[", previous, maxsplit=1)[0]
        huds = re.findall(pattern, top) or re.findall(pattern, previous)
        previous = re.sub(r"(?im)^[ \t]*(?:game|k2merge|hud)[ \t]*=.*\n?", "", previous)
        if previous and not previous.endswith("\n"):
            previous += "\n"
        if huds:
            # current holds only top-level settings, so the line goes there,
            # never after the player's sections.
            current = re.sub(r"(?im)^[ \t]*hud[ \t]*=.*\n?", "", current)
            if current and not current.endswith("\n"):
                current += "\n"
            current += f"hud={huds[-1].lower()}\n"
        (engine / "reone.cfg").write_text(current + previous, encoding=encoding)


def runtime_from_marker(installed):
    marker = installed / "verified-engine.txt"
    if marker.is_file():
        relative = Path(marker.read_text(encoding="utf-8").strip())
        engine = (installed / relative).resolve()
        if not engine.is_dir() and len(relative.parts) == 2 and RUNTIME_NAME.fullmatch(relative.parts[0]):
            # An update stopped after moving its runtime into place but before
            # recording the new path.
            engine = (installed / STABLE_RUNTIME / relative.parts[1]).resolve()
        if engine != installed and engine.is_relative_to(installed) and engine.is_dir():
            return engine
    return None


def _spare_runtime_name(installed):
    while True:
        name = f"runtime-{os.urandom(4).hex()}"
        if not (installed / name).exists():
            return name


def settle_runtime(installed, engine):
    """Move a freshly switched-to runtime to installed/runtime, keeping the
    folder it replaces under a runtime-xxxxxxxx name. Returns (engine, the
    replaced folder or None). If Windows will not move the folders, the engine
    keeps running from where it is and the next update tries again."""
    stable = installed / STABLE_RUNTIME
    current = engine.relative_to(installed).parts[0]
    if current == STABLE_RUNTIME or not RUNTIME_NAME.fullmatch(current):
        return engine, None
    if stable.exists() and not _plain_directory(stable):
        return engine, None
    try:
        if stable.exists() and running_engines(stable):
            return engine, None  # the game is running from it: move it next time
    except Exception:
        pass
    source = installed / current
    displaced = None
    try:
        if stable.exists():
            displaced = installed / _spare_runtime_name(installed)
            rename_with_retry(stable, displaced)
        try:
            rename_with_retry(source, stable)
        except OSError:
            if displaced is not None:
                rename_with_retry(displaced, stable)
            raise
    except OSError:
        return engine, None
    settled = stable / engine.relative_to(source)
    marker = installed / "verified-engine.tmp"
    try:
        marker.write_text(str(settled.relative_to(installed)), encoding="utf-8")
        marker.replace(installed / "verified-engine.txt")
    except OSError:
        marker.unlink(missing_ok=True)  # runtime_from_marker still finds the moved runtime
    return settled, displaced


def _plain_directory(path):
    """A real directory, not a symbolic link or junction."""
    try:
        info = path.lstat()
    except OSError:
        return False
    return stat.S_ISDIR(info.st_mode) and not getattr(info, "st_file_attributes", 0) & 0x400


def _remove_tree(path):
    if not path.is_absolute():
        raise ValueError(f"Refusing to remove a relative path: {path}")
    def retry_writable(function, name, _info):
        os.chmod(name, stat.S_IWRITE)
        function(name)
    target = path
    if os.name == "nt" and path.drive and not path.drive.startswith("\\"):
        target = "\\\\?\\" + str(path)
    # rmtree removes a junction itself without deleting the files it points to.
    shutil.rmtree(target, onerror=retry_writable)


def remove_work_files(path):
    """Delete setup's scratch files. Returns a note for the completion message when some remain."""
    try:
        if _plain_directory(path):
            _remove_tree(path)
    except OSError:
        return f"\nSome working files could not be removed: {path}"
    return ""


def saves_carried_forward(folder, engine):
    """Whether every save under folder also exists in the current engine's saves.

    Saves live beside engine.exe. Repairs and engine updates copy them into the
    new runtime, so a folder whose saves are all present there holds none the
    player would lose. Unreadable folders count as holding saves."""
    if engine is None or engine.is_relative_to(folder):
        return False
    current = engine / "saves"
    def fail(error):
        raise error
    try:
        for root, _, files in os.walk(folder, onerror=fail):
            parts = Path(root).relative_to(folder).parts
            outer = next((index for index, part in enumerate(parts) if part.casefold() == "saves"), None)
            if outer is None:
                continue
            relative = Path(*parts[outer + 1:])
            if any(not (current / relative / name).is_file() for name in files):
                return False
    except OSError:
        return False
    return True


def setup_verified(installed):
    """The current setup's engine when it passed verification and is ready to launch."""
    try:
        if (installed / "verification-failed.txt").exists():
            return None
        return ready_engine(installed, setup_game(installed))
    except (OSError, ValueError):
        return None


def installer_backups(home):
    """Previous setups that a repair moved aside, identified by name and installer markers."""
    try:
        entries = sorted(home.iterdir())
    except OSError:
        return []
    return [path for path in entries
            if BACKUP_NAME.fullmatch(path.name) and _plain_directory(path)
            and ((path / "verified-engine.txt").is_file() or (path / replay.STAGED_COPY_MARKER).is_file())]


def remove_backups(home, *, keep=None):
    """Delete previous-setup backups, only while the current setup is verified.

    Returns the removed paths and (path, reason) pairs for backups left in place."""
    installed = home / "installed"
    engine = setup_verified(installed)
    if engine is None:
        raise RuntimeError("Verify or repair the setup before removing backups.")
    game = setup_game(installed)
    removed, kept = [], []
    for backup in installer_backups(home):
        if backup == keep:
            continue
        if backup == installed or game.is_relative_to(backup) or engine.is_relative_to(backup):
            kept.append((backup, "the current setup uses it"))
        elif not saves_carried_forward(backup, engine):
            kept.append((backup, "it holds saves that are not in the current setup"))
        else:
            try:
                _remove_tree(backup)
            except OSError as error:
                kept.append((backup, f"it could not be removed ({error})"))
            else:
                removed.append(backup)
    return removed, kept


def backup_summary(removed, kept):
    lines = []
    if removed:
        lines.append(f"Removed {len(removed)} previous setup backup{'s' if len(removed) > 1 else ''}.")
    lines.extend(f"Kept {path} because {reason}." for path, reason in kept)
    return "\n".join(lines)


class RepairResult(str):
    """A completion message that names the backup a repair kept."""

    def __new__(cls, text, backup):
        result = super().__new__(cls, text)
        result.backup = backup
        return result


def finish_repair(home, backup, message):
    """Keep only the backup this repair made. The repair has already passed verification."""
    try:
        removed, kept = remove_backups(home, keep=backup)
        notes = backup_summary(removed, kept)
    except Exception as error:
        notes = f"Older backups were left in place: {error}"
    return RepairResult(f"{message}\n{notes}" if notes else message, backup)


def _runtime_marked(path):
    """A folder an installer extracted an engine into: its marker, an engine
    stamp, or (before engines were stamped) an engine beside its launcher."""
    try:
        if (path / RUNTIME_MARKER).is_file():
            return True
        for child in (path, *(child for child in path.iterdir() if child.is_dir())):
            if (child / ".botf-engine-sha256").is_file():
                return True
            if (child / "engine.exe").is_file() and (child / RUNTIME_LAUNCHER).is_file():
                return True
    except OSError:
        return False
    return False


def player_file(relative):
    """Where a file at relative (inside an old runtime folder) belongs in the
    current engine folder, or None when it is part of the engine, not the player's."""
    parts = relative.parts
    for index, part in enumerate(parts[:-1]):
        if part.casefold() in PLAYER_FOLDERS:
            return Path(*parts[index:])
    # Loose files sit beside engine.exe: in the runtime folder or the engine folder in it.
    if len(parts) <= 2 and PLAYER_FILE.fullmatch(parts[-1]):
        return Path(parts[-1])
    return None


def carry_runtime_data(folder, engine, archive):
    """Carry an old runtime's player files before it is removed.

    A save or other player file the current engine lacks is copied into it, so
    a game saved with the old engine (from a shortcut that still started it)
    shows up in the current one. The old engine's own logs, and a file the
    current engine has with other contents (reone.cfg, a save slot both
    engines wrote), are copied to archive instead, keeping the current
    engine's version in place; caches and generated textures the current
    engine has are not kept. Returns the number of files archived. Raises
    OSError when a file cannot be read or copied, so the folder is not removed."""
    if engine.is_relative_to(folder) or folder.is_relative_to(engine):
        raise ValueError(f"{folder} holds the current engine.")
    def fail(error):
        raise error
    archived = 0
    for root, _, files in os.walk(folder, onerror=fail):
        for name in files:
            source = Path(root) / name
            relative = source.relative_to(folder)
            belongs = player_file(relative)
            if belongs is None:
                continue
            target = engine / belongs
            # An old engine's own log is never the current one's: it is only kept aside.
            loose_log = len(belongs.parts) == 1 and belongs.suffix.casefold() == ".log"
            if not target.exists() and not loose_log:
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, target)
                continue
            if target.exists() and (REBUILT_PLAYER_FILE.fullmatch(belongs.as_posix())
                                    or filecmp.cmp(source, target, shallow=True)):
                continue
            kept = archive / relative
            kept.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, kept)
            archived += 1
    return archived


def retire_runtimes(installed, engine, game):
    """Remove the engine runtimes an installer made, other than the current one,
    after carrying their player files into the current engine (carry_runtime_data).

    Shortcuts and the setup folder's launcher start the current runtime, so an
    older one is never started again; a folder Windows will not let go of is
    kept and tried again after the next update. Returns (removed paths,
    (path, reason) pairs for runtimes kept, folders holding archived player files)."""
    removed, kept, archives = [], [], []
    if engine is None or not engine.is_relative_to(installed):
        return removed, kept, archives
    try:
        entries = sorted(installed.iterdir())
    except OSError:
        return removed, kept, archives
    stamp = time.strftime("%Y%m%d-%H%M%S")
    try:
        programs = running_programs()
    except (OSError, AttributeError):
        programs = None
    for path in entries:
        if (not RUNTIME_NAME.fullmatch(path.name) or not _plain_directory(path)
                or engine.is_relative_to(path) or game.is_relative_to(path) or not _runtime_marked(path)):
            continue
        # The game may have been started from an older runtime while setup
        # verified (minutes after setup checked it was closed). Removing files
        # from under it would break it, and its new saves would land in a
        # folder nothing starts any more. Keep it; the next setup carries
        # its saves forward and retires it.
        if programs is None or running_engines(path, programs):
            kept.append((path, "the game was running from it" if programs is not None
                         else "Windows did not say whether the game is running from it"))
            continue
        archive = installed / RETIRED_DATA / f"{path.name}-{stamp}"
        try:
            if carry_runtime_data(path, engine, archive):
                archives.append(archive)
        except (OSError, ValueError) as error:
            kept.append((path, f"its saves and settings could not be copied ({error})"))
            continue
        try:
            _remove_tree(path)
        except OSError as error:
            kept.append((path, f"Windows would not let it be removed ({error.strerror or error})"))
            continue
        removed.append(path)
    return removed, kept, archives


def update_runtime(installed, game):
    """Extract the bundled engine beside the current runtime and switch to it."""
    previous = runtime_from_marker(installed)
    extract_root = Path(tempfile.mkdtemp(prefix="runtime-", dir=installed))
    replacement = extract_root.with_suffix(".txt")
    try:
        # Mark the folder first so a later update can prune it if this one is interrupted.
        (extract_root / RUNTIME_MARKER).write_text("Bonds of the Force engine runtime\n", encoding="ascii")
        engine = extract_engine(extract_root, game)
        preserve_runtime_data(previous, engine)
        replacement.write_text(str(engine.relative_to(installed)), encoding="utf-8")
        replacement.replace(installed / "verified-engine.txt")
    except BaseException:
        replacement.unlink(missing_ok=True)
        current = runtime_from_marker(installed)
        if current is None or not current.is_relative_to(extract_root):
            try:
                _remove_tree(extract_root)
            except OSError:
                pass
        raise
    # The runtime this replaces is retired by finish_setup once the update is done.
    engine, _ = settle_runtime(installed, engine)
    return engine


def stack_digest():
    """Identifies the mod stack this kit builds: a verified stage from another
    stack is never published."""
    digest = hashlib.sha256()
    for path in (HERE / "mod-stack-manifest.json", replay.HERE / "replay-recipe.json"):
        try:
            digest.update(path.read_bytes())
        except OSError:
            digest.update(b"missing")
    return digest.hexdigest()


def mark_verified_stage(stage, mode):
    """mode is "full" (the stage is a whole setup) or "game" (only stage/game replaces installed/game)."""
    (stage / VERIFIED_STAGE_MARKER).write_text(f"{mode}\n{stack_digest()}\n", encoding="utf-8")


def verified_stage(home):
    """A stage from an earlier run that passed verification and can still be
    published, as (path, mode); None when there is none."""
    try:
        entries = sorted(home.iterdir())
    except OSError:
        return None
    installed = home / "installed"
    for path in entries:
        if not STAGE_NAME.fullmatch(path.name) or not _plain_directory(path):
            continue
        try:
            mode, digest = (path / VERIFIED_STAGE_MARKER).read_text(encoding="utf-8").split()[:2]
        except (OSError, ValueError):
            continue
        if digest != stack_digest() or not (path / "game" / "chitin.key").is_file():
            continue
        if mode == "full" and runtime_from_marker(path) is not None:
            return path, mode
        if (mode == "game" and not (installed / "external-game.txt").exists()
                and runtime_from_marker(installed) is not None):
            return path, mode
    return None


def stale_work(home):
    """Working folders an interrupted setup left in the setup folder. Never
    backups, the installed setup or a verified stage waiting to be published."""
    try:
        entries = sorted(home.iterdir())
    except OSError:
        return []
    keep = verified_stage(home)
    found = []
    for path in entries:
        if not STALE_WORK.fullmatch(path.name) or not _plain_directory(path):
            continue
        if keep is not None and path == keep[0]:
            continue
        if path.name.startswith("x"):
            # The extraction scratch folder holds only its "mods" folder.
            try:
                if any(child.name != "mods" for child in path.iterdir()):
                    continue
            except OSError:
                continue
        found.append(path)
    return found


def clean_stale_work(home):
    """Remove an interrupted setup's working folders. Call while holding setup_lock.
    Returns the bytes reclaimed."""
    reclaimed = 0
    for path in stale_work(home):
        size = _tree_size(path)
        try:
            _remove_tree(path)
        except OSError:
            continue
        reclaimed += size
    return reclaimed


def reclaimed_message(reclaimed):
    if not reclaimed:
        return ""
    return f"Removed working files left by an interrupted setup ({reclaimed / 1024**3:.1f} GiB reclaimed)."


def cleared_archives(catalog):
    """The archives the kit bundles: those permissions.json clears, as build.ps1 selects them."""
    permissions = json.loads((HERE / "permissions.json").read_text(encoding="utf-8"))
    inputs = {entry["filename"] for entry in catalog}
    return sorted(entry["filename"] for entry in permissions.get("archives", [])
                  if entry.get("status") == "cleared" and entry.get("filename") in inputs)


LAUNCHER_FILES = ("BotFLauncher.exe", "launcher.ps1", "common.ps1", "detect.ps1", "PlayerInstance.cs", "orbital-dock.jpg")


def kit_inventory(folder):
    """On Windows the directory listing already includes type and size.
    Opening each file separately can block on first-access security scans.
    Do not follow file symlinks when obtaining sizes.
    """
    try:
        with os.scandir(folder) as entries:
            return {entry.name for entry in entries if entry.is_file(follow_symlinks=False)
                    and entry.stat(follow_symlinks=False).st_size}
    except FileNotFoundError:
        return set()


def kit_problems(catalog, *, inventory_only=False):
    """Keep content checks off the startup path. Setup always runs the full check."""
    problems = []
    files = kit_inventory(HERE)
    launcher = kit_inventory(HERE / "launcher")
    for name in ("engine.zip", "ENGINE-SHA256.txt", "verify-mod-stack.py",
                 "mod-stack-manifest.json", "permissions.json"):
        if name not in files:
            problems.append(name)
    problems.extend(f"launcher/{name}" for name in LAUNCHER_FILES if name not in launcher)
    if inventory_only:
        return problems
    if "engine.zip" in files and "ENGINE-SHA256.txt" in files:
        try:
            with (HERE / "engine.zip").open("rb") as stream:
                if hashlib.file_digest(stream, "sha256").hexdigest() != engine_package_digest():
                    problems.append("engine.zip (does not match ENGINE-SHA256.txt)")
        except (OSError, IndexError):
            problems.append("engine.zip or ENGINE-SHA256.txt")
    if "permissions.json" in files:
        try:
            expected = cleared_archives(catalog)
        except (OSError, ValueError, KeyError, AttributeError):
            problems.append("permissions.json")
        else:
            bundled = kit_inventory(HERE / "bundled-archives")
            problems.extend(f"bundled-archives/{name}" for name in expected if name not in bundled)
    return problems


def checked_kit_problems(catalog, *, inventory_only=False):
    if not (getattr(sys, "frozen", False) or os.environ.get("BOTF_CHECK_KIT") == "1"):
        return []
    return kit_problems(catalog, inventory_only=inventory_only)


def verify_kit(catalog, progress):
    progress("Checking the installer package")
    startup_note("package verification started")
    problems = checked_kit_problems(catalog)
    if problems:
        raise ValueError(kit_message(problems))
    startup_note("package verification complete")


def kit_message(problems):
    shown = "\n".join(problems[:5]) + (f"\n...and {len(problems) - 5} more" if len(problems) > 5 else "")
    return f"{KIT_MISSING}\n\nMissing or damaged:\n{shown}"


def expected_verify_size():
    """(files, bytes) the verifier checks, from the recorded manifest; 0 for what is unknown."""
    try:
        manifest = json.loads((HERE / "mod-stack-manifest.json").read_text(encoding="utf-8"))
        receipt = next(receipt for receipt in manifest["receipts"] if receipt["role"] == "source")
    except (OSError, ValueError, KeyError, StopIteration, TypeError):
        return 0, 0
    def number(key):
        try:
            return max(0, int(receipt.get(key) or 0))
        except (TypeError, ValueError):
            return 0
    return number("files"), number("bytes")


# Windows job objects: a worker in a kill-on-close job dies with the installer.
JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x2000
JOB_OBJECT_EXTENDED_LIMIT_INFORMATION = 9


def create_kill_on_close_job():
    """A new job whose processes are killed when its last handle closes; None if unavailable."""
    if os.name != "nt":
        return None
    from ctypes import wintypes

    class IoCounters(ctypes.Structure):
        _fields_ = [(name, ctypes.c_ulonglong) for name in (
            "ReadOperationCount", "WriteOperationCount", "OtherOperationCount",
            "ReadTransferCount", "WriteTransferCount", "OtherTransferCount")]

    class BasicLimits(ctypes.Structure):
        _fields_ = [("PerProcessUserTimeLimit", ctypes.c_int64), ("PerJobUserTimeLimit", ctypes.c_int64),
                    ("LimitFlags", wintypes.DWORD), ("MinimumWorkingSetSize", ctypes.c_size_t),
                    ("MaximumWorkingSetSize", ctypes.c_size_t), ("ActiveProcessLimit", wintypes.DWORD),
                    ("Affinity", ctypes.c_size_t), ("PriorityClass", wintypes.DWORD),
                    ("SchedulingClass", wintypes.DWORD)]

    class ExtendedLimits(ctypes.Structure):
        _fields_ = [("BasicLimitInformation", BasicLimits), ("IoInfo", IoCounters),
                    ("ProcessMemoryLimit", ctypes.c_size_t), ("JobMemoryLimit", ctypes.c_size_t),
                    ("PeakProcessMemoryUsed", ctypes.c_size_t), ("PeakJobMemoryUsed", ctypes.c_size_t)]

    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.CreateJobObjectW.restype = wintypes.HANDLE
    kernel32.CreateJobObjectW.argtypes = (ctypes.c_void_p, wintypes.LPCWSTR)
    kernel32.SetInformationJobObject.argtypes = (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD)
    kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
    job = kernel32.CreateJobObjectW(None, None)
    if not job:
        return None
    limits = ExtendedLimits()
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not kernel32.SetInformationJobObject(job, JOB_OBJECT_EXTENDED_LIMIT_INFORMATION,
                                            ctypes.byref(limits), ctypes.sizeof(limits)):
        kernel32.CloseHandle(job)
        return None
    return job


def assign_to_job(job, process):
    """Put a started process in job; False if Windows refused."""
    if not job or os.name != "nt":
        return False
    from ctypes import wintypes
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.AssignProcessToJobObject.argtypes = (wintypes.HANDLE, wintypes.HANDLE)
    return bool(kernel32.AssignProcessToJobObject(job, int(process._handle)))


def close_job(job):
    if job and os.name == "nt":
        from ctypes import wintypes
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
        kernel32.CloseHandle(job)


# One job for the installer's lifetime: its handle closes, killing the
# workers, when the installer exits for any reason.
_worker_job = None


def contain_worker(process):
    global _worker_job
    try:
        if _worker_job is None:
            _worker_job = create_kill_on_close_job()
        return assign_to_job(_worker_job, process)
    except (OSError, AttributeError, ValueError):
        return False


def running_programs():
    """Full paths of the programs running now that this user can query."""
    if os.name != "nt":
        return []
    from ctypes import wintypes
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.OpenProcess.restype = wintypes.HANDLE
    kernel32.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
    kernel32.QueryFullProcessImageNameW.argtypes = (wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
                                                    ctypes.POINTER(wintypes.DWORD))
    kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
    count = 4096
    while True:
        pids = (wintypes.DWORD * count)()
        used = wintypes.DWORD()
        if not kernel32.K32EnumProcesses(pids, ctypes.sizeof(pids), ctypes.byref(used)):
            return []
        if used.value < ctypes.sizeof(pids):
            break
        count *= 2
    programs = []
    for pid in pids[:used.value // ctypes.sizeof(wintypes.DWORD)]:
        handle = kernel32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            continue
        try:
            buffer = ctypes.create_unicode_buffer(32768)
            size = wintypes.DWORD(len(buffer))
            if kernel32.QueryFullProcessImageNameW(handle, 0, buffer, ctypes.byref(size)):
                programs.append(buffer.value)
        finally:
            kernel32.CloseHandle(handle)
    return programs


def running_engines(home, programs=None):
    """engine.exe processes running from this setup folder."""
    root = os.path.normcase(os.path.abspath(home)).rstrip("\\/") + os.sep
    try:
        programs = running_programs() if programs is None else programs
    except (OSError, AttributeError):
        return []
    return [path for path in programs
            if os.path.basename(path).lower() == "engine.exe"
            and os.path.normcase(os.path.abspath(path)).startswith(root)]


def _run_hidden(command, timeout=60, **options):
    return subprocess.run(command, capture_output=True, timeout=timeout,
                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), **options)


LAUNCHER_SCRIPT = r"""@echo off
rem Bonds of the Force: starts co-op with the engine this setup last verified.
rem The installer rewrites this file on every install and update, and its
rem shortcuts run it, so they keep working when an update moves the engine.
setlocal
set "BOTF_INSTALLED=%~dp0installed\"
set "BOTF_ENGINE="
if exist "%BOTF_INSTALLED%verified-engine.txt" set /p BOTF_ENGINE=<"%BOTF_INSTALLED%verified-engine.txt"
if defined BOTF_ENGINE if exist "%BOTF_INSTALLED%%BOTF_ENGINE%\Play KotOR Co-op.cmd" goto launch
set "BOTF_ENGINE=runtime\engine"
if exist "%BOTF_INSTALLED%%BOTF_ENGINE%\Play KotOR Co-op.cmd" goto launch
rem The shortcut starts this window minimized: show the problem in a new window.
start "Bonds of the Force" cmd /c "echo No verified Bonds of the Force engine was found in this setup folder.& echo Open the Bonds of the Force installer and select Verify existing setup in Settings and support.& echo.& pause"
exit /b 1
:launch
cd /d "%BOTF_INSTALLED%%BOTF_ENGINE%"
if exist "%~dp0launcher-ui\BotFLauncher.exe" (
    "%~dp0launcher-ui\BotFLauncher.exe" "%CD%" Home
    exit /b
)
call "%BOTF_INSTALLED%%BOTF_ENGINE%\Play KotOR Co-op.cmd"
"""


def write_launcher(home):
    """Write the setup folder's launcher (LAUNCHER_SCRIPT) and return its path."""
    # Keep the shortcut usable after the installer kit is moved or deleted.
    # Publish the entry script last, after its dependencies are in place.
    source = HERE / "launcher"
    if source.is_dir():
        ui = home / "launcher-ui"
        ui.mkdir(exist_ok=True)
        for name in (*LAUNCHER_FILES[1:], LAUNCHER_FILES[0]):
            target = ui / name
            if target.is_file() and filecmp.cmp(source / name, target, shallow=False):
                continue
            temporary = ui / (name + ".tmp")
            try:
                shutil.copyfile(source / name, temporary)
                temporary.replace(target)
            finally:
                temporary.unlink(missing_ok=True)
    launcher = home / LAUNCHER_NAME
    script = LAUNCHER_SCRIPT.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii")
    if not launcher.is_file() or launcher.read_bytes() != script:
        temporary = launcher.with_name(launcher.name + ".tmp")
        try:
            temporary.write_bytes(script)
            temporary.replace(launcher)
        finally:
            temporary.unlink(missing_ok=True)
    return launcher


SHORTCUT_SCRIPT = r"""
$ErrorActionPreference = 'Stop'
$shell = New-Object -ComObject WScript.Shell
$folders = @(if ($env:BOTF_SHORTCUT_FOLDERS) { $env:BOTF_SHORTCUT_FOLDERS -split ';' } else {
    [Environment]::GetFolderPath('Desktop'), [Environment]::GetFolderPath('Programs') })
function Set-Launcher($link) {
    $link.TargetPath = $env:BOTF_TARGET
    $link.Arguments = ''
    $link.WorkingDirectory = $env:BOTF_DIRECTORY
    $link.WindowStyle = 7
    if ($env:BOTF_ICON) { $link.IconLocation = $env:BOTF_ICON }
    $link.Save()
}
foreach ($folder in $folders) {
    if (-not $folder) { continue }
    $link = $shell.CreateShortcut((Join-Path $folder ($env:BOTF_NAME + '.lnk')))
    $link.Description = 'Play KotOR co-op with Bonds of the Force'
    Set-Launcher $link
}
# A shortcut to a runtime's own launcher starts that runtime's engine even
# after an update has replaced it: point it at the setup folder's launcher.
$installed = $env:BOTF_INSTALLED.TrimEnd('\') + '\'
foreach ($folder in $folders) {
    if (-not $folder) { continue }
    foreach ($file in @(Get-ChildItem -LiteralPath $folder -Filter '*.lnk' -Recurse -Depth 1 -ErrorAction SilentlyContinue)) {
        try {
            $link = $shell.CreateShortcut($file.FullName)
            $target = [string]$link.TargetPath
            if (-not $target -or (Split-Path -Leaf $target) -ne $env:BOTF_RUNTIME_LAUNCHER) { continue }
            if (-not $target.StartsWith($installed, [StringComparison]::OrdinalIgnoreCase)) { continue }
            # Beside the new shortcut, an older one under another name is a
            # duplicate: remove it. Anywhere else, point it at the launcher.
            if ($file.DirectoryName -eq $folder.TrimEnd('\') -and $file.BaseName -ne $env:BOTF_NAME) {
                Remove-Item -LiteralPath $file.FullName -Force
                [Console]::Out.WriteLine('removed ' + $file.FullName)
                continue
            }
            Set-Launcher $link
            [Console]::Out.WriteLine('repointed ' + $file.FullName)
        } catch {}
    }
}
"""


def shortcuts_enabled():
    """The packaged installer makes shortcuts; a run from source only with BOTF_SHORTCUTS=1."""
    return os.name == "nt" and (getattr(sys, "frozen", False) or os.environ.get("BOTF_SHORTCUTS") == "1")


def create_shortcuts(home, engine):
    """Create or rewrite the Desktop and Start Menu shortcuts to the setup
    folder's launcher, and repoint older shortcuts there that start a runtime's
    own launcher in this setup. Returns the repointed shortcuts' paths, or None
    when Windows did not make the shortcuts. Never raises."""
    try:
        if engine is None or not shortcuts_enabled():
            return None
        target = home / LAUNCHER_NAME
        if not target.is_file():
            return None
        icon = engine / "engine.exe"
        environment = dict(os.environ, BOTF_NAME=SHORTCUT_NAME, BOTF_TARGET=str(target),
                           BOTF_DIRECTORY=str(home), BOTF_INSTALLED=str(home / "installed"),
                           BOTF_RUNTIME_LAUNCHER=RUNTIME_LAUNCHER,
                           BOTF_ICON=f"{icon},0" if icon.is_file() else "")
        powershell = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32" / "WindowsPowerShell" / "v1.0" / "powershell.exe"
        result = _run_hidden([str(powershell), "-NoProfile", "-NonInteractive",
                              "-Command", SHORTCUT_SCRIPT], env=environment)
        if result.returncode != 0:
            return None
        output = (result.stdout or b"").decode("utf-8", errors="replace")
        # Older shortcuts repointed, or removed as duplicates of the new one.
        return [line.split(" ", 1)[1].strip() for line in output.splitlines()
                if line.startswith(("repointed ", "removed "))]
    except Exception:
        return None


COOP_PREWARM_SECONDS = 30 * 60
SEM_FAILCRITICALERRORS = 0x0001
SEM_NOOPENFILEERRORBOX = 0x8000


def set_error_mode(mode):
    """Set this process's Windows error mode; returns the previous one (0 elsewhere)."""
    try:
        return ctypes.windll.kernel32.SetErrorMode(mode) if os.name == "nt" else 0
    except (OSError, AttributeError):
        return 0


def prewarm_coop(engine, game, progress=None):
    """Have the engine record the co-op file check's digests now, so the
    player's first Co-op does not read the whole game first. Optional: any
    failure leaves Co-op to do it later. Returns True when the cache is ready."""
    try:
        executable = engine / "engine.exe" if engine is not None else None
        if executable is None or not executable.is_file() or not (game / "chitin.key").is_file():
            return False
        # Only the engine this installer carries knows the flag; an older one
        # would start the game instead.
        if (engine / ".botf-engine-sha256").read_text(encoding="ascii").strip() != engine_package_digest():
            return False
        if progress:
            progress("Preparing the co-op file check, so Co-op starts quickly. "
                     "This reads the game once more and can take a few minutes.")
        # The engine inherits this error mode: a Windows error box (a missing
        # DLL, say) would wait, unseen, for someone to close it.
        previous_mode = set_error_mode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX)
        try:
            process = subprocess.Popen([str(executable), "--coop-prewarm", str(game)], cwd=engine,
                                       stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        finally:
            set_error_mode(previous_mode)
    except (OSError, ValueError, IndexError):
        return False
    contain_worker(process)
    deadline = time.monotonic() + COOP_PREWARM_SECONDS
    try:
        while True:
            try:
                return process.wait(timeout=1) == 0
            except subprocess.TimeoutExpired:
                if time.monotonic() > deadline:
                    return False
                acquire.check_cancelled()  # a cancel stops setup here: no launch after it
    finally:
        if process.poll() is None:
            process.kill()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                pass


def append_log(log, text):
    """Add a timestamped line to a setup log; a log that cannot be written is skipped."""
    if log is None:
        return
    try:
        with Path(log).open("a", encoding="utf-8") as stream:
            for line in str(text).splitlines() or [""]:
                print(f"{time.strftime('%Y-%m-%d %H:%M:%S')} {line}", file=stream)
    except OSError:
        pass


def finish_setup(home, engine, game, log=None):
    """The last steps after a verified install, repair or update: write the
    setup folder's launcher, point the shortcuts at it, then retire the older
    engine runtimes. Retiring comes last, so no launcher or shortcut is left
    pointing at a removed folder. Each step is written to log. Returns notes
    for the completion message; never fails a setup that has already passed
    verification."""
    installed = home / "installed"
    notes = []
    if engine is None:
        return ""
    append_log(log, f"Current engine: {engine}")
    remember_home(home)
    try:
        launcher = write_launcher(home)
        append_log(log, f"Wrote the setup folder's launcher {launcher}")
    except OSError as error:
        append_log(log, f"Could not write the setup folder's launcher: {error}")
        append_log(log, "Older engine runtimes were left in place, as older shortcuts may still start them")
        return "\n" + "\n".join(notes) if notes else ""
    repointed = create_shortcuts(home, engine)
    if repointed is None:
        append_log(log, "Shortcuts were not created or updated")
    else:
        append_log(log, f'The "{SHORTCUT_NAME}" shortcuts on the Desktop and in the Start menu run {launcher}')
        for path in repointed:
            if Path(path).exists():
                append_log(log, f"Repointed the older shortcut {path} to {launcher}")
            else:
                append_log(log, f"Removed the older shortcut {path}: the new one beside it starts co-op")
        notes.append(f'A "{SHORTCUT_NAME}" shortcut is on your Desktop and in the Start menu.')
        if repointed:
            notes.append(f"Updated {len(repointed)} older shortcut{'s' if len(repointed) > 1 else ''} "
                         "to start the current engine.")
    if repointed is None and shortcuts_enabled():
        # Older shortcuts may still start an older runtime: keep them all
        # until a later setup has repointed the shortcuts.
        append_log(log, "Older engine runtimes were left in place until the shortcuts can be updated")
        return "\n" + "\n".join(notes) if notes else ""
    try:
        removed, kept, archives = retire_runtimes(installed, engine, game)
    except Exception as error:
        removed, kept, archives = [], [], []
        append_log(log, f"Older engine runtimes were left in place: {error}")
    for path in removed:
        append_log(log, f"Removed older engine runtime {path} after copying its saves and settings forward")
    for path, reason in kept:
        append_log(log, f"Kept older engine runtime {path} because {reason}")
        notes.append(f"Kept the older engine in {path} because {reason}.")
    for archive in archives:
        append_log(log, f"Player files from an older engine that differ from the current ones are in {archive}")
    if removed:
        notes.append(f"Removed {len(removed)} older engine folder{'s' if len(removed) > 1 else ''}; "
                     "saves made with older engines are in the current setup.")
    if archives:
        notes.append(f"Logs, settings and any save slot both engines wrote are kept in {installed / RETIRED_DATA}.")
    return "\n" + "\n".join(notes) if notes else ""


def update_log_path(home):
    """A new install log for an update or check of an existing setup. Named
    like the install logs, so Open log and the support bundle include it."""
    return home / f"install-work-update-{time.strftime('%Y%m%d-%H%M%S')}-{os.getpid()}.log"


def installer_version():
    if not getattr(sys, "frozen", False):
        return "source"
    try:
        from ctypes import wintypes
        version = ctypes.WinDLL("version")
        size = version.GetFileVersionInfoSizeW(sys.executable, None)
        data = ctypes.create_string_buffer(size)
        if not size or not version.GetFileVersionInfoW(sys.executable, 0, size, data):
            return "unknown"
        pointer, length = ctypes.c_void_p(), wintypes.UINT()
        if not version.VerQueryValueW(data, "\\", ctypes.byref(pointer), ctypes.byref(length)):
            return "unknown"
        info = ctypes.cast(pointer, ctypes.POINTER(ctypes.c_uint32 * 13)).contents
        high, low = info[2], info[3]
        return f"{high >> 16}.{high & 0xFFFF}.{low >> 16}.{low & 0xFFFF}"
    except (OSError, AttributeError, ValueError):
        return "unknown"


def desktop_folder():
    if os.name == "nt":
        try:
            buffer = ctypes.create_unicode_buffer(260)
            if ctypes.windll.shell32.SHGetFolderPathW(None, 0x10, None, 0, buffer) == 0 and buffer.value:
                return Path(buffer.value)
        except (OSError, AttributeError):
            pass
    return Path.home() / "Desktop"


def start_menu_folder():
    """The player's Start menu Programs folder, or None."""
    if os.name == "nt":
        try:
            buffer = ctypes.create_unicode_buffer(260)
            if ctypes.windll.shell32.SHGetFolderPathW(None, 0x02, None, 0, buffer) == 0 and buffer.value:
                return Path(buffer.value)
        except (OSError, AttributeError):
            pass
    return None


def support_bundle(home, game, destination):
    """Zip the setup's logs and a short system summary for a bug report. Returns the zip's path."""
    import platform
    def newest(pattern, count):
        try:
            found = [path for path in home.glob(pattern) if path.is_file()]
        except OSError:
            return []
        return sorted(found, key=lambda path: path.stat().st_mtime, reverse=True)[:count]
    files = [*newest("install-work-*.log", 10), *newest("verify-*.log", 3), *newest("download-errors.txt", 1)]
    try:
        free = f"{shutil.disk_usage(home if home.exists() else home.anchor).free / 1024**3:.1f} GiB"
    except (OSError, ValueError):
        free = "unknown"
    summary = "\n".join((
        f"Installer version: {installer_version()}",
        f"Windows: {platform.platform()} ({platform.version()})",
        f"Free space on the setup drive: {free}",
        f"Game folder: {game}",
        f"Setup folder: {home}",
        f"Setup folder file system: {volume_filesystem(home) or 'unknown'}",
        f"Created: {time.strftime('%Y-%m-%d %H:%M:%S')}",
        "Logs: " + (", ".join(path.name for path in files) or "none"),
    )) + "\n"
    destination.mkdir(parents=True, exist_ok=True)
    stem = f"BotF-support-{time.strftime('%Y-%m-%d')}"
    path = destination / f"{stem}.zip"
    number = 2
    while path.exists():
        path = destination / f"{stem}-{number}.zip"
        number += 1
    with ZipFile(path, "w", ZIP_DEFLATED) as archive:
        archive.writestr("system.txt", summary)
        for file in files:
            try:
                archive.write(file, f"logs/{file.name}")
            except OSError:
                pass
    return path


# Digests of game files from the last check that matched the recorded install,
# by each file's identity, so an update does not read 26 GB again.
VERIFY_CACHE = "verify-cache.tsv"


def verify_arguments(home, *, thorough=False):
    """The verifier's cache options for a check of a setup in home. A thorough
    check reads every file (and still refreshes the cache)."""
    return ("--cache", home / VERIFY_CACHE, *(("--full",) if thorough else ()))


def worker_verify(game, options=()):
    verifier = HERE / "verify-mod-stack.py"
    old = sys.argv
    try:
        sys.argv = [str(verifier), str(game), *options]
        try:
            runpy.run_path(str(verifier), run_name="__main__")
        except SystemExit as result:
            return int(result.code or 0)
    finally:
        sys.argv = old
    return 0


VERIFY_MISMATCH = "The game files do not match the recorded Bonds of the Force mod stack."
ERROR_PREFIX = "Install error: "


def worker(argv):
    """Run one setup step in this process, writing to the log. A failure writes
    an "Install error: <reason>" line that run_worker shows the player (the
    first such line; replay.main writes a specific one before the generic one here)."""
    log = Path(argv[0])
    with log.open("a", encoding="utf-8", buffering=1) as stream:
        sys.stdout = sys.stderr = stream
        try:
            if argv[1] == "verify":
                code = worker_verify(Path(argv[2]), argv[3:])
                if code == 1:
                    print(f"{ERROR_PREFIX}{VERIFY_MISMATCH}", flush=True)
                elif code:
                    print(f"{ERROR_PREFIX}The game files could not be checked; see the lines above.", flush=True)
                return code
            sys.argv = ["replay.py", *argv[2:]]
            # replay.main writes its own "Install error:" line when it fails.
            code = replay.main() or 0
            if code:
                print(f"{ERROR_PREFIX}Applying the recorded mods stopped (exit code {code}).", flush=True)
            return code
        except BaseException as error:
            import traceback
            traceback.print_exc()
            print(f"{ERROR_PREFIX}{type(error).__name__}: {error}", flush=True)
            return 1


def run_worker(log, *arguments, progress=None):
    acquire.check_cancelled()
    command = [sys.executable]
    if not getattr(sys, "frozen", False):
        command.append(__file__)
    command.extend(("--worker", str(log), *map(str, arguments)))
    log.touch(exist_ok=True)
    reason = last_line = ""
    with log.open(encoding="utf-8", errors="replace") as updates:
        updates.seek(0, 2)
        step = ""
        with subprocess.Popen(command, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)) as process:
            # The worker dies with the installer, even when the installer is killed.
            contain_worker(process)
            while True:
                try:
                    code = process.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    code = None
                if code is None and acquire.cancel_requested.get()():
                    if os.name == "nt":
                        taskkill = Path(os.environ["SystemRoot"]) / "System32" / "taskkill.exe"
                        subprocess.run([str(taskkill), "/PID", str(process.pid), "/T", "/F"],
                                       capture_output=True, timeout=10,
                                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
                    if process.poll() is None:
                        process.kill()
                    raise acquire.SetupCancelled()
                for line in updates:
                    text = line.strip()
                    if text.startswith(ERROR_PREFIX):
                        # The first reason is the specific one; a later line only restates it.
                        reason = reason or text[len(ERROR_PREFIX):]
                    elif text and not text.startswith("Traceback"):
                        last_line = text
                    if not progress:
                        continue
                    if line.startswith("["):
                        step = text
                        progress(step)
                    elif line.startswith("HoloPatcher: "):
                        progress(f"{step}\n{text}")
                    elif line.startswith("Checked "):
                        progress(text)
                if code is not None:
                    break
    if code:
        raise WorkerFailed(reason or last_line or f"The setup step stopped with exit code {code}.",
                           code=code, log=log)
    acquire.check_cancelled()


def check_setup_space(home, folder, catalog, missing, game=None):
    pending = {entry["filename"] for entry in missing}
    cached = sum((folder / entry["filename"]).stat().st_size
                 for entry in catalog if entry["filename"] not in pending)
    # Measured archive, extracted and installation sizes from the verified profile.
    downloads = max(0, 24_100_000_000 - cached) if pending else 0
    extraction = 32_200_000_000 if game is not None else 0
    game_copy = 0
    if game is not None:
        source_size = sum(file.stat().st_size for file in game.rglob("*") if file.is_file())
        game_copy = max(26_500_000_000, source_size)
    needed = downloads + extraction + game_copy
    if not needed:
        return "All archives are cached."
    needed += 3 * 1024**3
    home.mkdir(parents=True, exist_ok=True)
    free = shutil.disk_usage(home).free
    locations = (f"{downloads / 1024**3:.1f} GiB downloads, {extraction / 1024**3:.1f} GiB extraction, "
                 f"{game_copy / 1024**3:.1f} GiB game copy, plus 3 GiB for temporary files")
    if free < needed:
        raise ValueError(f"{home} has {free / 1024**3:.1f} GiB free. Setup estimates "
                         f"{needed / 1024**3:.1f} GiB ({locations}). Choose a larger setup drive in Settings and support.")
    return f"Setup drive has {free / 1024**3:.1f} GiB free. Estimated use: {locations}."


def legacy_texture_files(game):
    """(path, expected_sha256) for any of the twelve obsolete TPCs present in Override."""
    override = game / "Override"
    if not override.is_dir():
        return []
    try:
        entries = {entry.name.casefold(): entry for entry in override.iterdir() if entry.is_file()}
    except OSError:
        return []
    found = []
    for name, expected in LEGACY_TEXTURES.items():
        path = entries.get(name.casefold())
        if path is not None:
            found.append((path, expected))
    return found


def has_legacy_textures(game):
    return bool(legacy_texture_files(game))


def _move_file(source, destination):
    """Move a file, falling back to copy + unlink across volumes."""
    destination.parent.mkdir(parents=True, exist_ok=True)
    try:
        rename_with_retry(source, destination)
        return
    except OSError as error:
        if getattr(error, "winerror", None) != 17 and error.errno != errno.EXDEV:
            raise
    shutil.copy2(source, destination)
    try:
        try:
            source.unlink()
        except PermissionError:
            os.chmod(source, stat.S_IWRITE)
            source.unlink()
    except BaseException:
        destination.unlink(missing_ok=True)
        raise


def _commit_legacy_backup(home, staging):
    """Keep the moved legacy textures in home/legacy-textures-backup for one update."""
    target = home / LEGACY_TEXTURES_BACKUP
    try:
        if _plain_directory(target):
            _remove_tree(target)
        rename_with_retry(staging, target)
        return target
    except OSError:
        fallback = home / f"{LEGACY_TEXTURES_BACKUP}-{time.strftime('%Y%m%d-%H%M%S')}"
        try:
            rename_with_retry(staging, fallback)
            return fallback
        except OSError:
            return staging


def upgrade_legacy_textures(home, game, log, progress, *, thorough=False):
    """Move the twelve obsolete TPCs into a small backup folder and verify the game in place.

    Every present texture's SHA-256 is checked before any file moves. If verification fails or is
    cancelled, every moved texture is restored to Override so the game stays untouched."""
    installed = home / "installed"
    textures = legacy_texture_files(game)
    if not textures:
        progress("Checking existing game resources against the recorded baseline")
        run_worker(log, "verify", game, *verify_arguments(home, thorough=thorough), progress=progress)
        return None
    progress("Checking obsolete texture files before updating")
    for path, expected in textures:
        with path.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != expected:
                raise VerificationFailed(f"Custom texture differs from the recorded original: {path.name}")
    staging = Path(tempfile.mkdtemp(prefix=".legacy-tex-", dir=home))
    moved = []
    try:
        progress(f"Moving {len(textures)} obsolete texture file{'s' if len(textures) != 1 else ''} to a backup folder")
        for path, _ in textures:
            backed_up = staging / path.name
            _move_file(path, backed_up)
            moved.append((path, backed_up))
        progress("Checking existing game resources against the recorded baseline")
        run_worker(log, "verify", game, *verify_arguments(home, thorough=thorough), progress=progress)
    except BaseException as error:
        restore_errors = []
        for original, backed_up in reversed(moved):
            try:
                _move_file(backed_up, original)
            except OSError as restore_error:
                restore_errors.append(f"{original.name}: {restore_error}")
        if not restore_errors:
            remove_work_files(staging)
        if isinstance(error, (WorkerFailed, subprocess.CalledProcessError)):
            if installed.is_dir():
                (installed / "verification-failed.txt").write_text(str(log), encoding="utf-8")
            reason = f"\n{error}" if isinstance(error, WorkerFailed) else ""
            extra = (f"\nCould not restore all original textures (kept in {staging}): "
                     f"{'; '.join(restore_errors)}" if restore_errors else "")
            raise VerificationFailed(f"The existing setup failed verification.{reason}{extra}\n\n{REPAIR_HINT}"
                                     f"\n\nLog: {log}") from error
        raise
    return _commit_legacy_backup(home, staging)


def publish_stage(home, stage, mode, progress, *, resumed=False, log=None):
    """Move a stage that passed verification into place and return the completion message.

    mode "full": the stage becomes the setup (the current one, if any, is
    kept as a backup). mode "game": only the stage's game replaces the
    setup's game. If Windows will not let go of the folders, the stage is
    kept with a marker, so the next run publishes it without redoing the work.
    Its last steps (finish_setup) are written to log."""
    installed = home / "installed"
    extracted = stage.with_name(f"{stage.name}-mods")
    backup_path = home / f"backup-{stage.name}"
    acquire.check_cancelled()
    if resumed and mode == "full":
        # Saves made since this stage was built go with it.
        previous, engine = runtime_from_marker(installed), runtime_from_marker(stage)
        if previous is not None and engine is not None and (previous / "saves").is_dir():
            shutil.copytree(previous / "saves", engine / "saves", dirs_exist_ok=True)
    try:
        if mode == "game":
            backup = replace_setup(stage / "game", installed / "game", backup_path)
        else:
            backup = replace_setup(stage, installed, backup_path if installed.exists() else None)
    except OSError as error:
        try:
            mark_verified_stage(stage, mode)
        except OSError:
            pass
        remove_work_files(extracted)
        raise PublishPending(
            f"Setup passed verification, but Windows would not let it replace the files in {home} "
            f"({error.strerror or error}). Close the game and any Explorer windows showing that folder, "
            "then run setup again: the verified build is kept and will be used without redoing the work."
        ) from error
    (installed / VERIFIED_STAGE_MARKER).unlink(missing_ok=True)
    (installed / "verification-failed.txt").unlink(missing_ok=True)
    engine = runtime_from_marker(installed)
    append_log(log, f"Setup passed verification and is in place in {installed}")
    prewarm_coop(engine, setup_game(installed), progress)
    progress("Removing older engine folders and updating shortcuts")
    note = finish_setup(home, engine, setup_game(installed), log)
    if mode == "game":
        leftover = remove_work_files(stage) + remove_work_files(extracted)
        message = f"Repair passed verification. Previous game files saved in {backup}.{leftover}"
    else:
        leftover = remove_work_files(extracted)
        if not backup:
            return f"Installation passed verification. Co-op is ready to launch.{leftover}{note}"
        message = f"Repair passed verification. Previous setup saved in {backup}.{leftover}"
    progress("Removing older setup backups")
    return finish_repair(home, backup, message + note)


def startup_note(stage):
    """Best-effort timings without game paths, account details or launch arguments."""
    if not getattr(sys, "frozen", False):
        return
    try:
        log = LAST_SETUP_RECORD.with_name("startup.log")
        log.parent.mkdir(parents=True, exist_ok=True)
        if log.exists() and log.stat().st_size > 512000:
            log.replace(log.with_suffix(".previous.log"))
        append_log(log, f"pid={os.getpid()} +{time.monotonic()-STARTED:.2f}s {stage}")
    except OSError:
        pass


STARTED = time.monotonic()


class Installer:
    def __init__(self, root, instance=None):
        self.root = root
        self.instance = instance
        self.catalog = acquire.load_catalog(HERE / "archive-catalog.json")
        startup_note("catalog loaded")
        # An import identical to a bundled archive is that archive, not the one asked for.
        acquire.REFERENCE_DIRS = [HERE / "bundled-archives"]
        game = steam_game()
        startup_note("Steam discovery complete")
        self.home = tk.StringVar(value=str(default_home(game)))
        # The setup folder follows the chosen game until the player picks one.
        self.automatic_home = self.home.get()
        self.game = tk.StringVar(value=game)
        self.status = tk.StringVar()
        self.show_all = tk.BooleanVar()
        self.events = queue.Queue()
        self.busy = False
        self.closing = False
        self.cancel_event = threading.Event()
        self.ready_engine = None
        self.advanced_open = False
        self.failed_verification = None
        self.verification_failed = False
        self.current = None
        self.buttons = []
        try:
            self.kit_problems = checked_kit_problems(self.catalog, inventory_only=True)
        except Exception as error:
            self.kit_problems = [str(error)]
        startup_note("package inventory complete")
        # Tk's scaling is in pixels per point: 96 DPI is 4/3. Sizes below are at 96 DPI.
        try:
            self.scale = max(1.0, float(root.tk.call("tk", "scaling")) * 72 / 96)
        except (tk.TclError, ValueError):
            self.scale = 1.0

        root.title(f"{TITLE} {release_name()}" if release_name() else TITLE)
        root.minsize(*self.clamp_size(640, 360))
        root.configure(bg="#111b26")
        root.protocol("WM_DELETE_WINDOW", self.close)
        # The windowed build has no console, so report callback failures to the user.
        root.report_callback_exception = lambda kind, error, trace: messagebox.showerror(TITLE, str(error))
        self.create_layout()
        self.fit_window()
        self.refresh()
        root.after(120, self.poll)
        if not self.kit_problems:
            root.after(300, self.clean_on_start)

    def px(self, value):
        return round(value * self.scale)

    def clamp_size(self, width, height):
        """A size in 96-DPI pixels, scaled, that fits on the screen."""
        screen_width, screen_height = self.root.winfo_screenwidth(), self.root.winfo_screenheight()
        return (min(self.px(width), max(320, screen_width - 40)),
                min(self.px(height), max(240, screen_height - 80)))

    def create_layout(self):
        # Everything sits in a scrolling canvas, so every button stays reachable
        # on a small screen or at 125-150% display scaling.
        outer = tk.Frame(self.root, bg="#111b26")
        outer.pack(expand=True, fill="both")
        outer.rowconfigure(0, weight=1)
        outer.columnconfigure(0, weight=1)
        self.canvas = canvas = tk.Canvas(outer, bg="#111b26", highlightthickness=0, borderwidth=0)
        canvas.grid(row=0, column=0, sticky="nsew")
        self.yscroll = ttk.Scrollbar(outer, orient="vertical", command=canvas.yview)
        self.xscroll = ttk.Scrollbar(outer, orient="horizontal", command=canvas.xview)
        canvas.configure(yscrollcommand=self.yscroll.set, xscrollcommand=self.xscroll.set)
        shell = tk.Frame(canvas, bg="#111b26", padx=20, pady=20)
        self.shell = shell
        self.shell_window = canvas.create_window(0, 0, window=shell, anchor="nw")
        canvas.bind("<Configure>", lambda _: self.fit_canvas())
        self.root.bind_all("<MouseWheel>", self.scroll_wheel, add="+")
        style = ttk.Style(self.root)
        style.theme_use("clam")
        style.configure(".", background="#10151b", foreground="#edf1f4", fieldbackground="#202932")
        style.configure("TButton", padding=(10, 6))
        style.map("TButton", background=[("active", "#344251")])
        style.configure("Primary.TButton", background="#ff783e", foreground="#14100d", padding=(20, 8))
        style.map("Primary.TButton", background=[("disabled", "#67717a"), ("active", "#ff9567")])
        style.configure("Treeview", fieldbackground="#f4f6f8", background="#f4f6f8", foreground="#17212a")
        panel = ttk.Frame(shell, padding=12)
        panel.pack(expand=True, fill="both")
        panel.columnconfigure(0, weight=1)
        panel.rowconfigure(4, weight=1)
        image = HERE / "installer-art.png"
        if image.is_file():
            self.art = tk.PhotoImage(file=image)
            ttk.Label(panel, image=self.art).grid(row=0, sticky="w")
        self.game_row = self.path_row(panel, 1, "KotOR game folder", self.game)
        welcome = ttk.Frame(panel)
        welcome.grid(row=2, column=0, sticky="ew", pady=8)
        self.primary = self.button(welcome, "Set up co-op", self.continue_setup)
        self.primary.configure(style="Primary.TButton")
        self.join_row = ttk.Frame(welcome)
        ttk.Label(self.join_row, text="Join a friend - host IP or invite").grid(row=0, column=0, sticky="w")
        self.address = ttk.Entry(self.join_row, width=33)
        self.address.grid(row=1, column=0)
        self.address.bind("<Return>", lambda _: self.launch("Join"))
        join = ttk.Button(self.join_row, text="Join", command=lambda: self.launch("Join"))
        join.grid(row=1, column=1, padx=5)
        self.buttons.extend((self.address, join))
        footer = ttk.Frame(panel)
        footer.grid(row=6, sticky="ew", pady=(12, 0))
        self.advanced_button = ttk.Button(footer, text="Settings and support", command=self.toggle_advanced)
        self.advanced_button.pack(side="left")
        update = ttk.Button(footer, text="Check for updates", command=lambda: self.launch("Update"))
        update.pack(side="left", padx=6)
        self.buttons.append(update)
        for caption, url in (("GitHub", "https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF"),
                             ("stonefletcher.com", "https://stonefletcher.com")):
            ttk.Button(footer, text=caption, command=lambda link=url: webbrowser.open(link)).pack(side="right", padx=3)
        self.handoff = None
        self.cancel_button = ttk.Button(welcome, text="Cancel setup", command=self.cancel_setup)
        ttk.Label(panel, textvariable=self.status, wraplength=self.px(620), justify="left").grid(
            row=3, sticky="w", pady=(12, 10))
        self.create_progress_view(panel)

        self.advanced = ttk.Frame(panel)
        self.advanced.grid(row=5, column=0, sticky="nsew")
        self.advanced.columnconfigure(0, weight=1)
        self.advanced.rowconfigure(3, weight=1)
        self.game_settings = ttk.Button(self.advanced, text="Player, display and game modes",
                                        command=lambda: self.launch("Settings"))
        self.game_settings.grid(row=0, sticky="w")
        self.buttons.append(self.game_settings)
        self.path_row(self.advanced, 1, "Setup and game copy folder", self.home)
        download = ttk.Frame(self.advanced)
        download.grid(sticky="ew", pady=(0, 6))
        self.button(download, "Get available files", self.fetch)
        self.button(download, "Import download folder", self.import_folder)
        self.button(download, "Refresh list", self.refresh)
        all_files = ttk.Checkbutton(download, text="Show cached files", variable=self.show_all, command=self.refresh)
        all_files.pack(side="left", padx=(5, 0))
        self.buttons.append(all_files)

        listing = ttk.Frame(self.advanced)
        listing.grid(sticky="nsew")
        self.files = tk.Listbox(listing, exportselection=False, height=8, font=("Segoe UI", 10))
        self.files.pack(side="left", expand=True, fill="both")
        scrollbar = ttk.Scrollbar(listing, command=self.files.yview)
        scrollbar.pack(side="right", fill="y")
        self.files.configure(yscrollcommand=scrollbar.set)
        self.files.bind("<<ListboxSelect>>", self.select)
        self.detail = ttk.Label(self.advanced, text="Select an archive to see the exact download and the options BoTF applies.",
                                wraplength=self.px(620), justify="left")
        self.detail.grid(sticky="w", pady=6)
        actions = ttk.Frame(self.advanced)
        actions.grid(sticky="ew")
        self.button(actions, "Open source", self.open_source)
        self.button(actions, "Import selected file", self.import_one)
        self.button(actions, "Download guide", self.open_download_guide)
        self.button(actions, "Open log", self.open_log)
        self.button(actions, "Save support bundle", self.save_support_bundle)
        setup = ttk.Frame(self.advanced)
        setup.grid(sticky="ew", pady=(6, 0))
        self.install_button = self.button(setup, "Install and verify", self.install)
        self.button(setup, "Verify existing setup", lambda: self.verify_existing(thorough=True))
        self.button(setup, "Remove setup backups", self.remove_backup)
        self.advanced.grid_remove()
        self.primary.focus_set()

    def create_progress_view(self, panel):
        """Every mod with its status, the stage under way and the whole setup's
        progress. Shown once setup starts, and kept afterwards."""
        self.progress_model = None
        self.progress_frame = frame = ttk.Frame(panel)
        frame.grid(row=4, column=0, sticky="nsew", pady=(0, 8))
        frame.columnconfigure(0, weight=1)
        frame.rowconfigure(4, weight=1)
        self.overall_text = tk.StringVar()
        self.stage_text = tk.StringVar()
        self.summary_text = tk.StringVar()
        ttk.Label(frame, textvariable=self.overall_text, font=("Segoe UI", 10, "bold"),
                  wraplength=self.px(680), justify="left").grid(sticky="w")
        ttk.Style(self.root).configure("Treeview", rowheight=self.px(20))
        self.overall_bar = ttk.Progressbar(frame, mode="determinate", maximum=1000)
        self.overall_bar.grid(sticky="ew", pady=(2, 6))
        ttk.Label(frame, textvariable=self.stage_text).grid(sticky="w")
        self.stage_bar = ttk.Progressbar(frame, mode="determinate", maximum=1000)
        self.stage_bar.grid(sticky="ew", pady=(2, 6))
        self.table_frame = table = ttk.Frame(frame)
        table.grid(sticky="nsew")
        table.columnconfigure(0, weight=1)
        table.rowconfigure(0, weight=1)
        self.mod_table = ttk.Treeview(table, columns=("mod", "archive", "status"), show="headings", height=10)
        for column, title, width, stretch in (("mod", "Mod", 300, True), ("archive", "Archive", 260, True),
                                              ("status", "Status", 220, False)):
            self.mod_table.heading(column, text=title)
            self.mod_table.column(column, width=width, stretch=stretch)
        self.mod_table.grid(row=0, column=0, sticky="nsew")
        # The row being worked on (or that failed) stays in view when the
        # table is resized, as when an error opens Advanced below it.
        self.focus_row = None
        self.mod_table.bind("<Configure>", lambda _: self.focus_row and self.mod_table.exists(self.focus_row)
                            and self.mod_table.see(self.focus_row))
        scroll = ttk.Scrollbar(table, command=self.mod_table.yview)
        scroll.grid(row=0, column=1, sticky="ns")
        self.mod_table.configure(yscrollcommand=scroll.set)
        bold = ("Segoe UI", 9, "bold")
        self.mod_table.tag_configure(setup_progress.ACTIVE, background="#dbe9ff", font=bold)
        self.mod_table.tag_configure(setup_progress.DONE, foreground="#1d7a33")
        self.mod_table.tag_configure(setup_progress.FAILED, foreground="#b3261e", font=bold)
        self.mod_table.tag_configure(setup_progress.NEEDED, foreground="#a15c00")
        self.mod_table.tag_configure(setup_progress.WAITING, foreground="#555555")
        self.summary_label = ttk.Label(frame, textvariable=self.summary_text, foreground="#b7c6d4")
        self.summary_label.grid(sticky="w", pady=(4, 0))
        frame.grid_remove()

    def start_progress(self, *, verify_only=False):
        """A fresh view of the setup about to run, from the archives it has now.
        A check of an existing setup shows only the verification."""
        files, size = expected_verify_size()
        self.progress_model = setup_progress.SetupProgress(
            self.catalog, list(getattr(self, "missing", [])),
            verify_only=verify_only, verify_total=files, verify_bytes=size)
        self.mod_table.delete(*self.mod_table.get_children())
        for name in self.progress_model.order:
            self.mod_table.insert("", "end", iid=name, values=self.row_values(name),
                                  tags=(self.progress_model.rows[name].group,))
        for widget in (self.table_frame, self.summary_label):
            widget.grid_remove() if verify_only else widget.grid()
        self.progress_frame.grid()
        self.fit_window()
        self.show_progress()

    def row_values(self, name):
        row = self.progress_model.rows[name]
        status = f"{row.status}: {row.detail}" if row.status == "Failed" and row.detail else row.status
        return (row.label, row.filename, status)

    def track_progress(self, changed):
        if not self.progress_model:
            return
        for name in changed:
            self.mod_table.item(name, values=self.row_values(name), tags=(self.progress_model.rows[name].group,))
        rows = self.progress_model.rows
        failed = [name for name in self.progress_model.order
                  if name in changed and rows[name].group == setup_progress.FAILED]
        if failed or self.progress_model.active:
            self.focus_row = shown = (failed or self.progress_model.active)[0]
            self.mod_table.see(shown)
            if failed:
                self.mod_table.selection_set(shown)
        self.show_progress()

    def show_progress(self):
        model = self.progress_model
        overall = model.overall_fraction()
        self.overall_bar["value"] = round(overall * 1000)
        if model.stopped:
            self.overall_text.set(f"Setup stopped: {model.stopped}")
        elif model.finished:
            self.overall_text.set("Setup complete")
        else:
            self.overall_text.set(f"Overall progress: {overall:.0%}")
        self.stage_bar["value"] = round(model.stage_fraction() * 1000)
        self.stage_text.set(model.stage_text())
        groups = model.summary()
        parts = [(setup_progress.DONE, "done"), (setup_progress.ACTIVE, "in progress"),
                 (setup_progress.NEEDED, "need a download"), (setup_progress.FAILED, "failed")]
        counts = ", ".join(f"{groups[key]} {label}" for key, label in parts if groups.get(key))
        self.summary_text.set(f"{len(model.rows)} archives" + (f": {counts}" if counts else ""))

    def fit_window(self):
        height = 510 + (330 if self.progress_frame.winfo_manager() else 0) + (290 if self.advanced_open else 0)
        width = 960 if height > 510 else 800
        width, height = self.clamp_size(width, height)
        geometry = f"{width}x{height}"
        # Keep the window on screen when it grows.
        self.root.update_idletasks()
        x, y = self.root.winfo_x(), self.root.winfo_y()
        screen_width, screen_height = self.root.winfo_screenwidth(), self.root.winfo_screenheight()
        if x + width > screen_width or y + height > screen_height - 40:
            geometry += f"+{max(0, min(x, screen_width - width - 10))}+{max(0, min(y, screen_height - height - 60))}"
        self.root.geometry(geometry)
        self.root.after_idle(self.fit_canvas)

    def fit_canvas(self):
        """Size the scrolled content to the window, and show scroll bars only when it does not fit."""
        canvas, shell = self.canvas, self.shell
        shell.update_idletasks()
        need_width, need_height = shell.winfo_reqwidth(), shell.winfo_reqheight()
        have_width, have_height = canvas.winfo_width(), canvas.winfo_height()
        if have_width <= 1 or have_height <= 1:
            return
        for bar, need, have, place in ((self.yscroll, need_height, have_height, dict(row=0, column=1, sticky="ns")),
                                       (self.xscroll, need_width, have_width, dict(row=1, column=0, sticky="ew"))):
            # A little slack, so showing a bar cannot make it hide again.
            if need > have:
                if not bar.winfo_manager():
                    bar.grid(**place)
            elif need <= have - 24 and bar.winfo_manager():
                bar.grid_remove()
        width, height = max(need_width, have_width), max(need_height, have_height)
        canvas.itemconfigure(self.shell_window, width=width, height=height)
        canvas.configure(scrollregion=(0, 0, width, height))

    def scroll_wheel(self, event):
        widget = event.widget
        # Lists and tables scroll themselves.
        if isinstance(widget, str) or widget.winfo_class() in ("Treeview", "Listbox", "TCombobox"):
            return
        if self.yscroll.winfo_manager():
            self.canvas.yview_scroll(-1 if event.delta > 0 else 1, "units")

    def toggle_advanced(self, *, show=None):
        self.advanced_open = not self.advanced_open if show is None else show
        if self.advanced_open:
            if show is None:
                self.status.set("Checking cached downloads...")
                self.root.update_idletasks()
            self.refresh()
            self.advanced.grid()
            self.game_row.grid()
            self.advanced_button.configure(text="Close settings")
        else:
            self.advanced.grid_remove()
            if self.ready_engine:
                self.game_row.grid_remove()
            self.advanced_button.configure(text="Settings and support")
        self.fit_window()

    def continue_setup(self):
        self.refresh()
        if self.ready_engine:
            self.launch()
            return
        home, _ = self.paths()
        # A failed verification is fixed by a repair, and a verified build from
        # last time is published by install without redoing the work.
        if self.verification_failed or verified_stage(home):
            self.install(launch_after=True)
        elif (home / "installed").is_dir():
            self.verify_existing(launch_after=True)
        else:
            self.install(launch_after=True)

    def button(self, parent, title, command):
        button = ttk.Button(parent, text=title, command=command)
        button.pack(side="left", padx=(0, 5))
        self.buttons.append(button)
        return button

    def path_row(self, parent, row, title, value):
        frame = ttk.Frame(parent)
        frame.grid(row=row, column=0, sticky="ew", pady=4)
        frame.columnconfigure(0, weight=1)
        ttk.Label(frame, text=title).grid(row=0, column=0, sticky="w")
        entry = ttk.Entry(frame, textvariable=value)
        entry.grid(row=1, column=0, sticky="ew")
        self.buttons.append(entry)
        button = ttk.Button(frame, text="Browse", command=lambda: self.pick_folder(value, title=f"Choose the {title}"))
        button.grid(row=1, column=1, padx=(6, 0))
        self.buttons.append(button)
        return frame

    def pick_folder(self, value, *, title=None):
        options = {"title": title} if title else {}
        chosen = filedialog.askdirectory(initialdir=value.get() or None, **options)
        if chosen:
            value.set(chosen)
            if value is self.game:
                self.game_chosen(chosen)
            elif value is self.home:
                self.automatic_home = None
            self.refresh()

    def game_chosen(self, game):
        """A setup folder the player has not changed follows the game to its drive."""
        if self.automatic_home is not None and self.home.get() == self.automatic_home:
            self.automatic_home = str(default_home(game))
            self.home.set(self.automatic_home)

    def paths(self):
        home = Path(self.home.get()).expanduser()
        if not home.is_absolute():
            raise ValueError("Choose an absolute setup folder.")
        home = home.resolve()
        return home, home / "archives"

    def refresh(self, *, check_downloads=False):
        self.ready_engine = None
        try:
            home, archive_dir = self.paths()
            # The download list is hidden on the home screen. Hashing up to
            # 24 GB here used to block first paint, launching and updating.
            self.missing = (acquire.inspect_archives(self.catalog, archive_dir)
                            if self.advanced_open or check_downloads else [])
            installed = home / "installed"
            self.install_button.configure(text="Repair setup" if installed.is_dir() else "Install and verify")
            failed = self.failed_verification == home or (installed / "verification-failed.txt").is_file()
            self.verification_failed = failed
            self.ready_engine = None if failed else ready_engine(installed, setup_game(installed))
            upgrade = self.ready_engine is not None and (
                not installed_engine_is_current(self.ready_engine) or has_legacy_textures(setup_game(installed)))
            if upgrade:
                self.ready_engine = None
            self.files.delete(0, tk.END)
            self.current = None
            self.visible_files = self.catalog if self.advanced_open and self.show_all.get() else self.missing
            missing_names = {entry["filename"] for entry in self.missing}
            for entry in self.visible_files:
                name = entry["filename"]
                self.files.insert(tk.END, name if name in missing_names else f"[Cached] {name}")
            pending = verified_stage(home)
            if getattr(self, "kit_problems", None):
                status = KIT_MISSING
            elif failed:
                status = f"Verification found an issue. {REPAIR_HINT}"
            elif pending:
                status = ("A setup that passed verification is ready but could not be moved into place. "
                          "Close the game and any Explorer windows in the setup folder, then select Set up co-op.")
            elif upgrade:
                status = "A BoTF setup update is ready. Close co-op before updating."
            elif self.ready_engine:
                status = ""
            elif installed.is_dir():
                status = "Existing setup needs verification or repair."
            elif not self.game.get():
                status = ("Steam KotOR 1 (English) wasn't found. Select Set up co-op to choose "
                          "your KotOR 1 folder.")
            else:
                status = "Set up using your own KotOR 1 game. We’ll ask if any downloads need your help."
            if failed:
                primary = "Repair setup"
            elif pending:
                primary = "Set up co-op"
            elif upgrade:
                primary = "Update setup"
            elif self.ready_engine:
                primary = "Launch Game"
            else:
                primary = "Verify setup" if installed.is_dir() else "Set up co-op"
            if self.ready_engine:
                self.join_row.pack(side="left", padx=12)
                if self.advanced_open:
                    self.game_row.grid()
                else:
                    self.game_row.grid_remove()
                self.game_settings.grid()
            else:
                self.join_row.pack_forget()
                self.game_row.grid()
                self.game_settings.grid_remove()
            self.primary.configure(text=primary)
            self.status.set(status)
        except Exception as error:
            self.ready_engine = None
            self.join_row.pack_forget()
            self.game_settings.grid_remove()
            self.game_row.grid()
            self.primary.configure(text="Set up co-op")
            self.status.set(str(error))

    def select(self, _event=None):
        indices = self.files.curselection()
        self.current = self.visible_files[indices[0]] if indices else None
        if self.current:
            entry = self.current
            steps = "; ".join(entry["steps"])
            note = entry.get("note") or ""
            source = entry.get("source_url") or "no source page recorded"
            self.detail.configure(text=f"Download {acquire.wanted_download(entry)}\nFrom {source}\n"
                                       f"BoTF applies {steps}.\n{note}")

    def open_download_guide(self):
        os.startfile(HERE / "DOWNLOAD-GUIDE.txt")

    def open_source(self):
        if not self.current:
            return
        url = self.current.get("source_url")
        candidates = self.current.get("source_candidates", [])
        if url:
            webbrowser.open(url)
        elif candidates or self.current.get("search_url"):
            dialog = tk.Toplevel(self.root)
            dialog.title("Find the original archive")
            dialog.transient(self.root)
            frame = ttk.Frame(dialog, padding=16)
            frame.pack(fill="both", expand=True)
            ttk.Label(frame, text=self.current["filename"], font=("Segoe UI", 12, "bold")).pack(anchor="w")
            ttk.Label(frame, text="Download the full archive shown above. BoTF applies the recorded options.",
                      wraplength=550).pack(anchor="w", pady=(4, 8))
            for candidate in candidates:
                ttk.Button(frame, text=candidate["label"],
                           command=lambda link=candidate["url"]: webbrowser.open(link)).pack(fill="x", pady=2)
            if self.current.get("search_url"):
                ttk.Button(frame, text="Search by original filename",
                           command=lambda link=self.current["search_url"]: webbrowser.open(link)).pack(fill="x", pady=2)
        else:
            messagebox.showinfo(TITLE, self.current.get("note") or "No exact source is recorded for this archive.")

    def start(self, task, *, verification_home=None, launch_after=False, show_downloads=False,
              import_entry=None, track=False):
        if self.busy or getattr(self, "handoff", None) is not None:
            return
        self.busy = True
        if track:
            self.start_progress(verify_only=track == "verify")
        self.cancel_event.clear()
        self.cancel_button.configure(state="normal")
        self.cancel_button.pack(side="left", padx=5)
        self.last_progress = "Starting setup"
        self.progress_at = time.monotonic()
        for button in self.buttons:
            button.configure(state="disabled")
        threading.Thread(target=self.run_task, daemon=False,
                         args=(task, verification_home, launch_after, show_downloads, import_entry)).start()

    def run_task(self, task, verification_home, launch_after, show_downloads, import_entry):
        """Run a setup task on the worker thread. Always posts exactly one end
        event, so the window never stays busy."""
        token = acquire.cancel_requested.set(self.cancel_event.is_set)
        event = None
        progress = lambda update: self.events.put(("progress", update))
        reporter = progress_reporter.set(progress)
        try:
            if verification_home is None:
                result = task(progress)
            else:
                with setup_lock(verification_home):
                    result = task(progress)
            event = ("done", (verification_home, result, launch_after, show_downloads, None))
        except acquire.SetupCancelled:
            event = ("cancelled", (None, "Setup cancelled. Valid downloads are still cached.", False, False, None))
        except VerificationFailed as error:
            # Only the verifier's own failure marks the setup as failed.
            event = ("error", (verification_home, str(error), False, False, import_entry))
        except BaseException as error:
            event = ("error", (None, str(error) or type(error).__name__, False, False, import_entry))
        finally:
            progress_reporter.reset(reporter)
            acquire.cancel_requested.reset(token)
            self.events.put(event or ("error", (None, "Setup stopped unexpectedly.", False, False, None)))

    def poll(self):
        try:
            self.handle_events()
        finally:
            if not getattr(self, "closed", False):
                self.root.after(120, self.poll)

    def handle_events(self):
        while True:
            try:
                kind, message = self.events.get_nowait()
            except queue.Empty:
                break
            if kind == "progress":
                if self.cancel_event.is_set():
                    continue
                self.last_progress = message
                self.progress_at = time.monotonic()
                self.status.set(message)
                if getattr(self, "progress_model", None):
                    try:
                        self.track_progress(self.progress_model.update(message))
                    except Exception:
                        pass  # The progress view is a convenience; setup goes on.
                continue
            self.busy = False
            # Buttons first: nothing below may leave the window stuck.
            self.cancel_button.pack_forget()
            for button in self.buttons:
                button.configure(state="normal")
            home, result, launch_after, show_downloads, import_entry = message
            if getattr(self, "closing", False):
                # The player closed the window during setup, which has now stopped.
                self.closed = True
                self.root.destroy()
                return
            if getattr(self, "progress_model", None):
                try:
                    if kind == "error":
                        self.track_progress(self.progress_model.fail(str(result)))
                    elif kind == "cancelled":
                        self.track_progress(self.progress_model.cancel())
                    elif result:
                        self.track_progress(self.progress_model.update(str(result)))
                except Exception:
                    pass
            if home is not None:
                self.failed_verification = home if kind == "error" else None
            self.refresh(check_downloads=show_downloads)
            if kind == "error":
                self.toggle_advanced(show=True)
                if import_entry:
                    self.current = import_entry
                    if messagebox.askyesno(TITLE, f"{result}\n\nOpen the original source for this archive?"):
                        self.open_source()
                    self.status.set("The cache is unchanged. Select Import selected file again with the correct archive.")
                else:
                    messagebox.showerror(TITLE, result)
            elif kind == "cancelled":
                self.status.set(result)
                messagebox.showinfo(TITLE, f"{result}\n\nIt stopped during: {self.last_progress}\n\n"
                                    "Select Set up co-op to continue. Large archives can take several "
                                    "minutes to extract; the status line shows how long the current step has run.")
            elif result:
                self.status.set(result)
            if kind == "done" and getattr(result, "backup", None) and messagebox.askyesno(
                TITLE, f"{result}\n\nRemove the previous setup backup now to free disk space? "
                       "Your saves were copied into the new setup, and any backup holding other saves is kept."
            ):
                self.remove_backup(confirmed=True)
            if show_downloads and self.missing:
                self.toggle_advanced(show=True)
                self.files.selection_set(0)
                self.select()
            if kind == "done" and launch_after and self.ready_engine:
                self.progress_frame.grid_remove()
                self.toggle_advanced(show=False)
                self.status.set("Setup verified. Launch your game or join a friend.")
        if self.busy and not self.cancel_event.is_set():
            elapsed = int(time.monotonic() - self.progress_at)
            if elapsed >= 10:
                self.status.set(f"{self.last_progress}\nLast update {elapsed} seconds ago. Still waiting for this step.")

    def fetch(self):
        home, folder = self.paths()
        self.start(lambda progress: self.get_available_archives(home, folder, progress), track=True)

    def get_available_archives(self, home, folder, progress, *, game=None):
        acquire.remove_stale_temporaries(folder)
        missing = acquire.inspect_archives(self.catalog, folder)
        progress(check_setup_space(home, folder, self.catalog, missing, game))
        # The real Downloads folder (it may be moved or redirected), and the
        # profile's default one if that differs.
        folders = acquire.download_folders()
        scanned = ", ".join(map(str, folders)) or "your Downloads folder"
        bundled = HERE / "bundled-archives"
        reasons = {}
        blocked = False
        for entry in missing:
            acquire.check_cancelled()
            filename = entry["filename"]
            # Every plausible file, newest first; content checks decide.
            sources = [bundled / filename, *acquire.candidate_files(entry, folders)]
            if entry.get("legacy_7z_sha256"):
                sources.append((folder / filename).with_suffix(".7z"))
            why = []
            found = False
            for source in dict.fromkeys(sources):
                if not source.is_file():
                    continue
                found = True
                if acquire.still_downloading(source):
                    why.append(f"still downloading: {source}")
                    continue
                progress(f"Importing {filename}")
                try:
                    acquire.import_archive(entry, source, folder)
                except acquire.SetupCancelled:
                    raise
                except Exception as error:
                    why.append(f"rejected {source}: {error}")
                else:
                    break
            else:
                if not found:
                    why.append(f"not found in {scanned}")
                if acquire.can_fetch(entry):
                    if blocked and acquire.is_deadly_stream(entry):
                        why.append(acquire.BROWSER_CHECK)
                    else:
                        progress(f"Downloading {filename}")
                        try:
                            # Byte counts go to the status line, not as a new
                            # "Downloading" step of the progress view.
                            acquire.fetch_archive(entry, folder, lambda message: progress(f"Still {message[:1].lower()}{message[1:]}"))
                        except acquire.SetupCancelled:
                            raise
                        except acquire.SourceBlocked as error:
                            # One browser check stops Deadly Stream fetches for this run.
                            blocked = blocked or acquire.is_deadly_stream(entry)
                            why.append(str(error))
                        except Exception as error:
                            why.append(f"fetch failed: {error}")
                reasons[filename] = why
        self.write_downloads_needed(home, folder, reasons, f"not found in {scanned}")

    def write_downloads_needed(self, home, folder, reasons, default):
        """download-errors.txt ("Downloads needed"): what each input still
        missing needs and why. Rewritten each time, so an input found since
        drops out. Returns the entries still missing."""
        still = acquire.inspect_archives(self.catalog, folder)
        home.mkdir(parents=True, exist_ok=True)
        (home / "download-errors.txt").write_text(
            acquire.downloads_needed(still, {entry["filename"]: reasons.get(entry["filename"]) or [default]
                                             for entry in still}), encoding="utf-8")
        return still

    def import_one(self):
        if not self.current:
            return
        selected = filedialog.askopenfilename(title="Choose the original mod archive")
        if selected:
            _, folder = self.paths()
            entry = self.current
            replace = (folder / entry["filename"]).is_file()
            if replace and not messagebox.askyesno(TITLE, f"Replace the cached copy of {entry['filename']}?"):
                return
            self.start(lambda _: acquire.import_archive(entry, Path(selected), folder, replace=replace),
                       import_entry=entry)

    def import_folder(self):
        selected = filedialog.askdirectory(title="Choose the folder containing downloaded mod archives")
        if not selected:
            return
        home, folder = self.paths()
        missing = list(self.missing)
        def work(progress):
            reasons = {}
            for entry in missing:
                acquire.check_cancelled()
                # Every file in the folder that could be this input, newest
                # first, tried in turn until one verifies: a stale download
                # beside a good one must not hide it.
                paths = acquire.candidate_files(entry, [Path(selected)])
                if paths:
                    reasons[entry["filename"]] = [
                        f"rejected: {error}" if not error.endswith(": still downloading") else error
                        for error in acquire.import_first(entry, paths, folder, progress)]
            still = self.write_downloads_needed(home, folder, reasons, f"not found in {selected}")
            pending = {entry["filename"] for entry in still}
            imported = sum(entry["filename"] not in pending for entry in missing)
            return f"Imported {imported}; {len(still)} still need downloading."
        self.start(work)

    def kit_ready(self):
        """Check the kit before long work; tell the player when part of it is missing."""
        self.kit_problems = checked_kit_problems(self.catalog, inventory_only=True)
        if self.kit_problems:
            self.status.set(KIT_MISSING)
            messagebox.showerror(TITLE, kit_message(self.kit_problems))
            return False
        return True

    def engine_closed(self, home):
        """The game must not run from this setup while setup replaces it."""
        while running_engines(home):
            if not messagebox.askretrycancel(TITLE, ENGINE_RUNNING):
                return False
        return True

    def clean_on_start(self):
        """Remove a crashed setup's working folders, unless another installer is using them."""
        try:
            home, _ = self.paths()
        except (ValueError, OSError):
            return
        if self.busy or not stale_work(home):
            return
        def task(progress):
            try:
                with setup_lock(home):
                    progress("Removing working files left by an interrupted setup")
                    return reclaimed_message(clean_stale_work(home))
            except (SetupLocked, ValueError):
                return ""
        self.start(task)

    def verify_existing(self, *, launch_after=False, thorough=False):
        """Check an existing setup. An update (launch_after) reuses the digests of
        files unchanged since the last check; the Verify existing setup button
        (thorough) reads every file."""
        home, _ = self.paths()
        installed = home / "installed"
        selected = self.game.get()
        if newer_setup(home):
            messagebox.showinfo(TITLE, "A newer version is already installed. Use the installed launcher to check for updates.")
            return
        if not installed.is_dir() and not selected:
            messagebox.showinfo(TITLE, "Choose the folder containing your existing KotOR 1 setup.")
            return
        if not self.kit_ready() or not self.engine_closed(home):
            return
        def work(progress):
            verify_kit(self.catalog, progress)
            reclaimed = reclaimed_message(clean_stale_work(home))
            if reclaimed:
                progress(reclaimed)
            game = setup_game(installed) if installed.is_dir() else Path(selected).resolve()
            validate_runtime_path(game)
            check_setup_folder(home)
            with tempfile.NamedTemporaryFile(prefix="verify-", suffix=".log", dir=home, delete=False) as log_file:
                log = Path(log_file.name)
            legacy_backup = None
            if has_legacy_textures(game):
                legacy_backup = upgrade_legacy_textures(home, game, log, progress, thorough=thorough)
            else:
                progress("Checking existing game resources against the recorded baseline")
                try:
                    run_worker(log, "verify", game, *verify_arguments(home, thorough=thorough), progress=progress)
                except (WorkerFailed, subprocess.CalledProcessError) as error:
                    if installed.is_dir():
                        (installed / "verification-failed.txt").write_text(str(log), encoding="utf-8")
                    reason = f"\n{error}" if isinstance(error, WorkerFailed) else ""
                    raise VerificationFailed(f"The existing setup failed verification.{reason}\n\n{REPAIR_HINT}"
                                             f"\n\nLog: {log}") from error
            engine = ready_engine(installed, game)
            acquire.check_cancelled()
            # The verify log covers the game files; this one covers what the update changed.
            install_log = update_log_path(home)
            append_log(install_log, f"Installer {installer_version()}: updating the setup in {home}")
            if legacy_backup is not None:
                append_log(install_log, f"Moved obsolete textures to {legacy_backup}")
            else:
                old_backup = home / LEGACY_TEXTURES_BACKUP
                if _plain_directory(old_backup):
                    try:
                        _remove_tree(old_backup)
                        append_log(install_log, f"Removed previous obsolete-texture backup {old_backup}")
                    except OSError as error:
                        append_log(install_log, f"Left previous obsolete-texture backup {old_backup} in place: {error}")
            append_log(install_log, f"The game in {game} passed verification (log: {log})")
            try:
                if not runtime_matches(engine):
                    append_log(install_log, f"Engine before the update: {engine or 'none'}")
                    if installed.is_dir():
                        engine = update_runtime(installed, game)
                    else:
                        stage = Path(tempfile.mkdtemp(prefix="install-work-", dir=home))
                        engine = extract_engine(stage / "runtime", game)
                        (stage / "external-game.txt").write_text(str(game), encoding="utf-8")
                        (stage / "verified-engine.txt").write_text(str(engine.relative_to(stage)), encoding="utf-8")
                        rename_with_retry(stage, installed)
                        engine = runtime_from_marker(installed)
                    append_log(install_log, f"Installed the bundled engine ({engine_package_digest()}) in {engine}")
                else:
                    (engine / ".botf-engine-sha256").write_text(engine_package_digest(), encoding="ascii")
                    write_release_name(engine)
                    append_log(install_log, f"The engine in {engine} already matches the bundled engine")
            except BaseException as error:
                append_log(install_log, f"Update stopped: {type(error).__name__}: {error}")
                raise
            (installed / "verification-failed.txt").unlink(missing_ok=True)
            prewarm_coop(engine, game, progress)
            progress("Removing older engine folders and updating shortcuts")
            notes = finish_setup(home, engine, game, install_log)
            if legacy_backup is not None:
                notes = f"\nMoved obsolete textures to {legacy_backup}.{notes}"
            append_log(install_log, "Update finished. Co-op is ready to launch.")
            return "Existing setup passed verification. Co-op is ready to launch." + notes
        self.start(work, verification_home=home, launch_after=launch_after, track="verify")

    def remove_backup(self, *, confirmed=False):
        home, _ = self.paths()
        if self.failed_verification == home:
            messagebox.showinfo(TITLE, "Verify or repair the setup before removing backups.")
            return
        if not confirmed and not messagebox.askyesno(
            TITLE, "Remove the previous setups that repairs saved? The current setup and its saves are kept, "
                   "and any backup holding saves the current setup lacks is kept."
        ):
            return
        def work(progress):
            progress("Removing previous setup backups")
            removed, kept = remove_backups(home)
            return backup_summary(removed, kept) or "No setup backups to remove."
        self.start(work, verification_home=home)

    def install(self, *, launch_after=False):
        if not self.kit_ready():
            return
        home, folder = self.paths()
        pending = verified_stage(home)
        game = None
        if pending is None:
            if not self.game.get():
                self.toggle_advanced(show=True)
                messagebox.showinfo(TITLE, GAME_NOT_FOUND)
                self.pick_folder(self.game, title="Choose your KotOR 1 folder")
                if not self.game.get():
                    return
                # Choosing the game can move an untouched setup folder to the game's drive.
                home, folder = self.paths()
                pending = verified_stage(home)
            game = Path(self.game.get()).resolve()
        installed = home / "installed"
        repairing = installed.is_dir()
        if not self.engine_closed(home):
            return
        if repairing and not messagebox.askyesno(
            TITLE, "Close the game before continuing. Rebuild from the selected clean game and keep a backup?"
                   if pending is None else
                   "Close the game before continuing. Switch to the setup that passed verification and keep a backup?"
        ):
            return
        def work(progress):
            verify_kit(self.catalog, progress)
            reclaimed = reclaimed_message(clean_stale_work(home))
            if reclaimed:
                progress(reclaimed)
            waiting = verified_stage(home)
            if waiting is not None:
                stage, mode = waiting
                progress("Moving the setup that passed verification into place")
                log = update_log_path(home)
                append_log(log, f"Publishing the setup that passed verification earlier: {stage} ({mode})")
                return publish_stage(home, stage, mode, progress, resumed=True, log=log)
            if game is None:
                raise ValueError("Choose your KotOR 1 folder in Settings and support.")
            if installed.exists() and not repairing:
                raise ValueError("A setup already exists. Refresh and choose Repair setup.")
            if home.is_relative_to(game) or game.is_relative_to(home):
                raise ValueError("Choose a setup folder separate from the Steam game folder.")
            check_setup_folder(home)
            validate_runtime_path(installed / "game")
            if steam_update_in_progress(game):
                raise ValueError(STEAM_UPDATING)
            replay.validate_clean_game(game)
            self.get_available_archives(home, folder, progress, game=game)
            pending_archives = acquire.inspect_archives(self.catalog, folder)
            if pending_archives:
                return (f"{len(pending_archives)} archives still need attention. Select an archive to see which file "
                        "to download. Keep it intact. Select Set up co-op or Repair setup again "
                        "to pick up files from Downloads, or import from another folder.")
            progress(check_setup_space(home, folder, self.catalog, pending_archives, game))
            stage = Path(tempfile.mkdtemp(prefix=".b-", dir=home))
            log = home / f"install-work-{stage.name[3:]}.log"
            log.touch()
            staged_game = stage / "game"
            # Kept beside the stage so a verified setup is published before these files are deleted.
            extracted = stage.with_name(f"{stage.name}-mods")
            try:
                # Archives first: a bad archive stops setup before the long game copy.
                progress("Extracting mod archives")
                with log.open("a", encoding="utf-8", buffering=1) as stream:
                    def extraction_log(message):
                        print(message, file=stream)
                        progress(message)
                    acquire.unpack_archives(self.catalog, folder, extracted, log=extraction_log)
                progress("Checking and copying your clean Steam install")
                stage_game(game, staged_game)
                progress("Applying the recorded mods. See Open log for details after this step.")
                run_worker(log, "replay", "--game", staged_game, "--extracted", extracted, progress=progress)
                progress("Verifying the installed game against the recorded baseline")
                try:
                    run_worker(log, "verify", staged_game, *verify_arguments(home), progress=progress)
                except WorkerFailed as error:
                    raise RuntimeError(f"The new setup did not pass verification: {error}") from error
                destination = installed / "game"
                if (not (installed / "external-game.txt").exists()
                        and runtime_matches(ready_engine(installed, destination))):
                    return publish_stage(home, stage, "game", progress, log=log)
                # Write the final path before publishing the staged installation.
                engine = extract_engine(stage / "runtime", destination)
                preserve_runtime_data(runtime_from_marker(installed), engine)
                (stage / "verified-engine.txt").write_text(str(engine.relative_to(stage)), encoding="utf-8")
                return publish_stage(home, stage, "full", progress, log=log)
            except PublishPending as error:
                try:
                    with log.open("a", encoding="utf-8") as stream:
                        print(f"Setup stopped: {error}", file=stream)
                except OSError:
                    pass
                raise
            except Exception as error:
                # The log says why setup stopped, and where: a stop with no
                # line after the last step reads as a silent failure.
                cancelled = isinstance(error, acquire.SetupCancelled)
                stopped = "Setup was cancelled" if cancelled else f"Setup stopped: {type(error).__name__}: {error}"
                try:
                    with log.open("a", encoding="utf-8") as stream:
                        print(f"{stopped} (during: {getattr(self, 'last_progress', '')})", file=stream)
                except OSError:
                    pass
                cleanup = ""
                if stage.resolve() == stage and stage.parent == home:
                    cleanup = remove_work_files(stage) + remove_work_files(extracted)
                if cancelled and not cleanup:
                    raise
                hint = ""
                if isinstance(error, OSError) and error.filename and len(str(error.filename)) >= 260:
                    hint = "\nChoose a shorter setup folder near the drive root in Settings and support."
                elif isinstance(error, PermissionError) and error.filename and Path(error.filename).is_relative_to(home):
                    hint = f"\n{FOLDER_NOT_WRITABLE}"
                raise RuntimeError(f"{error}{hint}\n\nYour validated downloads are still cached. After fixing the issue, "
                                   f"start setup again to rebuild the working copy.\n\nLog: {log}{cleanup}") from error
        self.start(work, verification_home=home, launch_after=launch_after, show_downloads=True, track=True)

    def launch(self, action="Host"):
        if self.busy or self.handoff is not None:
            return
        self.refresh()
        if action == "Update":
            home, _ = self.paths()
            engine = runtime_from_marker(home / "installed")
            if engine and not newer_setup(home) and not installed_engine_is_current(engine):
                self.verify_existing()
                return
            self.ready_engine = engine
        if not self.ready_engine:
            self.status.set("Verify your setup before launching.")
            return
        if self.kit_problems:
            messagebox.showerror(TITLE, kit_message(self.kit_problems))
            return
        scripts = HERE / "launcher"
        if not getattr(sys, "frozen", False) and not scripts.is_dir():
            scripts = HERE.parent / "package" / "files" / "scripts"
        command = [str(scripts / "BotFLauncher.exe"), str(self.ready_engine), action]
        if action == "Update":
            command.append(str(home))
        elif not getattr(sys, "frozen", False) and not Path(command[0]).is_file():
            # Source checkouts can use the unpackaged developer frontend.
            command = [str(Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"),
                       "-NoProfile", "-NonInteractive", "-File", str(scripts / "launcher.ps1"),
                       "-RuntimeRoot", str(self.ready_engine), "-LaunchAction", action]
            if action == "Join":
                command.append("-Address")
        if action == "Join":
            address = self.address.get().strip()
            if not re.fullmatch(r"(?:[A-Za-z0-9][A-Za-z0-9,.:\[\]-]*|\[[0-9a-fA-F:]+\](?::[0-9]+)?)", address):
                self.status.set("Enter a host IP, invite or join code.")
                self.address.focus_set()
                return
            command.append(address)
        try:
            # Existing verified setups can already use the current engine and
            # bypass finish_setup. Update their stable shortcut on first play.
            if action != "Update" and (HERE / "launcher").is_dir():
                home, _ = self.paths()
                # Older builds did not take the session mutex. Leave their
                # running executables and open artwork alone during upgrades.
                programs = running_programs()
                old_launcher = home / "launcher-ui" / "BotFLauncher.exe"
                if running_engines(home, programs) or any(Path(p) == old_launcher for p in programs):
                    self.status.set(ALREADY_OPEN)
                    return
                release = release_name()
                expected_release = f"release {release}" if release else None
                release_file = self.ready_engine / RELEASE_FILE
                release_stale = bool(expected_release and (
                    not release_file.is_file()
                    or release_file.read_text(encoding="ascii", errors="replace").strip() != expected_release
                ))
                if release_stale or not (home / LAUNCHER_NAME).is_file() or any(
                    not (home / "launcher-ui" / name).is_file()
                    or not filecmp.cmp(scripts / name, home / "launcher-ui" / name, shallow=False)
                    for name in LAUNCHER_FILES
                ):
                    with setup_lock(home):
                        try:
                            write_launcher(home)
                        except PermissionError:
                            self.status.set("Close the other launcher or game settings, check folder permissions and try again.")
                            return
                        write_release_name(self.ready_engine)
            self.handoff = start_launcher(command, self.ready_engine, self.instance)
        except (OSError, SetupLocked) as error:
            self.status.set(f"Could not open the launcher: {error}")
            return
        for button in self.buttons:
            button.configure(state="disabled")
        self.status.set({"Host": "Starting your game...", "Join": "Opening the game with your invite...",
                         "Settings": "Game settings are open.", "Update": "Checking for updates..."}[action])
        def finished():
            code = self.handoff.poll()
            if code is None:
                self.root.after(150, finished)
                return
            self.handoff = None
            if code == 0 and action != "Settings":
                self.close()
                return
            for button in self.buttons:
                button.configure(state="normal")
            self.refresh()
            if action == "Update" and code == 3:
                return
            if code == 2:
                self.status.set("Hosting cancelled.")
            elif code:
                self.status.set("Could not start the game. Check game settings and try again.")
        self.root.after(150, finished)

    def open_log(self):
        home, _ = self.paths()
        logs = sorted((*home.glob("install-work-*.log"), *home.glob("verify-*.log"),
                       *home.glob("download-errors.txt")),
                      key=lambda path: path.stat().st_mtime, reverse=True)
        if logs:
            os.startfile(logs[0])
        else:
            messagebox.showinfo(TITLE, "No installation log exists yet.")

    def save_support_bundle(self):
        try:
            home, _ = self.paths()
            path = support_bundle(home, self.game.get(), desktop_folder())
        except (OSError, ValueError) as error:
            messagebox.showerror(TITLE, f"Could not save the support bundle: {error}")
            return
        self.status.set(f"Saved {path}. Attach it to your bug report.")
        try:
            subprocess.Popen(["explorer", f"/select,{path}"])
        except OSError:
            pass

    def cancel_setup(self):
        self.cancel_event.set()
        self.cancel_button.configure(state="disabled")
        self.status.set("Cancelling setup. Valid downloads will be kept.")

    def close(self):
        if getattr(self, "closed", False):
            return
        if self.busy:
            # Stop setup, then close once the stop is confirmed (handle_events).
            self.closing = True
            self.cancel_setup()
            self.status.set("Cancelling setup. The window closes once it has stopped.")
        else:
            self.closed = True
            self.root.destroy()


def enable_dpi_awareness():
    """Draw at the display's real resolution instead of a blurry bitmap stretch."""
    if os.name != "nt":
        return
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except (AttributeError, OSError):
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except (AttributeError, OSError):
            pass


def window_icons():
    """Where the installer's icon may be, best first: installer.ico beside this
    script (PyInstaller unpacks it there), then the packaged program itself."""
    icons = [Path(__file__).resolve().parent / "installer.ico"]
    if getattr(sys, "frozen", False):
        icons.append(Path(sys.executable))
    return icons


def set_window_icon(root):
    """Show the installer's own icon on its windows and taskbar button: a Tk
    window otherwise has Tk's feather. Returns the icon used, or None."""
    if os.name != "nt":
        return None
    for icon in window_icons():
        try:
            root.iconbitmap(default=str(icon))
            return icon
        except tk.TclError:
            continue
    return None


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--worker":
        return worker(sys.argv[2:])
    parser = argparse.ArgumentParser(description=TITLE)
    parser.add_argument("--apply-update", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--tk-check", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--ui-smoke-test", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    enable_dpi_awareness()
    if args.tk_check:
        # Exercise the actual frozen Tcl/Tk and theme without a live setup,
        # taking the player lock, or running startup cleanup.
        try:
            root = tk.Tk()
            root.withdraw()
            ttk.Label(root, text=TITLE).pack()
            root.update_idletasks()
            root.destroy()
            return 0
        except tk.TclError:
            return 1
    startup_note(f"{installer_version()} started")
    # The launcher and its parent setup UI are exiting after the handoff.
    # Wait for the normal single-player lock, never bypass it.
    deadline = time.monotonic() + (12 if args.apply_update else 0)
    while True:
        try:
            with player_instance() as instance:
                return run_ui(args, instance)
        except SetupLocked as error:
            if time.monotonic() >= deadline:
                startup_note("existing session detected")
                if os.name == "nt":
                    ctypes.windll.user32.MessageBoxW(None, str(error), TITLE, 0x40)
                else:
                    messagebox.showinfo(TITLE, str(error))
                return 2
            time.sleep(0.15)


def run_ui(args, instance):
    try:
        root = tk.Tk()
    except tk.TclError as error:
        startup_note(f"Tk startup failed: {error}")
        if os.name != "nt":
            raise
        ctypes.windll.user32.MessageBoxW(None,
            "The installer could not start its window. Extract the entire ZIP into a fresh folder "
            "and check that Windows can write to your temporary folder. See startup.log in "
            "%LOCALAPPDATA%\\Bonds of the Force Installer.", TITLE, 0x10)
        return 1
    startup_note("Tk initialized")
    root.title(TITLE)
    if "vista" in ttk.Style(root).theme_names():
        ttk.Style(root).theme_use("vista")
    loading = ttk.Label(root, text="Opening Bonds of the Force...", padding=30)
    loading.pack()
    root.update_idletasks()
    startup_note("opening window shown")
    loading.destroy()
    set_window_icon(root)
    app = Installer(root, instance)
    if args.apply_update:
        home = args.apply_update.resolve()
        if not runtime_from_marker(home / "installed"):
            messagebox.showerror(TITLE, "The selected setup no longer has a verified engine.")
            root.destroy()
            return 2
        app.home.set(str(home))
        app.automatic_home = None
        app.refresh()
        root.after_idle(app.verify_existing)
    if args.ui_smoke_test:
        root.after(1200, root.destroy)
    startup_note("setup controls ready")
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
