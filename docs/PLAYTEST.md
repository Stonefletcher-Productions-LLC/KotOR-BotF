# Playtest Bonds of the Force

The current Windows build is ready for short LAN playtests. Start a new game
to test recruitment or load a copy of a save with two recruited companions to
test a three-player party. The host keeps the save and picks story replies.
Guests watch until the party has an eligible companion for them to control.

## Before you start

- Each player needs an installed copy of KotOR 1, the same mods and options,
  and the same Bonds of the Force build. Follow the
  [KotOR 1 mod guide](https://kotor.neocities.org/modding/mod_builds/).
- Use the same Windows test build on every PC. The installer is nearing
  completion. To build locally, see [Building](BUILDING.md).
- Copy the save you plan to test and keep a separate campaign slot. The first
  file verification can take several minutes on a large mod install.

## Play on the same network

1. The host opens **Co-op → Host campaign**, lets file verification finish,
   then starts a new campaign or loads a copied save.
2. On the current main build, guests select **Join by address** and enter the
   host's local address and UDP port. The default port is `27015`. On the
   invite build, the host can choose **Invite players → Copy direct invite**
   and guests can paste it into **Join by invite**.
3. The host approves each guest. In the opening, guests can spectate until
   recruitment. With fewer eligible companions than guests, the remaining
   guests keep watching.

## Try an internet invite

Use matching copies of the [internet-invite build](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/pull/50).
Invite routing has passed installed-game loopback tests. Gameplay between
separate households still needs verification.

1. The host chooses **Invite players → Internet invite** and sends the copied
   invite. The guest pastes it into **Join by invite**.
2. If the direct connection times out, open **Connection help** in the co-op
   menu. For the Tailscale fallback, install Tailscale on both PCs and share
   access to the host device. The host can then copy a **Tailscale invite**.
3. With a reachable public address, the host can optionally forward the
   game's UDP port to the host PC. The guest needs no forwarding.

If Windows asks for network access, allow the game on the network profile used
for the session. For a file mismatch, compare the engine builds, game files,
and mod selections before trying again.

## Report a playtest bug

Record the build, connection type, story location, active party, and the steps
that led to the problem. Include the exact error and whether file verification
finished. Remove personal details, addresses, and invite codes from screenshots
and logs. [Report a playtest bug](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/new?template=playtest-bug.yml)
