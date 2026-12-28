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

The guest plays a companion you recruit along the way, not a stand-in, beside their own character.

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

**[Windows v0.2.27 prerelease](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/tag/installer-v0.2.27)** bundles the installer window libraries and defers package verification until setup. It includes the v0.2.25 Undercity fixes and launcher updater. If you already have v0.2.25 or v0.2.26, use **Check for updates** in the co-op launcher. Back up your saves and update both PCs to this version. A clean Steam install and live multiplayer testing are still pending.

**Updating from v0.2.24 or earlier**

Extract the new ZIP into a fresh folder and run the installer once. Keep your existing setup folder and choose **Update setup**. For future builds, close the game and select **Check for updates** from the installed co-op launcher or installer. It checks the project's GitHub releases, asks before installing a prerelease, verifies the download against GitHub's SHA-256 digest and opens setup to apply it in place. Both players need the same version.

**Windows playtest download.** The [v0.2.23 Windows installer](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/tag/installer-v0.2.23) includes the compiled launcher and opt-in host firewall configuration. Setup and verification leave Windows Firewall unchanged. Hosts can optionally allow the game on one UDP port and one network profile. Older rules stay in place. Review the [hosting instructions](tools/bonds-of-the-force/START-HERE.txt) before upgrading.

Both builds are unsigned. Compare the ZIP with the published SHA-256 checksum. If security software flags a file, keep protection enabled and report the filename, detection name and scan link or hash.

Update both PCs before connecting. If your setup still has the older textures from v0.2.20 or earlier, choose **Update setup** — the installer now backs up and removes only those 12 obsolete texture files in place with automatic rollback instead of copying the entire game. Your campaign saves carry forward. For internet play, use the in-game [port forwarding guide](docs/PORT_FORWARDING.md) or [Tailscale instructions](docs/PLAYTEST.md#play-over-tailscale).

## Who plays whom?

<p align="center">
<a href="docs/tracker/ROADMAPS.md#two-players-four-characters"><img src="docs/assets/modes-two-player.svg" width="49%" alt="Host Co-op: two players, four characters. The host plays the protagonist and a companion. The guest plays their own character and a companion. Tab switches within each pair. The party shares one inventory and one credit pool."></a>
</p>

- **Host Co-op** starts a paired campaign. Each player controls their main character and one recruited companion when both companions are available. The party shares one inventory and one credit pool. [Two-player roadmap](docs/tracker/ROADMAPS.md#two-players-four-characters)
- Bonds of the Force is two-player only. Host Three-Player has been retired; saves made in it load as Host Co-op. [Issue #245](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/245)

The host chooses story replies and keeps the campaign save.

**The guest's partner stays the guest's.** A conversation, a party screen or a scripted character switch never makes the guest's partner the host's leader: the host keeps the protagonist. [Issue #245](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/245)

**When the story requires the protagonist to go alone**, the guest's character sits the scene out and the guest follows it as a spectator. [Hub playtests and remaining scenarios](docs/dev/campaign-hubs.md)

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

**Windows v0.2.24** allows one interactive session at a time on each PC. If the installer, launcher or game is already open, switch to that window. Close older versions before upgrading so Windows can replace their launcher files.

<p align="center">
<img src="docs/assets/quick-start.svg" width="100%" alt="Three steps. 1: every player matches their KotOR 1 install, mods and Bonds of the Force build. 2: the host opens Co-op, chooses Host Co-op and starts a game or loads a save. 3: the host copies a direct invite and the guest pastes it into Join by invite.">
</p>

1. **Match your installs.** Each player needs a PC copy of KotOR 1, the same community mods and options, and the same Bonds of the Force build. Use the [latest Windows playtest installer](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases/latest) on every PC, or [build from source](docs/BUILDING.md).
2. **Host a campaign.** Open **Co-op** and select **Host Co-op**, let file verification finish, then start a game or load a copied save. The host keeps the save and makes story choices. If you already have a campaign open, select **Co-op** from the pause menu to host it.
3. **Invite a friend on the same network.** Choose **Invite players → Copy direct invite**. Your friend pastes it into **Join by invite**. Approve the guest on the host. For a quick movement test, load a save with a recruited companion in the active party.

<details>
<summary><b>Playing from different homes</b></summary>
<br>

Choose **Internet invite** to try automatic router mapping, or **Tailscale invite** if both PCs have Tailscale access. One internet invite can include IPv6 and a mapped IPv4 route when both are available. Players host their own games. Open **Connection help** for setup and troubleshooting, or follow the step-by-step [Tailscale guide](docs/PLAYTEST.md#play-over-tailscale). A campaign playtest between separate households is still pending. [Playtest guide](docs/PLAYTEST.md) · [Internet play milestone](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/38)

</details>

<details>
<summary><b>Join-code playtest packages</b></summary>
<br>

In the Windows playtest launcher, select **Launch Game** to host a two-player campaign. A guest can paste the host IP or invite and press **Enter** or select **Join**. Packages with a configured join-code service also accept the code from the host's Co-op screen. [Join-code guide](doc/coop.md)

</details>

Found a problem? [Report a playtest bug](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/new?template=playtest-bug.yml).

## Mod compatibility

**Bonds of the Force is being built for the KOTOR 1 PC setup from the KOTOR Community Portal's mod builds guide.** Pick the spoiler-free guide for a first playthrough or the full guide if you already know the story. Follow the guide's installation order and coordinate optional choices with everyone who will join. [Mod builds guide](https://kotor.neocities.org/modding/mod_builds/) | [KOTOR 1 spoiler-free](https://kotor.neocities.org/modding/mod_builds/k1/spoiler-free) | [KOTOR 1 full](https://kotor.neocities.org/modding/mod_builds/k1/full)

Our recorded setup has **200 installation steps**, including patches and optional choices. We checked that **21,398 game resource files** matched across the source installation and both test copies. On that setup, in the retired Host Three-Player, two guests moved Carth and Canderous independently, saw one another move, and kept their assignments after the host saved and reloaded. Other combinations of mods and the rest of the campaign still need playtesting. [Tested setup and known gaps](docs/dev/mod-compatibility.md)

## Development progress

<p align="center">
<a href="docs/tracker/ROADMAPS.md#two-players-four-characters"><img src="docs/assets/coop-two-player.svg" width="49%" alt="Two players, four characters. Paired co-op milestones and validation status." align="top"></a>
</p>

**[Read the roadmap, playtest evidence, and issue status](docs/tracker/ROADMAPS.md)** on GitHub.

**[Open the interactive tracker downloads](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/actions/workflows/project-tracker.yml)**. Open the newest successful run, download **coop-progress-tracker** while signed in, then extract and open **index.html**. For the live work queue, see the [open issues](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues?q=is%3Aissue+is%3Aopen). GitHub Actions refreshes the roadmaps and cards after tracked issue changes and checks for updates daily.

<details>
<summary><b>Latest playtest notes</b></summary>
<br>

**Taris changes to test in v0.2.24** cover host health on the guest HUD, party healing in the Undercity, shield use and companion attacks. Guests receive confirmation when a shield takes effect or runs out. Dialogue close-ups center the speaker, and the Undercity gate scene can recover from a stalled script pause. These changes still need a two-PC campaign playtest.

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
