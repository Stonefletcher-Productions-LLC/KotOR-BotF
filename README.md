# KotOR: Bonds of the Force

**Two players, four characters.** Play *Star Wars: Knights of the Old Republic* together. The host plays the protagonist, the guest creates their own character, and each player controls one recruited companion. Press **Tab** to switch within your pair.

**Windows development alpha.** Paired co-op passed a scoped Taris hideout playtest on two Windows PCs. Full-campaign validation is pending. [Paired co-op playtest](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/pull/61)

![Three travelers meet beside a freighter on an orbital dock overlooking a blue planet. Original cover illustration.](docs/assets/orbital-dock.png)

Play *Star Wars: Knights of the Old Republic* with friends. One of you plays the protagonist and hosts the campaign. The others take control of companions you recruit along the way. When Carth joins the party, a friend can play **your save's Carth**, with his equipment, combat abilities, and place in the story.

**Windows playtest downloads.** Check the [release notes](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases) for the modes included in each installer. The Windows v0.2.0 playtest installer includes four-character co-op. The [release checklist](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/71) tracks the paired-mode installer and its validation. Each player needs a clean English Steam copy of KotOR 1 and the same installer version.

**[Start a playtest](#start-a-campaign-test)** ? [Gameplay screenshots](https://stonefletcher.com/#current-project) ? [Progress tracker](#current-development-and-progress) ? [Report a bug](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/new?template=playtest-bug.yml)

## Who plays whom?

- **Host Co-op** starts a paired campaign. Each player controls their main character and one recruited companion when both companions are available. Items and credits are shared within each pair. [Two-player roadmap](docs/tracker/ROADMAPS.md#two-players-four-characters)
- **Host Three-Player** lets up to two guests control recruited companions. Guests can spectate before recruitment or during forced solo scenes. [Three-player roadmap](docs/tracker/ROADMAPS.md#three-players-three-characters)

The host chooses story replies and keeps the campaign save.

**Aboard the Ebon Hawk and in the Taris hideout**, guests can keep playing their companions during ordinary visits. If the host speaks to a guest's companion, the guest spectates until the conversation ends. In a three-player test across two PCs, the party also kept its assignments through a shipboard save and reload.

**When the story requires the protagonist to go alone**, guests can follow the scene as spectators. On the first Dantooine landing, a guest watched the Jedi Council and automatically regained Canderous when the host could choose companions again. On departure, the party picker rechecks who can travel before the host's choices take effect. [Hub playtests and remaining scenarios](docs/dev/campaign-hubs.md)

## Mod compatibility

**Bonds of the Force is being built for the KOTOR 1 PC setup from the KOTOR Community Portal's mod builds guide.** Pick the spoiler-free guide for a first playthrough or the full guide if you already know the story. Follow the guide's installation order and coordinate optional choices with everyone who will join. [Mod builds guide](https://kotor.neocities.org/modding/mod_builds/) | [KOTOR 1 spoiler-free](https://kotor.neocities.org/modding/mod_builds/k1/spoiler-free) | [KOTOR 1 full](https://kotor.neocities.org/modding/mod_builds/k1/full)

Our recorded setup has **200 installation steps**, including patches and optional choices. We checked that **21,398 game resource files** matched across the source installation and both test copies. On that setup, two guests moved Carth and Canderous independently, saw one another move, and kept their assignments after the host saved and reloaded. Other combinations of mods and the rest of the campaign still need playtesting. [Tested setup and known gaps](docs/dev/mod-compatibility.md)

## Gameplay screenshots

Captured in the Windows development build of Bonds of the Force with the KOTOR Community Patch 1.10.0 and the rest of our test mod setup. The Endar Spire shot uses a later-game character to show lightsaber combat aboard the ship.

[![A blue lightsaber arcs toward a Sith trooper in a bright starship corridor.](docs/assets/screenshots/endar-spire.webp)](docs/assets/screenshots/endar-spire.webp)

**Endar Spire.** Lightsaber combat in the Starboard Section.

[![Three party members stand among weathered stones in the golden grasslands of Dantooine.](docs/assets/screenshots/dantooine.webp)](docs/assets/screenshots/dantooine.webp)

**Dantooine.** The party explores the Matale Grounds.

[![Sith troopers and civilians face one another in a blue-lit Upper City passage.](docs/assets/screenshots/taris.webp)](docs/assets/screenshots/taris.webp)

**Taris.** A Sith patrol stops civilians in the Upper City.

[![Carth stands beside the cockpit controls with a sunset visible through the Ebon Hawk windows.](docs/assets/screenshots/ebon-hawk.webp)](docs/assets/screenshots/ebon-hawk.webp)

**Ebon Hawk.** Carth in the cockpit at sunset.

## Start a campaign test

1. **Match your installs.** Each player needs a PC copy of KotOR 1, the same community mods and options, and the same Bonds of the Force build. Use the [Windows playtest installer listed in the release notes](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases) on every PC, or [build from source](docs/BUILDING.md).
2. **Host a campaign.** Open **Co-op** and select **Host Co-op** or **Host Three-Player**, let file verification finish, then start a game or load a copied save. The host keeps the save and makes story choices. If you already have a campaign open, select **Co-op** from the pause menu to choose either hosting mode.
3. **Invite a friend on the same network.** Choose **Invite players ? Copy direct invite**. Your friend pastes it into **Join by invite**. Approve the guest on the host. For a quick movement test, load a save with a recruited companion in the active party.

**Playing from different homes.** Choose **Internet invite** to try automatic router mapping, or **Tailscale invite** if both PCs have Tailscale access. One internet invite can include IPv6 and a mapped IPv4 route when both are available. Players host their own games. Open **Connection help** for setup and troubleshooting. A campaign playtest between separate households is still pending. [Playtest guide](docs/PLAYTEST.md) ? [Internet play milestone](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/38)

**Join-code playtest packages.** When you receive a Windows playtest package with a configured service, run its launcher, select your KotOR install, then use **Host campaign** or **Join by code**. The host shares the code from the Co-op screen. Guests paste it and select **Connect**. Maintainers can build this ZIP from the Windows release workflow by supplying the test service address. [Join-code guide](doc/coop.md)

## Current development and progress

[![Two players, four characters. Paired co-op milestones and validation status.](docs/assets/coop-two-player.svg)](docs/tracker/ROADMAPS.md#two-players-four-characters)

[![Three players, three characters. Three-player co-op milestones and validation status.](docs/assets/coop-three-player.svg)](docs/tracker/ROADMAPS.md#three-players-three-characters)

**[Read both roadmaps, playtest evidence, and issue status](docs/tracker/ROADMAPS.md)** on GitHub.

**[Open the interactive tracker downloads](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/actions/workflows/project-tracker.yml)**. Open the newest successful run, download **coop-progress-tracker** while signed in, then extract and open **index.html**. For the live work queue, see the [open issues](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues?q=is%3Aissue+is%3Aopen). GitHub Actions refreshes the roadmaps and cards after tracked issue changes and checks for updates daily.

A fresh Endar Spire co-op test on one PC verified Trask's recruitment, guest control, and the transition to the Starboard Section. The remaining route through the escape pod to the Taris apartment still needs a complete co-op test. [Campaign validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/7)

Later checkpoint tests verified the Leviathan rescue and both Star Forge epilogues. A Star Forge retest reached Malak's dialogue from a retained Command Center save after the earlier run's diagnostic movement interfered with the scene. [Star Forge validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/67)

Two players tested the first Dantooine Star Map over Ethernet. On the migration build, they continued from that campaign save through the Jedi Enclave and boarded the Ebon Hawk. Both saw Canderous and Bastila's conversation. The guest watched while the scene controlled Canderous and regained him automatically afterward. [Campaign test record](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/30)

The migrated engine is now on `main`. The Windows candidate `e91578834` passed 4,151 native tests on each PC and the physical Ethernet Enclave-to-Hawk replay. The macOS shutdown fix merged after Intel and Apple Silicon CI passed. [Migration](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/42) ? [macOS fix](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/pull/60)

## Credits

Stonefletcher Productions develops **Bonds of the Force** from [McChaffeeFAF's KotOR Co-op](https://github.com/McChaffeeFAF/kotor-coop), built on [reone](https://github.com/seedhartha/reone) by seedhartha and its contributors. The current co-op base is [McChaffeeFAF/reone `coop/next`](https://github.com/McChaffeeFAF/reone/tree/coop/next), forked from modawan/reone. The modawan fork contributed engine and shader work, including Vriff's visual effects. BruhfessorX contributed packaging fixes. [modawan/reone](https://github.com/modawan/reone) | [Upstream integration tracking](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/40) The KOTOR Community Portal authors and individual mod makers created the guide and mods used for testing. [Full contributors](CONTRIBUTORS) | [Contributing](CONTRIBUTING.md) | [Artwork](docs/assets/README.md)

This is an unofficial, non-commercial fan project, unaffiliated with Lucasfilm, Disney, BioWare, Aspyr, or Electronic Arts. Star Wars and KotOR belong to their respective owners. Players supply their own game and mod files. The engine source is licensed under [GPL-3.0](COPYING).
