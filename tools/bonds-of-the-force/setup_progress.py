"""What setup is doing, mod by mod: read from the installer's progress messages.

The installer reports progress as lines of text ("Downloading X",
"Extracting [14/199] X", the worker's "[52/203] Step"). SetupProgress turns
them into a status for every archive and a fraction for each stage and for
the whole setup, for the installer window to show. It has no UI of its own.
"""
from __future__ import annotations

from dataclasses import dataclass, field
import re

# Stages in the order setup runs them, with the share of the whole setup each
# takes (measured on a full install: downloads vary, unpacking and installing
# dominate, and reading back all 26 GB to verify takes five minutes or more). Archives are unpacked before the game is copied, so a bad archive
# stops setup before the long copy; the overall bar counts finished stages,
# so it only rises whichever order the messages arrive in.
STAGES = (
    ("download", "Getting archives", 0.15),
    ("unpack", "Unpacking archives", 0.30),
    ("copy", "Copying your game", 0.10),
    ("install", "Installing mods", 0.35),
    ("verify", "Verifying the game", 0.10),
)
STAGE_ORDER = {key: index for index, (key, _, _) in enumerate(STAGES)}
STAGE_TITLES = {key: title for key, title, _ in STAGES}

# Row statuses, and the colour group the window draws each in.
WAITING, ACTIVE, DONE, FAILED, NEEDED = "waiting", "active", "done", "failed", "needed"

_DOWNLOAD = re.compile(r"^(Downloading|Importing) (.+)$")
_EXTRACT = re.compile(r"^Extracting \[(\d+)/(\d+)\] (.+?)(?: \([\d,.]+ MB, this can take a few minutes\))?$")
_STEP = re.compile(r"^\[(\d+)/(\d+)\] (.+)$")
_CHECKED = re.compile(r"^Checked (\d+) files(?:, (\d+) bytes)?")
_COPIED = re.compile(r"^Copying your game: ([\d.]+) of ([\d.]+) GB")
_WAITING = re.compile(r"^\d+ archives? still needs? attention")
_FINISHED = ("Installation passed verification", "Repair passed verification", "Verification passed",
             "Existing setup passed verification")


@dataclass
class Row:
    filename: str
    label: str
    status: str = "Waiting"
    group: str = WAITING
    detail: str = ""


@dataclass
class StageCount:
    done: int = 0
    total: int = 0


@dataclass
class SetupProgress:
    catalog: list
    missing: list = field(default_factory=list)
    # A check of an existing setup: no archive rows, only the verify stage.
    verify_only: bool = False
    # Files the verifier checks, when known, for the verify stage's bar.
    verify_total: int = 0
    # Bytes the verifier reads, when known: the bar then follows bytes, as a
    # few huge files come first and a count of files would stall.
    verify_bytes: int = 0

    def __post_init__(self):
        missing = {entry["filename"] for entry in self.missing}
        self.rows = {}
        self.order = []
        self.step_archives = {}
        for entry in () if self.verify_only else self.catalog:
            name = entry["filename"]
            steps = entry.get("steps") or []
            row = Row(name, steps[0] if steps else name)
            if name in missing:
                row.status, row.group = "Needs download", NEEDED
            else:
                row.status, row.group = "Ready", WAITING
            self.rows[name] = row
            self.order.append(name)
            for step in steps:
                self.step_archives.setdefault(step, []).append(name)
        self.counts = {key: StageCount() for key, _, _ in STAGES}
        self.counts["download"].total = 0 if self.verify_only else len(missing)
        # The verify stage counts megabytes when the size is known, else files.
        self.counts["verify"].total = self.verify_bytes // 1_000_000 if self.verify_bytes else self.verify_total
        self._verify_files = 0
        self.completed = set()
        self.stage = None
        self.active = []
        self._step = None
        self.finished = False
        self.stopped = ""
        self.headline = ""

    # Reading messages.

    def update(self, message):
        """Read one progress message; returns the archive rows it changed."""
        first = message.splitlines()[0].strip() if message else ""
        changed = set()
        if match := _DOWNLOAD.match(first):
            self._enter("download", changed)
            self._finish_active(changed, "Downloaded" if match.group(1) == "Downloading" else "Imported")
            name = self._row_name(match.group(2))
            if name:
                self._activate(name, "Downloading" if match.group(1) == "Downloading" else "Importing", changed)
        elif first.startswith("Checking and copying your clean Steam install"):
            self._enter("copy", changed)
        elif match := _COPIED.match(first):
            self._enter("copy", changed)
            # Tenths of a gigabyte.
            self.counts["copy"] = StageCount(round(float(match.group(1)) * 10), round(float(match.group(2)) * 10))
        elif match := _EXTRACT.match(first):
            self._enter("unpack", changed)
            self._finish_active(changed, "Unpacked")
            index, total = int(match.group(1)), int(match.group(2))
            self.counts["unpack"] = StageCount(index - 1, total)
            name = self._row_name(match.group(3))
            if name:
                self._activate(name, "Unpacking", changed)
        elif first.startswith("Applying the recorded mods"):
            self._enter("install", changed)
        elif match := _STEP.match(first):
            self._enter("install", changed)
            index, total = int(match.group(1)), int(match.group(2))
            # The patcher's lines repeat the step they belong to: same step, nothing new.
            if (index, total) != self._step:
                self._step = (index, total)
                self._finish_active(changed, "Installed")
                self.counts["install"] = StageCount(index - 1, total)
                step = match.group(3)
                for name in self.step_archives.get(step, []):
                    self._activate(name, "Installing", changed, detail=step)
        elif first.startswith(("Verifying the installed game", "Checking existing game resources")):
            self._enter("verify", changed)
        elif match := _CHECKED.match(first):
            self._enter("verify", changed)
            self._verify_files = int(match.group(1))
            if self.verify_bytes and match.group(2):
                self.counts["verify"].done = int(match.group(2)) // 1_000_000
            elif not self.verify_bytes:
                self.counts["verify"].done = self._verify_files
        elif first.startswith(_FINISHED):
            self._enter(None, changed)
            self.finished = True
            self.stopped = ""
        elif _WAITING.match(first):
            # Setup returned to ask for downloads: nothing failed.
            self._enter(None, changed)
            self.stopped = "Waiting for downloads"
        if first:
            self.headline = first
        return changed

    def fail(self, message):
        """Setup stopped with an error: the rows it was working on failed."""
        changed = set()
        reason = (message or "").splitlines()[0][:200]
        for name in self.active:
            row = self.rows[name]
            row.status, row.group, row.detail = "Failed", FAILED, reason
            changed.add(name)
        self.active = []
        self.stopped = reason
        return changed

    def cancel(self):
        changed = set()
        for name in self.active:
            row = self.rows[name]
            row.status, row.group = "Stopped", WAITING
            changed.add(name)
        self.active = []
        self.stopped = "Cancelled"
        return changed

    # Fractions for the progress bars.

    def stage_fraction(self):
        if self.stage is None:
            return 1.0 if self.finished else 0.0
        count = self.counts[self.stage]
        return min(1.0, count.done / count.total) if count.total else 0.0

    def overall_fraction(self):
        if self.finished:
            return 1.0
        if self.verify_only:
            return self.stage_fraction() if self.stage == "verify" else 0.0
        weights = {key: weight for key, _, weight in STAGES}
        total = sum(weights.values())
        # Stages already passed count in full, whatever order they ran in.
        done = sum(weights[key] for key in self.completed if key != self.stage)
        if self.stage is not None:
            done += weights[self.stage] * self.stage_fraction()
        return min(1.0, done / total)

    def stage_text(self):
        if self.finished:
            return "Done"
        if self.stage is None:
            return ""
        count = self.counts[self.stage]
        title = STAGE_TITLES[self.stage]
        if self.stage == "copy" and count.total:
            return f"{title}: {count.done / 10:.1f} of {count.total / 10:.1f} GB"
        if self.stage == "verify" and count.total and self.verify_bytes:
            return (f"{title}: {min(count.done, count.total) / 1000:.1f} of {count.total / 1000:.1f} GB checked"
                    f" ({self._verify_files:,} files)")
        if self.stage == "verify" and count.total:
            return f"{title}: {min(count.done, count.total):,} of {count.total:,} files checked"
        if count.total:
            return f"{title}: {min(count.done + 1, count.total)} of {count.total}"
        if self.stage == "verify" and count.done:
            return f"{title}: {count.done:,} files checked"
        return title

    def summary(self):
        """How many archives are in each colour group."""
        groups = {}
        for row in self.rows.values():
            groups[row.group] = groups.get(row.group, 0) + 1
        return groups

    # Internals.

    def _enter(self, stage, changed):
        if stage == self.stage:
            return
        if self.stage is not None:
            self.completed.add(self.stage)
        if self.stage == "copy":
            count = self.counts["copy"]
            count.done = count.total
        if self.stage == "download":
            self._finish_active(changed, "Downloaded")
            self.counts["download"].done = self.counts["download"].total
        if self.stage == "unpack":
            self._finish_active(changed, "Unpacked")
            count = self.counts["unpack"]
            count.done = count.total
        if self.stage == "install":
            self._finish_active(changed, "Installed")
            count = self.counts["install"]
            count.done = count.total
        self.stage = stage

    def _activate(self, name, status, changed, *, detail=""):
        row = self.rows[name]
        row.status, row.group, row.detail = status, ACTIVE, detail
        if name not in self.active:
            self.active.append(name)
        changed.add(name)

    def _finish_active(self, changed, status):
        if self.stage == "download" and self.active:
            self.counts["download"].done += len(self.active)
        for name in self.active:
            row = self.rows[name]
            row.status, row.group, row.detail = status, DONE, ""
            changed.add(name)
        self.active = []

    def _row_name(self, text):
        text = text.strip()
        if text in self.rows:
            return text
        folded = text.casefold()
        for name in self.rows:
            if name.casefold() == folded:
                return name
        return None
