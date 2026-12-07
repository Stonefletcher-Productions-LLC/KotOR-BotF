<div align="center">

<a href="https://stonefletcher.com/open-source#kotor-bonds-of-the-force"><img src="docs/assets/botf-hero.webp" width="100%" alt="KotOR: Bonds of the Force by Stonefletcher Productions. Three travelers meet beside a freighter on an orbital dock overlooking a blue planet. Original cover illustration."></a>

# KotOR: Bonds of the Force

**Play *Star Wars: Knights of the Old Republic* together.**<br>
An open-source co-op campaign mod by [Stonefletcher Productions](https://stonefletcher.com).

[![Latest playtest](https://img.shields.io/github/v/release/Stonefletcher-Productions-LLC/KotOR-BotF?label=playtest&style=flat-square&labelColor=12161e&color=ff6b2c)](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/latest)
[![Windows build](https://img.shields.io/github/actions/workflow/status/Stonefletcher-Productions-LLC/KotOR-BotF/build-test-windows.yml?branch=main&label=windows%20build&style=flat-square&labelColor=12161e)](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/actions/workflows/build-test-windows.yml)
[![Platform: Windows](https://img.shields.io/badge/platform-Windows-8fb3ff?style=flat-square&labelColor=12161e)](#what-you-need)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-8fb3ff?style=flat-square&labelColor=12161e)](COPYING)
[![Made by Stonefletcher Productions](https://img.shields.io/badge/made%20by-Stonefletcher%20Productions-ff6b2c?style=flat-square&labelColor=12161e)](https://stonefletcher.com)

**[Download the playtest](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/latest)** · [How it works](#who-plays-whom) · [Screenshots](#gameplay-screenshots) · [Start a campaign](#start-a-campaign) · [Progress](#development-progress) · [Guides](#guides) · [stonefletcher.com](https://stonefletcher.com)

</div>

> [!NOTE]
> **Windows development alpha.** Paired co-op passed a scoped Taris hideout playtest on two Windows PCs. Full-campaign validation is pending. [Paired co-op playtest](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/pull/61)

## Two players, four characters

The host plays the protagonist, the guest creates their own character, and each player controls one recruited companion. Press **Tab** to switch within your pair. When Carth joins the party, a friend can play **your save's Carth**, with his equipment, combat abilities, and place in the story.

<table>
<tr>
<td width="33%" valign="top">

**Your campaign, shared**

The host keeps the campaign save and chooses story replies. Friends join the game the host is already playing.

</td>
<td width="33%" valign="top">

**Real companions**

Guests play the companions you recruit along the way, not stand-ins. Aboard the Ebon Hawk and in the Taris hideout, they keep playing during ordinary visits.

</td>
<td width="33%" valign="top">

**Built for modded KotOR**

Developed against the KOTOR Community Portal mod build. File verification checks that every PC matches before you connect.

</td>
</tr>
</table>

### What you need

| | |
| --- | --- |
| **Game** | A clean English Steam copy of KotOR 1 for each player |
| **Build** | The same Bonds of the Force installer version on every PC |
| **Mods** | The same community mods and options. See [mod compatibility](#mod-compatibility) |
| **System** | Windows. Each player hosts or joins from their own PC |

**Windows playtest download.** The current Windows playtest installer is [v0.2.14](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/latest), a pre-alpha with one window to set up, launch or join, a host lobby in the Co-op menu, a shared party inventory in Host Co-op, quick reconnect for guests, and the guest fixes found since the second two-PC playtest. This build also brings the latest upstream engine work: a reworked character sheet, charts and galaxy map, a scalable pointer, per-channel logging with log specs, and a batch of single-player fixes. The [release notes](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/latest) list what each installer includes and how to install or update. Every player needs the same installer version: update every host and guest before connecting. The [release checklist](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/71) tracks the paired-mode installer and its validation.

## Who plays whom?

<p align="center">
<a href="docs/tracker/ROADMAPS.md#two-players-four-characters"><img src="docs/assets/modes-two-player.svg" width="49%" alt="Host Co-op: two players, four characters. The host plays the protagonist and a companion. The guest plays their own character and a companion. Tab switches within each pair. The party shares one inventory and one credit pool."></a>
<a href="docs/tracker/ROADMAPS.md#three-players-three-characters"><img src="docs/assets/modes-three-player.svg" width="49%" alt="Host Three-Player: three players, three characters. The host plays the protagonist and two guests each play a recruited companion."></a>
</p>

- **Host Co-op** starts a paired campaign. Each player controls their main character and one recruited companion when both companions are available. The party shares one inventory and one credit pool. [Two-player roadmap](docs/tracker/ROADMAPS.md#two-players-four-characters)
- **Host Three-Player** lets up to two guests control recruited companions. Guests can spectate before recruitment or during forced solo scenes. [Three-player roadmap](docs/tracker/ROADMAPS.md#three-players-three-characters)

The host chooses story replies and keeps the campaign save.

**Aboard the Ebon Hawk and in the Taris hideout**, guests can keep playing their companions during ordinary visits. If the host speaks to a guest's companion, the guest spectates until the conversation ends. In a three-player test across two PCs, the party also kept its assignments through a shipboard save and reload.

**When the story requires the protagonist to go alone**, guests can follow the scene as spectators. On the first Dantooine landing, a guest watched the Jedi Council and automatically regained Canderous when the host could choose companions again. On departure, the party picker rechecks who can travel before the host's choices take effect. [Hub playtests and remaining scenarios](docs/dev/campaign-hubs.md)

## Gameplay screenshots

Captured in the Windows development build of Bonds of the Force with the KOTOR Community Patch 1.10.0 and the rest of our test mod setup. The Endar Spire shot uses a later-game character to show lightsaber combat aboard the ship. More on [stonefletcher.com](https://stonefletcher.com/#current-project).

<table>
<tr>
<td width="50%" valign="top">
<a href="docs/assets/screenshots/endar-spire.webp"><img src="docs/assets/screenshots/endar-spire.webp" alt="A blue lightsaber arcs toward a Sith trooper in a bright starship corridor."></a>
<br><b>Endar Spire.</b> Lightsaber combat in the Starboard Section.
</td>
<td width="50%" valign="top">
<a href="docs/assets/screenshots/dantooine.webp"><img src="docs/assets/screenshots/dantooine.webp" alt="Three party members stand among weathered stones in the golden grasslands of Dantooine."></a>
<br><b>Dantooine.</b> The party explores the Matale Grounds.
</td>
</tr>
<tr>
<td width="50%" valign="top">
<a href="docs/assets/screenshots/taris.webp"><img src="docs/assets/screenshots/taris.webp" alt="Sith troopers and civilians face one another in a blue-lit Upper City passage."></a>
<br><b>Taris.</b> A Sith patrol stops civilians in the Upper City.
</td>
<td width="50%" valign="top">
<a href="docs/assets/screenshots/ebon-hawk.webp"><img src="docs/assets/screenshots/ebon-hawk.webp" alt="Carth stands beside the cockpit controls with a sunset visible through the Ebon Hawk windows."></a>
<br><b>Ebon Hawk.</b> Carth in the cockpit at sunset.
</td>
</tr>
</table>

## Start a campaign

On Windows, open the installer and select **Set up co-op**. Once verification finishes, the same window offers **Launch Game** for the host and **Join** for a guest with a host IP, invite or code. Returning players can also use the **Bonds of the Force Co-op** shortcut.

<p align="center">
<img src="docs/assets/quick-start.svg" width="100%" alt="Three steps. 1: every player matches their KotOR 1 install, mods and Bonds of the Force build. 2: the host opens Co-op, picks a mode and starts a game or loads a save. 3: the host copies a direct invite and the guest pastes it into Join by invite.">
</p>

1. **Match your installs.** Each player needs a PC copy of KotOR 1, the same community mods and options, and the same Bonds of the Force build. Use the [latest Windows playtest installer](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/latest) on every PC, or [build from source](docs/BUILDING.md).
2. **Host a campaign.** Open **Co-op** and select **Host Co-op** or **Host Three-Player**, let file verification finish, then start a game or load a copied save. The host keeps the save and makes story choices. If you already have a campaign open, select **Co-op** from the pause menu to choose either hosting mode.
3. **Invite a friend on the same network.** Choose **Invite players → Copy direct invite**. Your friend pastes it into **Join by invite**. Approve the guest on the host. For a quick movement test, load a save with a recruited companion in the active party.

<details>
<summary><b>Playing from different homes</b></summary>
<br>

Choose **Internet invite** to try automatic router mapping, or **Tailscale invite** if both PCs have Tailscale access. One internet invite can include IPv6 and a mapped IPv4 route when both are available. Players host their own games. Open **Connection help** for setup and troubleshooting. A campaign playtest between separate households is still pending. [Playtest guide](docs/PLAYTEST.md) · [Internet play milestone](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/38)

</details>

<details>
<summary><b>Join-code playtest packages</b></summary>
<br>

In the Windows playtest launcher, select **Launch Game** to host a two-player campaign. A guest can paste the host IP or invite and press **Enter** or select **Join**. Packages with a configured join-code service also accept the code from the host's Co-op screen. For three players, open **Settings and support** and select **Host Three-Player**. [Join-code guide](doc/coop.md)

</details>

Found a problem? [Report a playtest bug](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/new?template=playtest-bug.yml).

## Mod compatibility

**Bonds of the Force is being built for the KOTOR 1 PC setup from the KOTOR Community Portal's mod builds guide.** Pick the spoiler-free guide for a first playthrough or the full guide if you already know the story. Follow the guide's installation order and coordinate optional choices with everyone who will join. [Mod builds guide](https://kotor.neocities.org/modding/mod_builds/) | [KOTOR 1 spoiler-free](https://kotor.neocities.org/modding/mod_builds/k1/spoiler-free) | [KOTOR 1 full](https://kotor.neocities.org/modding/mod_builds/k1/full)

Our recorded setup has **200 installation steps**, including patches and optional choices. We checked that **21,398 game resource files** matched across the source installation and both test copies. On that setup, two guests moved Carth and Canderous independently, saw one another move, and kept their assignments after the host saved and reloaded. Other combinations of mods and the rest of the campaign still need playtesting. [Tested setup and known gaps](docs/dev/mod-compatibility.md)

## Development progress

<p align="center">
<a href="docs/tracker/ROADMAPS.md#two-players-four-characters"><img src="docs/assets/coop-two-player.svg" width="49%" alt="Two players, four characters. Paired co-op milestones and validation status." align="top"></a>
<a href="docs/tracker/ROADMAPS.md#three-players-three-characters"><img src="docs/assets/coop-three-player.svg" width="49%" alt="Three players, three characters. Three-player co-op milestones and validation status." align="top"></a>
</p>

**[Read both roadmaps, playtest evidence, and issue status](docs/tracker/ROADMAPS.md)** on GitHub.

**[Open the interactive tracker downloads](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/actions/workflows/project-tracker.yml)**. Open the newest successful run, download **coop-progress-tracker** while signed in, then extract and open **index.html**. For the live work queue, see the [open issues](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues?q=is%3Aissue+is%3Aopen). GitHub Actions refreshes the roadmaps and cards after tracked issue changes and checks for updates daily.

<details>
<summary><b>Latest playtest notes</b></summary>
<br>

A fresh Endar Spire co-op test on one PC verified Trask's recruitment, guest control, and the transition to the Starboard Section. The remaining route through the escape pod to the Taris apartment still needs a complete co-op test. [Campaign validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/7)

Later checkpoint tests verified the Leviathan rescue and both Star Forge epilogues. A Star Forge retest reached Malak's dialogue from a retained Command Center save after the earlier run's diagnostic movement interfered with the scene. [Star Forge validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/67)

Two players tested the first Dantooine Star Map over Ethernet. On the migration build, they continued from that campaign save through the Jedi Enclave and boarded the Ebon Hawk. Both saw Canderous and Bastila's conversation. The guest watched while the scene controlled Canderous and regained him automatically afterward. [Campaign test record](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/30)

The migrated engine is now on `main`. The Windows candidate `e91578834` passed 4,151 native tests on each PC and the physical Ethernet Enclave-to-Hawk replay. The macOS shutdown fix merged after Intel and Apple Silicon CI passed. [Migration](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/42) · [macOS fix](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/pull/60)

</details>

## Guides

| For players | For contributors |
| --- | --- |
| [Playtest guide](docs/PLAYTEST.md): set up, connect and report results | [Building from source](docs/BUILDING.md) |
| [Co-op design](docs/COOP.md): party rules, progression and shared scenes | [Contributing](CONTRIBUTING.md) and the clean-room rule |
| [Join codes and network setup](doc/coop.md) | [Project architecture](doc/project-architecture.md) |
| [Roadmaps and playtest evidence](docs/tracker/ROADMAPS.md) | [Mod compatibility audit](docs/dev/mod-compatibility.md) |
| [Releases](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases) | [All guides](docs/README.md) |

## Credits

Stonefletcher Productions develops **Bonds of the Force** from [McChaffeeFAF's KotOR Co-op](https://github.com/McChaffeeFAF/kotor-coop), built on [reone](https://github.com/seedhartha/reone) by seedhartha and its contributors. The current co-op base is [McChaffeeFAF/reone `coop/next`](https://github.com/McChaffeeFAF/reone/tree/coop/next), forked from modawan/reone. The modawan fork contributed engine and shader work, including Vriff's visual effects. BruhfessorX contributed packaging fixes. [modawan/reone](https://github.com/modawan/reone) | [Upstream integration tracking](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/40) The KOTOR Community Portal authors and individual mod makers created the guide and mods used for testing. [Full contributors](CONTRIBUTORS) | [Contributing](CONTRIBUTING.md) | [Artwork](docs/assets/README.md)

This is an unofficial, non-commercial fan project, unaffiliated with Lucasfilm, Disney, BioWare, Aspyr, or Electronic Arts. Star Wars and KotOR belong to their respective owners. Players supply their own game and mod files. The engine source is licensed under [GPL-3.0](COPYING).

<div align="center">
<br>
<a href="https://stonefletcher.com"><img src="docs/assets/brand/stonefletcher-footer.svg" width="100%" alt="Stonefletcher Productions. Every project, paid and free. Visit stonefletcher.com."></a>

[Website](https://stonefletcher.com) · [This project](https://stonefletcher.com/open-source#kotor-bonds-of-the-force) · [Portfolio](https://stonefletcher.com/portfolio) · [Commissions](https://stonefletcher.com/commissions) · [itch.io](https://stonefletcher-productions.itch.io/) · [GitHub](https://github.com/Stonefletcher-Productions-LLC)

</div>
