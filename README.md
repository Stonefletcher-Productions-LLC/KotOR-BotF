# KotOR: Bonds of the Force

![Three travelers meet beside a freighter on an orbital dock overlooking a blue planet. Original cover illustration.](docs/assets/orbital-dock.png)

Play *Star Wars: Knights of the Old Republic* with friends. One of you plays the protagonist and hosts the campaign. The others take control of companions you recruit along the way. When Carth joins the party, a friend can play **your save's Carth**, with his equipment, combat abilities, and place in the story.

**Development alpha for PC.** Three players have shared a modded Dantooine save in local testing. In a separate two-PC LAN test, a guest joined that area and moved Canderous on the host. A full campaign across separate computers is still being tested. [See current progress](#current-development-and-progress).

**[Progress card](#current-development-and-progress) ? [Interactive tracker downloads](https://github.com/stonefletcher/KotOR-BotF/actions/workflows/project-tracker.yml) ? [Campaign roadmap](https://github.com/stonefletcher/KotOR-BotF/issues/1)**

## Who plays whom?

![Party layouts. Today: the host plays the protagonist and up to two guests play one recruited companion each. Planned for two players: each person controls a pair.](docs/assets/party-lineup.svg)

**Today**, you can host with one or two friends. Each guest controls one available party companion. Before recruitment or during a forced solo scene, a guest can watch until a companion becomes available. The host chooses the story replies and keeps the campaign save.

**Planned for two players**, the host will control the protagonist and one recruit. The guest will control two other recruits. Each person will be able to switch within their pair. This four-character layout follows testing of the regular campaign party.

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

1. **Prepare each computer.** Each player needs their own installed PC copy of KotOR 1, the same mods and options, and the same Bonds of the Force engine build. This fork currently ships as development source. [Build instructions](docs/BUILDING.md)
2. **Host first.** Launch the engine against your modded installation, open the co-op menu, and choose **Host campaign**. Wait for the file check to finish, then start a new campaign or load a copy of a save. Keep a separate save slot for testing.
3. **Invite your friends.** Guests paste the invite from the host or enter a reachable host address and UDP port (default `27015`). Each guest also checks their files, which can take several minutes with the full mod setup.
4. **Take your places.** Accept the guests on the host. For a quick three-player test, load a save with two recruited companions in the active party. On a new game, guests can watch the opening until the story gives them someone to play.

**Playing from different homes.** Start or load a co-op campaign, then choose **Options ? Co-op ? Invite players ? Internet invite**. Your friend pastes it into **Join by invite**. The host runs the campaign and keeps the save. **Internet invite** copies an invite with the available public IPv6 address and a temporary UDP port on a compatible UPnP router. The guest automatically tries both routes when available. If neither connects, connect both computers in Tailscale and send a **Tailscale invite**. These invites work without a BoTF server. See **Connection help** in the Co-op menu for setup and troubleshooting. [Internet play milestone](https://github.com/stonefletcher/KotOR-BotF/issues/38)

**Join-code playtest packages.** When you receive a Windows playtest package with a configured service, run its launcher, select your KotOR install, then use **Host campaign** or **Join by code**. The host shares the code from the Co-op screen. Guests paste it and select **Connect**. Maintainers can build this ZIP from the Windows release workflow by supplying the test service address. [Join-code guide](doc/coop.md)

If a join fails, first check that the host has finished preparing, then compare engine builds and mod choices. For a bug report, include the area, active party, who hosted, and what each player saw. [Report a problem](https://github.com/stonefletcher/KotOR-BotF/issues/new?template=bug_report.md)

## Current development and progress

[![Bonds of the Force campaign readiness and GitHub issue counts](docs/assets/coop-status.svg)](https://github.com/stonefletcher/KotOR-BotF/blob/main/docs/assets/coop-status.svg)

**[Open the tracker downloads](https://github.com/stonefletcher/KotOR-BotF/actions/workflows/project-tracker.yml)**. Open the newest successful run, download **coop-progress-tracker** while signed in, then extract and open **index.html**. For the live work queue, see the [campaign roadmap](https://github.com/stonefletcher/KotOR-BotF/issues/1). GitHub Actions refreshes the card after tracked issue changes and checks for updates daily.

A fresh Endar Spire co-op test on one PC verified Trask's recruitment, guest control, and the transition to the Starboard Section. The remaining route through the escape pod to the Taris apartment still needs a complete co-op test. [Campaign validation](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/7)

Two players tested the first Dantooine Star Map over Ethernet. On the migration build, they continued from that campaign save through the Jedi Enclave and boarded the Ebon Hawk. Both saw Canderous and Bastila's conversation. The guest watched while the scene controlled Canderous and regained him automatically afterward. [Campaign test record](https://github.com/stonefletcher/KotOR-BotF/issues/30)

The latest Windows playtest candidate, `e91578834`, uses protocol 21 and is based on McChaffeeFAF/reone's modawan-based `coop/next`. Both Windows PCs passed 4,151 native tests, and the same package passed the physical Ethernet Enclave-to-Hawk replay. The migrated engine is the current development base. [Migration and CI status](https://github.com/stonefletcher/KotOR-BotF/issues/42) ? [Party design](docs/dev/campaign-party-design.md)

## Credits

Stonefletcher Productions develops **Bonds of the Force** from [McChaffeeFAF's KotOR Co-op](https://github.com/McChaffeeFAF/kotor-coop), built on [reone](https://github.com/seedhartha/reone) by seedhartha and its contributors. The current co-op base is [McChaffeeFAF/reone `coop/next`](https://github.com/McChaffeeFAF/reone/tree/coop/next), forked from modawan/reone. The modawan fork contributed engine and shader work, including Vriff's visual effects. BruhfessorX contributed packaging fixes. [modawan/reone](https://github.com/modawan/reone) | [Upstream integration tracking](https://github.com/stonefletcher/KotOR-BotF/issues/40) The KOTOR Community Portal authors and individual mod makers created the guide and mods used for testing. [Full contributors](CONTRIBUTORS) | [Contributing](CONTRIBUTING.md) | [Artwork](docs/assets/README.md)

This is an unofficial, non-commercial fan project, unaffiliated with Lucasfilm, Disney, BioWare, Aspyr, or Electronic Arts. Star Wars and KotOR belong to their respective owners. Players supply their own game and mod files. The engine source is licensed under [GPL-3.0](COPYING).
