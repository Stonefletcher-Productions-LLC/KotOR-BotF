# Playtest Bonds of the Force

The current Windows build is a pre-alpha, ready for short LAN playtests. The
host keeps the save and picks story replies.

- **Host Co-op** is for two players. The host plays the protagonist and the
  guest creates their own character. Each player also controls one recruited
  companion once the party has two. Press **Tab** to switch between your two
  characters.
- **Host Three-Player** is for three. The host plays the protagonist and each
  guest controls a recruited companion. Guests watch until the party has an
  eligible companion for them. To test it quickly, load a copy of a save with
  two recruited companions.

The layout is fixed when hosting starts. See [the co-op guide](COOP.md) for
how each mode handles items, saves and reconnects.

## Before you start

- Each player needs an installed copy of KotOR 1, the same mods and options,
  and the same Bonds of the Force build. Follow the
  [KotOR 1 mod guide](https://kotor.neocities.org/modding/mod_builds/).
- Download the [Windows playtest installer](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases).
  Extract the ZIP, run **Bonds of the Force Installer.exe**, and choose
  **Set up and launch**. The installer uses a clean English Steam copy and
  prepares a separate modded game copy. If it prompts for a manual download,
  get the named file from its original source, then resume setup. Use
  **Advanced** to verify or repair an existing setup.
- Use the same playtest build on every PC. Each release note names the
  engine revision its installer bundles. To test newer changes, see [Building](BUILDING.md).
- Copy the save you plan to test and keep a separate campaign slot. The first
  file verification can take several minutes on a large mod install. The Co-op
  screen names the current phase (engine, K1 or K2). During the K1 and K2 scans
  it shows how many files were checked, how many came from the local cache, and
  how many MiB were read. A warm scan that reads no bytes is still verifying
  file metadata, not stalled.

## Play on the same network

1. The host opens **Co-op**, chooses **Host Co-op** or **Host Three-Player**,
   lets file verification finish, then starts a new campaign or loads a copied
   save. The portable package's launcher has the same two buttons.
2. The host chooses **Invite players → Copy direct invite**. Guests paste the
   invite into **Join by invite**. A reachable address and UDP port also work
   in that field. The default port is 27015.
3. The host approves each guest. A guest follows the host's layout. In Host
   Three-Player, guests spectate through the opening until recruitment, and
   with fewer eligible companions than guests the remaining guests keep
   watching.

## Try an internet invite

Internet invites are available on the current development build. Invite
routing passed installed-game loopback tests. Gameplay between separate
households still needs verification.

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

Record the build, co-op mode, connection type, story location, active party,
and the steps that led to the problem. A guest can also opt in to sending
their log to the host when asked on joining (see [log sharing](COOP.md#sharing-logs-with-the-host)). Include the exact error and whether file verification
finished. Remove personal details, addresses, and invite codes from screenshots
and logs. [Report a playtest bug](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/new?template=playtest-bug.yml)

---

<p align="center">
<a href="https://stonefletcher.com"><img src="assets/brand/stonefletcher-mark.svg" width="32" alt="Stonefletcher Productions"></a><br>
<sub><b>KotOR: Bonds of the Force</b> is made by <a href="https://stonefletcher.com">Stonefletcher Productions</a><br>
<a href="../README.md">Project home</a> · <a href="https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases">Downloads</a> · <a href="https://stonefletcher.com">stonefletcher.com</a></sub>
</p>
