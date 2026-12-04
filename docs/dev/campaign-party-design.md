# Campaign party design: Bonds of the Force

Original design checkpoint: 2026-12-02. The source constraints and proposed
layouts below record the original design. [Draft PR #61](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/pull/61)
implements two-player, four-character co-op on a separate branch. Its guest
creates a character and chooses a companion, and each player can switch within
their pair. The draft passed a two-PC Taris hideout test. Porting it to the
current engine and validating the wider campaign remain open.

## Observed source constraints

References name functions as well as files because line numbers change during work.

| Source | Observed behavior | Consequence |
| --- | --- | --- |
| [party.cpp](../../src/libs/game/party.cpp), `Party::addMember` | Rejects more than two ordinary active companions; the controlled-NPC substitution is counted separately. | A menu-only capacity change cannot create a supported expanded party. Preserve scripted substitution semantics. |
| [partyselect.cpp](../../src/libs/game/gui/partyselect.cpp), `kMaxFollowerCount` and selection context | Two follower slots; `forceNpc1` and `forceNpc2` enforce script-requested actors. | Capacity and mandatory participants need a shared policy. |
| [hud.cpp](../../src/libs/game/gui/hud.cpp), portrait update | Three authored portrait/status arrays and a three-member loop. | Four-actor HUD needs new layout, focus and input handling. |
| [game.cpp](../../src/libs/game/game.cpp), `PT_NUM_MEMBERS` load paths | Both inspected loading paths clamp saved companion members to two. | Larger saves must not silently lose actors on reload. |
| [savewidesnapshot.cpp](../../src/libs/game/savewidesnapshot.cpp), `currentSavedMembers` | Rejects more than two saved companion members; excludes canonical PC and controlled substitute. | Expanded serialization requires explicit versioning and load/validation changes together. |
| [party.h](../../include/reone/game/party.h), `RosterIdentity` | Save-wide companion identity is kind plus roster slot, independent of runtime object IDs. | Reuse logical identity for roster assignments; do not persist numeric runtime IDs as ownership. |
| [coopstandin.cpp](../../src/libs/game/coopstandin.cpp), `hostControlledId` | A guest resolves to one assigned companion, guest actor or stand-in. | Owning two actors and directly controlling one are distinct new concepts. |
| [coopcontrol.cpp](../../src/libs/game/coopcontrol.cpp), steering validation | Steering targets the actor currently controlled by that client. | Keep one direct input target per client; switching needs explicit host authorization. |
| [protocol.h](../../include/reone/net/protocol.h) | Replicated party bound is 16; commands/steering carry world generation. | Wire list capacity is not the present bottleneck. Generation alone does not identify ownership changes within one area. |
| [dialog.cpp](../../src/libs/game/gui/dialog.cpp), `resolveParticipantCreature` | PLAYER resolves to party player; named participants resolve by tag. | Direct-control switching must not casually redefine story identity or duplicate named actors. |
| [script routines](../../src/libs/game/script/routine/impl/main.cpp), `SwitchPlayerCharacter`, `SetPartyLeader`, `AddPartyMember`, `RemovePartyMember` | Scripts can replace the player actor, change leadership and mutate the party. | Script transitions must participate in ownership reconciliation, not bypass it. |

These are source-confirmed constraints. They do not prove which individual mod or
campaign scene fails. Record scene failures with a reproduction and installed-file
fingerprint instead of declaring every scripted sequence incompatible.

## Proposed layouts and invariants

The requested two-player target is four active characters: player 1 controls one
actor and has one companion; player 2 controls one actor and has one companion.
Each player can switch direct control within their assigned pair. The other actor
uses host-side companion AI. The canonical protagonist remains unique.

The three-player layout has exactly three actors total: the host controls the
canonical protagonist and each guest controls one real recruited companion.
There are no additional AI followers in this layout.
| Layout | Actors | Assignment | Status |
| --- | --- | --- | --- |
| Two players with one companion each | 4 | Host protagonist plus companion; guest real recruited companion plus another companion | Requested expanded-party target, deferred until baseline acceptance |
| Three players | 3 | Host protagonist; one real recruited companion per guest | Requested compact campaign layout |
Six active actors are outside scope. The second and third players do not create
new protagonists or bring independent Free Mode characters. Never fabricate an
extra named companion just to fill an assignment. Before enough companions are
recruited, show the smaller available roster and why additional roles are unavailable.
One host commits campaign state, inventory, XP and story decisions. Actor ownership
is exclusive. Ownership entitlement, selected direct-control actor, AI follow target,
party leader, dialogue speaker and canonical story player are separate fields.
Partner AI follows its assigned player when allowed; scene choreography overrides
that behavior temporarily. Initial implementation stays in one shared area and
uses the campaign's shared inventory/progression; independent area travel and
separate economies are outside scope.

## Safe assignment and switching

Proposed host transaction:

1. Receive a switch request containing world generation, roster revision and stable
   actor identity. Validate membership, exclusive ownership, scene restrictions,
   actor lifecycle and the requesting connection's restored identity.
2. Reject requests during world retirement, dialogue choreography, forced possession,
   loading, or a conflicting roster transaction. Give the player a readable reason.
   Ordinary roster replacement belongs at campaign-approved party selection points.
3. Stop steering and discard obsolete client-originated pending actions and deferred
   interaction callbacks for the old assignment. Preserve script-owned choreography;
   do not indiscriminately clear every action or effect.
4. Commit the ownership map and selected actor atomically; increment the roster
   revision. Broadcast a complete assignment snapshot and explicit acknowledgement.
5. Only then accept new steering. Validate generation plus roster revision on later
   commands and deferred callbacks so delayed packets cannot affect an actor that
   has changed owners in the same area. Bound retries and make repeated requests
   idempotent.

Reserve revision fields in the versioned protocol only when implementing this
transaction. Module-generation protection already exists but is not a substitute
for it. Two simultaneous requests for one actor must produce exactly one owner;
rejected requests must have no inventory, movement or story effects.

## Script and scene exceptions

Use a host-side scene policy with explicit entry, exit and recovery paths:

- Mandatory companion: reserve the original actor, suspend incompatible player
  assignments, and show the affected player why. Do not duplicate the actor.
- Solo protagonist sequence or temporary possession: retain canonical script
  identity, suspend unavailable actors, and provide spectator view or a documented
  temporary role only where the scene supports it. Do not promise every player can
  act in every scene.
- Party removal, captivity, death, departure or replacement: invalidate ownership
  before removing the actor. Resolve an eligible replacement or spectator state.
  Never respawn a plot-removed companion to satisfy an ownership reservation.
- Dialogue and cinematics: scene participant locks take priority over switching.
  Conversation completion, abort and load must release only the relevant locks.
- Forced leadership and area transition: retain the script's intended leader and
  destinations while reconstructing player assignments from logical identities.
- Narrow walkways and elevators: test formation, collision and arrival placement;
  do not solve blocked navigation by disabling collision globally.

Prefer general lifecycle integration first. Any scene-specific exception must be
small, documented, testable, and keyed to evidence; distinguish original campaign
behavior from a particular mod's changes.

## Taris hideout and Ebon Hawk

Treat a home-base visit as a pause in the field party's assignments. In three-player
sessions reserve each guest's last recruited companion. In two-player paired
sessions remember both pairs and which actor each person was controlling.
When the hub contains an eligible instance of the same companion, the guest
can control it during free movement. During a conversation or scripted scene,
the game directs the actor. A guest whose companion is absent watches the host
and keeps their assignment.

On a normal departure, preselect the previous eligible companions. Players can
keep them or request a switch, with the host confirming the outgoing party.
A story-mandated party takes precedence. Restore control only after the new
area has loaded and the selected actor is present. Validate apartment and ship
entry, crew conversations, save/load in the hub, reconnect, normal exits and
scripted departures for both layouts. [Installed hub scripts and acceptance cases](campaign-hubs.md) · [Hub ownership ticket #30](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/30)

## Save, reconnect and compatibility

Proposed saves keep authoritative campaign roster state separate from ephemeral
connections and runtime IDs. A versioned extension records campaign layout, logical
actor identities and player assignment preferences. On load, validate capacity,
duplicates, availability and plot state before materialization. Do not silently
truncate an expanded roster to two saved companions. Until a tested export exists,
label expanded saves incompatible with retail/upstream rather than promising
round-trip compatibility. Preserve original saves and use separate test slots.

On disconnect, stop input immediately and let host-side AI take over eligible actors;
retain a bounded logical reservation for the returning player. Reconnect verifies
identity and receives fresh world/roster revisions before control resumes. If the
story removed an actor meanwhile, show the current roster instead of restoring the
old one. Host migration is out of scope; host loss ends the session safely.

## Implementation tickets

| Work | GitHub |
| --- | --- |
| Campaign admission and retirement of Free Mode | [#24](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/24) |
| Three people controlling real companions and guest spectating | [#25](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/25) |
| Fourth roster slot, save format and HUD | [#26](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/26) |
| Actor ownership, AI and switching within each pair | [#27](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/27) |
| Rejoin, persistence and safe changes of layout | [#28](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/28) |
| Campaign, mod and physical multiplayer validation | [#29](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/29) |

## Implementation phases and exit gates

| Phase | Deliverable | Exit evidence |
| --- | --- | --- |
| 0: baseline | Player-hosted sessions limited to three humans (#24). Verify protagonist plus two recruited companions, guest spectating and return (#25), with the recorded mods | Baseline acceptance matrix, campaign checkpoints and physical-peer runs accepted |
| 1: ownership | Versioned roster mapping, switch transaction, AI handoff and scene locks within existing capacity | Rival requests, stale same-area packets, callbacks, disconnect and forced actor regressions |
| 2: capacity and saves | Central capacity policy; runtime, selector, HUD, save/load and replication agree | Four distinct actors survive save/load, transitions and roster changes without duplicates or loss |
| 3: campaign exceptions | Forced participants, solo scenes, dialogue and navigation reconciled | Recorded playthrough checkpoints with exact build/mod fingerprints; each exception has a regression |
| 4: release candidate | Packaging, migration messaging, supported layouts and recovery UX | Matching builds tested on separate physical machines with latency/loss and reconnect |
| Three-player validation | Exactly three actors, one per player, using real recruited companions | Separate three-physical-peer acceptance; no extra followers and no duplicate companions |

## Acceptance matrix for the new branch

All rows start **not run for expanded-party mode**. Unit tests alone cannot close
campaign or physical-network rows.

| Area | Required cases | Evidence |
| --- | --- | --- |
| Assignment | Both pairs; simultaneous switch; duplicate actor; locked/unavailable actor; mixed old revisions | Synthetic authoritative tests and readable refusals |
| Combat/AI | Two active inputs plus partner AI; targeting; stun/knockdown; death/revival; pause and queued commands | Deterministic regressions plus recorded combat checkpoints |
| Inventory/progression | Shared loot, equip restrictions, credits, XP and level-up; no duplicate item grants | Host/guest state comparison before and after save/reconnect |
| Dialogue/story | Host/guest initiated dialogue; mandatory actor; interruption; solo and possession scenes; abort/load | Scene-specific checkpoint receipts, no stale participant locks |
| Travel | Door/trigger readiness, party gather, narrow geometry, load during pending input | All actor identities/positions checked, stale commands rejected |
| Saves | New and earlier saves, missing/removed companion, repeated load, expanded schema mismatch | Round-trip identity/ownership checks, explicit incompatible-save rejection |
| Reconnect | Drop while moving, switching, looting, voting and loading; return after plot removal | No unauthorized control, duplication or obsolete reservation restoration |
| Mods | Exact recorded stack; modified dialogue/scripts/party UI; mismatched installation refusal | Content fingerprints, mod inventory and reproducible failure isolation |
| Physical peers | Two computers for paired layout; three computers for compact layout; LAN and routed UDP; latency/loss | Build hashes, topology, bounded logs and checklist signed off separately |
| Presentation | Mouse/gamepad; all portraits; owner labels; inactive companion; scene/spectator reasons | UI captures or non-proprietary test fixtures within repository asset rules |

Track implementation and bugs in GitHub; attach this design to the deferred
expanded-party issue. Update [baseline validation](coop-baseline-validation.md)
and [mod inventory](mod-compatibility.md) with observed results, keeping proposals
and accepted evidence separate.
