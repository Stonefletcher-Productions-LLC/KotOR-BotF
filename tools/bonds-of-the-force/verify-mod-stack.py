"""Compare an installed game's resources with the recorded BoTF baseline."""
import argparse
import hashlib
import json
import os
import stat
import time
from collections import Counter, defaultdict
from pathlib import Path


PROGRESS_SECONDS = 1.0
# A file changed this recently may still be being written: always read it.
RECENT_CHANGE_NS = 2_000_000_000
CACHE_HEADER = "botf-verify-cache-v1"


if os.name == "nt":
    import ctypes
    from ctypes import wintypes

    class _BasicInfo(ctypes.Structure):
        _fields_ = [("CreationTime", ctypes.c_longlong), ("LastAccessTime", ctypes.c_longlong),
                    ("LastWriteTime", ctypes.c_longlong), ("ChangeTime", ctypes.c_longlong),
                    ("FileAttributes", wintypes.DWORD)]

    _kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _kernel32.CreateFileW.restype = wintypes.HANDLE
    _kernel32.CreateFileW.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                      wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    _kernel32.GetFileInformationByHandleEx.argtypes = (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p,
                                                       wintypes.DWORD)
    _kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
    _INVALID = wintypes.HANDLE(-1).value

    def _change_time(path):
        """NTFS change time (100 ns units), which a restored write time does not hide; None if unavailable.
        Opened for attributes only, so antivirus does not scan the file."""
        handle = _kernel32.CreateFileW(str(path), 0x80, 7, None, 3, 0x02000000, None)
        if handle in (None, _INVALID):
            return None
        try:
            info = _BasicInfo()
            if not _kernel32.GetFileInformationByHandleEx(handle, 0, ctypes.byref(info), ctypes.sizeof(info)):
                return None
            return info.ChangeTime
        finally:
            _kernel32.CloseHandle(handle)
else:
    def _change_time(path):
        return os.stat(path).st_ctime_ns


def file_stamp(path):
    """What identifies a file's contents without reading them: size, write and
    change times, volume and file id. None when the file system gives no file
    id or change time; such a file is always read."""
    try:
        info = os.stat(path)
        change = _change_time(path)
    except OSError:
        return None
    if not info.st_ino or change is None:
        return None
    return (info.st_size, info.st_mtime_ns, change, info.st_dev, info.st_ino)


def _recent(stamp, scan_start_ns):
    """Changed within RECENT_CHANGE_NS of the scan's start (write time in ns; on
    Windows the change time is in 100 ns units since 1601)."""
    write = stamp[1]
    change = stamp[2]
    if os.name == "nt":
        change = (change - 116444736000000000) * 100
    return scan_start_ns - max(write, change) < RECENT_CHANGE_NS


def load_cache(path):
    """{key: (stamp, size, sha256)} from an earlier verified check; empty when absent or unreadable."""
    entries = {}
    if path is None:
        return entries
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except (OSError, UnicodeDecodeError):
        return entries
    if not lines or lines[0] != CACHE_HEADER:
        return entries
    for line in lines[1:]:
        parts = line.split("\t")
        if len(parts) != 8:
            continue
        try:
            stamp = tuple(int(value) for value in parts[1:6])
            size = int(parts[6])
        except ValueError:
            continue
        if len(parts[7]) == 64:
            entries[parts[0]] = (stamp, size, parts[7])
    return entries


def save_cache(path, entries):
    """Write the cache atomically; a failure only means the next check reads everything."""
    temporary = path.with_name(path.name + ".tmp")
    try:
        with temporary.open("w", encoding="utf-8", newline="\n") as stream:
            stream.write(CACHE_HEADER + "\n")
            for key in sorted(entries):
                stamp, size, sha = entries[key]
                stream.write("\t".join((key, *map(str, stamp), str(size), sha)) + "\n")
        temporary.replace(path)
    except OSError:
        try:
            temporary.unlink()
        except OSError:
            pass


def audit(game, scope, *, groups=None, cache=None, stamps=None):
    """Check every file in scope. With cache ({key: (stamp, size, sha256)}),
    a file whose stamp matches its entry, and that did not change in the last
    moments, is not read again. stamps, when given, collects the stamp, size
    and digest of every file for the next check."""
    rows = {}
    # Progress goes by bytes checked, about once a second: the first folders
    # hold few, very large files (data, movies), so a count of files alone sits
    # still for half the check and then races.
    checked = 0
    last_report = time.monotonic()
    scan_start = time.time_ns()

    def report(force=False):
        nonlocal last_report
        now = time.monotonic()
        if force or now - last_report >= PROGRESS_SECONDS:
            last_report = now
            print(f"Checked {len(rows)} files, {checked} bytes", flush=True)

    for name in scope:
        path = game / name
        files = path.rglob("*") if path.is_dir() else (path,)
        for file in files:
            if not file.is_file():
                continue
            key = file.relative_to(game).as_posix().lower()
            if key in rows:
                raise ValueError(f"Case-colliding resource: {key}")
            before = file_stamp(file) if (cache is not None or stamps is not None) else None
            known = cache.get(key) if cache and before else None
            if known and known[0] == before and not _recent(before, scan_start):
                size, sha = known[1], known[2]
                checked += size
            else:
                digest = hashlib.sha256()
                size = 0
                with file.open("rb") as stream:
                    for block in iter(lambda: stream.read(1024 * 1024), b""):
                        digest.update(block)
                        size += len(block)
                        checked += len(block)
                        report()
                sha = digest.hexdigest()
                # A file that changed while it was read is never remembered.
                if before is not None and file_stamp(file) != before:
                    before = None
            rows[key] = [key, size, sha]
            if stamps is not None and before is not None and not _recent(before, scan_start):
                stamps[key] = (before, size, sha)
            report()
    report(force=True)
    manifest = hashlib.sha256()
    group_hashes = defaultdict(hashlib.sha256)
    group_counts = Counter()
    for key in sorted(rows):
        line = json.dumps(rows[key], ensure_ascii=False, separators=(",", ":"))
        encoded = line.encode("utf-8") + b"\n"
        manifest.update(encoded)
        if groups is not None:
            group = key.split("/", 1)[0] if "/" in key else "<root>"
            group_hashes[group].update(encoded)
            group_counts[group] += 1
    if groups is not None:
        groups.update(
            (group, {"files": group_counts[group], "manifest_sha256": digest.hexdigest()})
            for group, digest in group_hashes.items()
        )
    return len(rows), manifest.hexdigest()


def report_groups(observed, expected):
    empty = {"files": 0, "manifest_sha256": hashlib.sha256().hexdigest()}
    for group in sorted(observed.keys() | expected.keys()):
        actual = observed.get(group, empty)
        reference = expected.get(group, empty)
        if all(actual[key] == reference[key] for key in empty):
            continue
        print(f"  {group}: {actual['files']} files, expected {reference['files']}")
        print(f"    Observed SHA-256: {actual['manifest_sha256']}")
        print(f"    Expected SHA-256: {reference['manifest_sha256']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="Path to the installed KotOR 1 folder")
    parser.add_argument("--cache", type=Path,
                        help="File remembering the digests of files from the last check that matched the "
                             "reference, so unchanged files are not read again; rewritten after a match")
    parser.add_argument("--full", action="store_true",
                        help="Read every file even when --cache remembers it (the cache is still rewritten)")
    args = parser.parse_args()
    try:
        if not stat.S_ISDIR(args.game.stat().st_mode):
            parser.error(f"KotOR 1 folder is not a directory: {args.game}")
    except FileNotFoundError:
        parser.error(f"KotOR 1 folder does not exist: {args.game}")
    except OSError as error:
        parser.error(f"Cannot access KotOR 1 folder {args.game}: {error}")
    for name in ("chitin.key", "dialog.tlk"):
        path = args.game / name
        try:
            if not stat.S_ISREG(path.stat().st_mode):
                parser.error(f"Expected a KotOR 1 file at {path}")
        except FileNotFoundError:
            parser.error(f"Choose the KotOR 1 folder containing chitin.key and dialog.tlk. Missing: {path}")
        except OSError as error:
            parser.error(f"Cannot access KotOR 1 file {path}: {error}")
    manifest = json.loads(Path(__file__).with_name("mod-stack-manifest.json").read_text(encoding="utf-8"))
    expected = next(receipt for receipt in manifest["receipts"] if receipt["role"] == "source")
    groups = {}
    cache = None if args.cache is None or args.full else load_cache(args.cache)
    stamps = {} if args.cache is not None else None
    try:
        count, digest = audit(args.game, manifest["scope"], groups=groups, cache=cache, stamps=stamps)
    except (OSError, ValueError) as error:
        parser.exit(2, f"Could not finish checking resources: {error}\n")
    if count == expected["files"] and digest == expected["manifest_sha256"]:
        print(f"Matches the recorded reference ({count} files).")
        if stamps is not None:
            # Only a check that matched is remembered.
            save_cache(args.cache, stamps)
            if cache:
                reused = sum(1 for key, entry in stamps.items() if key in cache and cache[key][0] == entry[0])
                print(f"{reused} unchanged files were not read again.")
        return 0
    print(f"Different from the recorded reference ({count} files, expected {expected['files']}).")
    print(f"Observed SHA-256: {digest}")
    print(f"Expected SHA-256: {expected['manifest_sha256']}")
    if expected.get("groups"):
        print("Resource groups with differences:")
        report_groups(groups, expected["groups"])
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
