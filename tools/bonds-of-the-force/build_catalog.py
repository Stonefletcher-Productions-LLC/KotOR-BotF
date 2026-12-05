"""Build the acquisition catalog from the recovered handoff and recipe."""

import argparse
from collections import defaultdict
import csv
from difflib import SequenceMatcher
import html
import json
from pathlib import Path, PurePosixPath
import re
from urllib.parse import quote_plus, urlsplit
import zipfile


RELEASES = {
    "KOTOR1-Thematic-Companions_v1.0.1_spoiler-free.zip": (
        "KOTOR1-Thematic-Companions", "v1.0.1", "b8f90ea85065999949431e49372c154a97592d5b9aba59a9b66e0558ed960031"),
    "KOTOR1-Thematic-The-One_v1.0.2_spoiler-free.zip": (
        "KOTOR1-Thematic-The-One", "v1.0.2", "64dc3b013efd0ff69e2f86ed01ed4b07a73389797edc2f1034908e28ee4a3660"),
    "KOTOR1-Republic-Soldier_v1.4.0.zip": (
        "KOTOR1-Republic-Soldier", "v1.4.0", "8e38d79359888df01160929815dc8d87e82a6997ff1f79ea7f8615484581717e"),
    "KOTOR1-Security-Spikes_v1.2.2.zip": (
        "KOTOR1-Security-Spikes", "v1.2.2", "5619d0bb78cfe901568e880410dc004d029170223410a803ec9268df3e784407"),
    "KOTOR1-Mandalorian-Armor_v2.0.0.zip": (
        "KOTOR1-Mandalorian-Armor", "v2.0.0", "18af51ec23eac6e5ae95a27e1c985618e9fa7f5c68716a553e9fdd738a548969"),
}
# The source manifest omits the archive filenames for the second extraction
# run. For those steps the recipe fixes the extraction root and required
# members. The user can supply the original archive in any supported format.
SECOND_PASS = {
    "NO_Fighters.zip-90-v1-0": "https://www.nexusmods.com/kotor/mods/90",
    "RecruitT3M4Early": "https://deadlystream.com/files/file/1868-recruit-t3-m4-early/",
    "k1hrm": "https://deadlystream.com/files/file/1159-kotor-high-resolution-menus/",
    "movies": "https://deadlystream.com/files/file/2380-k1-cutscenes-rescaled/",
    "N_DarthMalak01.tga": "https://deadlystream.com/files/file/2787-cinemalak-hd-malak-retexture/",
    "USG1.2": "https://deadlystream.com/files/file/2302-unique-sith-governor/",
    "tar02_duelorg021.dlg": "https://drive.google.com/file/d/1NuewBFq390wkZuBkbJzN-mN4sIRlvXGd/view",
    "Vurt-Yavin Compatch": "https://mega.nz/file/QAhhFTzD#rxS91pehFgNP7xFh3DNnNFC1d_YelF43K4-q6mh8xfI",
    "JC's Fashion Line I - Cloaked Jedi Robes for K1 v1.4": "https://deadlystream.com/files/file/1378-jcs-fashion-line-i-cloaked-jedi-robes-for-k1/",
    "PLC_Sign": "https://deadlystream.com/files/file/2442-plc_sign/",
    "Kiosk HD 15.03.2024": "https://deadlystream.com/files/file/2277-kiosk-hd/",
    "Kiosk Model Fix K1": "https://deadlystream.com/files/file/2909-kiosk-model-fix-for-k1/",
    "non-game weapon": "https://deadlystream.com/files/file/2434-non-game-weapon/",
    "Davik HD": "https://deadlystream.com/files/file/2371-davik-hd/",
    "High quality skyboxes model fixes": "https://deadlystream.com/files/file/2796-high-quality-skyboxes-model-fixes-v10/",
    "RepTab HD": "https://deadlystream.com/files/file/2222-reptab-hd/",
    "Manaan taxi (English)": "https://deadlystream.com/files/file/2739-manaan-fast-travel-system/",
    "[K1]_Movie-Style_Holograms_For_Twisted_Rancor_Trio_Puzzle": "https://deadlystream.com/files/file/1736-movie-style-holograms-for-twisted-rancor-trio-puzzle/",
}
EXACT_NOTE = "Match the original filename, version and option on the source page."
FLEX_NOTE = ("The records preserve the required contents, but do not identify the exact archive. "
             "Choose the appropriate option and confirm against the listed recipe paths.")
# Fingerprint files: prefer ones small enough to hash quickly at import.
FINGERPRINT_LIMIT = 16 * 2 ** 20
FINGERPRINT_COUNT = 3
# Larger files that may make up three where too few small ones exist (16 MiB
# textures saved with a header), unless the archive is huge (the 15 GiB
# cutscenes, whose every member read scans the archive).
FINGERPRINT_TOP_UP_LIMIT = 64 * 2 ** 20
FINGERPRINT_TOP_UP_ARCHIVE_LIMIT = 2 * 2 ** 30
# Files in a patcher's folder that it does not install: read-mes, its tools.
PATCHER_EXTRAS = {".rtf", ".txt", ".exe", ".pdf", ".doc", ".docx", ".md", ".jpg", ".jpeg", ".png", ".url"}
FINGERPRINT_COMMENT = (
    "Files that identify each input with no SHA-256 of its own: up to three files the recipe installs from it "
    "(the largest of at most 16 MB, else the smallest), at their paths in the archive, with their SHA-256. "
    "build_catalog applies them as the entry's files (and members when it has none); import refuses an "
    "archive whose copies differ, so another mod, version or option saved under the name is caught before "
    "replay. Generated from the verified archives with build_catalog.py --fingerprints-from.")


def flexible_note(entry):
    """What to get for an entry the source may serve in any archive format."""
    stem = Path(html.unescape(entry["filename"])).stem
    return (f"Download {stem} from the source page. A .zip, .rar or .7z version of it is fine; "
            "setup checks the files it needs.")


def normalize(value):
    return " ".join(re.findall(r"[a-z0-9]+", html.unescape(value).lower()))


def guide_sections(path):
    raw = path.read_text(encoding="utf-8-sig")
    headings = list(re.finditer(r"<h3\b[^>]*>(.*?)</h3>", raw, re.S))
    sections = []
    for index, heading in enumerate(headings):
        section = raw[heading.end():headings[index + 1].start() if index + 1 < len(headings) else len(raw)]
        title = html.unescape(re.sub(r"<[^>]+>", "", heading[1])).strip()
        links = []
        for url, label in re.findall(r'<a\b[^>]*href="([^"]+)"[^>]*>(.*?)</a>', section, re.S):
            url = html.unescape(url)
            parts = urlsplit(url)
            if parts.hostname in ("deadlystream.com", "www.nexusmods.com", "github.com",
                                  "drive.google.com", "mega.nz", "www.moddb.com", "www.gamefront.com"):
                source = parts._replace(scheme="https").geturl()
                link = {"url": source, "label": html.unescape(re.sub(r"<[^>]+>", "", label)).strip()}
                if source not in {i["url"] for i in links}:
                    links.append(link)
        if links:
            sections.append((title, links))
    return sections


def candidates(names, sections):
    best = []
    wanted = [normalize(name) for name in names]
    for title, links in sections:
        t = normalize(title)
        if not t:
            continue
        names_to_compare = [t, *[normalize(link["label"]) for link in links]]
        score = max(SequenceMatcher(None, n, candidate).ratio()
                    for n in wanted for candidate in names_to_compare if candidate)
        if score >= .64:
            best.append((score, title, links))
    result = {}
    for _, title, links in sorted(best, key=lambda row: (-row[0], row[1]))[:3]:
        for link in links:
            result.setdefault(link["url"], {"url": link["url"], "label": f"{title} | {link['label']}"})
    return list(result.values())[:8]


def build(records, recipe):
    with (records / "archive-inventory.tsv").open(encoding="utf-8-sig") as source:
        original = {Path(row["original_archive_filename"]).stem: row["original_archive_filename"]
                    for row in csv.DictReader(source, delimiter="\t")}
    sections = guide_sections(records / "k1_full.html")
    contexts = defaultdict(set)
    members = defaultdict(set)
    for step in json.loads(recipe.read_text(encoding="utf-8")):
        for op in step["operations"]:
            if "source" in op:
                root, *rest = PurePosixPath(op["source"]).parts
                contexts[root].add(step["name"])
                if rest:
                    members[root].add("/".join(rest))
    inputs = []
    for root, names in contexts.items():
        loose = Path(root).suffix.lower() in (".tga", ".dlg")
        manual_format = root not in original and not loose and root != "movies"
        filename = original.get(root, root if loose else root + ".zip")
        if root == "movies":
            filename = "k1rs_30fps_1920x1080.7z"
        item = {
            "filename": filename,
            "extract_root": root,
            "steps": sorted(names),
            "members": sorted(members[root]),
            "flexible_format": manual_format,
            "source_url": None,
            "source_candidates": [],
            "note": FLEX_NOTE if manual_format else EXACT_NOTE,
        }
        if root == "qel-droma-robes":
            # The ZIP repeats a long folder name twice. Strip those containers
            # before writing files to stay within Windows path limits.
            folder = "Effixian's Qel-Droma Robes Reskin for JC's Cloaked Jedi Robes"
            filename = original[folder]
            item.update(filename=filename, zip_prefix=f"{folder}/{folder}",
                        members=["g_a_jedirobe06.uti"], flexible_format=False, note=EXACT_NOTE)
        if filename in RELEASES:
            slug, version, digest = RELEASES[filename]
            repo = "https://github.com/JCarter426/" + slug + "/releases/"
            item.update(source_url=repo + "tag/" + version, sha256=digest,
                        download_url=repo + "download/" + version + "/" + filename)
        elif root in SECOND_PASS:
            item["source_url"] = SECOND_PASS[root]
            if root == "USG1.2":
                item["sha256"] = "aae6e798f2d08177de076598e31c77b82b6f9b81ae2f76ebf03ac6c0ca7e6a39"
            if root == "movies":
                # Read the upstream 7z metadata without fetching its payload.
                # All 61 top-level movies match the recorded 1920x1080 movie
                # group by filename, size and CRC32. The baseline group itself
                # matches the kit's historical SHA-256 receipt.
                item["source_attachment_id"] = "94572"
                item["note"] = ("Download the 1920x1080, 30 fps archive (15.43 GiB) and import "
                                "it directly. The installer uses the standard movies and skips "
                                "the optional subtitles and legal screens.")
        else:
            # Nexus mod IDs are encoded in the original download filenames.
            # They identify the mod page, while the rest of the filename
            # identifies the required variant.
            match = re.search(r"-(\d+)-(?:\d+-)+\d{10}$", root)
            if match:
                item["source_url"] = "https://www.nexusmods.com/kotor/mods/" + match[1]
            else:
                item["source_candidates"] = candidates([root, *names], sections)
                top = item["source_candidates"]
                if len(top) == 1 and any(normalize(n) == normalize(top[0]["label"].split(" | ")[0]) for n in names):
                    item["source_url"] = top[0]["url"]
            if root.startswith("K1_Community_Patch"):
                item["source_url"] = "https://deadlystream.com/files/file/1258-kotor-1-community-patch/"
        item["search_url"] = "https://www.google.com/search?q=" + quote_plus("KotOR mod " + html.unescape(filename))
        inputs.append(item)
    return inputs


def apply_permission_sources(entries, permissions):
    by_name = {row["filename"]: row for row in permissions["archives"]}
    for entry in entries:
        row = by_name.get(entry["filename"])
        if not row:
            continue
        if row.get("source_url") and not entry["source_url"]:
            entry["source_url"] = row["source_url"]
        if row.get("sha256") and row["status"] == "cleared":
            if entry.get("sha256") and entry["sha256"] != row["sha256"]:
                raise ValueError(f"Conflicting upstream SHA-256 for {entry['filename']}")
            entry["sha256"] = row["sha256"]
        if row.get("source_attachment_id"):
            entry["source_attachment_id"] = row["source_attachment_id"]


def apply_upstream_source(entry, source):
    """A pinned input's public source (upstream-sources.json): its page and
    release, and when the source serves it under another name or layout,
    that exact download as an alternative the installer accepts by digest."""
    entry["source_url"] = source["source_url"]
    if source.get("source_release_id"):
        entry["source_release_id"] = source["source_release_id"]
    upstream = source.get("upstream")
    if upstream:
        entry["upstream"] = upstream
        release = " (an older release: use the Download link on the linked version)" if source.get("source_release_id") else ""
        entry["note"] = (f"Download {upstream['filename']} from the source page{release}. "
                         "Setup checks it and uses the files the build needs; do not run the mod's own installer.")
    elif "deadlystream.com" not in source["source_url"]:
        entry["note"] = f"Download {entry['filename']} from the source page and import it."


def apply_fingerprints(entry, fingerprints):
    """An input with no SHA-256 is known by the digests of files it holds."""
    files = fingerprints.get(entry["filename"])
    if entry.get("sha256") or not files:
        entry.pop("files", None)
        return
    entry["files"] = dict(files)
    if not entry.get("members"):
        entry["members"] = list(files)


def apply_source_candidates(entry):
    """With a confirmed source page, other guessed pages only mislead (the
    Ithorian compatch listed the main mod's page first): keep only that one."""
    if entry.get("source_url"):
        entry["source_candidates"] = [candidate for candidate in entry.get("source_candidates", [])
                                      if candidate["url"] == entry["source_url"]]


def apply_flexible_note(entry):
    """A flexible-format entry without a pinned alternative takes the file in
    any archive format: say which file, and that its format does not matter."""
    if entry.get("flexible_format") and not entry.get("upstream"):
        entry["note"] = flexible_note(entry)


def recipe_operations(recipe):
    """The recipe's operations that read an input, by the input's extraction
    root: the first component of each operation's source path."""
    operations = defaultdict(list)
    for step in json.loads(Path(recipe).read_text(encoding="utf-8")):
        for operation in step["operations"]:
            if "source" in operation:
                root, *rest = PurePosixPath(operation["source"]).parts
                operations[root].append((operation, "/".join(rest)))
    return operations


def archive_listing(file):
    """(path, size) of each file in an archive, in archive order."""
    import acquire
    if zipfile.is_zipfile(file):
        with zipfile.ZipFile(file) as archive:
            return [(info.filename.replace("\\", "/"), info.file_size)
                    for info in archive.infolist() if not info.is_dir()]
    tar = acquire.tar_path()
    names = acquire.extract_command([tar, "-tf", str(file)])
    details = acquire.extract_command([tar, "-tvf", str(file)])
    if names.returncode or details.returncode:
        raise ValueError(f"tar cannot read {file}")
    files = []
    for name, line in zip(names.stdout.splitlines(), details.stdout.splitlines()):
        match = re.match(r"^(\S)\S*\s+\d+\s+\S+\s+\S+\s+(\d+)\s", line)
        if match and match[1] == "-" and not name.endswith("/"):
            files.append((name, int(match[2])))
    return files


def used_files(entry, operations, listing):
    """Files of the archive the recipe installs: a copy takes a folder's own
    files (as replay does), a patch its tslpatchdata, a file itself, any other
    operation everything under its source."""
    from replay import SKIP_EXTENSIONS, matches
    prefix = (entry.get("zip_prefix") or "").strip("/")
    sizes = dict(listing)
    folded = {path.casefold(): path for path in sizes}

    def archive_path(rest):
        for base in ([prefix] if prefix else []) + ["", entry["extract_root"]]:
            path = "/".join(part for part in (base, rest) if part)
            if not path or path.casefold() in folded or any(
                    key.startswith(path.casefold() + "/") for key in folded):
                return path
        return None

    used = {}
    for operation, rest in operations:
        for candidate in (rest, html.unescape(rest)):
            base = archive_path(candidate)
            if base is not None:
                break
        else:
            continue
        lower = base.casefold()
        for key, path in folded.items():
            name = PurePosixPath(path).name
            if operation["action"] == "file":
                keep = key == lower
            elif operation["action"] == "copy":
                keep = (PurePosixPath(key).parent.as_posix() == lower if lower else "/" not in key)
                keep = keep and (operation.get("raw") or (PurePosixPath(name).suffix.lower() not in SKIP_EXTENSIONS
                                                          and not name.startswith("._")))
                keep = keep and (not operation.get("only") or matches(name, operation["only"]))
                keep = keep and not matches(name, operation.get("exclude", ()))
            elif operation["action"] == "patch":
                keep = (key.startswith((lower + "/" if lower else "") + "tslpatchdata/")
                        and PurePosixPath(name).suffix.lower() not in PATCHER_EXTRAS)
            else:
                keep = ((not lower or key.startswith(lower + "/"))
                        and PurePosixPath(name).suffix.lower() not in SKIP_EXTENSIONS)
            if keep and sizes[path]:
                used[path] = sizes[path]
    return used


def pick_fingerprint_files(used, *, top_up=True):
    """Up to three files: the largest of at most 16 MiB (topped up with the
    smallest larger ones up to 64 MiB), else the smallest. Plain ASCII paths
    first, which every tar reads back by name."""
    def plain(path):
        return path.isascii()
    small = [path for path, size in used.items() if size <= FINGERPRINT_LIMIT]
    if not small:
        return sorted(used, key=lambda path: (not plain(path), used[path], path))[:FINGERPRINT_COUNT]
    ranked = sorted(small, key=lambda path: (not plain(path), -used[path], path))[:FINGERPRINT_COUNT]
    if top_up and len(ranked) < FINGERPRINT_COUNT:
        larger = sorted((path for path, size in used.items()
                         if FINGERPRINT_LIMIT < size <= FINGERPRINT_TOP_UP_LIMIT),
                        key=lambda path: (not plain(path), used[path], path))
        ranked += larger[:FINGERPRINT_COUNT - len(ranked)]
    return ranked


def make_fingerprints(catalog, recipe, archives, log=print):
    """Digests of the fingerprint files of every input without a SHA-256,
    read from the verified archives in \\p archives."""
    import acquire
    operations = recipe_operations(recipe)
    result = {}
    for entry in catalog:
        if entry.get("sha256") or Path(entry["filename"]).suffix.lower() not in acquire.ARCHIVE_SUFFIXES:
            continue
        file = Path(archives) / entry["filename"]
        listing = archive_listing(file)
        chosen = pick_fingerprint_files(used_files(entry, operations.get(entry["extract_root"], []), listing),
                                        top_up=file.stat().st_size < FINGERPRINT_TOP_UP_ARCHIVE_LIMIT)
        if not chosen:
            log(f"No recipe files found in {entry['filename']}")
            continue
        digests = {}
        for path in chosen:
            if zipfile.is_zipfile(file):
                digests[path] = acquire._zip_member_digest(file, path)
            else:
                digests[path] = acquire._tar_member_digest(file, path)
            if not digests[path]:
                raise ValueError(f"Could not read {path} from {file}")
        result[entry["filename"]] = digests
        log(f"{entry['filename']}: {len(digests)} files")
    return result


def refresh(catalog, fingerprints, previous=None):
    """Re-apply the generated parts to an existing catalog: fingerprints
    (members taken from earlier fingerprints are replaced), source
    candidates and flexible-format notes."""
    previous = previous or {}
    for entry in catalog:
        old = previous.get(entry["filename"])
        if old is not None and entry.get("members") == list(old):
            entry["members"] = []
        if entry.get("files") and entry.get("members") == list(entry["files"]):
            entry["members"] = []
        apply_fingerprints(entry, fingerprints)
        apply_source_candidates(entry)
        apply_flexible_note(entry)
    return catalog


def finalize(entries, confirmed, upstream_sources, fingerprints):
    for entry in entries:
        if entry["filename"] in confirmed:
            entry["source_url"] = confirmed[entry["filename"]]
        if entry["extract_root"] == "Random HD UI Elements":
            entry.update(
                filename="Random HD UI Elements.zip",
                source_url="https://deadlystream.com/files/file/1909-random-hd-ui-elements/",
                sha256="aa8f838577c67e7b0fdf728855bf204874964bf75af43a16422cfded3e6a849e",
                legacy_7z_sha256="ed3b856a66b8b97d17cef858ec6ed402d451f1dfea9ea835376c8735967f620d",
                note="Choose the main Random HD UI Elements.zip. The optional T3-M4 Request.zip is a different download.",
                search_url="https://www.google.com/search?q=KotOR+mod+Random+HD+UI+Elements.zip",
            )
        # Single files have no archive structure to check: pin the bytes the
        # build installs, so a saved sign-in page or a partial download is
        # refused at import rather than at the final verification.
        if entry["filename"] == "tar02_duelorg021.dlg":
            entry.update(sha256="6ebb0b909c4ac7496971e3cc1320ce14b04fc67aec167f0feeb0e332181aff57")
        if entry["filename"] == "N_DarthMalak01.tga":
            entry.update(sha256="04160ed9e2eef2c88a3ed644ec2be24e5cd765f67a7cca35106be062e20358cd")
        if entry["filename"] in upstream_sources:
            apply_upstream_source(entry, upstream_sources[entry["filename"]])
        if entry["filename"] == "Taris_Reskin-10-1-0.zip":
            entry.update(
                archive_reader="bsdtar",
                sha256="10b7632787e36921ea5111e22baf1c544a13b80d4769d860b13c396d9c0e17f5",
            )
        if entry["filename"] == "K1 Twi'lek Male NPC Diversity.7z":
            entry.update(
                source_url="https://deadlystream.com/files/file/2228-kotor-1-twilek-male-npc-diversity/?changelog=4943",
                source_release_id="4943",
                sha256="f5da0ee1823feeba8e881dd5626361f6bd4d0e5e6d8c0764ca45e5c6c6f69fc4",
                note="Download v1.1.7. The later release moves the required texture option.",
            )
        apply_fingerprints(entry, fingerprints)
        apply_source_candidates(entry)
        apply_flexible_note(entry)
    return entries


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("records", type=Path, nargs="?")
    parser.add_argument("--recipe", type=Path, default=Path(__file__).with_name("replay-recipe.json"))
    parser.add_argument("--output", type=Path, default=Path(__file__).with_name("archive-catalog.json"))
    parser.add_argument("--permissions", type=Path, default=Path(__file__).with_name("permissions.json"))
    parser.add_argument("--fingerprints-from", type=Path, metavar="ARCHIVES",
                        help="regenerate member-fingerprints.json from the verified archives")
    parser.add_argument("--refresh", action="store_true",
                        help="re-apply fingerprints, source candidates and notes to the existing catalog")
    args = parser.parse_args()
    fingerprint_path = Path(__file__).with_name("member-fingerprints.json")
    previous = json.loads(fingerprint_path.read_text(encoding="utf-8"))["inputs"]
    if args.fingerprints_from:
        catalog = json.loads(args.output.read_text(encoding="utf-8"))
        generated = make_fingerprints(catalog, args.recipe, args.fingerprints_from)
        fingerprint_path.write_text(json.dumps({"_comment": FINGERPRINT_COMMENT, "inputs": generated},
                                               indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    if args.refresh or args.fingerprints_from:
        catalog = json.loads(args.output.read_text(encoding="utf-8"))
        fingerprints = json.loads(fingerprint_path.read_text(encoding="utf-8"))["inputs"]
        refresh(catalog, fingerprints, previous)
        args.output.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        print(f"{len(catalog)} input entries, {sum(bool(i.get('files')) for i in catalog)} with file digests")
        return
    if not args.records:
        parser.error("records is required to build the catalog")
    result = build(args.records, args.recipe)
    if args.permissions.is_file():
        apply_permission_sources(result, json.loads(args.permissions.read_text(encoding="utf-8")))
    confirmed = json.loads(Path(__file__).with_name("confirmed-source-pages.json").read_text(encoding="utf-8"))
    upstream_sources = json.loads(
        Path(__file__).with_name("upstream-sources.json").read_text(encoding="utf-8"))["inputs"]
    fingerprints = json.loads(
        Path(__file__).with_name("member-fingerprints.json").read_text(encoding="utf-8"))["inputs"]
    finalize(result, confirmed, upstream_sources, fingerprints)
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(result)} input entries, {sum(bool(i['source_url']) for i in result)} source pages, "
          f"{sum(bool(i['download_url']) for i in result if 'download_url' in i)} exact direct downloads")


if __name__ == "__main__":
    main()
