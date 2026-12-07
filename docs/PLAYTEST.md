# Playtest Bonds of the Force

The current Windows build is a pre-alpha, ready for short LAN playtests. The
host keeps the save and picks story replies.

Bonds of the Force is for two players. In **Host Co-op** the host plays the
protagonist and the guest creates their own character. Each player also
controls one recruited companion once the party has two. Press **Tab** to
switch between your two characters. The party shares one inventory and one
credit pool, as in single-player KotOR. Host Three-Player has been retired
([#245](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/245)).

See [the co-op guide](COOP.md) for how items, saves and reconnects work.

## Before you start

- Each player needs an installed copy of KotOR 1, the same mods and options,
  and the same Bonds of the Force build. Follow the
  [KotOR 1 mod guide](https://kotor.neocities.org/modding/mod_builds/).
- Download the [Windows playtest installer](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases).
  Extract the ZIP, run **Bonds of the Force Installer.exe**, and select
  **Set up co-op**. The installer uses a clean English Steam copy and
  prepares a separate modded game copy. If it prompts for a manual download,
  get the named file from its original source, then select **Set up co-op**
  again. The same window then shows **Launch Game** and **Join**. When a new
  version needs it, the main button reads **Update setup** or **Repair setup**.
  To check or rebuild an existing setup, open **Settings and support** and
  select **Verify existing setup** or **Install and verify** (shown as
  **Repair setup** once a setup exists).
- Use the same playtest build on every PC. Each release note names the
  engine revision its installer bundles. To test newer changes, see [Building](BUILDING.md).
- Copy the save you plan to test and keep a separate campaign slot. The first
  file verification can take several minutes on a large mod install. The Co-op
  screen names the current phase (engine, K1 or K2). During the K1 and K2 scans
  it shows how many files were checked, how many came from the local cache, and
  how many MiB were read. A warm scan that reads no bytes is still verifying
  file metadata, not stalled.

## Play on the same network

1. The host selects **Launch Game** in the installer window, opens **Co-op**
   and chooses **Host Co-op**, then lets file verification finish. The Co-op
   menu is the lobby: the host can invite and accept a guest before starting a
   new campaign or loading a copied save.
2. The host chooses **Invite players → Copy direct invite**. The guest pastes
   the invite into **Join by invite** in the game, or into the installer
   window's join box and selects **Join**. A reachable address and UDP port
   also work. The default port is 27015.
3. The host's Co-op menu shows **Accept** and **Decline** buttons with the
   guest's name. An accepted guest waits in the lobby and joins as soon as the
   host starts or loads the game. If the host is already playing, the guest
   joins at once, or when the host's conversation or cutscene ends.

## Try an internet invite

Internet invites are available on the current development build. Invite
routing passed installed-game loopback tests. Gameplay between separate
households still needs verification.

1. The host chooses **Invite players → Internet invite** and sends the copied
   invite. The guest pastes it into **Join by invite**.
2. If the direct connection times out, open **Connection help** in the co-op
   menu. For the Tailscale fallback, install Tailscale on both PCs and share
   access to the host device. The host can then copy a **Tailscale invite**.
3. If the invite reports that no router answered, the host's router does not
   open ports on request. The host can forward the game's UDP port by hand:
   follow the [port forwarding guide](PORT_FORWARDING.md). The guest needs no
   forwarding.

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
