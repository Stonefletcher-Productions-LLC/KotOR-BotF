"""Collect exact-name mod inputs in a dedicated cache before modifying the game."""

from contextlib import contextmanager
from contextvars import ContextVar
import hashlib
import html
import http.client
from http.cookiejar import CookieJar
import json
import os
from pathlib import Path, PurePosixPath, PureWindowsPath
import shutil
import stat
import struct
import subprocess
import time
import tempfile
import re
from urllib.parse import parse_qs, urlsplit
from email.utils import parsedate_to_datetime
import urllib.error
import urllib.request
import zipfile
import zlib


CATALOG = Path(__file__).with_name("archive-catalog.json")
ARCHIVE_SUFFIXES = {".zip", ".rar", ".7z"}
USER_AGENT = "BondsOfTheForceInstaller/0.2.10 (+https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF)"
DAMAGED = "This download is damaged or incomplete, download it again."
cancel_requested = ContextVar("cancel_requested", default=lambda: False)


class SetupCancelled(Exception):
    pass


def check_cancelled():
    if cancel_requested.get()():
        raise SetupCancelled()


def copy_stream(source, target):
    while True:
        check_cancelled()
        block = source.read(1024 * 1024)
        if not block:
            return
        target.write(block)


def extract_command(command):
    check_cancelled()
    # tar.exe is a console program. Started from the windowed installer it
    # would get a console of its own each time; when Windows cannot set one
    # up, tar dies at start (0xC0000142) with no output, at random archives.
    # No console, as the installer's other helpers run.
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          stdin=subprocess.DEVNULL, text=True, errors="replace",
                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)) as process:
        while True:
            try:
                stdout, stderr = process.communicate(timeout=1)
                return subprocess.CompletedProcess(command, process.returncode, stdout, stderr)
            except subprocess.TimeoutExpired:
                if cancel_requested.get()():
                    process.kill()
                    process.communicate()
                    raise SetupCancelled()


def tar_path():
    """Windows' own bsdtar, which reads rar and 7z. A GNU tar earlier on PATH
    (Git's) cannot, so PATH is only the fallback."""
    system = Path(os.environ.get("SystemRoot") or r"C:\Windows") / "System32" / "tar.exe"
    if system.is_file():
        return str(system)
    return shutil.which("tar.exe") or shutil.which("tar")


def _tar_pattern(member):
    """bsdtar reads member arguments as patterns: "[K1]_x" would be a
    character class. Escape the pattern characters to name the path itself."""
    return re.sub(r"([\\[\]*?])", r"\\\1", member)


def _tar_member_digest(file, member, tar=None):
    """SHA-256 of one member of a rar or 7z, read through tar without
    extracting it. None when tar cannot read it (missing or damaged)."""
    tar = tar or tar_path()
    if not tar:
        raise FileNotFoundError("Windows tar.exe is required to check this archive.")
    check_cancelled()
    command = [tar, "-xOqf", str(file), _tar_pattern(member)]
    with tempfile.TemporaryFile() as errors, subprocess.Popen(
            command, stdout=subprocess.PIPE, stderr=errors, stdin=subprocess.DEVNULL,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)) as process:
        hasher = hashlib.sha256()
        try:
            for block in iter(lambda: process.stdout.read(1024 * 1024), b""):
                if cancel_requested.get()():
                    raise SetupCancelled()
                hasher.update(block)
        except BaseException:
            process.kill()
            raise
        if process.wait():
            return None
    return hasher.hexdigest()


FOLDERID_DOWNLOADS = "{374DE290-123F-4565-9164-39C4925E467B}"


def _known_folder_downloads():
    import ctypes
    import uuid

    class GUID(ctypes.Structure):
        _fields_ = [("Data1", ctypes.c_uint32), ("Data2", ctypes.c_uint16),
                    ("Data3", ctypes.c_uint16), ("Data4", ctypes.c_ubyte * 8)]

    guid = GUID.from_buffer_copy(uuid.UUID(FOLDERID_DOWNLOADS).bytes_le)
    path = ctypes.c_wchar_p()
    shell32 = ctypes.windll.shell32
    shell32.SHGetKnownFolderPath.argtypes = [ctypes.POINTER(GUID), ctypes.c_uint32,
                                            ctypes.c_void_p, ctypes.POINTER(ctypes.c_wchar_p)]
    try:
        if shell32.SHGetKnownFolderPath(ctypes.byref(guid), 0, None, ctypes.byref(path)) != 0:
            return None
        return path.value
    finally:
        if path:
            ctypes.windll.ole32.CoTaskMemFree(path)


def _registry_downloads():
    import winreg
    key_path = r"Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders"
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key_path) as key:
        value, _ = winreg.QueryValueEx(key, FOLDERID_DOWNLOADS)
    return os.path.expandvars(value)


def download_folders():
    """Every distinct Downloads folder this user's browsers may save to: the
    shell's known folder (moved to another drive, or redirected to OneDrive),
    the registry's record of it, and the default under the profile."""
    found = []
    for resolve in (_known_folder_downloads, _registry_downloads, lambda: Path.home() / "Downloads"):
        try:
            value = resolve()
        except Exception:
            continue
        if not value:
            continue
        folder = Path(value)
        try:
            if not folder.is_dir():
                continue
            key = os.path.normcase(str(folder.resolve()))
        except OSError:
            continue
        if key not in {os.path.normcase(str(f.resolve())) for f in found}:
            found.append(folder)
    return found


_COPY_SUFFIX = re.compile(r"\s*\(\d+\)$")
IN_PROGRESS_SUFFIXES = (".part", ".crdownload")


def _loose_key(name, *, archive):
    """A filename as browsers and sites vary it: "name (1).zip" copies,
    HTML entities, "_" for spaces, any dash, and (for an archive) any
    archive suffix."""
    name = html.unescape(name)
    path = PureWindowsPath(name)
    stem, suffix = path.stem, path.suffix.lower()
    if archive:
        if suffix not in ARCHIVE_SUFFIXES:
            return None
        suffix = ""
    stem = _COPY_SUFFIX.sub("", stem)
    stem = stem.replace("\u2014", "-").replace("\u2013", "-").replace("_", " ")
    return " ".join(stem.casefold().split()) + suffix


def _entry_is_archive(entry):
    return PureWindowsPath(entry["filename"]).suffix.lower() in ARCHIVE_SUFFIXES


def loosely_names_entry(name, entry):
    archive = _entry_is_archive(entry)
    key = _loose_key(name, archive=archive)
    return key is not None and key in {_loose_key(n, archive=archive) for n in archive_names(entry)}


def still_downloading(path):
    """A browser's file still being written: empty, or beside its .part
    (Firefox) or .crdownload (Chrome, Edge) twin, or that twin itself."""
    path = Path(path)
    if path.name.lower().endswith(IN_PROGRESS_SUFFIXES):
        return True
    try:
        if path.stat().st_size == 0:
            return True
    except OSError:
        return False
    return any(path.with_name(path.name + suffix).exists() for suffix in IN_PROGRESS_SUFFIXES)


def candidate_files(entry, folders):
    """Every file in \\p folders that could be \\p entry's download, newest
    first: the exact names and their loose variants, and browsers' unfinished
    copies of them (reported as still downloading). Content checks decide."""
    found = []
    for folder in folders:
        folder = Path(folder)
        try:
            children = list(folder.iterdir())
        except OSError:
            continue
        for path in children:
            name = path.name
            for suffix in IN_PROGRESS_SUFFIXES:
                if name.lower().endswith(suffix):
                    name = name[:-len(suffix)]
            try:
                if not path.is_file() or not loosely_names_entry(name, entry):
                    continue
                found.append((path.stat().st_mtime, path))
            except OSError:
                continue
    found.sort(key=lambda item: -item[0])
    return list(dict.fromkeys(path for _, path in found))
DOS_DEVICE_NAMES = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$",
                    *(f"{prefix}{number}" for prefix in ("COM", "LPT") for number in "123456789\u00b9\u00b2\u00b3")}


def _invalid_windows_part(part):
    return (any(char in '<>:"|?*' or ord(char) < 32 for char in part)
            or part.endswith((" ", "."))
            or part.split(".", 1)[0].rstrip().upper() in DOS_DEVICE_NAMES)


_digests = {}


def digest(path):
    """SHA-256 of a file; remembered for an unchanged file, as an import
    checks one download against several recorded digests."""
    path = Path(path)
    info = path.stat()
    key = (os.path.normcase(str(path.resolve())), info.st_size, info.st_mtime_ns)
    if key in _digests:
        return _digests[key]
    checksum = hashlib.sha256()
    with path.open("rb") as source:
        while True:
            check_cancelled()
            block = source.read(1024 * 1024)
            if not block:
                break
            checksum.update(block)
    if len(_digests) > 64:
        _digests.clear()
    _digests[key] = checksum.hexdigest()
    return _digests[key]


def archive_names(entry):
    """Filenames that identify the entry's download, including the decoded form
    of handoff names recorded with HTML entities such as &#39;."""
    filename = entry["filename"]
    decoded = html.unescape(filename)
    names = [filename] if decoded == filename else [filename, decoded]
    if entry.get("flexible_format"):
        # The source serves this archive in another format under the same
        # name (Nexus's compatibility patches come as .rar): the folder
        # import and the Downloads scan look for each, not just the one
        # recorded. Only the exact name with an archive suffix qualifies.
        for name in list(names):
            path = PureWindowsPath(name)
            if path.suffix.lower() in ARCHIVE_SUFFIXES:
                names.extend(path.stem + suffix for suffix in sorted(ARCHIVE_SUFFIXES)
                             if suffix != path.suffix.lower() and path.stem + suffix not in names)
    upstream = entry.get("upstream")
    if upstream:
        names.append(upstream["filename"])
    return names


def _upstream_layout(upstream):
    """The moves that turn the source's download into the pinned repack's
    layout: (folder in the download, folder in the repack) pairs, relative to
    the extraction root. "prefix" is the whole download under one folder."""
    if "layout" in upstream:
        return [(move["from"], move["to"]) for move in upstream["layout"]]
    return [("", upstream["prefix"])]


def _merge_into(origin, destination):
    """Move \\p origin's contents into \\p destination, which may already hold
    other moves' files; a file both would hold is an error, not an overwrite."""
    if not destination.exists():
        destination.parent.mkdir(parents=True, exist_ok=True)
        origin.rename(destination)
        return
    if not destination.is_dir() or not origin.is_dir():
        raise ValueError(f"Layout collision at {destination.name}")
    for child in list(origin.iterdir()):
        _merge_into(child, destination / child.name)
    origin.rmdir()


def _lay_out_upstream(folder, upstream):
    """Lay the source's download out as the pinned repack: each move takes a
    folder of the download (empty: all of it) to a folder of the repack
    (empty: the extraction root); what no move takes is dropped."""
    staging = folder.with_name(folder.name + ".upstream")
    folder.rename(staging)
    folder.mkdir()
    for source, target in _upstream_layout(upstream):
        origin = staging / _safe_member(source) if source else staging
        if not origin.exists():
            raise ValueError(f"The download has no {source or 'root'} folder. Check the download option.")
        destination = folder / _safe_member(target) if target else folder
        if origin == staging:
            # All of the download: its entries move, the staging folder stays.
            for child in list(staging.iterdir()):
                _merge_into(child, destination / child.name)
        else:
            _merge_into(origin, destination)
    if staging.exists():
        shutil.rmtree(staging)


def _is_upstream_download(entry, file, archive_format):
    """Whether \\p file is the entry's recorded upstream download: by the
    download's digest, or, for a source that repackages its archive (Nexus),
    by the digest of each file the build uses in it (upstream.files)."""
    upstream = entry.get("upstream")
    if not upstream or Path(upstream["filename"]).suffix.lower() != archive_format:
        return False
    if upstream.get("sha256"):
        return digest(file) == upstream["sha256"]
    return archive_format == ".zip" and _zip_holds(file, upstream.get("files") or {})


def _zip_holds(file, files):
    """Whether the zip holds each of \\p files (path: SHA-256) with that digest."""
    if not files:
        return False
    try:
        with zipfile.ZipFile(file) as archive:
            members = {info.filename.replace("\\", "/").casefold(): info for info in archive.infolist()}
            for path, expected in files.items():
                info = members.get(path.casefold())
                if info is None or info.is_dir():
                    return False
                with archive.open(info) as member:
                    hasher = hashlib.sha256()
                    for block in iter(lambda: member.read(1024 * 1024), b""):
                        hasher.update(block)
                if hasher.hexdigest() != expected.lower():
                    return False
    except (OSError, zipfile.BadZipFile):
        return False
    return True


def _check_complete_7z(file):
    """A 7z archive records where its header ends; a shorter file is an
    interrupted download (a browser's partial copy), not the archive."""
    with file.open("rb") as contents:
        start = contents.read(32)
    if len(start) < 32:
        raise ValueError("This 7z download is incomplete. Download it again.")
    offset, size = struct.unpack_from("<QQ", start, 12)
    expected = 32 + offset + size
    actual = file.stat().st_size
    if actual < expected:
        raise ValueError(f"This download is incomplete ({actual:,} of {expected:,} bytes). Download it again.")


def names_entry(name, entry):
    return name.casefold() in {candidate.casefold() for candidate in archive_names(entry)}


def load_catalog(path=CATALOG):
    with Path(path).open(encoding="utf-8") as source:
        catalog = json.load(source)
    seen = set()
    for item in catalog:
        filename = item["filename"]
        if PureWindowsPath(filename).name != filename or not filename or _invalid_windows_part(filename):
            raise ValueError(f"Invalid archive filename: {filename!r}")
        if filename.casefold() in seen:
            raise ValueError(f"Repeated archive filename: {filename}")
        seen.add(filename.casefold())
    return catalog


def inspect_archives(catalog, archive_dir):
    archive_dir = Path(archive_dir)
    missing = []
    for entry in catalog:
        check_cancelled()
        cached = archive_dir / entry["filename"]
        if not cached.is_file():
            missing.append(entry)
            continue
        try:
            _verify(entry, cached)
        except (OSError, ValueError, zipfile.BadZipFile):
            missing.append(entry)
    return missing


def _archive_format(header):
    if header.startswith(b"PK"):
        return ".zip"
    if header.startswith(bytes.fromhex("377abcaf271c")):
        return ".7z"
    if header.startswith(b"Rar!"):
        return ".rar"
    return None


# KotOR's GFF resources open with their type and "V3.2".
_GFF_SUFFIXES = {".dlg", ".utc", ".uti", ".utp", ".utd", ".utm", ".ute", ".utt", ".uts", ".utw", ".are", ".git", ".ifo", ".jrl", ".gui"}


def _check_single_file(file, suffix, header):
    """A file that is not an archive: refuse what is plainly not the mod's
    file, such as a sign-in or error page saved under its name."""
    with file.open("rb") as contents:
        start = contents.read(512).lstrip().lower()
    if start.startswith((b"<!doctype", b"<html", b"<?xml", b"<head", b"<body")):
        raise ValueError("This is a web page, not the mod's file. Open the source in a browser and download the file itself.")
    if suffix in _GFF_SUFFIXES and header[:8] != suffix[1:].upper().encode("ascii").ljust(4) + b"V3.2":
        raise ValueError(f"This is not a {suffix} file. Download it again from the source.")


def _verify(entry, file):
    filename = entry["filename"]
    expected = entry.get("sha256")
    suffix = Path(filename).suffix.lower()
    with file.open("rb") as contents:
        header = contents.read(8)
    archive_format = _archive_format(header)
    if archive_format == ".7z" and entry.get("legacy_7z_sha256"):
        expected = entry["legacy_7z_sha256"]
        suffix = ".7z"
    if entry.get("flexible_format") and archive_format:
        suffix = archive_format
    if archive_format == ".7z":
        _check_complete_7z(file)
    if entry.get("upstream") and _is_upstream_download(entry, file, archive_format):
        # The source's own download, verified by its digest: unpack_archives
        # lays its files out as the pinned repack has them.
        return archive_format
    if suffix not in ARCHIVE_SUFFIXES:
        _check_single_file(file, suffix, header)
    if suffix in ARCHIVE_SUFFIXES and archive_format != suffix:
        found = archive_format or "unrecognized file format"
        raise ValueError(f"Found {found}. Expected a valid {suffix} archive.")
    if expected and digest(file) != expected:
        raise ValueError("The file contents differ from the verified download. Check the version or download it again.")
    if suffix == ".zip":
        with zipfile.ZipFile(file) as archive:
            if not archive.namelist():
                raise ValueError(f"{entry['filename']} is empty")
    elif not header:
        raise ValueError(f"{entry['filename']} is empty")
    return archive_format


def _verify_cached(entry, target):
    try:
        _verify(entry, target)
    except (OSError, ValueError, zipfile.BadZipFile):
        return False
    return True


def _publish(entry, pending, target, replace):
    """Check \\p pending as \\p entry and move it into the cache at \\p target."""
    _check_members(entry, pending, _verify(entry, pending))
    check_cancelled()
    if replace:
        os.replace(pending, target)
        return target
    try:
        # Create the destination only if another installer has not filled it.
        # On Windows a rename refuses an existing target and, unlike a hard
        # link, also works on FAT and exFAT drives.
        (os.rename if os.name == "nt" else os.link)(pending, target)
    except FileExistsError:
        _verify(entry, target)
    return target


def _commit(entry, archive_dir, write, *, replace=False):
    archive_dir = Path(archive_dir)
    archive_dir.mkdir(parents=True, exist_ok=True)
    target = archive_dir / entry["filename"]
    if target.exists() and not replace:
        if _verify_cached(entry, target):
            return target
        replace = True
    descriptor, name = tempfile.mkstemp(prefix=".download-", dir=archive_dir)
    pending = Path(name)
    try:
        with os.fdopen(descriptor, "wb") as stream:
            write(stream)
        return _publish(entry, pending, target, replace)
    finally:
        pending.unlink(missing_ok=True)


def remove_stale_temporaries(archive_dir, *, older_than=15 * 60):
    """Temporary copies an interrupted import or download left in the cache
    (".download-*"). A recent one may be another installer's, still writing."""
    archive_dir = Path(archive_dir)
    if not archive_dir.is_dir():
        return
    now = time.time()
    for path in archive_dir.glob(".download-*"):
        try:
            if path.is_file() and now - path.stat().st_mtime >= older_than:
                path.unlink()
        except OSError:
            pass


def _deadly_stream_page(entry):
    parts = urlsplit(entry.get("source_url") or "")
    # A flexible-format entry may be any archive under its name, so only one
    # with a pinned alternative (upstream, by digest) is fetched for the player.
    if (parts.scheme == "https" and parts.netloc == "deadlystream.com"
            and re.fullmatch(r"/files/file/[\w%-]+/", parts.path)
            and (not entry.get("flexible_format") or entry.get("upstream"))):
        return parts._replace(query="", fragment="").geturl()
    return None


def is_deadly_stream(entry):
    return _deadly_stream_page(entry) is not None


def can_fetch(entry):
    return bool((entry.get("download_url") and entry.get("sha256")) or _deadly_stream_page(entry))


_RETRY_STATUS = {429, 500, 502, 503, 504}
BROWSER_CHECK = "Deadly Stream asked for a browser check: download it in your browser"
# The longest Retry-After the installer waits out; a longer one fails this file.
MAX_RETRY_AFTER = 300


class SourceBlocked(ValueError):
    """The site answered with a browser check or a sign-in page: no further
    automatic download from it can work in this run."""


def _pause(seconds):
    """Wait \\p seconds, a second at a time, so Cancel still answers."""
    left = seconds
    while left > 0:
        check_cancelled()
        step = min(left, 1)
        time.sleep(step)
        left -= step
    check_cancelled()


def _retry_after(headers):
    """The seconds a 429 or 503 asks to wait (Retry-After), or None."""
    value = headers.get("Retry-After") if headers is not None else None
    if not value:
        return None
    value = value.strip()
    if value.isdigit():
        return int(value)
    try:
        from datetime import datetime, timezone
        return max(0, (parsedate_to_datetime(value) - datetime.now(timezone.utc)).total_seconds())
    except (TypeError, ValueError, OverflowError):
        return None


def _is_browser_check(code, headers, body):
    """Cloudflare's challenge: a 403 or 503 marked cf-mitigated, or its
    "Just a moment" page served by Cloudflare."""
    headers = headers if headers is not None else {}
    if code in (403, 503) and headers.get("cf-mitigated"):
        return True
    return ("cloudflare" in (headers.get("Server") or "").lower()
            and "just a moment" in (body or "").lower())


def _is_sign_in(url, markup):
    """A sign-in wall in place of the file or its page."""
    parts = urlsplit(url or "")
    return (parts.path.rstrip("/").endswith("/login") or "do=login" in parts.query
            or re.search(r"<title>\s*Sign In\b", markup or "", re.I) is not None)


def _error_body(error):
    try:
        return error.read(64 * 1024).decode("utf-8", "replace")
    except Exception:
        return ""


def _request(opener, url, referer=None, *, attempts=3, offset=0):
    """A source request, retried after a pause when the server is busy or the
    connection drops (a site throttling a run of downloads), as long as any
    Retry-After asks. \\p offset asks for the rest of a file (Range)."""
    headers = {"Cache-Control": "no-cache", "User-Agent": USER_AGENT}
    if referer:
        headers["Referer"] = referer
    if offset:
        headers["Range"] = f"bytes={offset}-"
    for attempt in range(attempts):
        delay = 5 * 3 ** attempt
        try:
            return opener.open(urllib.request.Request(url, headers=headers), timeout=45)
        except urllib.error.HTTPError as error:
            if error.code in (403, 503) and _is_browser_check(error.code, error.headers, _error_body(error)):
                raise SourceBlocked(BROWSER_CHECK) from error
            if error.code not in _RETRY_STATUS or attempt == attempts - 1:
                raise
            wait = _retry_after(error.headers)
            if wait is not None:
                if wait > MAX_RETRY_AFTER:
                    raise
                delay = wait
        except (urllib.error.URLError, TimeoutError, ConnectionError):
            if attempt == attempts - 1:
                raise
        _pause(delay)


def _deadly_stream_file_id(path):
    match = re.fullmatch(r"/files/file/(\d+)-[\w%-]*/?", path)
    return match.group(1) if match else None


def _same_deadly_stream_page(url, page_url):
    """Whether \\p url downloads from the file page \\p page_url. Pages are
    known by their number: a renamed page redirects to a new slug, and its
    download links carry that slug."""
    url_parts = urlsplit(url)
    parts = urlsplit(page_url)
    same_file = (url_parts.path == parts.path
                 or (_deadly_stream_file_id(url_parts.path) is not None
                     and _deadly_stream_file_id(url_parts.path) == _deadly_stream_file_id(parts.path)))
    return ((url_parts.scheme, url_parts.netloc) == (parts.scheme, parts.netloc) and same_file
            and parse_qs(url_parts.query).get("do") == ["download"])


def _download_link(markup, page_url, label):
    matches = []
    for url, text in re.findall(r"""<a\b[^>]*\bhref=['"]([^'"]+)['"][^>]*>(.*?)</a>""", markup, re.I | re.S):
        if html.unescape(re.sub(r"<[^>]+>", "", text)).strip().casefold() != label.casefold():
            continue
        decoded = html.unescape(url)
        if _same_deadly_stream_page(decoded, page_url):
            matches.append(decoded)
    return matches[0] if len(matches) == 1 else None


def wanted_download(entry):
    """The file a player should download for \\p entry: the source's own
    download when the pinned archive is a repack it no longer serves."""
    upstream = entry.get("upstream")
    return upstream["filename"] if upstream else entry["filename"]


def _is_deadly_stream_file(response, entry):
    """Whether \\p response is the entry's file (False: a page, such as a
    release's list of files). Another file is an error."""
    name = response.headers.get_filename()
    if not name:
        return False
    if not names_entry(name, entry):
        try:
            decoded_name = name.encode("latin-1").decode("utf-8")
        except (UnicodeEncodeError, UnicodeDecodeError):
            decoded_name = name
    else:
        decoded_name = name
    if not names_entry(decoded_name, entry):
        raise ValueError(f"The source now offers {name}, not {wanted_download(entry)}. "
                         f"Download {wanted_download(entry)} from the source page if it is still listed there, then import it.")
    return True


def _read_page(response):
    markup = response.read(4 * 1024 * 1024).decode("utf-8", "replace")
    if (_is_sign_in(response.geturl(), markup)
            or _is_browser_check(getattr(response, "status", 200), response.headers, markup)):
        raise SourceBlocked(BROWSER_CHECK)
    return markup


def _open_deadly_stream(page_url, entry, offset=0):
    """Resolve the file's download link afresh (it carries a session key that
    expires) and open the file from \\p offset. The caller closes it."""
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(CookieJar()))
    revision = entry.get("source_release_id")
    if revision and not str(revision).isdigit():
        raise ValueError(f"Invalid Deadly Stream release ID: {revision}")
    release_page = f"{page_url}?changelog={revision}" if revision else page_url
    with _request(opener, release_page) as response:
        markup = _read_page(response)
    if revision:
        link = _download_link(markup, page_url, "Download")
        if link and parse_qs(urlsplit(link).query).get("version") == [str(revision)]:
            response = _open_offered(opener, link, release_page, page_url, entry, offset)
            if response:
                return response
        raise ValueError(f"Download {wanted_download(entry)} from the older release linked on the source page "
                         f"(release {revision}), then import it.")
    control = _download_link(markup, page_url, "Download this file")
    if control:
        response = _open_offered(opener, control, page_url, page_url, entry, offset)
        if response:
            return response
    raise ValueError(f"Download {wanted_download(entry)} from the source page in your browser, then import it.")


def _file_or_page(response, entry):
    """\\p response when it is the entry's file (left open), else its page."""
    try:
        if _is_deadly_stream_file(response, entry):
            return response, None
        return None, _read_page(response)
    except BaseException:
        response.close()
        raise


def _open_offered(opener, url, referer, page_url, entry, offset):
    """Follow a release's download control: one file is the download; a
    release of several files lists them, and the one the entry names is it."""
    response, listing = _file_or_page(_request(opener, url, referer, offset=offset), entry)
    if response:
        return response
    for section in re.split(r"<h4\b", listing, flags=re.I)[1:]:
        title, _, remainder = section.partition("</h4>")
        label = html.unescape(re.sub(r"<[^>]+>", "", title.split(">", 1)[-1])).strip()
        if not names_entry(label, entry):
            continue
        link = _download_link(remainder, page_url, "Download")
        if link:
            response, _ = _file_or_page(_request(opener, link, referer, offset=offset), entry)
            if response:
                return response
    return None


# Network failures a long download resumes after.
_NETWORK_ERRORS = (OSError, http.client.HTTPException)
DOWNLOAD_ATTEMPTS = 5
PROGRESS_STEP = 50 * 2 ** 20


def _content_range(response):
    """(first byte, total size) of a 206 response, from Content-Range."""
    match = re.fullmatch(r"\s*bytes\s+(\d+)-\d+/(\d+|\*)\s*", response.headers.get("Content-Range") or "")
    if not match:
        return None, None
    return int(match[1]), (None if match[2] == "*" else int(match[2]))


def _gigabytes(size):
    return f"{size / 2 ** 30:.1f}"


def download_resumable(partial, open_from, label, progress=None, *, attempts=DOWNLOAD_ATTEMPTS):
    """Download into \\p partial, which a cancel or failure keeps: the next
    attempt or run asks for the rest (Range) and appends when the server
    answers 206, or starts over on 200. A network error mid-transfer is
    retried up to \\p attempts times, with a growing pause; \\p open_from(offset)
    opens the file afresh each time (a new session key)."""
    partial = Path(partial)
    progress = progress or (lambda _: None)
    retries = 0
    while True:
        offset = partial.stat().st_size if partial.exists() else 0
        try:
            response = open_from(offset)
        except urllib.error.HTTPError as error:
            if error.code == 416 and offset:
                # The server has nothing past what is kept: start again.
                partial.unlink(missing_ok=True)
                retries += 1
                if retries > attempts:
                    raise
                continue
            if error.code not in _RETRY_STATUS or retries >= attempts:
                raise
            retries += 1
            wait = _retry_after(error.headers)
            _pause(min(wait, MAX_RETRY_AFTER) if wait is not None else min(60, 5 * 2 ** retries))
            continue
        except SourceBlocked:
            raise
        except ValueError:
            raise
        except _NETWORK_ERRORS:
            if retries >= attempts:
                raise
            retries += 1
            _pause(min(60, 5 * 2 ** retries))
            continue
        try:
            with response:
                status = getattr(response, "status", None) or response.getcode()
                start, total = _content_range(response) if status == 206 else (None, None)
                if status == 206 and offset and start == offset:
                    mode = "ab"
                else:
                    mode, offset = "wb", 0
                    if status == 206:
                        # A range that does not continue the kept bytes.
                        partial.unlink(missing_ok=True)
                        raise ConnectionError("The server sent another part of the file")
                    length = response.headers.get("Content-Length")
                    total = int(length) if length and length.isdigit() else None
                done = offset
                reported = done - done % PROGRESS_STEP
                with partial.open(mode) as stream:
                    while True:
                        check_cancelled()
                        block = response.read(1024 * 1024)
                        if not block:
                            break
                        stream.write(block)
                        done += len(block)
                        if done - reported >= PROGRESS_STEP:
                            reported = done - done % PROGRESS_STEP
                            of = f" of {_gigabytes(total)}" if total else ""
                            progress(f"Downloading {label}: {_gigabytes(done)}{of} GB")
                if total is not None and done < total:
                    raise ConnectionError(f"The connection closed after {done:,} of {total:,} bytes")
                return partial
        except _NETWORK_ERRORS:
            if retries >= attempts:
                raise
            retries += 1
            _pause(min(60, 5 * 2 ** retries))


def _fetch_deadly_stream(entry, archive_dir, page, progress):
    archive_dir = Path(archive_dir)
    archive_dir.mkdir(parents=True, exist_ok=True)
    target = archive_dir / entry["filename"]
    replace = False
    if target.exists():
        if _verify_cached(entry, target):
            return target
        replace = True
    partial = archive_dir / (entry["filename"] + ".partial")
    download_resumable(partial, lambda offset: _open_deadly_stream(page, entry, offset),
                       wanted_download(entry), progress)
    try:
        return _publish(entry, partial, target, replace)
    except (ValueError, zipfile.BadZipFile, EOFError, zlib.error):
        # Complete, but not the file: the next run starts over.
        partial.unlink(missing_ok=True)
        raise


def fetch_archive(entry, archive_dir, progress=None):
    """Download \\p entry into the cache. Errors name the source page."""
    url = entry.get("download_url")
    page = entry.get("source_url") or url
    try:
        if not url or not entry.get("sha256"):
            deadly_stream = _deadly_stream_page(entry)
            if not deadly_stream:
                raise ValueError(f"Use the source page for {entry['filename']}")
            return _fetch_deadly_stream(entry, archive_dir, deadly_stream, progress)

        def download(stream):
            if not url.startswith("https://"):
                raise ValueError(f"Download requires HTTPS for {entry['filename']}")
            with _request(urllib.request.build_opener(), url) as response:
                if urlsplit(response.geturl()).scheme != "https":
                    raise ValueError(f"Insecure download redirect for {entry['filename']}")
                copy_stream(response, stream)

        return _commit(entry, archive_dir, download)
    except SetupCancelled:
        raise
    except SourceBlocked as error:
        raise SourceBlocked(f"{error} ({page})") from error
    except Exception as error:
        raise ValueError(f"{error} (source page: {page})") from error


NEXUS_NOTE = "On Nexus, use Manual download (a free Nexus account is needed)."


def downloads_needed(entries, reasons):
    """The text of download-errors.txt: one block per input still missing,
    naming the file to download, where, and why setup does not have it."""
    lines = ["Downloads needed", ""]
    if not entries:
        lines.append("None: every download is in place.")
    else:
        lines += [f"{len(entries)} files still need downloading. Download each one in your browser and keep it "
                  "intact, then select Set up and launch again (it looks in your Downloads folder) or import "
                  "the folder you saved them to.", ""]
    for entry in entries:
        wanted = wanted_download(entry)
        lines.append(wanted)
        if wanted != entry["filename"]:
            lines.append(f"  Setup keeps it as {entry['filename']}")
        lines.append(f"  Download from: {entry.get('source_url') or entry.get('search_url') or 'no source page recorded'}")
        for reason in reasons.get(entry["filename"]) or ["not found"]:
            lines.append("  Why: " + re.sub(r"\s*\n\s*", " ", str(reason)).strip())
        if urlsplit(entry.get("source_url") or "").netloc.endswith("nexusmods.com"):
            lines.append(f"  {NEXUS_NOTE}")
        lines.append("")
    return "\n".join(lines)


# Folders of archives the installer knows by name, besides the cache: the
# installer's bundled archives. Set by the installer.
REFERENCE_DIRS = []


def _duplicate_of(entry, selected_path, archive_dir):
    """The name of another input \\p selected_path is byte-identical to, if
    any: a file saved under the wrong name (the main mod as its patch)."""
    size = selected_path.stat().st_size
    own = entry["filename"].casefold()
    candidates = []
    for folder in (Path(archive_dir), *map(Path, REFERENCE_DIRS)):
        if folder.is_dir():
            candidates += [path for path in folder.iterdir()
                           if path.is_file() and not path.name.startswith(".")
                           and path.name.casefold() != own and path.resolve() != selected_path.resolve()
                           and path.stat().st_size == size]
    if not candidates:
        return None
    wanted = digest(selected_path)
    return next((path.name for path in candidates if digest(path) == wanted), None)


def import_archive(entry, selected_path, archive_dir, *, replace=False):
    selected_path = Path(selected_path)
    duplicate = _duplicate_of(entry, selected_path, archive_dir) if selected_path.is_file() else None
    if duplicate:
        raise ValueError(f"Selected {selected_path.name} is the same file as {duplicate}, another mod's archive. "
                         f"Download {wanted_download(entry)} from its own source page.")
    if selected_path.is_file() and still_downloading(selected_path):
        raise ValueError(f"{selected_path.name} is still downloading. Wait for the browser to finish, then try again.")
    # Another name is accepted only where the contents prove the file: a
    # pinned digest, or the digests of the files the recipe uses.
    if (not names_entry(selected_path.name, entry)
            and not entry.get("sha256") and not entry.get("flexible_format") and not entry.get("files")):
        raise ValueError(
            f"Expected {entry['filename']}. Confirm the version and variant on the source page; "
            f"if this is that file, rename it to {entry['filename']}."
        )

    def copy(stream):
        with selected_path.open("rb") as source:
            copy_stream(source, stream)

    try:
        return _commit(entry, archive_dir, copy, replace=replace)
    except (ValueError, zipfile.BadZipFile) as error:
        raise ValueError(f"Selected {selected_path.name}\nRequired {entry['filename']}\n\n{error}") from error


def _set_aside(file):
    """Move a cached input that turned out wrong out of the cache's way."""
    target = file.with_name(file.name + ".wrong-download")
    try:
        os.replace(file, target)
    except OSError:
        file.unlink(missing_ok=True)


def _archive_members(file, archive_format):
    """Member paths of an archive, without extracting it."""
    if archive_format == ".zip":
        with zipfile.ZipFile(file) as archive:
            return archive.namelist()
    tar = tar_path()
    if not tar:
        return None
    listing = extract_command([tar, "-tf", str(file)])
    if listing.returncode:
        # tar cannot read it to the end: a truncated or corrupted download.
        raise ValueError(DAMAGED)
    return listing.stdout.splitlines()


def _zip_member_digest(file, member):
    """SHA-256 of a zip member (by case-insensitive path), or None if absent."""
    with zipfile.ZipFile(file) as archive:
        wanted = member.casefold()
        info = next((info for info in archive.infolist()
                     if info.filename.replace("\\", "/").casefold() == wanted and not info.is_dir()), None)
        if info is None:
            return None
        hasher = hashlib.sha256()
        with archive.open(info) as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                check_cancelled()
                hasher.update(block)
        return hasher.hexdigest()


def _check_files(entry, file, archive_format, names):
    """An input with no digest of its own is known by the digests of files the
    recipe installs from it (entry "files": archive path -> SHA-256), taken
    from the verified archives: a different mod, version or option differs."""
    listed = {name.replace("\\", "/").rstrip("/").casefold(): name.replace("\\", "/").rstrip("/")
              for name in names or ()}
    for path, expected in entry["files"].items():
        try:
            if archive_format == ".zip":
                actual = _zip_member_digest(file, path)
            else:
                if names is not None and path.casefold() not in listed:
                    actual = None
                else:
                    member = listed.get(path.casefold(), path)
                    actual = _tar_member_digest(file, member)
                    if actual is None and names is not None:
                        raise ValueError(DAMAGED)
        except (zipfile.BadZipFile, EOFError, zlib.error) as error:
            raise ValueError(DAMAGED) from error
        if actual is None:
            raise ValueError(f"This download does not contain {path}, so it is not {entry['filename']} "
                             "(perhaps another mod's archive, or another version or option). "
                             f"Download {wanted_download(entry)} from its own source page.")
        if actual != expected.lower():
            raise ValueError(f"{path} in this download differs from the verified {entry['filename']} "
                             "(another version or option). "
                             f"Download {wanted_download(entry)} from its own source page.")


def _check_members(entry, file, archive_format):
    """At import, an archive must hold the folders the recipe uses, where an
    entry has no special layout (those are checked as they are unpacked)."""
    if not archive_format:
        return
    if entry.get("upstream") and _is_upstream_download(entry, file, archive_format):
        return  # The source's own download, already proved by its digests.
    files = entry.get("files") if not entry.get("sha256") else None
    special = ("upstream", "legacy_7z_sha256", "zip_prefix")
    check_members = not (any(entry.get(key) for key in special)
                         or entry.get("extract_root") == "k1hrm" or not entry.get("members"))
    if not files and not check_members:
        return
    names = _archive_members(file, archive_format)
    if files:
        _check_files(entry, file, archive_format, names)
    if names is None or not check_members:
        return
    paths = {PurePosixPath(name.replace("\\", "/").rstrip("/")).as_posix().casefold() for name in names}
    for member in entry["members"]:
        wanted = member.casefold().rstrip("/")
        if not any(path == wanted or path.startswith(wanted + "/") for path in paths):
            raise ValueError(f"This download does not contain {member}, so it is not {entry['filename']} "
                             "(perhaps another mod's archive, or another version or option). "
                             f"Download {wanted_download(entry)} from its own source page.")


def import_first(entry, paths, archive_dir, progress=lambda _: None):
    """Import the first of \\p paths (existing files only) that verifies as
    \\p entry. Returns the errors of the ones tried when none did; none
    when one did or no file exists."""
    errors = []
    for path in dict.fromkeys(Path(p) for p in paths):
        if not path.is_file():
            continue
        if still_downloading(path):
            errors.append(f"{path.name}: still downloading")
            continue
        progress(f"Importing {path.name}")
        try:
            import_archive(entry, path, archive_dir)
        except (ValueError, OSError) as error:
            errors.append(str(error))
        else:
            return []
    return errors


def _safe_member(name):
    if "\\" in name or ":" in name:
        raise ValueError(f"Invalid archive member: {name!r}")
    member = PurePosixPath(name)
    if member.is_absolute() or not member.parts or ".." in member.parts:
        raise ValueError(f"Invalid archive member: {name!r}")
    if any(_invalid_windows_part(part) for part in member.parts):
        raise ValueError(f"Invalid Windows archive member: {name!r}")
    return member


def _extract_zip(file, folder, prefix=None):
    with zipfile.ZipFile(file) as archive:
        seen = set()
        selected = []
        for info in archive.infolist():
            check_cancelled()
            member = _safe_member(info.filename)
            key = str(member).casefold()
            if key in seen or stat.S_ISLNK(info.external_attr >> 16):
                raise ValueError(f"Duplicate or linked member in {file.name}: {info.filename}")
            seen.add(key)
            if any(part.casefold() == "__macosx" or part.startswith("._") for part in member.parts):
                continue
            if prefix is None:
                selected.append((info, member))
            elif member != prefix and member.is_relative_to(prefix):
                selected.append((info, member.relative_to(prefix)))
        if prefix is not None and not selected:
            raise ValueError(f"{file.name} is missing archive folder {prefix}")
        for info, member in selected:
            check_cancelled()
            target = folder / member
            if info.is_dir():
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(info) as source, target.open("xb") as dest:
                    copy_stream(source, dest)


def _extract_tar(file, folder):
    tar = tar_path()
    if not tar:
        raise FileNotFoundError("Windows tar.exe is required for this archive.")
    # bsdtar refuses paths with '..' and symlink traversal by default. Only
    # regular files and directories are accepted before any write.
    listing = _run_tar([tar, "-tvf", str(file)], f"list {file.name}")
    if not listing.stdout or any(not line.startswith(("-", "d")) or " link to " in line
                                 for line in listing.stdout.splitlines()):
        raise ValueError(f"{file.name} contains unsupported entries")
    members = _run_tar([tar, "-tf", str(file)], f"list {file.name}")
    # Windows folders ignore case, so names differing only by case would overwrite each other.
    seen = set()
    for member in members.stdout.splitlines():
        key = str(_safe_member(member)).casefold()
        if key in seen:
            raise ValueError(f"Duplicate member in {file.name}: {member}")
        seen.add(key)

    def clear():
        for child in list(folder.iterdir()):
            shutil.rmtree(child) if child.is_dir() else child.unlink()
    _run_tar([tar, "-xf", str(file), "-C", str(folder)], f"extract {file.name}", before_retry=clear)


def _tar_failure(action, result):
    """What a failed tar run reports: everything it left, as the exit code
    alone (0xC0000142: it could not start) is often the only clue."""
    code = result.returncode
    lines = [f"Could not {action}: tar exited with {code} (0x{code & 0xFFFFFFFF:08X})",
             f"Command: {subprocess.list2cmdline(result.args)}"]
    for label, text in (("Output", result.stdout), ("Errors", result.stderr)):
        text = (text or "").strip()
        if text:
            lines.append(f"{label}: {text[-2000:]}")
    return "\n".join(lines)


class TarError(ValueError):
    """tar could not read or extract an archive."""


def _run_tar(command, action, *, attempts=3, before_retry=None):
    """Run tar; a run that fails without a word (the process did not start
    or was stopped from outside) is tried again, a reported error is not."""
    for attempt in range(attempts):
        result = extract_command(command)
        if not result.returncode:
            return result
        silent = not (result.stderr or "").strip()
        if not silent or attempt == attempts - 1:
            raise TarError(_tar_failure(action, result))
        check_cancelled()
        time.sleep(2 * (attempt + 1))
        if before_retry:
            before_retry()


@contextmanager
def _work_directory(extracted_dir, log):
    """A scratch folder beside \\p extracted_dir, removed afterwards. With
    BOTF_KEEP_WORK=1 a failed extraction's folder is kept for inspection."""
    temporary = Path(tempfile.mkdtemp(prefix="x", dir=extracted_dir.parent))
    try:
        yield temporary
    except BaseException:
        if os.environ.get("BOTF_KEEP_WORK") == "1":
            kept = extracted_dir.with_name(f"{extracted_dir.name}-failed-{temporary.name}")
            try:
                temporary.rename(kept)
                log(f"Kept the failed extraction for inspection: {kept}")
            except OSError as error:
                log(f"Could not keep the failed extraction ({error}); it is at {temporary}")
            raise
        shutil.rmtree(temporary, ignore_errors=True)
        raise
    shutil.rmtree(temporary, ignore_errors=True)


def unpack_archives(catalog, archive_dir, extracted_dir, log=print):
    archive_dir = Path(archive_dir).resolve()
    extracted_dir = Path(extracted_dir).resolve()
    missing = inspect_archives(catalog, archive_dir)
    if missing:
        raise FileNotFoundError(f"{len(missing)} archive inputs are missing, starting with {missing[0]['filename']}")
    if extracted_dir.exists():
        raise FileExistsError(f"Choose a new extraction directory: {extracted_dir}")
    extracted_dir.parent.mkdir(parents=True, exist_ok=True)
    with _work_directory(extracted_dir, log) as temporary:
        work = Path(temporary) / "mods"
        work.mkdir()
        for index, entry in enumerate(catalog, 1):
            check_cancelled()
            file = archive_dir / entry["filename"]
            archive_format = _verify(entry, file)
            size = file.stat().st_size
            # Big archives take minutes to extract; say so, so a slow step
            # does not look stuck.
            large = f" ({size / 2 ** 20:,.0f} MB, this can take a few minutes)" if size >= 100 * 2 ** 20 else ""
            log(f"Extracting [{index}/{len(catalog)}] {file.name}{large}")
            if file.suffix.lower() not in ARCHIVE_SUFFIXES:
                shutil.copy2(file, work / file.name)
                continue
            stem = entry.get("extract_root", file.stem)
            if PureWindowsPath(stem).name != stem or not stem or _invalid_windows_part(stem):
                raise ValueError(f"Invalid extraction root: {stem!r}")
            folder = work / stem
            folder.mkdir()
            try:
                if archive_format == ".zip" and entry.get("archive_reader") != "bsdtar":
                    prefix = entry.get("zip_prefix")
                    _extract_zip(file, folder, _safe_member(prefix) if prefix else None)
                else:
                    _extract_tar(file, folder)
            except (TarError, zipfile.BadZipFile, zlib.error, EOFError) as error:
                # A damaged download (a CRC error, a truncated rar): set it
                # aside so the next run asks for it again.
                _set_aside(file)
                raise ValueError(
                    f"{file.name} could not be extracted: the download is damaged or incomplete. "
                    f"It was set aside. Download {wanted_download(entry)} again from "
                    f"{entry.get('source_url') or 'its source page'}, then run setup again.\n\n{error}"
                ) from error
            upstream = entry.get("upstream")
            if upstream and _is_upstream_download(entry, file, archive_format):
                # The source's own download (_verify accepted it by digest): its
                # files go where the pinned repack keeps them.
                _lay_out_upstream(folder, upstream)
            if archive_format == ".7z" and entry.get("legacy_7z_sha256"):
                root = folder / stem
                for name, pattern in (("Party Selection", "po_*.tga"), ("Planet Icons", "lbl_*.tga")):
                    target = root / name
                    target.mkdir()
                    for texture in (root / "Override").glob(pattern):
                        texture.rename(target / texture.name)
            required = entry.get("members", [])
            if stem == "k1hrm" and required and not all((folder / member).exists() for member in required):
                nested = folder / stem
                if nested.is_dir() and all((nested / member).exists() for member in required):
                    for file in nested.iterdir():
                        file.rename(folder / file.name)
                    nested.rmdir()
            for member in required:
                if not (folder / _safe_member(member)).exists():
                    # A download of the wrong option or version: set it aside,
                    # so the next run asks for it again instead of reusing it.
                    _set_aside(file)
                    raise ValueError(f"{entry['filename']} is missing {member}. It was set aside; "
                                     "download it again with the option the source page names.")
        check_cancelled()
        work.rename(extracted_dir)
