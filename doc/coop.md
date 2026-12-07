# Campaign co-op play

Bonds of the Force is a two-player, player-hosted KotOR 1 campaign.

- **Host Co-op** supports two players and up to four characters. The host plays the protagonist and the guest creates a character. When two recruited companions are active, each player gets one companion and can press **Tab** to switch within their pair. The party shares one inventory and one credit pool.
- **Host Three-Player** has been retired ([#245](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/245)). Saves made in it load as Host Co-op.

Each player supplies their own installed game and mods. Use the exact same engine package and matching KotOR 1 resource files on every computer. The engine checks these before connecting; it does not transfer game assets. If a player's file check fails, nothing can be compared, so that player cannot join: the guest is told whether its own files or the host's could not be checked. Check that player's log and try again.

## Prepare a safe test folder

Extract the package into its own writable folder, outside the Steam/GOG game installation. Keep that folder at a stable path: Windows Firewall permissions apply to the executable path, and moving a package may require a new permission. The package scripts run the engine from this folder.

Campaign saves live in `saves` beside `engine.exe`, not in the original game's save folder. To continue a checkpoint, copy its entire save-slot folder into this package's `saves` directory; keep the original untouched. Do not replace an existing test slot with the same directory name. New games and normal saves also stay in this separate folder. Only the host saves the campaign; retain the whole slot, including any co-op sidecar files, when backing it up or moving it to another package.

The host should use a separate test slot and keep a backup before trying a new build. Save compatibility across arbitrary engine revisions or with the original retail game is not established.

## Optional KotOR II settings

The launcher detects an installed KotOR II automatically. Setting `k2game` enables its gameplay merge by default (`k2merge=1`), even when the selected HUD is the KotOR 1 look. Everyone must agree on whether that merge is enabled. With it enabled, all peers also need matching KotOR II gameplay content; one peer using merged gameplay and another using only KotOR 1 cannot join.

For the tested KotOR 1-only gameplay configuration, close the launcher and game, then add or change these top-level lines in the package's `reone.cfg`, above any `[Section]` header:

```ini
k2merge=0
hud=k1
```

The launcher preserves `k2merge=0` when it saves settings. It may still detect or retain `k2game`; with the merge disabled that path does not enable KotOR II gameplay. Merely selecting the KotOR 1 HUD does not disable the merge. `Host.cmd` and `Join.cmd` use the same configuration. The KotOR II HUD remains an optional presentation choice when its resources are installed, but is outside this K1-only playtest setup.

## Host and join by invite

1. Start the game and choose **Host Co-op** from **Co-op** on the main menu. **Launch Game** in the launcher and `Host.cmd` also host Host Co-op.
2. Wait for the installed-file check to finish. A cold check of the large mod setup can take several minutes; a later unchanged scan can reuse its cache. Then start a new campaign or load the copied checkpoint.
3. Open **Co-op** on the host and choose **Invite players ? Copy direct invite**. The guest chooses **Join by invite** and pastes it. The launcher or `Join.cmd` also accepts the invite. The guest checks its own files before connecting.
4. Allow `engine.exe` through Windows Firewall for the network being used. Accept each guest's request on the host; ordinary interactive hosting asks for approval by default.
5. For an immediate test with companions, use a save with two recruits in the active party. The guest plays their own character and one of the two companions, and presses **Tab** to switch within that pair. During normal area transitions, respond to the ready prompt on each computer.

Keep the host running throughout the session. If a guest cannot connect, check that the host has finished preparing, the address/port is correct, the exact executable path is allowed through the firewall, and both engine and content checks agree. Do not disable the firewall as a troubleshooting shortcut.

A direct invite contains the host's IP address and UDP port. It prefers an internet-routable address when the host has one. A local address works on the same network. If your friend cannot reach the direct address, connect both computers in Tailscale and use **Tailscale invite** on the host. The guest pastes it in the same join box. This does not require router changes. See [Play over Tailscale](../docs/PLAYTEST.md#play-over-tailscale) for setup steps. Share invites only with the people you want to play with.

To try automatic router setup, start or load the campaign and open **Options ? Co-op ? Invite players ? Internet invite**. The game asks the router for a temporary UDP mapping, trying UPnP IGD v2, then PCP, then NAT-PMP, and the status line names the method that worked and combines it with the host?s public IPv6 address when both are available. The guest starts with IPv6 and tries IPv4 if needed. Either address can also work on its own. BoTF renews the lease while the host plays and removes its mapping when hosting stops. If the router restarts and forgets the mapping, BoTF notices within about 30 seconds and asks for it again; if the router hands out a different port, the invite changes and the status line asks you to share the new one. When the invite includes an IPv6 address and the router supports PCP over IPv6, BoTF also asks the router to open its IPv6 firewall for the game port, on the same short lease, and closes it again when hosting stops. If neither route connects, use the Tailscale invite. Windows may still ask you to allow the game through its local firewall.

### Invite routes

An internet invite lists up to four routes, separated by commas: the host's public IPv6 address, the router-mapped IPv4 address, then up to two private LAN addresses of the host (the best RFC 1918 IPv4 address, then one unique-local IPv6 address or a second IPv4 adapter). The LAN routes let a guest on the same network as the host connect even when the router cannot loop traffic back to its own public address. Loopback, link-local, Tailscale (100.64.0.0/10 and `fd7a:115c:a1e0::/48`) and virtual-adapter addresses are never listed. The guest tries every route in parallel, in tiers 250 ms apart: LAN routes first, then IPv6, then the router-mapped IPv4 route (and a Tailscale or named address). Starting a tier does not cancel earlier attempts, and when every running attempt has failed the next tier starts at once. The first route to connect is kept and the others are closed, so the host receives one join request and approves it as usual. The Connecting screen shows which routes are being tried and which one connected, and a failed join lists every route that did not answer. The order is chosen by the guest from the addresses themselves, so invites keep the same format and older invites get the same treatment. A LAN route sent to a guest on another network goes to a private address on the guest's own network. That attempt sends a few UDP packets on the guest's LAN and then times out.

Invites with one or two routes keep the format that earlier builds read, and this build still accepts every older invite. **Copy direct invite** and **Tailscale invite** still produce a single route. A build that predates LAN routes rejects a three- or four-route invite before connecting. It reports "The invite is invalid. Ask the host to copy it again." The build check would refuse that guest anyway, because host and guest must run matching builds. The only effect is a less specific error, and the guest should update.

Open **Connection help** in the Co-op menu for the in-game steps on inviting, router setup, Tailscale and connection errors.

Join codes work only when a join-code service is configured with `coop-server`; the package does not supply a public service by default. Direct internet play additionally needs a reachable UDP port. See [the join-code service](../tools/coopserver/README.md) and [internet play validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/38).

## Options

Options go on the command line (`engine --game GAME_DIR --host`) or in `reone.cfg` as `name=value`. Command-line values win. Networking is off unless `--host` or `--join` is given.

| Option | Default | Meaning |
|---|---|---|
| `host` | 0 (off) | Host a session on this UDP port. With no number, 27015. |
| `join` | empty | Join by BoTF invite, numeric address and port, or a short code from a configured service. Cannot be combined with `host`. |
| `coop-server` | empty | The join-code service, `host[:port]`. Default port 27200. |
| `coop-mode` | `paired` when hosting | `paired` (Host Co-op): two players with two characters each. `story` (Host Three-Player) is retired; an older setting that names it hosts `paired`. Guests follow the host's mode by default. |
| `coop-name` | empty | Your player name. |
| `coop-slot` | empty | Ignored. Host Co-op gives the guest its partner; the option is kept so older settings still parse. |
| `coop-password` | empty | Host: guests must send this password. Guest: the password to send. Empty means none. |
| `coop-ask-join` | -1 | Host: 1 asks Accept/Decline for every new player, 0 never asks. -1 asks, except when running headless. |
| `coop-host-only-transitions` | 0 | Host: only the host's exit moves the party (no ready check). |
| `coop-host-only-scenes` | 1 | Host: only the host's character starts scripted conversations and cutscenes. |
| `coop-host-only-trading` | 0 | Retired with Host Three-Player; accepted and ignored. Any player may open a store. |
| `coop-no-pause` | 0 | Host: nobody can pause. |
| `coop-pause-cooldown` | 0 | Host: seconds a player waits between pauses. 0 to 3600. |
| `coop-enemy-scaling` | 1.0 | Host: enemy HP and damage scaling per extra player. 0 is off. 0 to 4. |
| `coop-relay-only` | 0 | Connect through the relay only. For tests. |
| `coop-sim-lag` | 0 | Test: milliseconds of lag added to everything this engine sends. 0 to 5000. |
| `coop-sim-jitter` | 0 | Test: milliseconds of random extra delay. 0 to 2000. |
| `coop-sim-loss` | 0 | Test: percent of packets dropped on send. 0 to 90. |
| `coop-record` | empty | Write the game and co-op state once a second to this JSON-lines file, for bug reports. |

## Saves, loads and story scenes

The host runs the authoritative world and chooses story replies. Guests load the host's current area from their own installation and receive replicated state. A scene that starts on arrival waits for connected guests to load. Companions needed by an authored scene can be released from guest control and reacquired when eligible; a guest must not bypass that scene by moving its participant.

The physical LAN checkpoint test has covered the Dantooine Enclave-to-Hawk route, installed shipboard banter, automatic companion reassignment, save/reload, and normal departure. This is scoped evidence, not a full-campaign or all-mods certification. See [campaign hub records](../docs/dev/campaign-hubs.md) and the [tracker](../docs/tracker/README.md).

## Unsupported modes and remaining limits

`--dedicated` and `--coop-mode free` are rejected. The optional signaling/relay service does not run the campaign or replace the player host. [Dedicated-host retirement](../docs/dedicated_host.md)

Custom external gameplay resource roots are not yet supported by the co-op content check. Put supported mods into the standard installation resource roots. Windows physical LAN tests do not establish Linux/macOS gameplay or cross-internet campaign readiness; consult the current CI and campaign tracking records before relying on those configurations.

---

<p align="center">
<a href="https://stonefletcher.com"><img src="../docs/assets/brand/stonefletcher-mark.svg" width="32" alt="Stonefletcher Productions"></a><br>
<sub><b>KotOR: Bonds of the Force</b> is made by <a href="https://stonefletcher.com">Stonefletcher Productions</a><br>
<a href="../README.md">Project home</a> · <a href="https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases">Downloads</a> · <a href="https://stonefletcher.com">stonefletcher.com</a></sub>
</p>
