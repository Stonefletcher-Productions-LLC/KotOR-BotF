<p align="center">
  <img src="docs/assets/stonefletcher-coop-hero.svg" alt="KotOR: Bonds of the Force - an original starship crossing a blue starfield. Campaign co-op, built together." width="100%">
</p>

# KotOR: Bonds of the Force

**A shared galaxy. A stable campaign first.**

Stonefletcher Productions' development fork of
[McChaffeeFAF's KotOR Co-op](https://github.com/McChaffeeFAF/kotor-coop),
powered by the open-source [reone engine](https://github.com/seedhartha/reone).
The engine reads your installed copy of *Star Wars: Knights of the Old Republic*.
Bonds of the Force is designed for campaign co-op with two or three people.

| Players | Planned active party | Who controls whom |
| --- | --- | --- |
| Two | Four characters | The host controls the protagonist and one companion. The guest controls two recruited companions. Each player can switch within their pair. |
| Three | Three characters | The host controls the protagonist. Each guest takes control of one existing story companion. |

Both layouts use the campaign's actual companions, with their quest identities,
dialogue and equipment. The host chooses story replies. During a forced solo scene
or before enough companions join, guests without an eligible character spectate
until control can resume. The planned four-character layout follows acceptance of
the modded baseline. Eight-player Free Mode is outside the fork's design.

**Development alpha / Unreleased source changes / GPL-3.0**

| Follow development | Build and understand | Report and contribute |
| --- | --- | --- |
| [Progress map](#current-development-and-progress) | [Build from source](docs/BUILDING.md) / [Co-op architecture](docs/COOP.md) | [Bug reports](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues/new?template=bug_report.md) / [Contributing](CONTRIBUTING.md) |
| [Baseline work queue](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues/1) | [Validation evidence](docs/dev/coop-baseline-validation.md) | [All issues](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues) |

## Current development and progress

[![Co-op progress map: verified evidence, outstanding validation, tracked fixes and deferred four-character work](docs/assets/coop-status.svg)](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues/1)

The image is a dated snapshot of tracked work and validation evidence. Click it
to open the work queue; tile counts are not a percentage of campaign completion.

This fork is stabilizing co-op against the recorded mod setup. A complete modded
campaign and two-computer play are **not yet accepted**. The separate mode with two
players and one companion each (four active characters) starts only after that
baseline passes; it is not implemented by these fixes.

- Read the [campaign party design and implementation plan](docs/dev/campaign-party-design.md).
- Follow the [baseline work queue](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues/1)
  and [deferred four-character plan](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues/8).
- An optional [offline dashboard](docs/tracker/README.md) provides filters and
  detailed issue links. The progress image above is viewable directly on GitHub.
- Review the [campaign acceptance matrix](docs/dev/coop-baseline-validation.md)
  and [mod compatibility inventory](docs/dev/mod-compatibility.md).
- Development automation follows the [baseline skill](.agents/skills/kotor-coop-baseline/SKILL.md).

Current source fixes scripted vector placement, click locks after reload, saved
creature/item replication, and container actions interrupting tutorial dialogue.
Protocol 17 also binds guest commands and steering to their area generation so
delayed input cannot operate on a reloaded world. Use matching source builds on
both peers; these changes are not part of the v0.5.2 release below.

<p align="center">
  <img src="docs/assets/coop-roadmap.svg" alt="Campaign roadmap: validate three players controlling the protagonist and two recruited companions. After baseline acceptance, add two-player parties with two characters per person." width="100%">
</p>

## Get started

### This Stonefletcher development fork

The changes described above are **unreleased source work**. Follow the
[build instructions](docs/BUILDING.md), use matching builds on all peers, and
review the [mod inventory](docs/dev/mod-compatibility.md) before testing.
Start the host first. Wait for its file check to finish and the hosting screen
to appear before guests join. Each guest checks their own installed files, which
can take several minutes on a large mod setup.
Compatibility with every mod is a validation goal, not an established result.
The [acceptance matrix](docs/dev/coop-baseline-validation.md) records what has
actually been checked. Keep experimental sessions separate from your normal saves.

### Upstream v0.5.2 player package

For the upstream alpha, the original project's packages and launcher steps are
below. **They do not contain this fork's fixes.** Upstream v0.5.2 uses protocol 15;
this source tree uses protocol 17, so the two cannot play together.

1. Find the **v0.5.2 upstream release** under
   **[McChaffeeFAF releases](https://github.com/McChaffeeFAF/kotor-coop/releases)** and unzip it
   anywhere (not inside your game folder).
2. Double-click **Play KotOR Co-op.cmd**. The first time, it finds your game installs by
   itself (Steam, including libraries on other drives, and GOG). If it can't, click
   *Change...* and pick the folder that has `swkotor.exe`.
3. Choose *Play solo*, *Host a co-op game* or *Join by IP:port*.

The first time, Windows may warn that `engine.exe` is an unrecognised app (it is not
code-signed): click *More info*, then *Run anyway*. Allow it through Windows Firewall
when asked, or co-op cannot connect. On Linux, run `./play.sh` from the Linux package
instead.

**What you need**

- **Your own copy of Star Wars: Knights of the Old Republic**, ideally the Steam version
  (other versions such as GOG may work but are untested). No game files are included or
  downloaded; the engine reads your install and never changes it.
- **Knights of the Old Republic II is optional.** If you have it installed, the engine
  can use its interface look, and merges KotOR II's feats, Force powers and classes into
  the KotOR campaign.

## Host and join by IP

- **Host:** click *Host a co-op game*, then start a new game or load a save. You host on
  **UDP port 27015**. For friends outside your home network, **forward UDP 27015** on
  your router to your PC and allow `engine.exe` through your firewall. Then send them
  your **public IP** address and the port, for example `203.0.113.7:27015`.
- **Join:** type the host's IP:port into the launcher and click *Join by IP:port*. An
  address without a port uses 27015.
- **Same network (LAN):** use the host's local IP address (for example `192.168.1.10`);
  no port forwarding is needed.
- When someone connects, the host gets an **Accept / Decline** prompt.

In the **upstream v0.5.2 package**, Story Mode takes up to 3 players: the host plays the main character and friends take
over companions. **Free Mode** takes up to 8 players, each with their own character.

## Known issues

Current fork work is tracked in [our issue queue](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues).
A full modded campaign and two-computer acceptance remain open. The following
limitations were documented for the upstream v0.5.2 alpha:

- **KotOR II tables for guest stand-ins** aren't written yet: in a KotOR II game a guest
  with no free companion plays a copy of the host's character.
- **Free Mode map:** a guest exploring a different area from the host doesn't reveal that
  area's map.
- **Gamepad support** is lightly tested.
- All players must run the same version (network protocol 15: v0.5.2 does not play with v0.5.0 or v0.5.1).

## Reporting bugs

- Open an issue on **[GitHub Issues](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues)**
  with the *Bug report* template.
- Right after the problem happens, click *Report a bug* in the launcher (or run
  **ReportBug.cmd**; `./report-bug.sh` on Linux). It packs the game's log, the co-op
  recording and your settings (no game files, no saves) into the `reports` folder.
  Attach that file to the issue.
- Include the source commit or upstream release version, mod setup, host/guest role
  and reproduction steps. Review the report for private information before attaching it.
- Questions and ideas: open a [feature request](https://github.com/stonefletcher/kotor-bonds-of-the-force/issues/new?template=feature_request.md).

## Engine capabilities

The development build supports player-hosted campaign sessions. See the acceptance matrix above for tested scenarios.

- **Host-authoritative co-op**: the host runs the game, and guests send what they do and
  see the host's world. The host can admit up to two guests.
- **Connect by IP:port** over UDP; no account or server needed.
- **Co-op chat and pings.**
- **Campaign hosting** uses a player as the story authority. [Dedicated hosting has been retired](docs/dedicated_host.md).
- **KotOR II systems in KotOR** (optional, with a KotOR II install): KotOR II's feats,
  Force powers and prestige classes in the KotOR campaign.
- **Enhanced graphics**: bloom, soft shadows, ambient occlusion, tone mapping,
  reflections and more, each effect switchable in *Options > Graphics*. A fresh install
  starts with a tuned selection on, and the Retail preset gives the original look.
  *Surface Detail* maps can be generated on your PC from your own textures
  ([docs/texgen.md](docs/texgen.md)).
- **Gamepad support** with rebinding ([docs/gamepad.md](docs/gamepad.md)).
- **Linux and Steam Deck**: finds Steam (including Flatpak), GOG, Heroic and Lutris
  installs.

## Building from source

CMake and a C++17 compiler on Windows (Visual Studio and vcpkg) or Linux. See
**[docs/BUILDING.md](docs/BUILDING.md)**. The unit tests need no game files
([docs/TESTING.md](docs/TESTING.md)). How the engine and co-op are put together:
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [docs/COOP.md](docs/COOP.md).
Contributions are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

Stonefletcher Productions maintains this development fork and its baseline
stabilization work. The existing engine and co-op foundation come from the projects
and contributors below; this branding does not change their authorship.

- **[McChaffeeFAF / kotor-coop](https://github.com/McChaffeeFAF/kotor-coop)**,
  the direct upstream project, including the v0.5.2 co-op foundation;

- **reone** by seedhartha and its contributors, the engine this project is based on;
- the **modawan** fork, whose commits form a large part of this tree;
- the forks and ports credited in [CONTRIBUTORS](CONTRIBUTORS);
- contributors to this project, including **BruhfessorX** (packaging fixes).

Thank you to all of them. The full list is in [CONTRIBUTORS](CONTRIBUTORS).

## This is a fan project

This is an unofficial, non-commercial fan project. It is not affiliated with, endorsed
by or connected to Lucasfilm, Disney, BioWare, Aspyr or Electronic Arts. Star Wars,
Knights of the Old Republic and related names are trademarks of their respective
owners. You need your own, legally obtained copy of the game. This repository contains
no game files.

Licence: GPL-3.0, see [COPYING](COPYING). Source files keep their copyright headers.

## Project provenance

The engine's behaviour was matched using public file-format documentation, observation
of the original games, and clean-room research notes. No original game code or assets
are included or distributed.

The README illustrations are original vector artwork created for this fork; they
contain no game artwork. See [artwork notes](docs/assets/README.md) for their source
and licensing. Upstream copyright headers, [CONTRIBUTORS](CONTRIBUTORS), and
[COPYING](COPYING) remain intact.
