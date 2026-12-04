# Stable modded co-op acceptance

Tracking: [campaign, networking, and release acceptance #7](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/7).
The two-player/four-character mode tracked in [#8](https://github.com/stonefletcher/KotOR-BotF/issues/8)
merged in [PR #61](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/pull/61)
and passed a scoped two-PC Windows LAN test in the KotOR I Taris hideout.
[Campaign validation for both layouts #29](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/29) remains open.

## Original save check after the hub tests

On 2 December 2026, the original Steam installation and both retained test
copies had identical contents in all 25 save directories. A read-only SHA-256
comparison covered 125 save files and the Steam cloud metadata file at the root.
The test host saved and loaded its checkpoints in a separate runtime directory.

## Migration trial (#40) on 2026-12-02

An isolated three-way port onto `McChaffeeFAF/reone` `coop/next`
(`4b0f05cfa11aa048a88e3e7b14626d722b2f154f`, protocol 21) completed on local
branch `migration/mcchaffee-reone` (`a95979aa5`, runtime
`reone-coop/p21/28dc7cfaedeed13e`, engine SHA-256
`1947DE3936C9D362991F408A1130F660ECE1180F67611DC701BA38B746D79141`). These
protocol-21 trial receipts are separate from the v0.5.2 (`p17`) baseline above
and do **not** yet represent an accepted replacement engine:

- **Core modded K1 UI fix:** Caught and fixed an upstream `0xC0000005` crash when
  modded K1 `Override/equip.gui` omits optional `BTN_CHARLEFT`/`BTN_CHARRIGHT`
  party arrows (added null guards + `P3Menus` regression test).
- **Automated suites:** Local workstation passed **4,142 native tests** (13
  skipped, 0 failed), **13/13 Python `coopserver`** tests, tracker checks, and
  CLI policy refusals (`--dedicated`, `--coop-mode free`). Second Windows PC
  `SF-NODE-01` validated `b9822f474`: focused filter 361/361 (1 skip), `P3Menus`
  8/8, standalone native suite 4,139 passed (13 skipped, 2 hardcoded
  build-machine path tests), and staged two-process `tar_m03aa` loopback on
  modded K1 (`115` snapshots, `0` violations, guest `t3m4` moved `2.0000 m`).
- **Staged `#41` courtyard rubble retest (copied genuine save 38, `danm14aa`):**
  In local two-process loopback (`a95979aa5`, guest controlling `cand`),
  ordinary ground-Z movement crossed the previously blocking rubble to
  `(257.19, 117.657)` in 2 seconds and `click man14aa_door03 now` walked Bastila
  ~140 m continuously to `(122.29, 98.79)` where Bastila's `k_hbas_dialog`
  triggered and replicated cleanly (`3,879` snapshots applied, `0` dropped, `0`
  violations, `46/46` bound replicas). A later two-PC Ethernet replay on
  `e91578834` took the party through the Enclave and boarded the Ebon Hawk
  normally. Both peers saw the earned Canderous/Bastila banter. The physical
  guest regained Canderous after the scene and after save reload, then returned
  to the Enclave. The original rubble obstruction remains open in
  [#41](https://github.com/stonefletcher/KotOR-BotF/issues/41).

## Earned Dantooine checkpoint on 2026-12-02

A host continued genuine retained save 25 through Padawan promotion and Vandar's
ruins mission on engine SHA-256
`C2F49E98EEA28E7B35AF35660A7C0CB00294C0A43900AF9AE921093CE452CF44`
(runtime `reone-coop/p17/781e651087df7c22`). A physical LAN guest joined in the
ruins and controlled Canderous through ordinary guardian combat, both terminal
puzzles and the K1CP Star Map scene. The guest's retreat allowed knocked-out host
characters to recover before the second guardian was defeated. Normal healing,
shields, grenades and earned level-ups were used; no plot edits, warps, forced
wins or early dialogue skips were used.

After the scene, observed values were `K_STAR_MAP=10`, `DAN_STARMAP_DONE=true`,
`DAN_BASTILA_AT_JEDI=false` and `G_Banter6=false`. Semantic saves 33?37 reached
DurableSuccess; save 37 retains the genuinely earned first map. Return navigation
then stalled near courtyard rubble. Save 38 preserves that state, and reloading
37 reproduced the obstruction on the known outbound route in reverse.
The host stopped this run at the courtyard without reaching the Hawk. The
later Ethernet replay reached the Hawk through the Enclave. The cause of the
original obstruction remains open in
[navigation issue #41](https://github.com/stonefletcher/KotOR-BotF/issues/41).
Local receipt for the original run is
`run/hub-acceptance/organic-star-map-progress-result.json`.

This run predates [ownership fix #37](https://github.com/stonefletcher/KotOR-BotF/issues/37).
It exposed host item input reaching guest-owned Canderous after automatic leader
selection on knockout. Fix `71b4b10` has separate native UI regression coverage
and an installed diagnostic guest-movement check; neither is a corrected replay
of this organic campaign encounter.

## Evidence audited on 2026-12-01

These are local development receipts, outside the repository; they contain no
redistributable game assets. Paths below are relative to the developer's
`E:/GameModding/KOTOR_Work/coop/` directory. Both peers ran on one PC against isolated
game copies. None of this establishes two-computer or Internet compatibility.

| Scenario | Evidence | Observed result and limit |
|---|---|---|
| Opening tutorial | `run/campaign/CAMPAIGN-TEST-REPORT.md` | The historical probe used some fast-forwarded dialogue and left Trask in conversation. Party selection placed characters off the floor. A subsequent normal two-process run passed through the first door, as recorded in issues #2 and #3. |
| Guest combat | `run/campaign/fresh-combat-result.json` | Accepted guest attack, host damage and guest HP agreement, target dead/removed, XP 27,210 -> 27,360 in `tar_m09aa`. This was a fresh session; it does not clear the earlier-clock failure. |
| Natural area exit | `run/campaign/transition-result.json` | Guest accepted the ready check; host and guest reached `danm14aa` from `danm13`. No warp or instant-door shortcut was used for this result. |
| Save/reload and rejoin | `run/campaign/courtyard-save-result.json` | Passed courtyard position/equipment restoration, guest generation follow and recovery of the same character after disconnect. One checkpoint, not all save/scene states. |
| Original saves | `run/campaign/original-saves-verification.json` | 125 files matched the initial baseline, with zero differences at that run. Repeat after later validation; this is not a permanent guarantee. |
| Retail-save binding | `run/fixed-test/summary.json` | Build `reone-coop/p16/168fa2aa0499ba81`: `danm13`, 71 host load keys; Carth movement/local model and equipment agreed, no unbound objects, zero protocol violations, guest scripts suppressed. The probe also checks saved-door replication using an explicit position setup; that door check is not natural traversal acceptance. |

The historical campaign report identifies build `reone-coop/p16/f5e2b841da74b59e`.
It must not be attributed to a newer revision without rerunning. Local
`evidence.jsonl` and `engine.log` files are reused; they can contain later runs or
be overwritten. The historical JSONL also has an interleaved malformed record.
Preserve a concise per-scenario receipt with the exact build, asset manifest,
commands, assertions and terminal result before reusing an output directory.

## Acceptance matrix

Status means **passed on the recorded candidate**, **failed**, **partial**, or
**untested**. A fix with passing synthetic tests remains partial until its retail
scenario passes. Reset affected rows when engine or mod inputs change.

| Gate | Required exercise and pass criteria | Current status |
|---|---|---|
| Input identity | Record source commit, executable hash, protocol/build identity, mod manifest digest, peer asset equality, game variant and settings. Preserve originals. | Partial; exact mod reconciliation in #6. |
| Endar Spire | Fresh game, normal reply timing, locker/equipment, Trask follow-up and party selection, normal doors/combat, Trask departure and escape pod to Taris. No reload/warp/coordinate/global workaround. | Partial. A same-PC run on SF-NODE-01 with `e91578834` verified Trask recruitment, guest control and the first door. Both peers entered the Starboard Section after the story released Trask. The escape pod and Taris arrival still need a continuous opening replay. [Campaign tracker #7](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/7) |
| Taris | Apartment arrivals, recruitment/replacement, Lower/Undercity quests, swoop rescue, Sith base, Davik and escape/turret sequence. Verify journals and dialogue conditions after save/rejoin. | Partial. Separate tests covered Sith-base combat, Upper City travel to the hideout, and Davik's hangar through the turret sequence to Dantooine. The fresh apartment arrival and a continuous Taris run are still open. [Hub evidence #30](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/30) |
| Dantooine | Training and class/equipment changes, trials/recruitment, investigation and Star Map; normal Enclave/courtyard travel. | Partial. The earned Star Map run passed promotion and both ruins tests with a physical guest before hitting the #41 obstruction. A later Ethernet replay on `e91578834` reached the Enclave and boarded the Hawk. Earlier trials still need coverage, and the original rubble failure remains unexplained. |
| Tatooine | Local quests, swoop/minigame outcomes, companion interactions and Star Map progression. | Untested. |
| Kashyyyk | Party restrictions, Zaalbar loss/restoration, Jolee recruitment and Star Map progression. | Untested. |
| Manaan | Trial/underwater/solo restrictions, quest branches and Star Map progression. | Untested. |
| Korriban | Academy membership/tests, restricted companions, tombs and Star Map progression. | Untested. |
| Leviathan | Capture, selected rescuer and guest waiting/control policy, equipment recovery, reunion, revelation and escape. No duplicate or stranded actors. | Partial. Two Windows processes on SF-NODE-01 ran continuously from Game364 through capture, Canderous's rescue, Bastila's reassignment, and Command Deck travel. The party was defeated outside Bridge Storage. Escape and independent-PC coverage remain open. |
| Unknown World/finale | Forced party and story branches, temple decisions, Rakatan quests, Star Forge/endings and epilogues. Record which branches were actually exercised. | Partial. Separate checkpoints verified Lehon Hawk departure and both epilogues. The Game519 run stopped after the fleet scene. A replay from its retained Command Center checkpoint passed the Malak scene with the guest connected after waiting for the fleet briefing to end. [Star Forge validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/67) |
| Optional/modded content | Yavin and installed additional/altered quests, restored dialogue, companion branches and interactions between patches. Record per-mod/group evidence in #6. | Untested. |
| Forced control | During each forced solo/party/cinematic segment, validate guest wait/stand-in/reassignment behavior, story speaker, camera, scene completion and restoration afterward. | Partial synthetic coverage; campaign acceptance pending. |
| Earlier-clock load | In the same connected session, load an earlier-clock checkpoint after an expired click lock; guest movement/attack must be accepted while a newly active cinematic lock must still reject it. | Partial: fix/regression in #4; retail same-session acceptance pending. |
| Persistence | Save/reload and process restart at representative pre/post-scene checkpoints; compare quest state, roster, ownership, inventory/equipment, XP and positions; reconnect at travel and conversation boundaries. | Partial: courtyard and opening reconnect only. |
| Gameplay systems | Guest actions, death/revival, leveling/feats/powers, loot and quest items, stores/workbench, pause arbitration, Pazaak/swoop/turrets; no double rewards or unauthorized control. | Partial combat and synthetic coverage. |
| Real network | Two machines on LAN, then Internet; valid host/join, refused build/mod mismatch, reconnect, latency/jitter/loss and interrupted area loads. Validate final convergence and bounded queues. | Partial: two physical PCs passed LAN join, Canderous movement and automatic reconnect on ccb8d82. Internet, three physical peers and campaign-length stability remain open. |
| Presentation | Native player-facing rendering/input, four relevant classes of scenes (dialogue, combat, UI/inventory, travel), modded model/texture/audio correctness. Headless state checks cannot certify visual quality. | Untested for final candidate. |
| Packaging | Source-matching package from frozen inputs, fresh-folder install, launcher detection/manual selection, host/join, missing dependencies and clear mismatch failures. No proprietary assets bundled. | Untested for final candidate. |

The release gate requires no unresolved campaign blocker, save corruption, lost
ownership or persistent desynchronization in the supported mod manifest. Disclose
any untested branch and any nonblocking limitation; do not silently mark it passed.
Attach the accepted revision and manifest to #7. Before releasing paired co-op,
retest both layouts on the integrated build under [#29](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/29).

### Star Forge Command Center test

The Game519 run issued a long diagnostic move just before Bastila's meditation.
The actor reached Malak's trigger while that scene was still running. A separate
solo control reproduced the trigger's one-shot flag being set during Bastila's
dialogue, with Malak's dialogue and droid activation still pending. This was
observed with the developer movement command.

For the repeatable route, wait for `k_sta_bastila` to finish normally. After the
fleet movie and `cut51a_diag`, confirm the host is back in `sta_m45ac` with no
movie or active dialogue. Walk up to the Malak door and use it, or walk into the
trigger interior near `(101.4, 4.3)`. Its reported origin near `(99.368, 2.180)`
is on the boundary. Confirm both peers receive `k_sta_darthmalak`, then check
droid activation and proceed through the East Elevator. Record the first save
used, full walk route, scene completion, any player defeat or save reload, and
whether both peers reached the duel. [Reproduction and receipts](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/67)

## Next executable local scenarios

Use the existing local control-port client `run/campaign/cli.py`, whose `host` and
`guest` roles currently map to 5575 and 5576. Only the operator owning those engine
processes should run commands. Start/restart binaries in separate runtime folders
with copied saves, `--headless 1`, and loopback-only control ports; never point an
engine's working save directory at the original single-player saves. Do not run a
second scenario against a peer another operator is using.

### 1. Finish the opening replay through Taris arrival

From the local campaign harness directory, on fresh owned peers:

```powershell
python cli.py host 'coophost' 'newgame 2 BaselineRegression'
python cli.py guest 'coopjoin 127.0.0.1:27015'
python cli.py host 'dumpstate 10'
python cli.py guest 'netstatus'
```

Wait for the guest's joined/loaded state and for normal story progression. If the
introductory movie is skipped, record that choice; do not skip dialogue entries for
this regression. Poll `dumpstate 10`; issue `pickreply <row>` only when the current
entry has `entryEnded=true`, `autoPick=false`, and a visible chosen reply. After the
locker instructions, use `click end_locker01` to select and a second click to act.
Once the container is open, use `takeall` and `equipauto`. Let subsequent tutorial
dialogue finish under the same rule, then use `partyselect available` only when its
screen is active. Check `dumpobject end_trask`, `dumpstate 10` and guest `coopdump`.
Require an ended conversation to leave no stale talking/in-conversation flag, both
actors on the expected floor, and normal first-door travel without reload. Repeat
on two Windows PCs over Ethernet. Follow Trask's release, leave by the escape
pod, and verify both peers reach the Taris apartment. Record guest spectator
state while alone, confirm Carth is assigned once he can join, and move him as
the guest. Compare the active party and journal on both peers.

### 2. Load an earlier save without restarting the session

Record host `dumpstate 0`, `netstatus`, guest `netstatus`, and a prior expired lock
observation. Run host `listgames`; resolve the copied Game6 checkpoint's current
index rather than assuming index zero. Load it with `loadgame <index>`. Wait until
host and guest generation/module agree and the guest has a bound assigned actor.
Obtain the target from host `dumpstate 100`, then submit guest
`coopattack <host-object-id>`. Extract its returned sequence and query
`coopresult <sequence>`; require `accepted=true`, subsequent damage and matching
guest `localHp` in `coopdump`. Use the same pattern for `coopmove <x> <y>` and verify
actual host movement. Do not restart to make this test pass. Separately establish
that a real active cinematic lock still rejects guest input.

The existing `fresh_combat.py` starts with `loadgame 0` and rehosts. It is useful
reference code, but running it unchanged would not prove this same-session case.

### 3. Revalidate natural travel and persistence

Resolve copied Game24 with `listgames`, load it, and wait for both peers. From
`danm13`, select then act on `dan13_door03` using normal `click` commands. When host
`netstatus.readyCheck.active` is true, guest `coopready 1`; require both modules to
be `danm14aa` and all relevant objects bound. The existing `transition.py` records
this assertion but does not initiate the walk itself.

Choose an unused semantic test slot and `savegame <slot> <name>`. Wait for durable
publication via `listgames`, resolve its current list index, then `loadgame <index>`.
Compare pre/post positions, equipment, quest/roster state and both generations.
Guest `coopdrop` should recover the same owned character after automatic reconnect.
`courtyard_save.py` illustrates this, but hardcodes slot 900101; do not overwrite an
existing receipt/save unknowingly. Repeat at forced-party and conversation
boundaries before claiming general persistence acceptance.

## Focused regression gaps

- Conversation tests already cover replacement callbacks and finishing into another
  screen. Add the actual #3 reproduction using `DialogGUI` participant ownership,
  not only a stub `Conversation` callback; verify every participant is released and
  a new legitimate conversation can start. Preserve replacement-session flags.
- The expired-click-lock regression covers runtime retirement. Add/retain a
  positive active-lock assertion and validate the complete earlier-save load with
  guest command acceptance, rather than only inspecting the deadline field.
- Existing retail-binding tests cover initial creature shells and position deltas.
  Extend evidence for identity/look changes after binding, repeated reload/rejoin,
  and missing/ambiguous modded resource references without duplicate actors.
- Token/rejoin and load-conversation tests are synthetic. Exercise disconnect during
  a scene and an area-load boundary in two processes and on two machines.
- Keep raw VM vector return tests independent of the test NSS compiler; otherwise
  compensating compiler behavior can hide retail-bytecode bugs again.
- A passing old fuzz/coverage report in `protocol_coverage.md` does not certify the
  new protocol-16 identity fields. Keep malformed identity/delta cases in current
  tests and run current protocol fuzzing when its supported toolchain is available.

## Evidence receipt for every accepted row

Record scenario, date, source commit plus any uncommitted patch identity, engine
SHA-256/build string, mod-manifest digest on each peer, checkpoint identity, process
roles, exact command sequence, expected versus actual assertions, terminal outcome,
linked bug numbers and final original-save verification. Separate diagnostic
teleports/forced quest changes from playable progression. A missing receipt is
untested, even if a scenario appeared to work interactively.

## Windows LAN playtest

The private playtest package uses engine da6c2409a and launcher dc55ccd12.
Extract it on each PC and open Play KotOR Co-op.cmd. Select matching KotOR
installs and mods. Start or load a campaign as host, then share the host's
LAN IP address. Guests enter that address in the launcher. The game uses
UDP 27015 by default.

The packaged engine joined over Ethernet from SF-NODE-01 and accepted
Canderous movement. Both peers bound all 46 replicas without snapshot
drops or protocol violations. The guest joined after 541 seconds cold
while the full native suite ran concurrently, then 6 seconds warm.
The node suite passed 4,145 tests, with 12 skipped and no failures.
