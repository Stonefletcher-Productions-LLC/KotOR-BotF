"""What setup is doing, mod by mod: read from the installer's progress messages.

The installer reports progress as lines of text ("Downloading X",
"Extracting [14/199] X", the worker's "[52/203] Step"). SetupProgress turns
them into a status for every archive and a fraction for each stage and for
the whole setup, for the installer window to show. It has no UI of its own.
"""
from __future__ import annotations

from dataclasses import dataclass, field
import re

# Stages in order, with the share of the whole setup each takes (measured
# on a full install: downloads vary, unpacking and installing dominate).
STAGES = (
    ("download", "Getting archives", 0.15),
    ("copy", "Copying your game", 0.10),
    ("unpack", "Unpacking archives", 0.30),
    ("install", "Installing mods", 0.40),
    ("verify", "Verifying the game", 0.05),
)
STAGE_ORDER = {key: index for index, (key, _, _) in enumerate(STAGES)}
STAGE_TITLES = {key: title for key, title, _ in STAGES}

# Row statuses, and the colour group the window draws each in.
WAITING, ACTIVE, DONE, FAILED, NEEDED = "waiting", "active", "done", "failed", "needed"

_DOWNLOAD = re.compile(r"^(Downloading|Importing) (.+)$")
_EXTRACT = re.compile(r"^Extracting \[(\d+)/(\d+)\] (.+?)(?: \([\d,.]+ MB, this can take a few minutes\))?$")
_STEP = re.compile(r"^\[(\d+)/(\d+)\] (.+)$")
_CHECKED = re.compile(r"^Checked (\d+)")
_FINISHED = ("Installation passed verification", "Repair passed verification", "Verification passed")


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

    def __post_init__(self):
        missing = {entry["filename"] for entry in self.missing}
        self.rows = {}
        self.order = []
        self.step_archives = {}
        for entry in self.catalog:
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
        self.counts["download"].total = len(missing)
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
        elif first.startswith("Verifying the installed game"):
            self._enter("verify", changed)
        elif match := _CHECKED.match(first):
            self._enter("verify", changed)
            self.counts["verify"].done = int(match.group(1))
        elif first.startswith(_FINISHED):
            self._enter(None, changed)
            self.finished = True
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
        if self.stage is None:
            return 0.0
        current = STAGE_ORDER[self.stage]
        total = sum(weight for _, _, weight in STAGES)
        done = sum(weight for index, (_, _, weight) in enumerate(STAGES) if index < current)
        return (done + STAGES[current][2] * self.stage_fraction()) / total

    def stage_text(self):
        if self.finished:
            return "Done"
        if self.stage is None:
            return ""
        count = self.counts[self.stage]
        title = STAGE_TITLES[self.stage]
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
