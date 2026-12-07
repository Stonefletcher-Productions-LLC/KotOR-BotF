# Bonds of the Force co-op

## Campaign party design

**Host Co-op** is the two-player campaign. The host plays the protagonist and
the guest creates or reuses a custom character. The guest's character profile
is stored separately on the guest's computer, and that character steps out
during shared scenes. In the story's one-on-one sections (Naga Sadow's tomb,
the Leviathan and Star Forge duels) the guest spectates. The Taris Upper City
cantina is a hub: the guest's character stays in it and watches the
protagonist's duels from outside the ring.

When two recruited companions are active, each player gets one partner. The
guest can choose their partner around the Taris hideout and Ebon Hawk, and the
host gets the other companion. When the story forces a party without the guest's
chosen partner (Mission and Zaalbar in the Undercity, T3 at the Sith base), the
guest is told who partners them for now and is offered the choice again. When
the party has only one companion (Bastila after the swoop race), that companion
partners the guest for now and the host plays the protagonist alone; if the host
was playing that companion, it goes back to the protagonist at the next quiet
moment. Press **Tab** to switch between the characters you control. Equipment
stays on the character wearing it. Everything else goes into one party inventory
and one credit pool that both players use (see
[Shared inventory and credits](#shared-inventory-and-credits)).

Personal menus leave the world running. Either player can pause or resume the
shared simulation. The normal area-exit ready check waits for both players,
with the existing host override.

**Host Three-Player** (Story Mode) has been retired: Bonds of the Force is
two-player only (issue #245). The Co-op screen and the launchers no longer
offer it, and `--coop-mode story` or `coop-mode=story` from an older shortcut
or reone.cfg hosts Host Co-op instead, so Three-Player saves load as Host
Co-op. The host retains authority over dialogue and scripted party changes.
The notes below on Three-Player saves still describe how those saves load.

Command-line hosts use `--coop-mode paired` (the default).
Guests joining from the menu or using `--join` follow the host's mode by
default.

The player layout is fixed when hosting starts: Host Co-op seats one guest and
Host Three-Player seats two. A save does not change the layout, so either
mode can load a save made in the other. Saves keep each pair's companion
choice. Host Three-Player keeps the Host Co-op choice unused and saves it
again. When the host asks to approve joins, which is the default with a
display, a guest gets no companion until the host accepts them. This includes
a second guest joining a Host Co-op save loaded as Three-Player. A guest who
drops keeps their pair for a rejoin. Orders the host had not yet carried out
are discarded and are not replayed.

### Party assignments across sessions

The host's save keeps the co-op party metadata in `coop_party.json` beside the
save. It records:

- **`players`**: each Three-Player guest's companion, by name and roster slot.
  Runtime object IDs are not saved.
- **`pairedNpc`**: the Host Co-op guest's companion. The host's pair is the
  protagonist and the other fielded companion. The guest's own character is
  saved on the guest's computer. The host's save leaves it out but does not
  touch it: the character keeps its object ID, gear, effects, vitality, orders
  and slot through a save, and the guest's copy is brought up to date.
- **`seats`**: the number of guest seats in the campaign. It is written only when
  it cannot be worked out from the other entries: one seat per remembered player,
  or one for a Host Co-op pair. Older builds ignore it, and saves that do not
  need it are unchanged. A save made in Host Co-op records one seat, even when it
  was loaded from a Three-Player save.

These rules apply when a campaign is played again:

- **New session.** Guests named in the save get their companions back, in any
  joining order. In Host Co-op the guest's pair comes back, and the host keeps
  the other companion. A save that remembers no players, such as a retail or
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
  a Three-Player guest spectates but keeps their seat. A Host Co-op guest gets
  the higher of the two fielded companions for now (the default partner), with a
  notice, and is offered the choice between the two once out of combat and
  scenes. A party with a single companion gives that companion to the guest,
  with the same notice and no choice. Saving and loading during the override keeps the original choice. When
  the companion returns, it goes back to the same guest without a party
  selection.
- **A third participant.** A guest beyond the save's seats spectates first. This
  includes the second guest when a Host Co-op save is hosted as Three-Player, or
  a newcomer to a Three-Player save that recorded one guest. Accepting the join
  only admits them. They take a companion when the host presses **Done** on a
  party selection, from the party the host confirmed. A rejoin token,
  ask-to-join being turned off, or naming a companion does not seat them. The
  host's player list shows them as *spectating until you confirm the next party
  selection*, and the guest is told the same. Once seated, they keep the seat
  for rejoins and later saves.
- **Loading during a session.** Loading a save resets the seats to what that
  save records. Loading a Host Co-op save while two guests are connected
  therefore holds the second guest until the next party selection.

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

Free Mode is unchanged: each Free Mode guest keeps their own bag and credits.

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

Enemy scaling in paired mode accounts for the guest as an extra actor alongside
the existing story party. At the default `coop-enemy-scaling=1`, a full party
(protagonist, two companions and guest) gives enemies about 33% extra HP and 5%
extra damage. With fewer companions, extra HP is capped at 50% to keep the
opening manageable. Without the guest present in the area, scaling is off.
Knockouts and switching controlled characters do not reduce the party count.
Setting `coop-enemy-scaling=0` disables these bonuses; the normal game difficulty
setting still applies. Story Mode retains its existing scaling curve.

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

## Joining by IP:port

Co-op uses [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets)
over UDP (`net/gnstransport.cpp`). The host listens on UDP **27015** by default
(`--host` or `--host <port>`). A guest joins with `--join <ip>:<port>`, or the Co-op screen
in the menus. A bare IP or host name uses port 27015. Direct IP play across the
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
