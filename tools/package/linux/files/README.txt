KotOR: Bonds of the Force playtest (Linux / Steam Deck)
===========================================

This folder holds the game engine only. It contains no game files: it
plays from YOUR copy of Star Wars: Knights of the Old Republic (the Steam
version, which Steam installs for Proton; it is a Windows install and that
is fine, only the data files are read), and never changes it. Star Wars:
Knights of the Old Republic II is OPTIONAL: with it you get the KotOR II
look and its feats, powers and classes; without it the game plays KotOR 1
with the KotOR look.

1. Run ./play.sh (double-click it, or run it in a terminal). The first time
   it finds your KotOR install by itself: Steam in
   ~/.local/share/Steam, ~/.steam/steam, the Flatpak Steam, other Steam
   libraries listed in libraryfolders.vdf, and the Steam Deck SD card; GOG
   copies in ~/GOG Games, ~/Games and the default Heroic and Lutris Wine
   prefixes (also their Flatpaks). Folder names may be in any capitalisation
   (Override or override). KotOR II is detected too and used if present. If it
   can't find KotOR 1 it asks for the folder with swkotor.exe.
   Run ./setup.sh to choose again.

2. To host: choose "Host Co-op" for two players with two characters each
   (./host.sh paired), or "Host Three-Player" for the host plus up to two
   guests playing companions (./host.sh). Then New Game or Load Game as
   usual. In the game, Co-op > Invite players copies an invite to send to
   your friend. With a join-code service configured, your join code (like K7QM-4TXR) shows on the main menu's
   Co-op screen and in game under Options > Co-op. Send it to your friend.

3. To join: choose "Join a co-op game" and paste the invite or type the code
   (or ./join.sh CODE, or an ip:port). You play whichever layout the host
   chose. Co-op uses UDP; if you host on your own network, forward
   the host port (27015) or use a join code.

4. Steam Deck: the engine notices a Deck (Gaming Mode, or the user "deck") and
   starts at the panel's 1280x800, fullscreen, with a larger interface. To
   make the interface bigger or smaller, put guiscale=1.5 (and, for the text,
   guitextscale=0.75) in reone.cfg; --width, --height and --fullscreen work
   the same way.

   To start it from Gaming Mode, add it as a non-Steam game in Desktop Mode:
     a. Steam > Games > Add a Non-Steam Game to My Library > Browse, choose
        play.sh (set the file filter to "All files"), Add.
     b. Right-click the new entry > Properties. Launch options: leave empty for
        the menu, or use "host", "host paired", "join CODE" or "solo" to skip
        the menu.
     c. Properties > Compatibility: tick "Force the use of a specific Steam Play
        compatibility tool" and choose "Steam Linux Runtime 3.0 (sniper)". This
        runs the native Linux engine inside Valve's container of current
        libraries, so it behaves the same on every SteamOS version. (If it is
        not in the list, install it once: Library > filter "Tools" >
        "Steam Linux Runtime 3.0 (sniper)" > Install.) Do NOT choose Proton:
        the engine is a native Linux program, not a Windows one.
     d. Questions (name, game folders) appear as dialogs when there is no
        terminal (zenity or kdialog, both present on SteamOS). Run play.sh once
        from Desktop Mode first so setup finds your games.
   Your KotOR installs on the Deck's SD card are found too (Steam libraries on
   /run/media/...). They are Windows installs run through Proton; only the data
   files are read.

5. Something went wrong? ./report-bug.sh packs the game's log, the co-op
   recording and your settings (no game files, no saves) into reports/ as a
   .tar.gz. Send that to the developer with a line about what happened.

Dependencies. The package carries its own SDL3, networking, FFmpeg and OpenAL
libraries in lib/. It relies on the system for the C and C++ runtimes and the
graphics stack (OpenGL via Mesa or a vendor driver, X11 or Wayland, ALSA/
PulseAudio/PipeWire); nothing needs installing on a normal desktop or a Deck.
If the engine does not start, run "ldd bin/engine" and look for "not found".

Needs: a 64-bit Linux with OpenGL 4.0+ (Mesa or a vendor driver), glibc 2.38
or newer (VERSION.txt names the exact need). Other libraries (SDL3,
networking, FFmpeg, OpenAL) are bundled in lib/.

Engine license and credits

This package includes the GNU General Public License in COPYING, project
credits in AUTHORS.md and CONTRIBUTORS, and bundled third-party notices in
licenses/. Source: https://github.com/stonefletcher/KotOR-BotF
