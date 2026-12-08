# Upstream pull requests

We develop on top of McChaffeeFAF/reone `coop/next`. Work that is engine-level rather
than campaign-level goes back to that fork as small, single-subject PRs instead of
drifting inside our tree. This page records what is open, what we deliberately did
not send, and how to keep the two trees close enough to merge.

As of **8 December 2026**. Update it when a PR merges, is dropped, or is replaced.

## How these are kept

- Every branch starts at the current `upstream/coop/next`, never at `main`. A branch
  cut from `main` drags our campaign work with it and is not reviewable upstream.
- One subject per PR, with the tests that exercise it. Upstream runs its own full
  co-op gate suite on top of each PR, so a PR that touches their harness or their
  gate scripts has to leave those behaving exactly as they were.
- The branch lives in this repository as `upstream/<subject>` and is pushed to
  `Stonefletcher-Productions-LLC/KotOR-BotF`, not to McChaffeeFAF/reone. His PRs are
  opened against `McChaffeeFAF/reone:coop/next`.
- When a PR merges into `coop/next`, it comes back with the next `coop/next`
  integration. Do not re-land the same change in `main` by hand; that is how the two
  trees get two versions of one fix.

## Open now

All were opened from the fork's `coop/next` and none has merged yet; several are
waiting on his batched gate run rather than on review.

| PR | Branch here | What it carries |
| --- | --- | --- |
| [#5](https://github.com/McChaffeeFAF/reone/pull/5) | `upstream/approved-travel-voters` | Pending joins cannot vote on or trap campaign travel. He asked for the `config.k1` → `config.files` rename after the fingerprint change; the branch has it. |
| [#9](https://github.com/McChaffeeFAF/reone/pull/9) | `upstream/coopserver-hardening` | Join-code service limits slow clients; the TURN secret stays off coturn's command line. |
| [#10](https://github.com/McChaffeeFAF/reone/pull/10) | `upstream/packaging-script-fixes` | Linux setup stops cleanly without a game folder; packaging script slips. |
| [#11](https://github.com/McChaffeeFAF/reone/pull/11) | `upstream/dialogue-and-forced-move-fixes` | A walk the player queued stops when full-screen dialogue opens; authored walks and barks continue; forced moves carry restrained creatures. Harness `moveto`/`movetoobject` stay diagnostic orders: not user actions, and still queue during dialogue, or the gate scripts walk the party into a wall. |
| [#12](https://github.com/McChaffeeFAF/reone/pull/12) | `upstream/campaign-credits` | The campaign credits play on a co-op guest. |
| [#13](https://github.com/McChaffeeFAF/reone/pull/13) | `upstream/restored-regression-tests` | Gameplay regression tests that were kept off are back on. |
| [#14](https://github.com/McChaffeeFAF/reone/pull/14) | `upstream/saved-player-replica-key` | A saved host player binds to the guest party object. |
| [#18](https://github.com/McChaffeeFAF/reone/pull/18) | `upstream/opening-hold-through-movie` | The opening conversation stays held through a movie that plays as the module opens. |
| [#19](https://github.com/McChaffeeFAF/reone/pull/19) | `upstream/unfocused-guest-keeps-running` | A guest keeps running while its window has no focus. |
| [#20](https://github.com/McChaffeeFAF/reone/pull/20) | `upstream/guest-host-movies` | The host's movies play on a guest from start to end. His review points were addressed; he asked for a rebase after #18 lands. |
| [#21](https://github.com/McChaffeeFAF/reone/pull/21) | `upstream/caps-lock-free-look` | Caps Lock is KotOR's free-look, and the camera always comes back to the character. |
| [#22](https://github.com/McChaffeeFAF/reone/pull/22) | `upstream/furniture-aware-placement` | A player's character is kept out of furniture when it is placed. |
| [#23](https://github.com/McChaffeeFAF/reone/pull/23) | `upstream/confirmpopup-without-icon` | `showConfirm` passed `nullptr` where `show` takes a `const std::string &`. Split out of #11 at his request. |
| [#24](https://github.com/McChaffeeFAF/reone/pull/24) | `upstream/transport-close-flush` | A quitting side flushes its goodbye and closes before the listen socket and the library go; a closed connection's unread messages are emitted ahead of its `Disconnected`. Without both, a guest sits out the timeout and then reconnects to a game that has ended. |

## Deliberately not sent

- **Stealth perception re-check.** #11 originally re-ran sight detection for a
  stealthed creature already seen, and reported the sighting lost when it failed.
  His review showed it changes single-player behaviour — an enemy can lose a
  stealthed player at point-blank for up to 20 s — and asked for evidence that the
  original game does this. We have none, so it is out of #11 and not sent as its own
  PR. Do not re-add it to a PR without that evidence.
- **Prediction, snapshot pacing, fingerprint cache, UPnP/PCP/NAT-PMP, guest log
  sharing, Paired Mode content.** Not portable: they depend on files that exist only
  downstream (`cooppredict`, `portmapping`, `routermapping`, `cooplogshare`) or on a
  fingerprint implementation that has already diverged. These are fork features, not
  engine fixes, and stay here.

## Drift in the other direction

`coop/next` also carries engine work we do not have, including his Review A1–A6,
B1–B5 and C batches and "Preserve guest movement, script XP and normal level-up
recovery". Those reach `main` only through an integration branch, and until they do,
the same defects get fixed twice in two shapes. Check `coop/next` before fixing
something that looks like an upstream bug.
