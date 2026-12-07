KotOR: Bonds of the Force playtest
======================

Set up with the Bonds of the Force installer? It did the extracting and the
reone.cfg settings below for you: start co-op from the "Bonds of the Force
Co-op" shortcut, and update with the next installer. To remove it all, see
Uninstalling in the installer's START-HERE.txt.

This folder holds the game engine only. It contains no game files: it
plays from YOUR copy of Star Wars: Knights of the Old Republic (intended
for the Steam version; other versions such as GOG or retail discs may work
but are untested), and never changes it. Star Wars: Knights of the Old
Republic II is OPTIONAL: it can supply the KotOR II look and a gameplay
merge. The tested K1-only setup below disables that merge.

Before starting, extract this package into a separate writable folder outside
Steam/GOG and your original game installation. Keep that folder at a stable
path: moving engine.exe may require new Windows Firewall permission.

Saves are stored in the saves folder beside engine.exe. To continue a save,
COPY its entire slot folder there and keep the original untouched. Do not
replace an existing test slot with the same name. Only the host saves the
campaign. Back up the whole slot, including co-op sidecar files, before trying
a new engine build; compatibility with arbitrary builds or retail is unproven.

1. Double-click "Play KotOR Co-op.cmd". The first time, it finds your
   KotOR install by itself (Steam, including libraries on other drives,
   and GOG). If it can't find it, open Settings and support, click
   Change... and pick the folder that
   has swkotor.exe. KotOR II is detected too and used if present. Your
   name defaults to your Windows user name; change it in Settings and support.
   Display: "Fullscreen windowed" (the default: a borderless window at
   your desktop resolution, easy to Alt+Tab), "Fullscreen" (switches the
   screen to the Size you pick) or "Windowed" (a window of that Size).

   K1-only gameplay playtest: close the launcher before editing reone.cfg.
   Add or change k2merge=0 and hud=k1 above any [Section] headers, then reopen
   it. The launcher preserves k2merge=0 even if it detects KotOR II. Choosing
   the KotOR look alone does NOT disable the K2 gameplay merge. A Bonds of
   the Force installer setup always uses k2merge=0: with k2merge=1 the
   installer treats the setup as needing repair and sets it back.

2. Click Launch Game to host. Start or load a campaign after the file
   check finishes:
     "Launch Game"        two players. The host plays the protagonist and
                          the guest creates their own character. Each
                          player also controls one recruited companion;
                          press Tab to switch between your two characters.
   Bonds of the Force is two-player only: Host Three-Player is retired,
   and saves made in it load as two-player games.
   The layout is fixed when hosting starts. In the game, open Co-op >
   Invite players > Copy direct invite and send the invite to your guests.
   For a friend in another home, try Internet invite; Connection help in
   the same menu covers the Tailscale fallback and, when Internet invite
   says no router answered, Port forwarding. The default game port is
   UDP 27015. Accept each guest's request in the game. Free Mode and
   dedicated hosting are not available.

   Playing over Tailscale (no router changes needed):
     a. Both players install Tailscale from tailscale.com/download and
        sign in with their own accounts.
     b. The host shares their PC with the guest: in the Tailscale admin
        console, open the "..." menu next to the host PC, choose Share,
        and send the link. The guest accepts it.
     c. The host opens Co-op > Invite players > Tailscale invite and sends
        the invite (BOTF-100.x.y.z:27015). The guest pastes it into
        "Join a friend" or the game's Join by invite. A typed Tailscale
        address needs the port: 100.x.y.z:27015.
     d. To check for lag, the guest runs "tailscale ping <host-name>". "via
        DERP" means a slower relay; enabling UPnP on the router or
        forwarding UDP 41641 usually gives a direct connection.
   Full guide: https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/blob/main/docs/PLAYTEST.md#play-over-tailscale

3. To join, paste the host's invite into the launcher's "Join a friend"
   box and press Enter or click Join. A host address also works, with :27015 if
   needed. You play whichever layout the host chose. All players need the
   same release (shown in the launcher's title bar) and matching KotOR mods. The first content check can
   take several minutes with a large install.

   If your build has a join-code service configured, the host can also
   share the code shown in the game's Co-op screen.

   The first time, Windows may warn that engine.exe is an unrecognised app
   (it isn't code-signed): click "More info", then "Run anyway". Windows
   Firewall may ask whether engine.exe may use the network: allow it, or
   co-op cannot connect.

   Setup.cmd, Host.cmd and Join.cmd do the same from a console window if
   the launcher won't open. Host.cmd hosts the two-player
   layout.

   Optional: "Generate enhanced textures" builds extra surface-detail maps
   from your own KotOR install (used by the Enhanced graphics preset). It
   uses time and disk space according to your installed textures.
   The generated files stay on your PC (in the enhanced_textures folder
   here); nothing is uploaded.

4. Something went wrong? Click "Report a bug" in the launcher (or ReportBug.cmd) right after it happens.
   It makes a zip in the reports folder with the game's log, the co-op
   state recording and your settings (no game files, no saves), and opens
   the folder. Attach that zip to a new issue at
   https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues
   with a line about what happened.
   The game runs without a console window. If it cannot start, it shows a
   message and writes engine.log here; launcher errors go to launcher.log.
   The game needs a graphics driver with OpenGL 4.0.

Engine license and credits

This package includes the GNU General Public License in COPYING, project
credits in AUTHORS.md and CONTRIBUTORS, and bundled third-party notices in
licenses/. Source: https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF
