"""Windows setup for the recorded Bonds of the Force playtest."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
import hashlib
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
from zipfile import ZipFile

import acquire
import replay
import setup_progress

TITLE = "Bonds of the Force Installer"
HERE = Path(sys.executable if getattr(sys, "frozen", False) else __file__).resolve().parent
# Earlier installers set up here; a setup or download cache found here stays.
LEGACY_HOME = Path(os.environ.get("LOCALAPPDATA", Path.home())) / "Bonds of the Force"
DEFAULT_HOME = LEGACY_HOME
SETUP_FOLDER_NAME = "Bonds of the Force"


def default_home(game=""):
    """Where a new setup goes: beside the game, at the root of its drive,
    not in AppData. The game copy and mod cache take tens of gigabytes, and
    the game's drive is the one the player chose for games. An existing
    setup in the earlier default folder keeps being used."""
    if any((LEGACY_HOME / name).exists() for name in ("installed", "archives")):
        return LEGACY_HOME
    anchor = Path(game).anchor if game else ""
    if not anchor:
        anchor = os.environ.get("SystemDrive", "C:") + "\\"
    return Path(anchor) / SETUP_FOLDER_NAME


BACKUP_NAME = re.compile(r"backup-\.b-[a-z0-9_]{8}")
RUNTIME_NAME = re.compile(r"runtime(?:-[a-z0-9_]{8})?")
RUNTIME_MARKER = ".botf-runtime"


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


def stage_game(source, destination):
    replay.validate_clean_game(source)
    if destination.is_relative_to(source) or source.is_relative_to(destination):
        raise ValueError("Choose a setup folder separate from the original game.")
    # Refuse junctions and symlinks before copying files into the writable staging tree.
    def validate(current, names):
        for name in names:
            path = Path(current) / name
            info = path.lstat()
            if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
                raise ValueError(f"Game folder contains a linked item: {path}")
        return {"saves", "logs"}.intersection(names) if Path(current) == source else set()
    def copy_file(src, dest):
        with open(src, "rb") as input_file, open(dest, "wb") as output_file:
            acquire.copy_stream(input_file, output_file)
        shutil.copystat(src, dest)
    shutil.copytree(source, destination, ignore=validate, copy_function=copy_file)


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
        archive.extractall(destination)
    engine = destination / roots.pop()
    if not (engine / "engine.exe").is_file():
        raise ValueError("Engine ZIP is missing engine.exe.")
    (engine / "reone.cfg").write_text(
        f"game={staged_game}\nk2merge=0\nhud=k1\n",
        encoding="mbcs" if os.name == "nt" else "utf-8",
    )
    (engine / ".botf-engine-sha256").write_text(engine_package_digest(), encoding="ascii")
    return engine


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
    if Path(entries.get("game", "")) != game or entries.get("k2merge") != "0" or entries.get("hud") != "k1":
        return None
    return engine


def engine_package_digest():
    return (HERE / "ENGINE-SHA256.txt").read_text(encoding="ascii").split()[0].lower()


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


def replace_setup(source, target, backup=None):
    replacing = backup is not None and target.exists()
    if replacing:
        target.rename(backup)
    try:
        source.rename(target)
    except OSError:
        if replacing:
            backup.rename(target)
        raise
    return backup if replacing else None


@contextmanager
def setup_lock(home):
    import msvcrt
    home.mkdir(parents=True, exist_ok=True)
    with (home / ".setup.lock").open("a+b") as handle:
        try:
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as error:
            raise RuntimeError("Another installer is working in this setup folder.") from error
        yield


def preserve_runtime_data(old, engine):
    if old is None:
        return
    for name in ("saves", "enhanced_textures", "logs", "reports"):
        if (old / name).is_dir():
            shutil.copytree(old / name, engine / name, dirs_exist_ok=True)
    if (old / "reone_settings.ini").is_file():
        shutil.copy2(old / "reone_settings.ini", engine / "reone_settings.ini")
    encoding = "mbcs" if os.name == "nt" else "utf-8"
    if (old / "reone.cfg").is_file():
        current = (engine / "reone.cfg").read_text(encoding=encoding)
        previous = (old / "reone.cfg").read_text(encoding=encoding)
        previous = re.sub(r"(?im)^[ \t]*(?:game|k2merge|hud)[ \t]*=.*\n?", "", previous)
        (engine / "reone.cfg").write_text(current + previous, encoding=encoding)


def runtime_from_marker(installed):
    marker = installed / "verified-engine.txt"
    if marker.is_file():
        engine = (installed / marker.read_text(encoding="utf-8").strip()).resolve()
        if engine != installed and engine.is_relative_to(installed) and engine.is_dir():
            return engine
    return None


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
    try:
        return (path / RUNTIME_MARKER).is_file() or any(
            (child / ".botf-engine-sha256").is_file() for child in path.iterdir() if child.is_dir())
    except OSError:
        return False


def prune_runtimes(installed, keep, engine, game):
    """Remove engine runtimes other than the kept ones that carry installer markers."""
    removed = []
    for path in sorted(installed.iterdir()):
        if (path.name in keep or not RUNTIME_NAME.fullmatch(path.name) or not _plain_directory(path)
                or engine.is_relative_to(path) or game.is_relative_to(path) or not _runtime_marked(path)
                or not saves_carried_forward(path, engine)):
            continue
        try:
            _remove_tree(path)
        except OSError:
            continue
        removed.append(path)
    return removed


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
    keep = {extract_root.name}
    if previous is not None:
        keep.add(previous.relative_to(installed).parts[0])
    try:
        prune_runtimes(installed, keep, engine, game)
    except OSError:
        pass
    return engine


def worker_verify(game):
    verifier = HERE / "verify-mod-stack.py"
    old = sys.argv
    try:
        sys.argv = [str(verifier), str(game)]
        try:
            runpy.run_path(str(verifier), run_name="__main__")
        except SystemExit as result:
            return int(result.code or 0)
    finally:
        sys.argv = old
    return 0


def worker(argv):
    log = Path(argv[0])
    with log.open("a", encoding="utf-8", buffering=1) as stream:
        sys.stdout = sys.stderr = stream
        try:
            if argv[1] == "verify":
                return worker_verify(Path(argv[2]))
            sys.argv = ["replay.py", *argv[2:]]
            return replay.main() or 0
        except Exception as error:
            import traceback
            traceback.print_exc()
            return 1


def run_worker(log, *arguments, progress=None):
    acquire.check_cancelled()
    command = [sys.executable]
    if not getattr(sys, "frozen", False):
        command.append(__file__)
    command.extend(("--worker", str(log), *map(str, arguments)))
    log.touch(exist_ok=True)
    with log.open(encoding="utf-8", errors="replace") as updates:
        updates.seek(0, 2)
        step = ""
        with subprocess.Popen(command, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)) as process:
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
                if progress:
                    for line in updates:
                        if line.startswith("["):
                            step = line.strip()
                            progress(step)
                        elif line.startswith("HoloPatcher: "):
                            progress(f"{step}\n{line.strip()}")
                        elif line.startswith("Checked "):
                            progress(line.strip())
                if code is not None:
                    break
    if code:
        raise subprocess.CalledProcessError(code, command)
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
                         f"{needed / 1024**3:.1f} GiB ({locations}). Choose a larger setup drive in Advanced.")
    return f"Setup drive has {free / 1024**3:.1f} GiB free. Estimated use: {locations}."


class Installer:
    def __init__(self, root):
        self.root = root
        self.catalog = acquire.load_catalog(HERE / "archive-catalog.json")
        # An import identical to a bundled archive is that archive, not the one asked for.
        acquire.REFERENCE_DIRS = [HERE / "bundled-archives"]
        game = steam_game()
        self.home = tk.StringVar(value=str(default_home(game)))
        self.game = tk.StringVar(value=game)
        self.status = tk.StringVar()
        self.show_all = tk.BooleanVar()
        self.events = queue.Queue()
        self.busy = False
        self.cancel_event = threading.Event()
        self.ready_engine = None
        self.advanced_open = False
        self.failed_verification = None
        self.current = None
        self.buttons = []

        root.title(TITLE)
        root.geometry("920x460")
        root.minsize(870, 420)
        root.configure(bg="#111b26")
        root.protocol("WM_DELETE_WINDOW", self.close)
        # The windowed build has no console, so report callback failures to the user.
        root.report_callback_exception = lambda kind, error, trace: messagebox.showerror(TITLE, str(error))
        self.create_layout()
        self.refresh()
        root.after(120, self.poll)

    def create_layout(self):
        shell = tk.Frame(self.root, bg="#111b26", padx=20, pady=20)
        shell.pack(expand=True, fill="both")
        sidebar = tk.Frame(shell, bg="#111b26")
        sidebar.pack(side="left", fill="y", padx=(0, 20))
        image = HERE / "installer-art.png"
        if image.is_file():
            self.art = tk.PhotoImage(file=image)
            tk.Label(sidebar, image=self.art, bg="#111b26", borderwidth=0).pack()
        tk.Label(sidebar, text="STONE FLETCHER\nPRODUCTIONS", justify="left",
                 font=("Segoe UI", 13, "bold"), fg="#edbd77", bg="#111b26").pack(anchor="w", pady=16)

        panel = ttk.Frame(shell, padding=20)
        panel.pack(side="left", expand=True, fill="both")
        panel.columnconfigure(0, weight=1)
        panel.rowconfigure(4, weight=1)
        ttk.Label(panel, text="Bonds of the Force", font=("Segoe UI", 23, "bold")).grid(sticky="w")
        ttk.Label(panel, text="Windows co-op installer", font=("Segoe UI", 12)).grid(sticky="w", pady=(0, 12))
        welcome = ttk.Frame(panel)
        welcome.grid(row=2, column=0, sticky="ew")
        self.primary = self.button(welcome, "Set up and launch", self.continue_setup)
        self.advanced_button = ttk.Button(welcome, text="Advanced", command=self.toggle_advanced)
        self.advanced_button.pack(side="left", padx=5)
        self.cancel_button = ttk.Button(welcome, text="Cancel setup", command=self.cancel_setup)
        ttk.Label(panel, textvariable=self.status, wraplength=620, justify="left").grid(row=3, sticky="w", pady=(12, 10))
        self.create_progress_view(panel)

        self.advanced = ttk.Frame(panel)
        self.advanced.grid(row=5, column=0, sticky="nsew")
        self.advanced.columnconfigure(0, weight=1)
        self.advanced.rowconfigure(3, weight=1)
        self.path_row(self.advanced, 0, "KotOR 1 folder (clean game or existing mod setup)", self.game)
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
                                wraplength=620, justify="left")
        self.detail.grid(sticky="w", pady=6)
        actions = ttk.Frame(self.advanced)
        actions.grid(sticky="ew")
        self.button(actions, "Open source", self.open_source)
        self.button(actions, "Import selected file", self.import_one)
        self.button(actions, "Download guide", self.open_download_guide)
        self.button(actions, "Open log", self.open_log)
        setup = ttk.Frame(self.advanced)
        setup.grid(sticky="ew", pady=(6, 0))
        self.install_button = self.button(setup, "Install and verify", self.install)
        self.button(setup, "Verify existing setup", self.verify_existing)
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
                  wraplength=680, justify="left").grid(sticky="w")
        self.overall_bar = ttk.Progressbar(frame, mode="determinate", maximum=1000)
        self.overall_bar.grid(sticky="ew", pady=(2, 6))
        ttk.Label(frame, textvariable=self.stage_text).grid(sticky="w")
        self.stage_bar = ttk.Progressbar(frame, mode="determinate", maximum=1000)
        self.stage_bar.grid(sticky="ew", pady=(2, 6))
        table = ttk.Frame(frame)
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
        ttk.Label(frame, textvariable=self.summary_text, foreground="#555555").grid(sticky="w", pady=(4, 0))
        frame.grid_remove()

    def start_progress(self):
        """A fresh view of the setup about to run, from the archives it has now."""
        self.progress_model = setup_progress.SetupProgress(self.catalog, list(getattr(self, "missing", [])))
        self.mod_table.delete(*self.mod_table.get_children())
        for name in self.progress_model.order:
            self.mod_table.insert("", "end", iid=name, values=self.row_values(name),
                                  tags=(self.progress_model.rows[name].group,))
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
        height = 460 + (330 if self.progress_frame.winfo_manager() else 0) + (290 if self.advanced_open else 0)
        height = min(height, max(560, self.root.winfo_screenheight() - 80))
        self.root.geometry(f"1080x{height}" if height > 460 or self.advanced_open else "920x460")

    def toggle_advanced(self, *, show=None):
        self.advanced_open = not self.advanced_open if show is None else show
        if self.advanced_open:
            self.advanced.grid()
            self.advanced_button.configure(text="Hide Advanced")
        else:
            self.advanced.grid_remove()
            self.advanced_button.configure(text="Advanced")
        self.fit_window()

    def continue_setup(self):
        self.refresh()
        if self.ready_engine:
            self.launch()
            return
        home, _ = self.paths()
        if (home / "installed").is_dir():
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
        button = ttk.Button(frame, text="Browse", command=lambda: self.pick_folder(value))
        button.grid(row=1, column=1, padx=(6, 0))
        self.buttons.append(button)

    def pick_folder(self, value):
        chosen = filedialog.askdirectory(initialdir=value.get() or None)
        if chosen:
            value.set(chosen)
            self.refresh()

    def paths(self):
        home = Path(self.home.get()).expanduser()
        if not home.is_absolute():
            raise ValueError("Choose an absolute setup folder.")
        home = home.resolve()
        return home, home / "archives"

    def refresh(self):
        try:
            home, archive_dir = self.paths()
            self.missing = acquire.inspect_archives(self.catalog, archive_dir)
            installed = home / "installed"
            self.install_button.configure(text="Repair setup" if installed.is_dir() else "Install and verify")
            failed = self.failed_verification == home or (installed / "verification-failed.txt").is_file()
            self.ready_engine = None if failed else ready_engine(installed, setup_game(installed))
            upgrade = self.ready_engine is not None and not installed_engine_is_current(self.ready_engine)
            if upgrade:
                self.ready_engine = None
            self.files.delete(0, tk.END)
            self.current = None
            self.visible_files = self.catalog if self.show_all.get() else self.missing
            missing_names = {entry["filename"] for entry in self.missing}
            for entry in self.visible_files:
                name = entry["filename"]
                self.files.insert(tk.END, name if name in missing_names else f"[Cached] {name}")
            if failed:
                status = "Verification found an issue. Open the log for details."
            elif upgrade:
                status = "A BoTF engine update is ready. Close co-op before updating."
            elif self.ready_engine:
                status = "Existing setup detected. Verify it or launch co-op."
            elif installed.is_dir():
                status = "Existing setup needs verification or repair."
            else:
                status = "Set up using your own KotOR 1 game. We’ll ask if any downloads need your help."
            self.primary.configure(text="Update and launch" if upgrade else "Launch co-op" if self.ready_engine else
                                   ("Verify and launch" if installed.is_dir() else "Set up and launch"))
            self.status.set(status)
        except Exception as error:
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
              verifies_game=False, import_entry=None, track=False):
        if self.busy:
            return
        self.busy = True
        if track:
            self.start_progress()
        self.cancel_event.clear()
        self.cancel_button.configure(state="normal")
        self.cancel_button.pack(side="left", padx=5)
        self.last_progress = "Starting setup"
        self.progress_at = time.monotonic()
        for button in self.buttons:
            button.configure(state="disabled")
        def work():
            token = acquire.cancel_requested.set(self.cancel_event.is_set)
            try:
                progress = lambda update: self.events.put(("progress", update))
                if verification_home is None:
                    result = task(progress)
                else:
                    with setup_lock(verification_home):
                        result = task(progress)
                self.events.put(("done", (verification_home,
                                          result, launch_after, show_downloads, None)))
            except acquire.SetupCancelled:
                self.events.put(("cancelled", (None, "Setup cancelled. Valid downloads are still cached.",
                                               False, False, None)))
            except Exception as error:
                self.events.put(("error", (verification_home if verifies_game else None,
                                           str(error), False, False, import_entry)))
            finally:
                acquire.cancel_requested.reset(token)
        threading.Thread(target=work, daemon=False).start()

    def poll(self):
        try:
            self.handle_events()
        finally:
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
                    self.track_progress(self.progress_model.update(message))
                continue
            self.busy = False
            if getattr(self, "progress_model", None):
                _, outcome, _, _, _ = message
                if kind == "error":
                    self.track_progress(self.progress_model.fail(str(outcome)))
                elif kind == "cancelled":
                    self.track_progress(self.progress_model.cancel())
                elif outcome:
                    self.track_progress(self.progress_model.update(str(outcome)))
            self.cancel_button.pack_forget()
            home, result, launch_after, show_downloads, import_entry = message
            if home is not None:
                self.failed_verification = home if kind == "error" else None
            for button in self.buttons:
                button.configure(state="normal")
            self.refresh()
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
                                    "Select Set up and launch to continue. Large archives can take several "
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
            if launch_after and self.ready_engine:
                self.launch()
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

    def verify_existing(self, *, launch_after=False):
        home, _ = self.paths()
        installed = home / "installed"
        selected = self.game.get()
        if not installed.is_dir() and not selected:
            messagebox.showinfo(TITLE, "Choose the folder containing your existing KotOR 1 setup.")
            return
        def work(progress):
            game = setup_game(installed) if installed.is_dir() else Path(selected).resolve()
            validate_runtime_path(game)
            home.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(prefix="verify-", suffix=".log", dir=home, delete=False) as log_file:
                log = Path(log_file.name)
            progress("Checking existing game resources against the recorded baseline")
            try:
                run_worker(log, "verify", game, progress=progress)
            except subprocess.CalledProcessError as error:
                if installed.is_dir():
                    (installed / "verification-failed.txt").write_text(str(log), encoding="utf-8")
                raise RuntimeError(f"The existing setup failed verification. See {log}") from error
            engine = ready_engine(installed, game)
            acquire.check_cancelled()
            if not runtime_matches(engine):
                if installed.is_dir():
                    engine = update_runtime(installed, game)
                else:
                    stage = Path(tempfile.mkdtemp(prefix="install-work-", dir=home))
                    engine = extract_engine(stage / "runtime", game)
                    (stage / "external-game.txt").write_text(str(game), encoding="utf-8")
                    (stage / "verified-engine.txt").write_text(str(engine.relative_to(stage)), encoding="utf-8")
                    stage.rename(installed)
            else:
                (engine / ".botf-engine-sha256").write_text(engine_package_digest(), encoding="ascii")
            (installed / "verification-failed.txt").unlink(missing_ok=True)
            return "Existing setup passed verification. Co-op is ready to launch."
        self.start(work, verification_home=home, launch_after=launch_after, verifies_game=True, track=True)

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
        home, folder = self.paths()
        installed = home / "installed"
        repairing = installed.is_dir()
        if not self.game.get():
            self.toggle_advanced(show=True)
            self.pick_folder(self.game)
            if not self.game.get():
                return
        game = Path(self.game.get()).resolve()
        if repairing and not messagebox.askyesno(
            TITLE, "Close the game before continuing. Rebuild from the selected clean game and keep a backup?"
        ):
            return
        def work(progress):
            if installed.exists() and not repairing:
                raise ValueError("A setup already exists. Refresh and choose Repair setup.")
            if home.is_relative_to(game) or game.is_relative_to(home):
                raise ValueError("Choose a setup folder separate from the Steam game folder.")
            validate_runtime_path(installed / "game")
            replay.validate_clean_game(game)
            self.get_available_archives(home, folder, progress, game=game)
            pending = acquire.inspect_archives(self.catalog, folder)
            if pending:
                return (f"{len(pending)} archives still need attention. Select an archive to see which file "
                        "to download. Keep it intact. Select Set up and launch or Repair setup again "
                        "to pick up files from Downloads, or import from another folder.")
            progress(check_setup_space(home, folder, self.catalog, pending, game))
            stage = Path(tempfile.mkdtemp(prefix=".b-", dir=home))
            log = home / f"install-work-{stage.name[3:]}.log"
            log.touch()
            staged_game = stage / "game"
            # Kept beside the stage so a verified setup is published before these files are deleted.
            extracted = stage.with_name(f"{stage.name}-mods")
            try:
                progress("Checking and copying your clean Steam install")
                stage_game(game, staged_game)
                progress("Extracting mod archives")
                with log.open("a", encoding="utf-8", buffering=1) as stream:
                    def extraction_log(message):
                        print(message, file=stream)
                        progress(message)
                    acquire.unpack_archives(self.catalog, folder, extracted, log=extraction_log)
                progress("Applying the recorded mods. See Open log for details after this step.")
                run_worker(log, "replay", "--game", staged_game, "--extracted", extracted, progress=progress)
                progress("Verifying the installed game against the recorded baseline")
                run_worker(log, "verify", staged_game, progress=progress)
                destination = installed / "game"
                backup_path = home / f"backup-{stage.name}"
                if (not (installed / "external-game.txt").exists()
                        and runtime_matches(ready_engine(installed, destination))):
                    acquire.check_cancelled()
                    backup = replace_setup(staged_game, destination, backup_path)
                    (installed / "verification-failed.txt").unlink(missing_ok=True)
                    leftover = remove_work_files(stage) + remove_work_files(extracted)
                    progress("Removing older setup backups")
                    return finish_repair(home, backup,
                                         f"Repair passed verification. Previous game files saved in {backup}.{leftover}")
                # Write the final path before publishing the staged installation.
                engine = extract_engine(stage / "runtime", destination)
                preserve_runtime_data(runtime_from_marker(installed), engine)
                (stage / "verified-engine.txt").write_text(str(engine.relative_to(stage)), encoding="utf-8")
                acquire.check_cancelled()
                backup = replace_setup(stage, installed, backup_path if repairing else None)
                leftover = remove_work_files(extracted)
                if backup:
                    progress("Removing older setup backups")
                    return finish_repair(home, backup,
                                         f"Repair passed verification. Previous setup saved in {backup}.{leftover}")
                return f"Installation passed verification. Co-op is ready to launch.{leftover}"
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
                    hint = "\nChoose a shorter setup folder near the drive root in Advanced."
                raise RuntimeError(f"{error}{hint}\n\nYour validated downloads are still cached. After fixing the issue, "
                                   f"start setup again to rebuild the working copy.\n\nLog: {log}{cleanup}") from error
        self.start(work, verification_home=home, launch_after=launch_after, show_downloads=True, track=True)

    def launch(self):
        self.refresh()
        if not self.ready_engine:
            messagebox.showinfo(TITLE, "A verified install is required before launch.")
            return
        os.startfile(self.ready_engine / "Play KotOR Co-op.cmd")

    def open_log(self):
        home, _ = self.paths()
        logs = sorted((*home.glob("install-work-*.log"), *home.glob("verify-*.log"),
                       *home.glob("download-errors.txt")),
                      key=lambda path: path.stat().st_mtime, reverse=True)
        if logs:
            os.startfile(logs[0])
        else:
            messagebox.showinfo(TITLE, "No installation log exists yet.")

    def cancel_setup(self):
        self.cancel_event.set()
        self.cancel_button.configure(state="disabled")
        self.status.set("Cancelling setup. Valid downloads will be kept.")

    def close(self):
        if self.busy:
            self.cancel_setup()
        else:
            self.root.destroy()


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--worker":
        return worker(sys.argv[2:])
    parser = argparse.ArgumentParser(description=TITLE)
    parser.add_argument("--ui-smoke-test", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    root = tk.Tk()
    style = ttk.Style(root)
    if "vista" in style.theme_names():
        style.theme_use("vista")
    Installer(root)
    if args.ui_smoke_test:
        root.after(1200, root.destroy)
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
