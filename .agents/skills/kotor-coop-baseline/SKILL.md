---
name: kotor-coop-baseline
description: Stabilize and validate this repository's modded KotOR co-op engine, preserve campaign evidence, and maintain its public GitHub tracker before beginning the separate two-player/four-character mode.
---

# KotOR co-op baseline

Use this for engine fixes, mod compatibility, campaign regression and project
tracking in this repository. Follow the user's current scope; this skill does not
authorize a release, public publication or unrelated machine changes.

## Development order

First establish stable base co-op with the user's exact installed mod stack.
Only after the baseline acceptance gates pass, create a separate branch from the
accepted revision for two human players, each owning one additional companion.
Do not treat a larger party limit, a successful checkpoint or green unit tests as
full campaign acceptance. Keep the accepted base independently usable.

Read [the baseline matrix](../../../docs/dev/coop-baseline-validation.md) for
campaign gates and evidence requirements. Read
[the mod audit](../../../docs/dev/mod-compatibility.md) when investigating assets
or claiming compatibility. Read [testing](../../../docs/TESTING.md) and
[co-op](../../../docs/COOP.md) for harness/protocol behavior. Keep transient results
in these project records and GitHub issues, not in this skill.

## Isolate execution and protect originals

- Read `E:/DEV-ENVIRONMENT.md`; keep checkouts, build output and scratch on E:.
- Use CLI, connected APIs and the headless engine control port. Do not interrupt
  the user's desktop apps or existing browser sessions. If a genuinely visual
  check is needed, coordinate an authorized isolated route and distinguish it
  from headless behavioral evidence.
- Read game assets through isolated test copies. Keep each peer's runtime/save
  directory separate. Never overwrite the original installation or single-player
  saves to make a test pass. Record and compare original-save hashes.
- Agree on one owner for a build/output directory and for each running peer.
  Assign unique loopback control ports and runtime directories; do not repoint or
  issue mutating commands to another agent's peer. Coordinate shutdown/rebuild
  before replacing binaries. Stop only processes started for this task.

## Test the actual lifecycle

The control port accepts a command before its asynchronous gameplay action may
finish. Wait on observable state, not merely `ok=true` or a fixed sleep.

- For normal dialogue acceptance, wait for `entryEnded=true`, `autoPick=false`
  and a visible reply before `pickreply`. Do not fast-forward a scene and call
  the result ordinary player behavior. After dialogue, verify participants are
  released and the next legitimate interaction starts.
- Container and Security actions can be queued before a trigger opens dialogue.
  Test interruption during navigation and safe resumption afterward; commands
  must not silently replace the conversation screen or skip its end scripts.
- Resolve each save's current index with `listgames`; a semantic save slot is not
  a stable list index. Wait for durable publication before reloading.
- For earlier-clock or same-session reload bugs, keep the host session and guest
  connected. Rehosting/restarting can erase the failing state and invalidate the
  test. Confirm generation/module agreement, then check the guest command result
  and actual host/replica state. Preserve legitimate active cinematic locks.
- Use normal walking, interaction and ready checks for campaign traversal.
  Teleports, warps, forced quest globals and spawned actors are diagnostic setup;
  label that evidence separately from playable progression.
- Assert peer convergence, ownership, inventory/equipment and quest state across
  load/rejoin/forced-party boundaries. A token reconnect alone is insufficient.

## Bind claims to frozen inputs

Record source revision (and any uncommitted patch identity), executable hash and
build/protocol string, asset/mod-manifest hashes on both peers, checkpoint identity,
commands, expected/actual results and final outcome. Freeze code and assets before
an integration sweep; later changes invalidate affected acceptance evidence.
Retain concise per-scenario receipts before reusing mutable logs/output folders.

Inventory actual files and install order, not just remembered mod names. Distinguish
data/script mods from original-executable hooks or patches. A successful handshake
only certifies resources the current fingerprint implementation actually covers.
Never publish copyrighted assets or raw saves as test fixtures; create synthetic
regressions. Keep VM behavior tests independent of compensating test-compiler code.

## GitHub and public progress tracking

Maintain actionable GitHub issues with observed reproduction, affected inputs,
acceptance criteria, owner/status, linked changes and verification evidence. Search
for an existing issue before filing a duplicate. Distinguish written, built,
unit-tested, integration-verified and accepted; keep blockers open until their
criteria are met. Update the baseline tracker when findings or status change.

Read [tracker instructions](../../../docs/tracker/README.md) before changing its
data or workflow. Generate the public-facing self-contained artifact with authenticated
GitHub access only in the build environment. Never place a token in browser code,
enable public Pages or change visibility
without the user's explicit publication decision. The repository is public;
review titles and curated receipts as public content. Exclude raw issue bodies,
comments, personal metadata and proprietary files from the artifact.

Keep the snapshot date honest on refresh failure. Curated evidence gates and the
accepted revision/manifest control baseline acceptance; closed issue counts and
unit-test totals do not. Report concrete completed work, current blockers and the
next test rather than speculative delivery estimates.
