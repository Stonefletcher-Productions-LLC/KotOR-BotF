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
2. The host chooses **Invite players → Copy LAN invite**. The guest pastes
   the invite into **Join by invite** in the game, or into the installer
   window's join box and selects **Join**. A reachable address and UDP port
   also work. The default port is 27015.
3. The host's Co-op menu shows **Accept** and **Decline** buttons with the
   guest's name. An accepted guest waits in the lobby and joins as soon as the
   host starts or loads the game. If the host is already playing, the guest
   joins at once, or when the host's conversation or cutscene ends.

## Try an internet invite

In v0.2.21, the host chooses **Internet invite (code)** and sends the code to the guest. The guest pastes it into **Join by invite**. Both PCs use the public service at `stonefletcher.com:27200` and can reach each other through Cloudflare TURN without port forwarding.

To use a direct invite instead:

1. The host chooses **Invite players → Direct internet invite** and sends the copied
   invite. The guest pastes it into **Join by invite**.
2. If the direct connection times out, open **Connection help** in the co-op
   menu, or follow [Play over Tailscale](#play-over-tailscale) below. The host
   then copies a **Tailscale invite** instead.
3. If the invite reports that no router answered, the host's router does not
   open ports on request. With a reachable public address, the host can forward
   the game's UDP port by hand: follow the
   [port forwarding guide](PORT_FORWARDING.md). The guest needs no forwarding.

If Windows asks for network access, allow the game on the network profile used
for the session. For a file mismatch, compare the engine builds, game files,
and mod selections before trying again.

## Play over Tailscale

[Tailscale](https://tailscale.com/) puts both PCs on a private network, so
neither player changes router settings. Use it when an internet invite times
out or the router has no public address. The free personal plan is enough.

### Set up once

1. **Install Tailscale on both PCs.** Download it from
   [tailscale.com/download](https://tailscale.com/download), install it, and
   sign in. Each player uses their own account.
2. **Give the guest access to the host PC.** The simplest way is to share the
   host's machine:
   1. The host opens the [Tailscale admin console](https://login.tailscale.com/admin/machines),
      opens the **…** menu next to their PC and chooses **Share**.
   2. The host sends the share link to the guest.
   3. The guest opens the link, signs in and accepts. The host PC now appears
      in the guest's Tailscale menu.

   Sharing only gives the guest access to that one PC. If you would rather
   join one network, the host can invite the guest to their tailnet instead
   (**Users → Invite users** in the admin console).
3. **Find the host's Tailscale address.** On the host, click the Tailscale
   icon in the taskbar tray. The entry for this device shows its address, such
   as `100.x.y.z`; click it to copy. In a terminal, `tailscale ip -4` prints
   the same address.

### Play

1. **Host.** Start or load the campaign as usual. Open **Co-op → Invite
   players → Tailscale invite**. The game copies an invite such as
   `BOTF-100.x.y.z:27015`. Send it to the guest.
2. **Join.** The guest pastes the invite into **Join by invite** in the game,
   or into **Join a friend** in the launcher. Typing the address works too,
   but include the port: `100.x.y.z:27015`. Approve the guest on the host.

If the game says "Connect both PCs in Tailscale, then retry Tailscale invite",
Tailscale is not connected on the host. Open the tray menu, connect, and try
again.

### Check for a direct connection

Tailscale tries to connect the PCs directly. When it cannot, it sends traffic
through its relay servers (DERP). The relay works but adds lag.

1. On the guest, run `tailscale ping <host-name>` in a terminal. Use the host
   PC's name from the Tailscale menu, or its `100.x.y.z` address.
2. A reply ending in `via <ip>:<port>` means a direct connection. `via DERP`
   means the relay is in use.
3. If it stays on DERP after a few pings:
   - Turn on UPnP in the router settings, or forward UDP port 41641 to the PC.
     The host's router matters most, but either side's router can cause it.
   - Use wired Ethernet rather than Wi-Fi if you can.
   - Quit Tailscale from the tray menu, start it again, and ping again.

### Troubleshooting

- **Windows Firewall prompt.** When Windows asks whether `engine.exe` may use
  the network, allow it on **Private networks**. If you dismissed the prompt,
  allow `engine.exe` in **Windows Security → Firewall & network protection →
  Allow an app through firewall**. Do not turn the firewall off.
- **"Version mismatch: you and the host have different releases."** Both PCs
  need the same Bonds of the Force release. Compare the version in each
  launcher's title bar and update the older one.
- **"Your … files differ from the host's".** Both players need the same KotOR
  files and mods.
- **Connecting timed out.** Check that the host is still hosting and that
  both PCs show as connected in Tailscale, then ask for a fresh Tailscale
  invite. If you use custom Tailscale access rules, allow the guest to reach
  the host's UDP port (27015 by default).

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
