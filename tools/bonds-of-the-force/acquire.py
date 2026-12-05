"""Collect exact-name mod inputs in a dedicated cache before modifying the game."""

from contextlib import contextmanager
from contextvars import ContextVar
import hashlib
import html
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
import urllib.error
import urllib.request
import zipfile


CATALOG = Path(__file__).with_name("archive-catalog.json")
ARCHIVE_SUFFIXES = {".zip", ".rar", ".7z"}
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
DOS_DEVICE_NAMES = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$",
                    *(f"{prefix}{number}" for prefix in ("COM", "LPT") for number in "123456789\u00b9\u00b2\u00b3")}


def _invalid_windows_part(part):
    return (any(char in '<>:"|?*' or ord(char) < 32 for char in part)
            or part.endswith((" ", "."))
            or part.split(".", 1)[0].rstrip().upper() in DOS_DEVICE_NAMES)


def digest(path):
    checksum = hashlib.sha256()
    with path.open("rb") as source:
        while True:
            check_cancelled()
            block = source.read(1024 * 1024)
            if not block:
                return checksum.hexdigest()
            checksum.update(block)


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


def _commit(entry, archive_dir, write, *, replace=False):
    archive_dir = Path(archive_dir)
    archive_dir.mkdir(parents=True, exist_ok=True)
    target = archive_dir / entry["filename"]
    if target.exists() and not replace:
        try:
            _verify(entry, target)
        except (OSError, ValueError, zipfile.BadZipFile):
            replace = True
        else:
            return target
    descriptor, name = tempfile.mkstemp(prefix=".download-", dir=archive_dir)
    pending = Path(name)
    try:
        with os.fdopen(descriptor, "wb") as stream:
            write(stream)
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
    finally:
        pending.unlink(missing_ok=True)


def _deadly_stream_page(entry):
    parts = urlsplit(entry.get("source_url") or "")
    # A flexible-format entry may be any archive under its name, so only one
    # with a pinned alternative (upstream, by digest) is fetched for the player.
    if (parts.scheme == "https" and parts.netloc == "deadlystream.com"
            and re.fullmatch(r"/files/file/[\w%-]+/", parts.path)
            and (not entry.get("flexible_format") or entry.get("upstream"))):
        return parts._replace(query="", fragment="").geturl()
    return None


def can_fetch(entry):
    return bool((entry.get("download_url") and entry.get("sha256")) or _deadly_stream_page(entry))


_RETRY_STATUS = {429, 500, 502, 503, 504}


def _request(opener, url, referer=None, *, attempts=3):
    """A source request, retried after a pause when the server is busy or the
    connection drops (a site throttling a run of downloads)."""
    headers = {"Cache-Control": "no-cache"}
    if referer:
        headers["Referer"] = referer
    for attempt in range(attempts):
        try:
            return opener.open(urllib.request.Request(url, headers=headers), timeout=45)
        except urllib.error.HTTPError as error:
            if error.code not in _RETRY_STATUS or attempt == attempts - 1:
                raise
        except (urllib.error.URLError, TimeoutError, ConnectionError):
            if attempt == attempts - 1:
                raise
        check_cancelled()
        time.sleep(5 * 3 ** attempt)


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


def _copy_deadly_stream_file(response, entry, stream):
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
    copy_stream(response, stream)
    return True


def _download_deadly_stream(page_url, entry, stream):
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(CookieJar()))
    revision = entry.get("source_release_id")
    if revision and not str(revision).isdigit():
        raise ValueError(f"Invalid Deadly Stream release ID: {revision}")
    release_page = f"{page_url}?changelog={revision}" if revision else page_url
    with _request(opener, release_page) as response:
        markup = response.read(4 * 1024 * 1024).decode("utf-8", "replace")
    if revision:
        link = _download_link(markup, page_url, "Download")
        if (link and parse_qs(urlsplit(link).query).get("version") == [str(revision)]
                and _download_offered(opener, link, release_page, page_url, entry, stream)):
            return
        raise ValueError(f"Download {wanted_download(entry)} from the older release linked on the source page "
                         f"(release {revision}), then import it.")
    control = _download_link(markup, page_url, "Download this file")
    if control and _download_offered(opener, control, page_url, page_url, entry, stream):
        return
    raise ValueError(f"Download {wanted_download(entry)} from the source page in your browser, then import it.")


def _download_offered(opener, url, referer, page_url, entry, stream):
    """Follow a release's download control: one file is the download; a
    release of several files lists them, and the one the entry names is it."""
    with _request(opener, url, referer) as response:
        if _copy_deadly_stream_file(response, entry, stream):
            return True
        listing = response.read(4 * 1024 * 1024).decode("utf-8", "replace")
    for section in re.split(r"<h4\b", listing, flags=re.I)[1:]:
        title, _, remainder = section.partition("</h4>")
        label = html.unescape(re.sub(r"<[^>]+>", "", title.split(">", 1)[-1])).strip()
        if not names_entry(label, entry):
            continue
        link = _download_link(remainder, page_url, "Download")
        if link:
            with _request(opener, link, referer) as response:
                if _copy_deadly_stream_file(response, entry, stream):
                    return True
    return False


def fetch_archive(entry, archive_dir):
    url = entry.get("download_url")
    if not url or not entry.get("sha256"):
        page = _deadly_stream_page(entry)
        if not page:
            raise ValueError(f"Use the source page for {entry['filename']}")
        return _commit(entry, archive_dir, lambda stream: _download_deadly_stream(page, entry, stream))

    def download(stream):
        if not url.startswith("https://"):
            raise ValueError(f"Download requires HTTPS for {entry['filename']}")
        with _request(urllib.request.build_opener(), url) as response:
            if urlsplit(response.geturl()).scheme != "https":
                raise ValueError(f"Insecure download redirect for {entry['filename']}")
            copy_stream(response, stream)

    return _commit(entry, archive_dir, download)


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
    if (not names_entry(selected_path.name, entry)
            and not entry.get("sha256") and not entry.get("flexible_format")):
        raise ValueError(
            f"Expected {entry['filename']}. Confirm the version and variant on the source page."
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
    tar = shutil.which("tar.exe") or shutil.which("tar")
    if not tar:
        return None
    listing = extract_command([tar, "-tf", str(file)])
    return listing.stdout.splitlines() if not listing.returncode else None


def _check_members(entry, file, archive_format):
    """At import, an archive must hold the folders the recipe uses, where an
    entry has no special layout (those are checked as they are unpacked)."""
    special = ("upstream", "legacy_7z_sha256", "zip_prefix")
    if (not archive_format or any(entry.get(key) for key in special)
            or entry.get("extract_root") == "k1hrm" or not entry.get("members")):
        return
    names = _archive_members(file, archive_format)
    if names is None:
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
    tar = shutil.which("tar.exe")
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


def _run_tar(command, action, *, attempts=3, before_retry=None):
    """Run tar; a run that fails without a word (the process did not start
    or was stopped from outside) is tried again, a reported error is not."""
    for attempt in range(attempts):
        result = extract_command(command)
        if not result.returncode:
            return result
        silent = not (result.stderr or "").strip()
        if not silent or attempt == attempts - 1:
            raise ValueError(_tar_failure(action, result))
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
            if archive_format == ".zip" and entry.get("archive_reader") != "bsdtar":
                prefix = entry.get("zip_prefix")
                _extract_zip(file, folder, _safe_member(prefix) if prefix else None)
            else:
                _extract_tar(file, folder)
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
