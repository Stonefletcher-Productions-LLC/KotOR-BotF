# Bonds of the Force co-op

## Campaign party design

**Host Co-op** is the two-player campaign. The host plays the protagonist and
the guest creates or reuses a custom character. The guest's character profile
is stored separately on the guest's computer, and that character steps out
during shared scenes. In the story's one-on-one sections (Naga Sadow's tomb,
the Leviathan and Star Forge duels) the guest spectates. The Taris Upper City
cantina is a hub: the guest's character stays in it and watches the
protagonist's duels from outside the ring.

The field holds up to four characters: the protagonist, the guest's own
character and two companions. The guest's character is not a party member, so
it never takes a companion's place. Companions go to the host first:

- **One companion** (Carth before Mission and Zaalbar join, Bastila after the
  swoop race) stays with the host, as in single player. The host can switch to
  and lead it. The guest plays only their own character and has no partner.
- **Two companions:** the host keeps the first in roster order (the order of
  the party selection screen's slots) and the second partners the guest.
  Around the Taris hideout and Ebon Hawk the guest is offered the choice
  between the two, and the host gets the other.

The assignment follows every party change: a companion joining or leaving, a
party selection, a module load. A second companion joining can take the first
slot from the host's companion (Bastila joining Carth), which then partners the
guest. If the host was playing the companion that becomes the guest's, it goes
back to the protagonist at the next quiet moment. When the story forces a party
without the guest's chosen partner (Mission and Zaalbar in the Undercity, T3 at
the Sith base), the guest is told who partners them for now and is offered the
choice again. Press **Tab** to switch between the characters you control; a
guest with no partner has nobody to switch to. Equipment stays on the character
wearing it. Everything else goes into one party inventory
and one credit pool that both players use (see
[Shared inventory and credits](#shared-inventory-and-credits)).

In paired play, the lower portrait row shows your characters. The **Host**
or **Guest** panel above the pause button shows the other player's team and
health. It has no character-switch buttons. Turning off overhead names leaves
the panel visible.

With host-only scenes enabled, walking across a story trigger as the guest
waits silently for the host. An explicit click on a held scene trigger still
explains who can start it. The guest can start ambient walks such as the
Undercity patrol when the script only looks up objects and assigns movement.
Conversations, movies, quest changes and ambushes retain their existing rules.

Personal menus leave the world running. Either player can pause or resume the
shared simulation. The normal area-exit ready check waits for both players,
with the existing host override.

**Host Three-Player** (Story Mode) has been retired: Bonds of the Force is
two-player only (issue #245). The Co-op screen and the launchers no longer
offer it, and `--coop-mode story` or `coop-mode=story` from an older shortcut
or reone.cfg hosts Host Co-op instead, so Three-Player saves load as Host
Co-op. The host retains authority over dialogue and scripted party changes,
but never leads the guest's partner: a conversation's character switch, the
party screens and the leader's death leave the guest's partner with the guest.

Command-line hosts use `--coop-mode paired` (the default).
Guests joining from the menu or using `--join` follow the host's mode by
default.

Host Co-op seats one guest. A save does not change that: a save made in Host
Three-Player loads as Host Co-op, with one guest seat. Saves keep each pair's
companion choice. When the host asks to approve joins, which is the default
with a display, a guest gets no companion until the host accepts them. A guest
who drops keeps their pair for a rejoin. Orders the host had not yet carried
out are discarded and are not replayed.

### Party assignments across sessions

The host's save keeps the co-op party metadata in `coop_party.json` beside the
save. It records:

- **`players`**: each guest's companion, by name and roster slot, written by
  Host Three-Player. It is still checked when a save loads, so a malformed file
  is refused, but it is no longer used: a save made now writes it empty.
- **`pairedNpc`**: the Host Co-op guest's companion. The host's pair is the
  protagonist and the other fielded companion. The guest's own character is
  saved on the guest's computer. The host's save leaves it out but does not
  touch it: the character keeps its object ID, gear, effects, vitality, orders
  and slot through a save, and the guest's copy is brought up to date.
- **`seats`**: the number of guest seats a Three-Player campaign recorded
  (issue #28). It is still checked when a save loads, so a malformed file is
  refused, but it is no longer used or written: Host Co-op has one guest seat.

These rules apply when a campaign is played again:

- **New session.** The guest's pair comes back, and the host keeps the other
  companion. A save that remembers no players, such as a retail or
  solo save, uses the layout chosen when hosting started.
- **Reconnect.** A guest who drops keeps their seat and companion for a rejoin
  with their token. The AI controls the companion meanwhile, and queued orders
  are discarded, including during combat. Nobody else takes the companion.
  The guest's own character stands where it is for a minute. A guest who is
  back within that time takes up the same character: same place, health,
  effects and equipment. After a minute it leaves the host's world, and a later
  rejoin puts it back where it stood, or beside the leader if the party has
  moved on.
- **Quick reconnect.** A guest whose screen has gone wrong, such as equipment
  that will not equip or a character shown twice, can rejoin at once from
  **Options > Co-op > Quick reconnect**. Only guests see the button, and it asks
  first. The guest's game leaves the session with a goodbye and joins the same
  address or join code again, as the same player, with the rejoin token saved
  for that host. The host keeps the guest's character where it stands, then
  gives back the same seat, that same character with its equipment, and the
  companion, without asking to approve the join. The guest's saved
  paired character is used without the choice of a new one. The host then sends
  its world afresh. While this runs, the Co-op screen and the top of the screen
  say *Reconnecting...*. If it fails, the Co-op screen shows the join page with
  the reason. Code: `Game::quickReconnectCoop` (`coopgame.cpp`), `CoopMenu`.
- **Plot overrides.** When the story forces a party without a guest's companion,
  the guest gets the higher of the two fielded companions for now (the default
  partner), with a notice, and is offered the choice between the two once out
  of combat and scenes. A party with a single companion leaves that companion
  with the host, and the guest has no partner until a second companion joins.
  Saving and loading during the override keeps the original choice. When the companion returns, it goes back
  to the same guest without a party selection.
- **Loading during a session.** Loading a save brings back the partner choice
  that save records.

## Shared inventory and credits

Host Co-op shares one party inventory and one credit pool, as single-player
KotOR does. The host's party holds them, and every player
sees and uses the same items:

- An item anyone picks up, loots, buys or is given by a script goes into the
  party's inventory. The guest's inventory screen lists it at once.
- The guest equips their own character and their companion from that
  inventory, and uses medpacs, grenades and other items from it. An equipped
  item stays on the character that wears it and leaves the shared inventory,
  as equipping a companion does in single-player. Unequipping returns it.
- The host checks every request and settles conflicts: when two players ask
  for the same item, the first request wins.
- Stores, loot, quest rewards, minigame prizes and workbench materials all use
  the party's credits, components and chemicals.

Free Mode and dedicated hosting are retired in Bonds of the Force; the shared
party pool above is the only co-op inventory.

Builds before v0.2.12 gave a Host Co-op guest a separate bag and credits. The
host kept them in its in-memory record of the guest (never in the host's save),
and the guest's computer kept them in `coop_paired_guest_<name>.bin`. When a
guest with such a bag or credits joins, their character is built as usual and
then everything in its own bag, and its credits, moves into the party's
inventory and credits. The host immediately sends the guest a copy of the
character without them, which replaces the guest's file. The items are moved,
not copied, and the host's record keeps only what the character wears, so a
rejoin, a reconnect mid-session or a later sync never moves them again. A new
character's two starter medpacs join the party's inventory the same way.

## Shared journal and messages

The campaign's quests and its message history are the host's, as the
inventory is. Scripts run only on the host, so the host sends every guest:

- **Its quest journal** (`JournalState`), when it changes. The guest's
  Quests screen lists the host's quests, at the host's entries. A quest that
  is new to the guest, or that moved on, shows as unread. A module load on the
  guest does not lose it.
- **Its message log** (`MessageLines`): the whole log when the guest joins or
  the host loads a save, then each new line. The guest's Messages screen shows
  the conversation lines and the feedback and combat lines the host logged.
  A control byte in a line (a TLK or a script's text) is dropped as the line is
  encoded: a guest refuses a batch that holds one, and one stray byte must not
  cost the log. The guest keeps each list to what its message log holds (64
  lines in the conversation list, 64 in each message list), so a stretch of
  combat never pushes the conversation history out of what a load puts back.

Code: `coopjournal.cpp`. Builds up to v0.2.17 sent neither, so a guest's
Quests and Messages screens were empty.

## Four-character progression and balance

Paired mode keeps the campaign's XP awards: adding a fourth character does not
divide rewards or multiply the party XP pool. The guest receives each positive
credited host award once, including XP modifiers and rewards earned while their
character steps out for a scene. XP granted directly to the guest is preserved
when the next shared award arrives. On joining, a guest behind the protagonist
catches up to the protagonist's earned XP, including unspent levels and progress
toward the next level. The guest
still chooses their own level-ups. An imported character already ahead keeps
their progress; this first pass does not normalize imported equipment or builds.

New paired characters start with clothes, two basic medpacs, and a basic pistol
if they have blaster proficiency, otherwise a longsword if they have melee
proficiency. The kit is created once; loading, rejoining and returning from a
scene do not refill it. Installed mod rules determine proficiencies, and the kit
does not grant feats, credits or equipment scaled to the host's level. Imported
characters retain their own equipment. The paired guest uses the same difficulty
adjustment and natural vitality/Force recovery rules as the story party; natural
recovery does not revive a dead guest.
The host does not trust the guest's copy of a new character: a level 1
character the campaign has not seen before keeps only this creation kit and at
most the protagonist's XP, and starts with no credits, components or chemicals,
whatever the client sends. Every guest item's stack is bounded by its base item's
maximum when the character spawns.
Co-op level-ups use the normal character level-up routine for vitality restoration,
Force gains and level history, while retaining host validation of the choices.

Enemy scaling in paired mode counts the whole fielded party, guest included. At
the default `coop-enemy-scaling=1`, two active characters (protagonist and guest,
no companion) give enemies 25% extra HP and 5% extra damage; one companion
(three active) gives 30% and 10%; two companions (four active) give 40% and 15%.
Without the guest present in the area, scaling is off. Knockouts and switching
controlled characters do not reduce the party count. Setting
`coop-enemy-scaling=0` disables these bonuses; the normal game difficulty
setting still applies.

Scaling changes preserve a wounded enemy's remaining HP percentage, rounded to
whole HP with at least 1 HP for a living enemy. Scaling does not change challenge
ratings or XP rewards. This avoids accelerating campaign levels merely because
enemies have more health. An enemy that becomes neutral or joins the party loses
its co-op bonuses while retaining its remaining health percentage.

These are provisional tuning values, not a completed gameplay acceptance pass.
Before calling the mode balanced, compare the same saves, equipment, difficulty
and installed mods with scaling off and on: the opening with no companion,
Taris with one companion, a full four-character group on Dantooine, and a later
boss/Force-heavy encounter. Record combat duration, rounds spent unable to act,
knockouts, consumables, XP deltas and whether both players had useful choices.
Include melee/ranged and support-heavy pairs, ordinary dialogue, a scripted solo
sequence, save/reload and reconnect. Avoid raising enemy defenses or saves just
to compensate for extra actions: repeated misses and ineffective powers need
separate evidence before tuning. Modded NPC XP percentages, TSL mentor bonuses
and overleveled imported characters also need dedicated campaign checks.

### Checking the Undercity gate

Use a copy of a save from before the gate. On both screens watch Hendar
cross the shot at entry 2 of `tar04_outwom043`. Choose to open the gate and
check that the player crosses it, entry 17 resumes and combat starts. Repeat
after loading the save. Check the party row and the remote panel again after
Mission joins and after each player switches characters.

Keep both engine logs and the session JSONL files. In `tar_m04aa`, compare
`coop.undercityGate` positions for `outcastman046` and `hendarsfate` with
the guest's received positions and animations. The host's `Scene walk`
diagnostic identifies failed paths. Match guest `Co-op order` sequence
numbers and host ticks to host commands, attack rolls and `Damage` lines.
The latter show the result after mitigation, difficulty, co-op scaling and
the HP change. A shared `Co-op bark` can have another speaker. Check its
string reference and speaker before attributing it to a rejected command.

For one rescue attempt per fresh log pair, run
`python tools/dev/check_undercity.py host.jsonl guest.jsonl`. It checks
Hendar's visible movement in entry 2, both parties leaving the settlement,
and a drop in the Rakghoul's HP after entry 17. It cannot detect occlusion
or verify the camera framing. Inspect captures on both machines too. Repeat
with the guest attacking first while the host waits. Verify the nearby AI
companion joins without a host attack and never selects a security spike
as a stimulant. Keep guards for solo mode, stealth and explicit orders.

For graphics checks, run a headless engine with `--commands-file` pointing to
`scripts/undercity-render.txt` in an isolated directory. Run once with
`--pbr 1` from startup and compare the same three cameras with reflections
enabled and disabled. To use a save, replace the warp with `loadgame 0` in
a copy of the script and verify the slot in the log.

## Joining by host:port

Co-op uses [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets)
over UDP (`net/gnstransport.cpp`). The host listens on UDP **27015** by default
(`--host` or `--host <port>`). A guest joins with `--join <host>:<port>`, or the Co-op screen
in the menus using an invite or `host:port` (for example `203.0.113.27:27015`).
Both IPv4 addresses and DNS host names are accepted. Direct play across the
internet requires a reachable host address and UDP port. A home router with a
public IPv4 address can forward that port. Carrier-grade NAT can prevent this;
the [Tailscale guide](PLAYTEST.md#play-over-tailscale) avoids router changes.

A configured join-code service (`--coop-server host[:port]`) exchanges
signaling messages so the peers can negotiate a path using ICE. STUN helps
discover reachable addresses. TURN relays game traffic when a direct route
fails. The campaign simulation and save stay on the host in both cases.

The shipping Windows transport exchanged bidirectional payloads between separate
processes using a join code, then with TURN forced on a private network interface.
Relay counters confirmed traffic in both directions. Independent residential
internet connections, gameplay under WAN conditions and a publicly operated
default service remain open. [Internet play milestone](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/38)

See the [upstream co-op guide](../doc/coop.md) for network setup and controls (note: upstream documents Free Mode and `--dedicated`, which are retired in Bonds of the Force; see [dedicated_host.md](dedicated_host.md)).

## Sharing logs with the host

Each guest who agrees sends their game log to the host, so whoever hosts a
session has every player's log for bug reports and crash triage. The design
follows the SOSGSGMP mod's reports.

**Asking first.** Sharing is opt-in. At each start, a window over the main menu
asks whether to share. It lists what is sent and offers **Share my log** or
**Don't share**. Ticking **Don't show this again** keeps the answer and stops
the window. The answer is stored in `coop_logshare.json` next to `reone.cfg`.
To change it later, enter `coopsharelogs 1`, `coopsharelogs 0` or
`coopsharelogs ask` in the console. Headless runs do not show the window, and
nothing is shared from them.

**What a guest sends.** A guest that agreed sends two files after it joins:

- this run's `engine.log`, followed as it grows
- the previous run's `engine.prev.log`, sent once first

At start-up, the engine renames the last run's log to `engine.prev.log`, so a
crash's log is still there after a restart. Only whole lines are sent. Each
file is capped at 32 MB per session, and a longer log sends its newest part.
The user name and home folder are replaced with `<user>` and `<home>` before a
line leaves the PC. Chat text, saves and other files are never sent. Sending is
paced: chunks of at most 8 KB, at most 128 KB/s, and none while more than 16 KB
of the guest's traffic is still waiting to reach the host. A HUD notice reminds
the guest that the log is shared.

**What the host keeps.** The host writes each guest's logs to its own folder:

```
<game folder>/coop-logs/<date-time of the session>/<player name>/engine.log
<game folder>/coop-logs/<date-time of the session>/<player name>/engine.prev.log
```

The host's own `engine.log` is beside the executable, as always. A guest that
reconnects keeps appending to its folder. The host keeps at most 40 MB of each
file per guest. Chunks arrive numbered, and the host counts a gap or a replay as
a protocol violation. If the disk refuses a write, the host stops keeping logs
for the rest of the session and play continues. The message is `LogChunk`
(id 180, protocol 24). Code: `cooplogshare.h`, `cooplogsession.cpp`.

---

<p align="center">
<a href="https://stonefletcher.com"><img src="assets/brand/stonefletcher-mark.svg" width="32" alt="Stonefletcher Productions"></a><br>
<sub><b>KotOR: Bonds of the Force</b> is made by <a href="https://stonefletcher.com">Stonefletcher Productions</a><br>
<a href="../README.md">Project home</a> · <a href="https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases">Downloads</a> · <a href="https://stonefletcher.com">stonefletcher.com</a></sub>
</p>
