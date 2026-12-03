# Co-op play

This fork of reone adds online co-op. One player hosts a game. Friends join it as guests. Everyone needs their own copy of KotOR (or TSL) installed: guests load the host's module from their own install, and no game data is sent over the network.

This page describes what the code does today. See also [engine options](engine-options.md), [the dedicated host](../docs/dedicated_host.md) and [the join-code service](../tools/coopserver/README.md).

## Modes and player count

There are two modes. The Co-op screen describes them like this:

- **Story Mode**: friends play your companions. 3 players.
- **Free Mode**: friends bring their own characters. 8 players.

A guest's character in Free Mode lives on the guest's machine.

On the host, `--coop-mode` takes `story` (the default) or `free`. A dedicated host is always Free Mode.

## Host and join from the menus

The main menu has a **Co-op** button, in the slot where the Movies button used to be.

To host:

1. Click **Co-op**.
2. Click **Host Story Mode** or **Host Free Mode**.
3. The screen shows your join code. Give it to your friends. **Copy code** copies it. **New code** makes a new one, and the old one stops working.
4. Click **New Game** or **Load Game** and start playing.
5. **Stop hosting** ends the session.

To join:

1. Click **Co-op**, then **Join a game**.
2. Type or paste the join code, then click **Connect**.
3. The host may get an Accept/Decline prompt. Once accepted, you load into the host's game.
4. **Leave the game** takes you back to the main menu.

A game that is already running also has a Co-op page in the in-game options, with **Host this game**. For a guest, that page has a **Name tags** toggle.

Join codes have 8 letters and digits, for example `K7QM-4TXR`. Case and the dash do not matter.

If no join-code service is set up, hosting listens on UDP port 27015 and **Join a game** takes an `ip:port` instead of a code. You then need to make that port reachable yourself.

## Options

Options go on the command line (`engine --game GAME_DIR --host`) or in `reone.cfg` as `name=value`. Command-line values win. Networking is off unless `--host` or `--join` is given.

| Option | Default | Meaning |
|---|---|---|
| `host` | 0 (off) | Host a session on this UDP port. With no number, 27015. |
| `join` | empty | Join a session by join code (needs `coop-server`) or by `ip:port`. Cannot be combined with `host`. |
| `coop-server` | empty | The join-code service, `host[:port]`. Default port 27200. |
| `coop-mode` | `story` | `story` or `free`. |
| `coop-name` | empty | Your player name. |
| `coop-slot` | empty | Guest: the companion tag to ask for. Empty means any. |
| `coop-password` | empty | Host: guests must send this password. Guest: the password to send. Empty means none. |
| `coop-ask-join` | -1 | Host: 1 asks Accept/Decline for every new player, 0 never asks. -1 asks, except when running headless. |
| `coop-host-only-transitions` | 0 | Host: only the host's exit moves the party (no ready check). |
| `coop-host-only-scenes` | 1 | Host: only the host's character starts scripted conversations and cutscenes. |
| `coop-host-only-trading` | 0 | Host: only the host may open Story Mode stores. |
| `coop-no-pause` | 0 | Host: nobody can pause. |
| `coop-pause-cooldown` | 0 | Host: seconds a player waits between pauses. 0 to 3600. |
| `coop-enemy-scaling` | 1.0 | Host: enemy HP and damage scaling per extra player. 0 is off. 0 to 4. |
| `coop-relay-only` | 0 | Connect through the relay only. For tests. |
| `coop-sim-lag` | 0 | Test: milliseconds of lag added to everything this engine sends. 0 to 5000. |
| `coop-sim-jitter` | 0 | Test: milliseconds of random extra delay. 0 to 2000. |
| `coop-sim-loss` | 0 | Test: percent of packets dropped on send. 0 to 90. |
| `coop-record` | empty | Write the game and co-op state once a second to this JSON-lines file, for bug reports. |

## Dedicated server

`engine --dedicated` runs a Free Mode host with no local player, no window and no audio. It is meant for a machine that stays up. It resumes from a save, autosaves, and takes admin commands (`status`, `players`, `kick`, `save`, `shutdown`) on standard input.

| Option | Default | Meaning |
|---|---|---|
| `dedicated` | 0 | Run as a dedicated host. Cannot be combined with `join`. |
| `host` | 27015 | The UDP port. |
| `coop-max-players` | 8 | How many guests it takes, 1 to 8. |
| `dedicated-save-slot` | 1000 | The save slot it resumes from and autosaves to. |
| `dedicated-autosave` | 300 | Seconds between autosaves. 0 for none (it still saves on shutdown). |
| `dedicated-start-module` | empty | With no save, the module a new game starts in. Empty means the game's first. |
| `dedicated-stdin` | 1 | Read admin commands from standard input. |

Example:

    engine --game GAME_DIR --dedicated --host 27015 --coop-max-players 6 --coop-password tableword

With `coop-server` set, a dedicated host also gets a join code. The join-code service allows at most 7 guests per game, so use 7 or fewer there. The full rules (who leads conversations with no host player, saving, exit codes) are in [docs/dedicated_host.md](../docs/dedicated_host.md).

## Saves, loads and conversations

- The host runs the real game. Guests are thin viewers. The host's saves hold the session, including the Free Mode loot each guest has taken.
- Guests load the host's current module from their own install, and see the host's game once it has loaded.
- A conversation that starts right after a module load waits until the guests have finished loading.
- By default only the host's character starts scripted conversations and cutscenes. Change this with `coop-host-only-scenes`.
- When a script jumps the host's party leader during a shared scene, Free Mode guests in the area go along. See [docs/guest_scenes.md](../docs/guest_scenes.md).
- On a dedicated host, the guest who has been in the session longest leads conversations. See [docs/dedicated_host.md](../docs/dedicated_host.md).

## Running your own join-code service

Join codes need a small service that also provides STUN and TURN, so players behind home routers can connect. See [tools/coopserver/README.md](../tools/coopserver/README.md). Point the game at it with `coop-server`, for example `coop-server=coop.example.org` in `reone.cfg`.

## Known limitations

- This co-op branch is developed and tested on Windows only. Linux and macOS builds are untested.
- Without a join-code service you must open a UDP port yourself and share an `ip:port`.
- The engine can be built without the network transport. In that case `--host` and `--join` are refused. See the README for the dependency.
- Co-op is still under development. Expect rough edges.
