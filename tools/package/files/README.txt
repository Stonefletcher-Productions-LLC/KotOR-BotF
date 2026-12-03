KotOR: Bonds of the Force playtest
======================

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
   and GOG). If it can't find it, click Change... and pick the folder that
   has swkotor.exe. KotOR II is detected too and used if present. Your
   name defaults to your Windows user name; change it in the box.
   Display: "Fullscreen windowed" (the default: a borderless window at
   your desktop resolution, easy to Alt+Tab), "Fullscreen" (switches the
   screen to the Size you pick) or "Windowed" (a window of that Size).

   K1-only gameplay playtest: close the launcher before editing reone.cfg.
   Add or change k2merge=0 and hud=k1 above any [Section] headers, then reopen
   it. The launcher preserves k2merge=0 even if it detects KotOR II. Choosing
   the KotOR look alone does NOT disable the K2 gameplay merge. If you opt
   into the merge (k2merge=1 with k2game set), every player must enable it and
   use matching KotOR II gameplay files as well as matching KotOR I mods.

2. To host on a LAN, click "Host a co-op game", then start or load a
   campaign after the file check finishes. Share your LAN IPv4 address
   with your guests. The default
   game port is UDP 27015. Accept each guest's request in the game. This is
   Story campaign co-op: host protagonist plus up to two guests controlling
   recruited companions. Free Mode, dedicated hosting and four-character
   parties are not available.

3. To join, enter your host's LAN IP address in the launcher, with
   :27015 if needed, then click Join. All players need the same engine
   build and matching KotOR mods. The first content check can take
   several minutes with a large install.

   If your build has a join-code service configured, the host can also
   share the code shown in the game's Co-op screen.

   The first time, Windows may warn that engine.exe is an unrecognised app
   (it isn't code-signed): click "More info", then "Run anyway". Windows
   Firewall may ask whether engine.exe may use the network: allow it, or
   co-op cannot connect.

   Setup.cmd, Host.cmd and Join.cmd do the same from a console window if
   the launcher won't open.

   Optional: "Generate enhanced textures" builds extra surface-detail maps
   from your own KotOR install (used by the Enhanced graphics preset). It
   uses time and disk space according to your installed textures.
   The generated files stay on your PC (in the enhanced_textures folder
   here); nothing is uploaded.

4. Something went wrong? Click "Report a bug" in the launcher (or ReportBug.cmd) right after it happens.
   It makes a zip in the reports folder with the game's log, the co-op
   state recording and your settings (no game files, no saves), and opens
   the folder. Send that zip to the developer with a line about what
   happened.

Engine license and credits

This package includes the GNU General Public License in COPYING, project
credits in AUTHORS.md and CONTRIBUTORS, and bundled third-party notices in
licenses/. Source: https://github.com/stonefletcher/KotOR-BotF
