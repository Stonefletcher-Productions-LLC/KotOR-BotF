# Stable modded co-op acceptance

Tracking: [campaign, networking, and release acceptance #7](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/7).
The two-player/four-character mode tracked in [#8](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/8)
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
  [#41](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/41).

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
[navigation issue #41](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/41).
Local receipt for the original run is
`run/hub-acceptance/organic-star-map-progress-result.json`.

This run predates [ownership fix #37](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/37).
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
| Unknown World/finale | Forced party and story branches, temple decisions, Rakatan quests, Star Forge/endings and epilogues. Record which branches were actually exercised. | Partial. Separate checkpoints verified Lehon Hawk departure and both epilogues. On the exact v0.2.0 Windows Release build, two local peers reached Malak's dialogue from the pre-meditation checkpoint. A separate late-duel checkpoint reached credits. The uninterrupted Star Forge route remains open. [Star Forge validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/67) |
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

On the Windows v0.2.0 Release build (`56312648d5148f4090fe615fc6712c0a02998bbb`),
the normal Malak door approach started the dialogue on both loopback peers.
The guest had zero dropped snapshots at that checkpoint. A separate run from
the late-duel Game547 save reached the epilogue and started credits on both
peers. The uninterrupted Debug replay stopped after four of six generators
when the remaining terminals required more computer spikes.
[Release and Debug results](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/67#issuecomment-7400092985)

A separate headless host on the same Release build pressed W one, two, and
three ticks before meditation. The scene started in every trial and the Malak
trigger stayed clear. Holding W through the end of meditation left the host
stationary with an empty action queue. This trial stopped before the fleet
scene. [Keyboard timing results](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/67#issuecomment-7400595930)

For the remaining uninterrupted test, record the computer spike count before
each generator terminal, how spikes were obtained, and when each generator
was disabled. Continue through the East Elevator, duel, and credits on the
same session. Report any checkpoint jump or diagnostic input in the receipt.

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

## Paired-mode balance first pass (2026-12-03)

This is separate from baseline/campaign acceptance. On `feat/paired-campaign-coop`,
base revision `1aaebe712c6e13e6f4db05d6662a679fc871f5fb`, the local balance patch
adds earned-XP catch-up for the guest, a paired-only encounter curve and percentage
HP preservation across scaling changes. See [the balance rules and playtest
criteria](../COOP.md#four-character-progression-and-balance).

- Built the native `tests` target with MSVC 19.52, Debug, movies disabled, in
  `E:/scratch/kotor-paired-balance`. Existing local dependency headers and runtime
  DLLs were supplied to this isolated output; no game assets or saves were used.
- Filter: `Coop*:*Party*:C11Experience.*:*XP*:*Snapshot*:CombatDifficulty.*`.
  **511/511 passed** on the repeat run, including six new balance regressions.
  The initial run passed 510/511: the K1
  `LoadTransactionFixture.invalidPartyCandidateDoesNotMutatePublishedParty`
  received `EndOfStreamException` instead of `ValidationException`. It passed
  both in isolation and on the full focused rerun without a code change.
  The cause of that transient failure remains unconfirmed.
- Source/test diff SHA-256:
  `F7FCA6D4DC42AF4887CAE965F3D035A7D2BBDFF826DAB8E5721335BB064AC14C`.
  Native test executable SHA-256:
  `F214BA3F46AE45BAF60AFA08F600190F490FF6C3BC82E54D3602B110DD9B6282`.
  Local receipts: `balance-source.patch`, `balance-tests.xml`, `load-isolated.xml`
  and `balance-retest.xml` in the isolated build directory above.
- No two-process campaign or subjective gameplay acceptance is claimed. Opening,
  full-party, boss, scripted-solo, modded-XP and imported-character balance remain
  playtest gates. This pass does not update or publish the playtest package.

### Follow-up: XP modifiers, faction changes and fixture isolation

Two regression cases failed before the follow-up fixes: with a 63% general XP
share, the guest received the raw 101-XP award instead of the host's credited
64 XP, and that award overwrote a separate 25-XP grant to the live guest. An
enemy also retained its HP/damage bonuses after becoming friendly or recruited.

Paired XP now mirrors the amount actually credited to the host, and shared awards
use the live guest's XP when present. Tests cover rounded modifiers, zero XP,
direct script awards and scene absence. Former enemies are restored to base HP
with the same remaining percentage; damage checks honor faction changes before
the next scaling tick. A snapshot regression verifies temporary unscaling and
exact restoration of live HP, with guest XP retained on return.

The earlier load-test flakiness was investigated with 30 repeats. During another
native test process's run, the fixed temporary directory produced missing-file,
directory-removal and save-read failures. The shared archive fixture now claims
a unique directory atomically and never removes an existing directory on entry.
Two concurrent processes each passed 30 iterations of three isolation/load tests
(**180/180 executions**). This fixes test isolation, not a demonstrated campaign
save corruption bug.

Follow-up receipts remain under `E:/scratch/kotor-paired-balance`:
`edge-repro.xml`, `edge-targeted.xml`, `load-repeat.log`,
`edge-concurrent-1.log`, `edge-concurrent-2.log` and `edge-source.patch`.
The targeted post-fix run passed **63/63** tests before the snapshot/isolation
coverage was added. Source/test diff SHA-256:
`87B740D165D409256D7EEF1028BE916607A8F193C637BB8DA24382C920A5A1C5`.
Final native executable SHA-256:
`D401C253EEE6DB6C3FFE896B5E8FE17DDA57827FA242BB7855E0F8AD1CE524D9`.

The final full native run passed **4,173 tests**, with **12 skipped and zero
failures** (4,185 total, 1,211.515 seconds), including the K1 and TSL damaged-save
sweeps. Receipts: `edge-full.xml` and `edge-full.log`. The command used
`--gmock_verbose=error` with no test filter; `TEMP` and `TMP` pointed to the
isolated build's `test-tmp` directory. No original saves or game installations
were modified. Paired campaign playtesting remains open.


### Paired campaign balance investigation — 2026-12-03

The first isolated two-peer pass used the modded Dantooine Grove checkpoint
`Game21` (`danm14ac`), with the protagonist and two companions plus a custom
guest. This is campaign-derived headless evidence, not full campaign acceptance
or a completed subjective playtest. Scratch receipts and command traces are in
`E:/scratch/kotor-paired-campaign-20261203`.

The staged asset manifest matched the earlier modded baseline exactly:
`24647c2dc0bb0eebde70b4f7cb512ebbef3700dc52753f0c672d3b022a12cb59`
(21,398 files, 26,409,689,855 bytes). Both peers use the same isolated asset copy
and separate profiles, saves, ports and runtimes. All 23 original save files
matched their before-run hashes. The incomplete older Game20 directory was
excluded by the normal save list; the complete Game21 checkpoint loaded.

Observed XP catch-up reached 41,160, matching the host's earned XP. The guest
could spend the pending levels through the normal Recommended screens to reach
level 9. Four fielded actors triggered the intended HP curve on the four living
hostiles. Ordinary walking reached the approach to the Mandalorian encounter;
no teleport, spawned gear or forced quest state was used.

The pass found three concrete defects:

- Difficulty applied only to the story roster, excluding the custom guest.
  A failing regression confirmed that Easy and Difficult left a 100-point hit
  unchanged for the guest. Paired guests now use the same difficulty adjustment.
- Removing Carth's off-hand pistol placed it in the host-authoritative guest bag,
  but the guest's inventory stayed empty. Imported items with only a tag were
  omitted by the guest bag/save path. It now uses the same validated resource
  reference fallback as equipment replication; the paired bag regression checks
  the actual published inventory message.
- Guest spawning never initialized the player movement row. A run command was
  active, but the guest fell far behind at the minimum fallback speed. Spawning
  now initializes movement exactly as normal character creation does, with a
  regression checking the resulting base walking speed.

The original reproduction runtime is frozen under `scaling-on` with engine hash
`bfb6bcc3c276e272aebbafbb662ed5f7f67866f1238a4693182a5ba870d506a6`.
The rebuilt runtime under `fixed-on` has engine hash
`6e4afd4ab1232786b3165ac0f622ebccc545e3cf4f11ae78955b41c5e9147374`.
Source/test patch `campaign-source.patch` has SHA-256
`92b0a691ae4d45141f8a2e5b84523e9a2c7ecade814d9f59b3e1b5044a0b615b`.

A fresh guest also starts without a weapon or credits at this checkpoint.
XP parity alone therefore does not establish combat-power parity. Starter
resources, paired recovery behavior, and scaling-on/off encounter measurements
remain balance work; the HP curve is provisional. The full-suite result above
predates these three campaign-derived fixes and must not be presented as their
full-suite validation.

The final focused native run passed **38/38 tests**, covering paired sessions,
Free Mode sessions, the scaling curve and combat difficulty. Receipts:
`E:/scratch/kotor-paired-balance/campaign-final.xml` and `campaign-final.log`.
Test executable SHA-256:
`EDFD8FB71D0E0D1C923C047F1259A5A247B37F368CF11EA2E1CE77300B74A61A`.
The recovery discrepancy is concrete: the initial guest remained at 92/117 HP
while roster members regenerated during traversal. `Creature::updateRegeneration`
currently excludes non-roster actors, including the paired guest. This remains
open; neither recovery parity nor final campaign combat balance is accepted.

After the rebuilt peers connected with matching manifests, the same Carth
unequip operation published the pistol in the guest inventory. A normal run
request then brought the guest from the northern approach to within one metre
of the host at (360, 390), with Carth following. This verifies the inventory
visibility and movement fixes on the modded checkpoint. Equipping that pistol
was correctly refused by equipment validation: the generated guest's authoritative
feat list lacks blaster proficiency (39). Whether the intended guest creation
policy should grant the usual starting proficiencies remains open; no cheat
feat or equipment grant was used to hide it. The difficulty fix has synthetic
regression coverage; this Normal-difficulty pass does not verify Easy/Difficult
in the campaign.

The rebuilt run completed the four-enemy patrol encounter using normal attack
requests, with the guest unarmed. Combat started at tick 1092; all four enemies
were gone by tick 2172 (36 simulated seconds), and no rounds remained at tick
2352. The protagonist suffered one observed knockout and recovered to 1 HP;
no consumables were used. Host and guest both advanced from 41,160 to 42,310 XP
(+1,150), including an observed matching +50 on the first kill. The final guest
replica sheet agreed, and its saved character file contained the transferred
pistol reference. Receipt: `fixed-on/encounter-receipt.json`. This is a functional
encounter smoke test, not a controlled scaling comparison or a human fun rating.
All 23 original save hashes still matched after the encounter. Task-owned peers
were stopped after preserving receipts; other running campaign peers were untouched.


### Paired recovery, starter kit and matched patrol runs — 2026-12-03

The passive-recovery defect is fixed: the live paired guest participates in the
ordinary vitality/Force regeneration path. Dead actors remain excluded; normal
post-combat recovery is a separate mechanism. The installed mod's `feat.2da`
explains the earlier pistol rejection: Soldier blaster proficiency is selectable
(`sol_list=1`, `sol_granted=-1`), while melee proficiency is granted at level 1.
These mod rules are preserved, not replaced with hard-coded proficiency grants.
`mod-proficiency-receipt.json` records the inspected table hash and relevant cells.

Newly created paired guests receive clothes, a basic pistol if proficient,
otherwise a longsword if melee-proficient, and two basic medpacs. No feats,
credits or level-scaled equipment are added. Creation supplies the kit once;
imported characters and subsequent joins/loads retain their existing inventory.
A further progression defect was fixed by using `Creature::applyLevelUp` for
co-op level-ups: normal vitality restoration, Force gains and level history
are no longer bypassed. Automatic class feats are applied before that routine
computes the restored maximum.

The `kit-on` and `kit-off` runs under
`E:/scratch/kotor-paired-campaign-20261203` used the same frozen engine
`b7d68de9b4ce729f6bf24c7954b4cff777eb9c82eaea1cfff5b28360c734a4cd`,
the same previously verified asset copy, Game21 checkpoint, fresh Soldier guest,
Recommended level-ups, walking route and combat seed 47219. That engine contains
the recovery/kit fixes but predates the later level-up restoration fix.
`matched-start.json` asserts equality for all four actors' position, HP/max HP,
FP/max FP, XP, level, equipment and pending-level state at combat tick 1173.
Both guest characters carried an equipped longsword; their HP rose during the
approach, verifying recovery on the real modded checkpoint.

One scripted patrol trial per setting completed by tick 2163: at most 33 simulated
seconds in both cases, sampled every 3 seconds. Each human gained exactly
1,150 XP in both trials. The scaled trial had no observed character knockout;
the unscaled trial had one, the protagonist. Damage/targeting diverged between
the runs, so this single seed does not establish a difficulty trend. The scaling
curve remains provisional and was not retuned from this result.

Carth used the guest pair's two starter medpacs to heal the protagonist in both
runs. The guest inventory was empty afterward. The controller issued no manual
consumable commands; this is distinct from zero consumables used. Total party
stock consumption was not independently inventoried. Earlier smoke-test notes
about no consumables should likewise be read as no manual consumable commands,
not a complete audit of autonomous companion item use.

Same-session save/reload of the scaled run used semantic slot 9004, resolved to
list index 9 before loading. Both peers converged on generation 2 and `danm14ac`;
the guest retained the longsword and 42,310 XP, the host retained 42,310 XP, and
the spent medpac supply stayed empty. Receipt: `kit-on/spent-kit-reload.json`.
The comparison receipts are `kit-on/balance-receipt.json`,
`kit-off/balance-receipt.json` and `balance-comparison.html`. Traces retain normal
creation, leveling, walking and attack commands; no teleports, forced quest
state or injected combat equipment were used.

Final native verification passed **41/41 focused tests**, including recovery,
proficiency-aware creation and normal/co-op level-up parity. Logs and XML:
`E:/scratch/kotor-paired-balance/final-parity.log` and `final-parity.xml`.
Final source/test patch SHA-256:
`55f80dea9fa82a3aa90eb03da140d78a6b8c156d6d3f3daed25b3998921dbf9a`.
Final engine SHA-256:
`44f45848cbcbc5e02603667619a81407b6858a25a389a8db4836272a57107de8`.
Final test executable SHA-256:
`be3377401106be45cf3d96f033c41786fa32a8353a04883968134e36f05bde1c`.
The final level-up correction is native-tested, not campaign-verified by the
older frozen comparison engine. Full-suite acceptance, later bosses/Force-heavy
encounters, multiple seeds and human play-feel testing remain open. This section
supersedes the earlier open passive-recovery finding and clarifies that missing
blaster proficiency was an installed mod rule, not a broken grant.
