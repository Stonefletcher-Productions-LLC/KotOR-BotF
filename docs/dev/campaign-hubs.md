# Campaign hubs: Taris safe house and the Ebon Hawk

Research checkpoint: 2026-12-02. Tracking: [#30](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/30).
This hub design draws on the installed game resources and the live checkpoints below. It builds on
[campaign party design](campaign-party-design.md): the current baseline supports a host and up to two
guests. The host plays the protagonist and each guest controls one recruited
companion when the story permits. The later paired mode gives two players two
actors each outside hubs. No
stand-ins, duplicate companions or independent imported protagonists.

## Evidence actually inspected

Read-only inspection used the recorded K1 installation and locally extracted mod
package. No game assets or script payloads are included here. Resource names,
metadata, digest receipts and behavioral summaries are sufficient to reproduce
this investigation with an owned installation. See [mod compatibility](mod-compatibility.md)
for the larger installation fingerprint and its limits.

| Installed resource | Observed metadata |
| --- | --- |
| `tar_m02af.mod` | Module OnModLoad is `k_pebn_pophawk`; area `m02af` OnEnter is `k_ptar_02af_en`. GIT includes `p_carth`, triggers `tar02_carbas` and `tar02_carstr`; apartment exit door points to `tar_m02aa`, entry `tar02_sw02af`. |
| `ebo_m12aa.mod` | Module OnModLoad is `k_pebn_pophawk`; area `m12aa` OnEnter is `k_pebo_skybox`. Exit trigger templates include `ebn12_ebonexit` and `ebn12_ebonexi002`. Their embedded templates reference `k_pebn_leavhawk` and `k_pebn_basttalk`. Another embedded exit template references `k_pebn_exithawk`. |
| `ebo_m40aa.mod`, `ebo_m40ad.mod`, `ebo_m41aa.mod` | All inspected IFOs reference `k_pebn_pophawk`; they contain different story-era templates and triggers. `ebo_m41aa` also references `k_pebn_hawkgo` on client leave. These variants are not interchangeable with ordinary travel on `ebo_m12aa`. |
| Installed Override | No `*pophawk*` file found at inspection time. This is a check of that resource name, not proof that no other hub script is overridden. |

The installed `k_pebn_pophawk.ncs` bytes match the corresponding files in the
locally extracted **Party Conversations on the Ebon Hawk 1.3.1** package:

| Module / packaged file | SHA-256 of compiled script |
| --- | --- |
| `ebo_m12aa` / `EBO_k_pebn_pophawk.ncs` | `0565fafc58c85d2f2af244a272e8e81c37c6dc21600fa2b61649516766f67266` |
| `tar_m02af` / `TAR_k_pebn_pophawk.ncs` | `0c2df2f2427e27002b06a5f42c6b09c3a6c267ff2fa44b818970f8bf23363136` |

The package installer routes both files to those module archives under the shared
resource name. Its supplied script source describes delayed crew cleanup and
repopulation (0.2 and 0.5 seconds), availability/plot checks and delayed banter.
This is package-source evidence plus a compiled-resource identity match, not a
verified source-to-binary rebuild or observed execution trace. Do not copy that
source into this repository or replace the installed scripts to implement co-op.

The package source names crew tags `bastila`, `carth`, `cand`, `hk47`, `jolee`,
`juhani`, `mission`, `t3m4`, and `zaalbar`. Installed story-era templates also show
variants such as `Carth02`, `Carth`, `Bastilla`, `Bastila`, and `T3M4` with differing
dialogue references. Consequently, tag similarity alone cannot prove a unique
recruited companion identity. A plot-specific actor must not be commandeered merely
because its tag resembles a companion.

## Existing engine paths and limits

- [Party roster identity](../../include/reone/game/party.h) is save-wide and separate
  from runtime object IDs. [Party runtime](../../src/libs/game/party.cpp) can retire
  and reconstruct bindings. These are the right boundaries for assignment intent.
- [Script routines](../../src/libs/game/script/routine/impl/main.cpp) expose party
  selection, member removal, player substitution and leader changes. Keep those
  host-authoritative; hub entry is not an invitation to bypass campaign scripts.
- [Party selection](../../src/libs/game/gui/partyselect.cpp) currently assumes two
  followers and supports forced NPC slots. Expanded two-player departure needs
  the capacity work described in the party design, not just a hub button.
- [Dialogue participants](../../src/libs/game/gui/dialog.cpp) resolve PLAYER from
  the party player and other participants by tag. Changing the story player to
  the guest-controlled crew member can change dialogue meaning.
- [Story assignment](../../src/libs/game/coopstandin.cpp) normally requires an
  active expedition companion. In the ordinary Hawk and Taris hideout, a guest
  can also control a recruited crew member explicitly bound to their roster slot
  in the current area. Story-era ship variants use the expedition rule.
- Existing cast data mentions the Taris apartment and several Ebon Hawk
  modules. Those stand-in placements are not authority for this design and must
  not create additional crew actors. (The John Shepard cameos and Story Mode
  generic character were removed on 2026-12-06.)

## Arrival policy

On hub entry, save each connection's last expedition assignment as a logical NPC
identity and preferred active actor, never a runtime ID. Suspend movement, queued
interactions and terminal ownership from the old area. Keep the host's canonical
protagonist and the campaign's native crew-spawn/dialogue scripts authoritative.

Wait for actual crew lifecycle events and identity reconciliation. Do not use a
fixed 0.5-second timer as proof that scripts are finished: delayed banter, saves,
mods and interrupted loads can change timing. During arrival or ambiguous binding,
guests follow the host as spectators with a visible reason.

After stabilization, grant temporary control of the uniquely
identified, recruited, present crew actor matching each guest's remembered primary
assignment. This actor remains the native crew member: retain dialogue, inventory,
plot flags, scripts and roster provenance. A lease is direct input authority, not
an instruction to insert every crew member into the expedition party. No extra
companion follows a guest around the ship; the rest of the crew keeps its native
hub behavior and placement.

If the actor is absent for plot reasons, occupied in a scene, unavailable, duplicated
or ambiguous, retain the assignment preference and spectator state. The host may
approve a different eligible recruited crew actor. Do not spawn or resurrect the
missing actor. Preserve independent preferences for both members of a two-player
pair even though only the selected primary actor receives hub movement control.

## Conversations and script authority

The host initiates and commits story dialogue choices as the protagonist. Guests
may request a conversation with native crew; the host authorizes and routes the
request through the normal story-player path. All peers see the same conversation.
Do not run companion dialogue locally on a guest or pretend its crew actor is a
second canonical player.

Before a native banter, scripted animation, forced dialogue or crew movement starts,
script control takes priority over any lease on its participants. Stop direct input
and invalidate deferred interactions. Preserve native action queues and conversation
participants. On completion/abort, reconcile identities again before restoring a
lease. A player currently controlling the conversation target must yield that actor
so the protagonist can talk to the original companion without a duplicate.

Do not clear all crew actions just to make movement responsive. Ordinary hub idle
behavior, autonomous banter and authored scene actions need an explicit arbitration
policy. A conversation interrupted by load or disconnect must not leave input locks
or in-conversation flags behind. Keep social chat and ready votes available while
spectating; never require spectators to physically walk to an exit.

## Departure and layout changes

The host opens native departure/party selection and commits one roster transaction.
Prefill the last valid expedition choices, then apply current recruitment, plot
availability and forced-companion requirements. Guest requests are preferences;
they cannot dismiss required crew, take another player's actor or mutate the roster
before host approval.

| Session | Departure roster |
| --- | --- |
| Two players, current baseline | Protagonist and up to two recruited companions. One eligible companion is guest-controlled. |
| Two players, planned paired mode | Protagonist plus three distinct eligible recruited companions: one host companion and two guest-owned actors. Requires expanded-party capacity/save/UI support; unavailable until that implementation passes. |
| Three players | Protagonist plus two distinct eligible recruited companions, one per guest. No extra AI follower. |
| Too few eligible companions | Show the supported smaller roster and spectator assignments explicitly; never fill missing roles with copies. |

Commit roster, ownership revision and selected direct-control actors atomically,
then let native transition scripts run. Revoke hub leases before exit. At the new
area rebind the expedition assignments only after materialization; reject delayed
hub input. A cancelled departure leaves the hub and native crew unchanged. A forced
story departure can override preferences but must explain the temporary restriction.
Changing player count/layout belongs at this safe selection boundary, not during a
conversation, loading or combat. Persist last-valid preferences separately from
transient hub actor bindings so a save made on the ship can resume safely.

## Implementation checkpoint

The first baseline implementation recognizes only `tar_m02af` and `ebo_m12aa`.
It remembers each approved player's NPC roster slot, not the runtime object ID or
tag. A temporary hub lease requires an existing live actor explicitly bound to
that slot by the party lifecycle, present in the current area, commandable and
outside conversation or authored queued actions. Missing bindings remain
spectators; tag similarity does not repair them. The lease does not insert native
crew into the expedition party or change the canonical protagonist. The three
story-era Hawk variants retain ordinary campaign roster restrictions.

For a legacy hub save without preferences, a host-approved spectator can explicitly
request an eligible native companion with the existing `cooppick <tag>` request.
The selector must resolve uniquely to an explicitly bound recruited actor; an
unbound lookalike, ambiguous tag, scene-owned actor or another player's reserved
companion is rejected. The request records a preference without growing the party.

Preferences travel in optional bounded `coop_party.json` metadata alongside the
host save. Loading an earlier save or a retail save without it clears later
preferences, pending input and temporary assignments. Preferences never grant
join approval or replace reconnect authentication. Only connected approved players'
available/selectable remembered slots are offered to the native departure picker;
forced companions and host confirmation remain authoritative. Paired two-player
ownership remains deferred.

At confirmation, the host rechecks each selected companion against the current
roster. If a plot change invalidated a choice while the picker was open, the host
can revise it without losing the other valid selections. A story-required
companion can travel while ordinarily unselectable, provided they are still
available. If the required companion becomes unavailable, repeated confirmation
leaves the picker open and the expedition unchanged. The native GUI regression
exercises both outcomes. [Departure regression #35](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/35)

Focused source regressions cover both ordinary hub names, two distinct leases,
story variants, scene yielding without clearing authored actions, stale queued
input, missing bindings despite matching tags, authenticated reconnect, explicit
replacement binding and malformed/absent preference metadata. These are synthetic
policy tests, not full installed-campaign acceptance. The live results below cover the ordinary hubs and the first scripted landing.

The live before-change boarding observation retained the same runtime Canderous
and Carth actors after leaving the expedition party. This supports testing their
existing explicit bindings; it does not establish provenance for all modded crew
recreations, nor for a hub restored from a save. Those paths remain acceptance gates.

## Two-PC Ebon Hawk playtest

Three players boarded from Dantooine on `bf6423e`. The guests regained Canderous
and Carth aboard the ship. When the host spoke with Carth, his guest spectated
until the conversation ended. Canderous stayed assigned. One guest disconnected
and automatically recovered the same companion. After loading a save made aboard
the ship, both guests recovered their original companions with new runtime IDs.
The host confirmed both preselected crew members for the return to Dantooine.
Guest movement stopped short on this build and required a separate correction.
[Playtest details](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/30)

### Does changing guest control alter the save?

A workstation host and loopback guest used the installed mod build on
`df56fdf`. The host restored a copy of the ordinary shipboard checkpoint
with the protagonist as the sole expedition member and Bastila absent. The
guest controlled Canderous, tried to select Bastila, switched to Carth and
disconnected. The host rejected the Bastila request with `target_invalid`;
the guest still controlled Canderous until requesting Carth.

| Comparison | Result |
| --- | --- |
| Before joining, with Canderous, after switching to Carth, and after leaving | All 1,189 reported global entries matched. Six actors (protagonist and five crew) kept their IDs, XP, levels, carried items and equipped items. |
| Two fresh saves bracketing the guest session | The 125,010-byte shared inventory resource matched byte for byte. All 11 journal entries, credits, pooled XP, expedition members and available-NPC records matched. |

These comparisons cover guest assignment on a restored ordinary Hawk. The
ownership metadata itself is expected to change when the guest chooses Carth.
A separate automated regression on `4910de9` exercises a remembered companion
becoming unavailable in both ordinary hubs. After restoring the preference data
and reconnecting, the guest spectates until that companion returns. A second
guest retains their companion throughout.

## Three-player Taris hideout playtest

On `9938933`, two Windows PCs loaded the retained modded cantina save with one
host and two guests. They walked through Upper City South and the apartments to
the hideout. The protagonist remained the story player. Carth and Bastila
stayed with their guests. Bastila moved inside the hideout, yielded to a native
conversation with the host, and returned to the same guest when it ended. The
host saved inside and confirmed both preselected companions on the way out.
This route also exercises the fractional texture animation rate that previously
prevented two Taris areas from loading.
[Taris resource regression](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/33)

## Automatic crew banter on boarding

The installed **Party Conversations on the Ebon Hawk 1.3.1** checks the
protagonist's distance from the boarding ramp in the module load script. A
retained Dantooine save predates its story prerequisites. In an isolated copy,
the testers enabled the star-map milestone and Bastila's availability
(`K_STAR_MAP=10`, `DAN_BASTILA_AT_JEDI=false`). The Canderous/Bastila banter
flag `G_Banter6` was initially false.

On `f86f90c`, boarding normally from this fixture left the banter silent.
Two diagnostic loads used the same warp and story flags. Changing only the
protagonist's pre-warp coordinates to the Hawk ramp made the installed script
start `wk_canbas` automatically. The scene finished, marked the banter seen,
and returned the crew to their waypoints. This identified the load-order
defect tracked in [#36](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/36).

With the correction in `df56fdf`, the host loaded the same checkpoint with
the two plot prerequisites enabled. A guest on a second Windows PC controlled
Canderous and voted to board. Normal ramp entry started the banter without a
warp, coordinate override or direct script call. The guest saw entries 0 through
9. A movement request during the dialogue returned `busy`. Canderous was
assigned in the sampled dialogue states, with brief release/reassignment around
boarding and cleanup. When the banter finished, `G_Banter6` was true and the
guest moved Canderous 1.62 units. All 27 replicas were bound and the node
reported zero dropped snapshots, dropped inputs, violations or reconnects.
Both Windows machines passed 4,009 native tests with 14 skips each. A save
where the campaign itself enabled the two prerequisites remains a separate test.

## First Dantooine landing on LAN

A host and one guest on separate Windows PCs began with a copy of a retained save
at Davik's estate on `f86f90c`. Opening the hangar door triggered Davik's dialogue.
The guest controlled Canderous, saw the dialogue camera, and attacked Calo during
combat. After Calo's detonator scene, the host boarded the Hawk through its ramp
dialogue. Both peers traversed `stunt_06`, `stunt_07`, the turret module `m12ab`,
and the Hawk. The host harness used ordinary turret aim and fire commands to defeat
the six fighters. In Bastila's ship dialogue (`ebo_bast_vision`, entry 21), the
guest requested movement. The host returned `busy` and the scene continued.

The scripted landing in `danm13` left the protagonist alone. Canderous's guest
became a spectator and a movement request was refused locally before transmission.
A new save recorded `tar_escape` advancing from 50 to 99, with new entries
`tar_planetinfo` at 99 and `k_ebonhawk` at 1. The node recorded 109 dropped
snapshots around the landing. The count stayed flat while new snapshots and ticks
continued to apply. The cause of the drops was not measured. A host movement
command intended for the ship reached the courtyard during the transition; the
tester cancelled it. The exact landing position is outside this check.

The guest watched the first Council audience, the vision in `stunt_00`, and the
return to Dantooine. After Carth's dialogue, the host selected Canderous and Carth
in the game's party selection screen. The guest automatically regained Canderous
(actor 468). The host accepted the guest's next movement command at tick 45,317,
and Canderous moved 1.080 units toward the target. The guest applied 12,892
snapshots and finished with zero reconnects, unmatched objects, protocol
violations or dropped inputs. The host saved the resulting party in slot 32.

## Story-era resource audit (2026-12-02)

Read-only compiled-script inspection found `RemovePartyMember` calls in the
installed `k_pebn_pophawk` of all three story-era variants. Their shared resource
name does not make them ordinary travel hubs. The current policy keeps available
but non-expedition crew outside guest control in these modules.

A concrete Lehon scene checkpoint is `ebo_m41aa` / `unk41_carth.dlg`, entry 10,
whose action script is `cp_ebo41_misswlk`. The installed script SHA-256 is
`184010cfb1d0b902449e9d7a1ea64f12e95c1c6652412530c42009f74df9b43c`;
it exactly matches the locally extracted Community Patch compiled package.
The accompanying package source describes a paused conversation and Mission's
authored movement while commandable. That is scene authority, not guest authority.

The synthetic regression
`CoopHostileTest.story_hawk_native_mission_scene_keeps_authored_movement_despite_stale_guest_requests`
models roster removal followed by that commandable scripted move. It checks that
queued guest movement and explicit re-selection cannot reclaim the native actor or
clear its authored action. This does not execute the installed dialogue or prove
all script branches. No new production defect was established by this audit.

For natural acceptance, retain an owned save before Lehon's Hawk conversation,
enter through the authored campaign transition with Mission previously guest-owned,
and verify both guests spectate after roster removal. Let the T3 interjection and
Mission movement finish; compare dialogue completion, actor count and subsequent
forced roster with solo behavior. Repeat before/after reconnect and save reload.
Current retained live saves do not yet reach this story point. A module teleport
does not establish that the preceding plot state or transition worked.

### Ordinary Hawk and Lehon compared on the node

A host and a guest ran on loopback on one Windows node with the installed mod
build and engine `f86f90c`. The setup used a new game, developer warps and a
roster seeded with Carth and T3-M4. On both ships the active expedition contained
only the protagonist, with both crew actors present in the area.

| Guest action | Ordinary Hawk (`ebo_m12aa`) | Lehon Hawk (`ebo_m41aa`) |
| --- | --- | --- |
| Request T3-M4 | Host assigned him and accepted a movement command. | Travel released him. The host rejected the request during the landing conversation and again outside dialogue. |
| Request Carth | Host rejected the request. Using him as T3-M4 returned `host_leads_conversation`. | Host rejected the request. The spectator client refused movement and interaction before transmission. |

Both peers received the Lehon landing conversation `unk41_carth`. Its
completion, Mission's movement and arrival through the campaign remain open.
This exercise compared installed modules on a single node.

### Leviathan departure in an isolated module test

On engine `f86f90c`, one workstation process loaded a copy of the post-Council
checkpoint with the protagonist, Canderous and Carth. A developer warp entered
`ebo_m40aa`. The ship reduced the expedition to the protagonist while native
crew were present. The tester explicitly opened `lev40_carth` and picked
Canderous as rescuer through the normal dialogue choices. The installed dialogue
then took the player to `lev_m40aa`, where `lev40_sithcomman` began with the
capture report. The tester supplied neither the destination nor the exit script.

This supplies a solo reference for the forced departure. The normal campaign
interception, multiplayer ownership and rescue sequence beyond the opening
capture dialogue still need a checkpoint with the relevant story state.

### Leviathan rescuer handoff with a guest

Two isolated processes on SF-NODE-01 ran the installed mod build on
`df56fdf`. A new game, a developer roster addition and a warp supplied the
starting conditions. Before boarding, the guest controlled Canderous. On the
Leviathan-era Hawk, he became scene crew and the guest became a spectator.
Movement was refused, and a fresh request for Canderous returned
`target_invalid`.

After the tester skipped the movie, `lev40_carth` opened on both peers. The
tester restarted that dialogue once, then chose Canderous's healing plan through
the ordinary replies. Entry 35 took both peers into `lev_m40aa` and the capture
dialogue. After the commander and Saul scenes, the story made the same Canderous
actor the host's sole party leader. The guest stayed a spectator and could
neither move nor reclaim him. The guest applied 2,198 snapshots with zero
dropped snapshots, missing baselines, unmatched replicas, protocol violations,
dropped inputs or reconnects. An authentic pre-interception save and later
restoration of the expedition still need testing.

## Acceptance still required

The following scenarios define campaign acceptance. Individual checkpoints have passed within this matrix:

- Taris entry from the street before/after each relevant recruitment; Carth and
  Bastila conversations, original triggers, save/reload and repeated return.
- Ordinary Ebon Hawk arrival/departure, first post-Taris briefing, planet-specific
  absences, ship banter mod, and each inspected story-era ship variant.
- Two-player paired assignment and three-player compact assignment across entry,
  cancelled selection, forced companion selection and departure; no duplicate crew.
- Guest leases interrupted by native conversations, animation, destruction/respawn,
  scene changes, disconnect/reconnect or loading an earlier save.
- Host and guest talking to the same companion, guest controlling the dialogue
  target, and hub-local plot actors whose tags resemble roster companions.
- Native crew inventory/XP/quest globals unchanged by lease grant/revocation;
  departure and reload preserve the intended expedition roster and ownership.
- Two and three physical peers with the recorded mod fingerprints; latency/loss and
  late packets during hub reconciliation. Single-machine/source evidence does not
  close these rows.

Implement general ownership and lifecycle hooks first, then narrowly scoped hub
recognition. Any module-specific override needs a recorded reproduction and explicit
mod compatibility evidence. This research does not establish full compatibility
with the recorded mod stack or authorize removing native crew scripts.
