# Co-op

How co-op works, for developers. For players, the README's "Host and join by IP" section covers
hosting and joining.

## The model: host-authoritative

- **The host** runs the full single-player game, unchanged: scripts, AI, combat, dice,
  saves. Between simulation ticks it applies the commands its guests sent, after checking
  each against the creature that guest controls. After each tick it sends every guest a
  delta snapshot of the replicated state.
- **A guest** is a thin viewer. It loads the host's current module from its **own**
  install, runs no scripts and no simulation, binds its copy of each object to the host's
  object (`coopidmap.cpp`: stable keys from the module's own data, because object ids
  differ between processes), applies snapshots, and interpolates between them. What
  its player does becomes commands (move, attack, use, cast, equip, ...).
- Without a session, the game behaves exactly as single-player.

Because guests never simulate, a guest cannot change story state by itself, and the host
rejects any command that names an object or item that is not the guest's to use (every
refusal has a `CommandReject` reason).

The host's simulation runs at a fixed 30 ticks per second (see
[DETERMINISM.md](DETERMINISM.md)).

## Campaign party design

Bonds of the Force targets a player-hosted campaign with at most two guests.
Three people share the protagonist and two recruited story companions, one actor
per person. The two-person target is four actors, with each person controlling a
pair. Four-actor support follows acceptance of the modded baseline. The host
retains authority over dialogue and scripted party changes.

The upstream engine includes Free Mode, dedicated hosting and temporary stand-ins.
In the campaign build, guests spectate when the active party has no eligible
companion. The host assigns each available companion to one guest and revokes
control when a script removes that actor. Live validation is tracked in #25. See the
[campaign party design](dev/campaign-party-design.md) for the implementation plan.

Host options: `--coop-host-only-transitions` (no area-exit ready check: only the host's
exit moves the party), `--coop-host-only-trading` (only the host opens Story Mode stores),
`--coop-no-pause`, `--coop-pause-cooldown <s>`, `--coop-enemy-scaling <f>` (enemy hit
points and damage per extra player), `--coop-ask-join 0|1`, `--coop-password <text>`.

## Joining by IP:port

Co-op uses [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets)
over UDP (`net/gnstransport.cpp`). The host listens on UDP **27015** by default
(`--host` or `--host <port>`). A guest joins with `--join <ip>:<port>`, or the Co-op screen
in the menus. A bare IP or host name uses port 27015. Direct IP play across the
internet requires a reachable host address and UDP port. A home router with a
public IPv4 address can forward that port. Carrier-grade NAT can prevent this.

A configured join-code service (`--coop-server host[:port]`) exchanges
signaling messages so the peers can negotiate a path using ICE. STUN helps
discover reachable addresses. TURN relays game traffic when a direct route
fails. The campaign simulation and save stay on the host in both cases.

The shipping Windows transport exchanged bidirectional payloads between separate
processes using a join code, then with TURN forced on a private network interface.
Relay counters confirmed traffic in both directions. Independent residential
internet connections, gameplay under WAN conditions and a publicly operated
default service remain open. [Internet play milestone](https://github.com/stonefletcher/KotOR-BotF/issues/38)

When a guest connects, the host is asked to Accept or Decline (unless `--coop-ask-join 0`
or headless).

## Protocol

`include/reone/net/protocol.h` defines every message; `src/libs/net/protocol.cpp` encodes
and decodes them, with hard size limits (a client message is at most 2 KiB, except a
guest's character, 16 KiB) and every enum checked on decode.

**Versioning.** `kProtocolVersion` (now **17**) goes in `Hello`. The host also compares the
build and fingerprints of both players' game files, and rejects a mismatch with a reason
the guest sees (`ProtocolMismatch`, `BuildMismatch`, `FilesMismatchK1`, `FilesMismatchK2`,
`ModeMismatch`, `SessionFull`, `Declined`, `Kicked`, `BadPassword`, ...). In practice the
host and every guest must run the same release. Bump the version whenever a message's
encoding changes; the comment beside `kProtocolVersion` lists what each version added.

**Messages** (by type byte):

| ids | messages |
|---|---|
| 1-11 | `Hello`, `Welcome`, `Reject`, `SlotRequest`, `SlotAssign`, `ModuleInfo`, `Snapshot`, `Command`, `CommandResult`, `Bye`, `Notice` |
| 12-15 | `ContainerView`, `ReadyCheck`, `SnapshotAck` (unreliable: the newest snapshot a guest holds, the base for deltas), `Events` (one tick's visual-effect and projectile events) |
| 20-27 | `SharedInventory`, `CharacterSheet`, `Bark`, `GuestCharacter`, `StoreView`, `GuestRoster`, `Offer`, `BenchView` |
| 28-29 | `MiniGameControl` (a guest's minigame input), `MiniGameState` |
| 100-103 | `ChatSend`, `ChatMessage`, `PingSend`, `PingMarker` |

`Command` carries a `CommandType` (32 types: movement, combat, items, feats, powers,
skills, ready check, pause, containers, equipment, level-up, stores, offers, Pazaak,
conversation replies, workbench and minigame commands). The host answers with a
`CommandResult` that is either accepted or one `CommandReject` reason.

[protocol_coverage.md](dev/protocol_coverage.md) lists how every message, command and
refusal is round-trip tested and fuzzed.

## What guests can and cannot do

Guests can move, fight, use feats, Force powers, skills and items, loot containers,
equip, level up (checked by the host: a companion never out-levels the host), trade,
take part in the area-exit ready check, pause (if the host allows it), use workbenches
and labs ([guest_workbench.md](guest_workbench.md)), drive swoop races and turrets the
host hands over ([guest_minigames.md](guest_minigames.md)), and chat.

The host leads conversations: guests watch, and pick replies only in a terminal session
the host hands to them. Module minigames belong to the host unless handed over. Some host
options (above) take transitions, trading or pausing away from guests.

## Chat and pings

Guests and the host can type chat lines and drop ping markers on points or objects. The
host checks and relays them (at most 5 chat lines per 5 seconds and 3 pings per 4
seconds per guest; the host itself is never limited), can mute players by name, and
guests keep a chat log; pings fade after 6 seconds. The parts
that need no engine are in `game/coopchat.h`; the HUD side is `gui/hudchat.cpp` and
`coopchatui.cpp`.

## Testing co-op

`test/game/coopnet.cpp` and the other `test/game/coop*.cpp` tests run a host and guests in
one process over the loopback transport, with synthetic data. `test/net/` covers the wire
format. The engine has `--coop-sim-lag`, `--coop-sim-loss` and `--coop-sim-jitter` for
testing under bad networks, and `--coop-record <file>` writes the game and co-op state
once a second for bug reports. See [TESTING.md](TESTING.md).

## Joining a loaded retail save

A host may start co-op after loading a save. Attaching the host session initializes
its load keys immediately, as a module load does. Retail saves can contain full
creature records without `TemplateResRef`; their snapshots carry appearance,
gender and display name in identity (protocol 17), plus the full equipment/body
look. The guest builds presentation-only creature shells and applies host state;
it does not run their spawn scripts. Doors without template references match by
type, tag and position only when exactly one unbound local door matches.

Regression coverage in `test/game/coopnet.cpp` checks late host initialization,
template-less creature binding and updates, and repeated/ambiguous door tags.
`test/net/protocol.cpp` covers identity round trips, deltas and invalid metadata.
Both peers must use protocol 17 builds.

Guest commands and steering carry the module generation that supplied their object IDs.
The host rejects stale input across module changes and save reloads, clears pending
input and temporary terminal permissions, and binds ready replies to their check ID.

## Modded baseline fingerprints

The historical `modules` fingerprint field now hashes resource paths and contents
across the standard install trees (including Override and NWM), not merely module
names and sizes. Saves, logs and configuration files are excluded. Missing required
files, unreadable data and ambiguous case-colliding paths fail closed. FNV detects
accidental differences; it is not a content-authenticity or security proof. Keep
assets unchanged during a session and record the tested manifest.

The current baseline is K1 with the pinned mod stack. A TLK-only difference warns;
localized audio and other resource differences are rejected. Optional K2 mismatch
handling is still warning-only, and merge-option parity needs correction in
[#21](https://github.com/stonefletcher/KotOR-BotF/issues/21). External resource roots
require coverage or an explicit startup guard in
[#22](https://github.com/stonefletcher/KotOR-BotF/issues/22). Neither configuration is
certified by the current K1 test receipts.
