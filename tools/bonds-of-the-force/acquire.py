"""Collect exact-name mod inputs in a dedicated cache before modifying the game."""

from contextvars import ContextVar
import hashlib
import html
from http.cookiejar import CookieJar
import json
import os
from pathlib import Path, PurePosixPath, PureWindowsPath
import shutil
import stat
import subprocess
import tempfile
import re
from urllib.parse import parse_qs, urlsplit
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
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True, errors="replace") as process:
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
    upstream = entry.get("upstream")
    if upstream:
        names.append(upstream["filename"])
    return names


def _upstream_format(entry, file, archive_format):
    """The format of the source's own download of a repacked input, when
    \\p file is that exact download (its recorded SHA-256); otherwise None.
    A mod build may pin a repack of a mod whose source now serves the same
    files under another name, format and folder layout."""
    upstream = entry.get("upstream")
    if not upstream or not archive_format:
        return None
    if Path(upstream["filename"]).suffix.lower() != archive_format:
        return None
    return archive_format if digest(file) == upstream["sha256"] else None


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
    if archive_format != suffix and _upstream_format(entry, file, archive_format):
        # The source's own download, verified by its digest: unpack_archives
        # lays its files out as the pinned repack has them.
        return archive_format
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
        _verify(entry, pending)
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
    if (parts.scheme == "https" and parts.netloc == "deadlystream.com"
            and re.fullmatch(r"/files/file/[\w%-]+/", parts.path)
            and not entry.get("flexible_format")):
        return parts._replace(query="", fragment="").geturl()
    return None


def can_fetch(entry):
    return bool((entry.get("download_url") and entry.get("sha256")) or _deadly_stream_page(entry))


def _request(opener, url, referer=None):
    headers = {"Cache-Control": "no-cache"}
    if referer:
        headers["Referer"] = referer
    return opener.open(urllib.request.Request(url, headers=headers), timeout=45)


def _same_deadly_stream_page(url, page_url):
    url_parts = urlsplit(url)
    parts = urlsplit(page_url)
    return ((url_parts.scheme, url_parts.netloc, url_parts.path) == (parts.scheme, parts.netloc, parts.path)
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
        raise ValueError(f"Source offered {name}. Find the recorded version of {entry['filename']} in your browser.")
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
        if link and parse_qs(urlsplit(link).query).get("version") == [str(revision)]:
            with _request(opener, link, release_page) as response:
                if _copy_deadly_stream_file(response, entry, stream):
                    return
        raise ValueError(f"Open the source and download the recorded release of {entry['filename']}.")
    control = _download_link(markup, page_url, "Download this file")
    if control:
        with _request(opener, control, page_url) as response:
            if _copy_deadly_stream_file(response, entry, stream):
                return
            listing = response.read(4 * 1024 * 1024).decode("utf-8", "replace")
        for section in re.split(r"<h4\b", listing, flags=re.I)[1:]:
            title, _, remainder = section.partition("</h4>")
            label = html.unescape(re.sub(r"<[^>]+>", "", title.split(">", 1)[-1])).strip()
            if not names_entry(label, entry):
                continue
            link = _download_link(remainder, page_url, "Download")
            if link:
                with _request(opener, link, page_url) as response:
                    if _copy_deadly_stream_file(response, entry, stream):
                        return
    raise ValueError(f"Complete the download for {entry['filename']} in your browser and import it.")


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


def import_archive(entry, selected_path, archive_dir, *, replace=False):
    selected_path = Path(selected_path)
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
    listing = extract_command([tar, "-tvf", str(file)])
    if listing.returncode:
        raise ValueError(f"Could not list {file.name}: {listing.stderr.strip()}")
    if not listing.stdout or any(not line.startswith(("-", "d")) or " link to " in line
                                 for line in listing.stdout.splitlines()):
        raise ValueError(f"{file.name} contains unsupported entries")
    members = extract_command([tar, "-tf", str(file)])
    members.check_returncode()
    # Windows folders ignore case, so names differing only by case would overwrite each other.
    seen = set()
    for member in members.stdout.splitlines():
        key = str(_safe_member(member)).casefold()
        if key in seen:
            raise ValueError(f"Duplicate member in {file.name}: {member}")
        seen.add(key)
    result = extract_command([tar, "-xf", str(file), "-C", str(folder)])
    if result.returncode:
        raise ValueError(f"Could not extract {file.name}: {result.stderr.strip()}")


def unpack_archives(catalog, archive_dir, extracted_dir, log=print):
    archive_dir = Path(archive_dir).resolve()
    extracted_dir = Path(extracted_dir).resolve()
    missing = inspect_archives(catalog, archive_dir)
    if missing:
        raise FileNotFoundError(f"{len(missing)} archive inputs are missing, starting with {missing[0]['filename']}")
    if extracted_dir.exists():
        raise FileExistsError(f"Choose a new extraction directory: {extracted_dir}")
    extracted_dir.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="x", dir=extracted_dir.parent, ignore_cleanup_errors=True) as temporary:
        work = Path(temporary) / "mods"
        work.mkdir()
        for index, entry in enumerate(catalog, 1):
            check_cancelled()
            file = archive_dir / entry["filename"]
            archive_format = _verify(entry, file)
            log(f"Extracting [{index}/{len(catalog)}] {file.name}")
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
            if upstream and archive_format != Path(entry["filename"]).suffix.lower():
                # The source's own download (_verify accepted it by digest): its
                # files go where the pinned repack keeps them.
                prefix = folder / _safe_member(upstream["prefix"])
                staging = folder.with_name(folder.name + ".upstream")
                folder.rename(staging)
                prefix.parent.mkdir(parents=True)
                staging.rename(prefix)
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
                    raise ValueError(f"{entry['filename']} is missing {member}. Check the download option.")
        check_cancelled()
        work.rename(extracted_dir)
