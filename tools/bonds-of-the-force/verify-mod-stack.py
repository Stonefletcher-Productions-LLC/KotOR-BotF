"""Compare an installed game's resources with the recorded BoTF baseline."""
import argparse
import hashlib
import json
import stat
import time
from collections import Counter, defaultdict
from pathlib import Path


PROGRESS_SECONDS = 1.0


def audit(game, scope, *, groups=None):
    rows = {}
    # Progress goes by bytes read, about once a second: the first folders hold
    # few, very large files (data, movies), so a count of files alone sits
    # still for half the check and then races.
    checked = 0
    last_report = time.monotonic()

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
            digest = hashlib.sha256()
            size = 0
            with file.open("rb") as stream:
                for block in iter(lambda: stream.read(1024 * 1024), b""):
                    digest.update(block)
                    size += len(block)
                    checked += len(block)
                    report()
            rows[key] = [key, size, digest.hexdigest()]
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
    try:
        count, digest = audit(args.game, manifest["scope"], groups=groups)
    except (OSError, ValueError) as error:
        parser.exit(2, f"Could not finish checking resources: {error}\n")
    if count == expected["files"] and digest == expected["manifest_sha256"]:
        print(f"Matches the recorded reference ({count} files).")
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
