# Modded baseline compatibility

Tracking: [mod inventory #6](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/6),
[campaign/network validation #7](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/7).
The reference setup is the [KOTOR Community Portal mod builds guide](https://kotor.neocities.org/modding/mod_builds/), using the KOTOR 1 PC build. The manifest below records the choices in the tested installation.

## What this inventory proves

The local installation record contains **200 completed installation steps**, not
200 independently verified mods. Steps include optional variants, compatibility
patches, removals and deliberately superseded assets. The recorded order is in
`mod-stack-manifest.json`; each step's runtime compatibility remains **untested**
unless a linked issue or campaign receipt establishes otherwise.

The SHA-256 audit completed on **2026-12-02 05:07 UTC**. The source install and
both isolated test copies are content-identical within the selected resource
scope: **21,398 files / 26,409,689,855 bytes** per install, including 5,817 Override
files and 344 module files. No missing, extra or changed files were found.
All three sorted content manifests have digest
`24647c2dc0bb0eebde70b4f7cb512ebbef3700dc52753f0c672d3b022a12cb59`.
Group digests and the exact aggregation algorithm are in
[the manifest](mod-stack-manifest.json). Original saves and installation files
were not modified. Identical inputs do not establish runtime compatibility.

Evidence sources are the existing `install_state.json`, `install.log`, `install.py`,
`pass2.py`, `fix_hqb.py`, `widescreen.py`, extracted mod readmes and actual installed
files. These local installation tools contain historical paths and are evidence,
not safe commands to rerun. The manifest contains names and digests only, never
game or mod payloads.

## Version and installation evidence

Extracted source directories identify KOTOR Community Patch **1.10.0**, KOTOR
Dialogue Fixes **5.5**, Thematic Companions **1.0.1**, Thematic The One **1.0.2**,
and JC's Minor Fixes **1.1**. The Unique Sith Governor readme identifies **1.2.0**.
These are source-package version evidence, not proof that every individual final
file still comes from that package: later steps intentionally overwrite earlier
ones. Many other versions are only partially identifiable from archive/directory
names. The final resource digest, ordered steps and chosen variants are the
reproducible baseline; version attribution remains incomplete.

Installation warnings need context:

- K1CP reported 11 Override-shadow warnings: `man26_enter4` through
  `man26_enter7`, `man26_exit4` through `man26_exit7`, and `dan13_bluecryst`,
  `dan13_goldcryst`, `dan13_grncryst`. Those resources remain in Override. Test
  the Manaan transitions and Dantooine crystal behavior with the final winners;
  do not delete them simply to silence a warning.
- High Quality Blasters logged two errors for the deliberately omitted
  `keblastore.utm`. The subsequent repair log explicitly accepts the omitted
  store patch, renames the ion-rifle model pair and removes conflicting models
  and an item. The installed `w_ionrfl_004.mdl` exists and the old spelling does
  not. Validate the intended store inventory and weapon appearance in play;
  an installer error count alone is not the final compatibility result.
- The recorded Redrob model/texture cleanup and later UCO compatibility patches
  deliberately retain some later replacement assets. Reinstalling whole folders
  would undo that composition.
- Fourteen texture basenames still have both TGA and TPC files in Override:
  `lts_kataarn`, `lts_swpg`, `n_mandalorian02`, `n_qarrenb01`, `n_quarrenh01`,
  `n_twilekf01`, `n_twilekfa01`, `pfbal01`, `pfbam01`, `pfbas01`, `pmbala01`,
  `pmbama01`, `pmbasa01`, `p_carthba01`. The texture provider takes whichever
  format is found in the source searched first (Override, then class-1
  archives, resource images, class-2 archives such as the texture packs and
  modules, then BIFs) and, within one source, the TPC, as the original game
  and xoreos do. So for all fourteen the Override TPC is shown, not the TGA,
  in retail and in this engine alike. Every pair differs: the TGAs are mostly
  2048x2048 32-bit, the TPCs DXT5 at 256 to 2048. A loose TXI next to the pair
  (`n_qarrenb01`, `n_quarrenh01`, `pfbas01`) is applied to the TPC; whether
  retail does the same is not yet confirmed. Confirm the intended visual
  winner in engine; the earlier recorded duplicate-cleanup step does not mean
  the final stack is duplicate-free. No files were removed during this audit.

  The recipe now deletes all fourteen TPCs in a step placed after the Redrob
  step (#145), so the installed HD TGA reskins win again and their loose TXIs
  apply to the TGAs. The engine's TPC-over-TGA lookup order is unchanged: only
  the stack changed. This also changes `stack_digest()`, so a stage built from
  the previous recipe is not reused.

## Original executable patches versus engine behavior

`widescreen.py` adds work beyond the 200-step record: UniWS resolution/movie
patches, the HR Menus executable patch, the large-address-aware (4GB) flag,
1920x1080 GUI resources, a Galaxy Map HR Menu patch and replacement movies.
The source and both test copies' `swkotor.exe` exactly match the local `ws_build`
executable (SHA-256 `a927d56acb9afd9ae90009824c1c8cbd411cceb8c3bd17f1e7cb31d249043d33`).

Co-op runs its own `engine.exe`, so the binary patches to `swkotor.exe` do not
execute in this engine. `ResourceDirector::loadAuxiliaryResources` does read the
original executable as a cursor-resource source; that is separate from executing
its patched code. This is not proof that their user-facing behavior is
missing: the replacement engine has its own display, UI and memory behavior.
Acceptance must test the equivalent result, especially menu geometry, mouse
targets, aspect ratio, movie sizing and native 64-bit operation. The accompanying
GUI/movie resources **are** game assets and must remain in parity and rendering
tests. Installer executables such as HoloPatcher are build-time tools; the final
data they produce, rather than the installer binary, affects runtime.

## Validation matrix

All rows below remain open. A matching digest means identical inputs, not correct
interpretation by this replacement engine.

| Group | Representative installed changes | Required combined-stack evidence |
| --- | --- | --- |
| Startup and party | Character Startup Changes/patch, Thematic Companions, Recruit T3-M4 Early | New game, tutorial, recruitment, forced swaps, host/guest ownership, saves |
| Core scripts and dialogue | K1CP, Dialogue Fixes, Jedi Choice, Juhani restoration/romance, Ebon Hawk party conversations | Quest globals, speaker selection, branching replies, normal completion, XP and persistent state |
| Forced scenes and endings | All Hands on Deck, Leviathan Differentiated Dialogue, Dark Sacrifice, Dark-Side Ending enhancement, vision/hologram changes | Solo/party restrictions, missing companions, cutscene actors, return to player control, light/dark routes |
| Added/restored locations and travel | Yavin Hangar, Hidden Bek Control Room, Crashed Republic Cruiser, Taris Rapid Transit, Manaan Fast Travel | Door/trigger transitions, ready checks, area exits, save/rejoin and resource resolution |
| Combat and progression | Rebalanced Grenades, Multifire/Autofire, Battle Meditation, Sneak Attack, Force-power/alignment and repair changes | Host simulation, guest commands, damage/effects, feats/powers, level-up and equipment serialization |
| Stores and items | HQ Blasters, security spikes, Ajunta swords, logical datapads, Jedi Tailor, training lightsabers | Correct item/store winners, equip/unequip, inventory transfer, unique/plot items and save round trips |
| Minigames | Swoop Bike Upgrades, Balanced Pazaak, Turret Minigame Remover | Modified progression trigger, rewards, bypass semantics and return to campaign |
| Models, textures and effects | Ultimate packs, character overhauls, custom Selkath animation, weapon models, skyboxes, animated effects | Render review, animations, bounds/collision, model variants, alpha/emissive behavior and guest appearances |
| Audio and movies | Ported VO/K1CP compatibility, Elder Droid VO, Minor Music Tweaks, 1080p movies | Duration, playback, lip sync, dialogue completion, cutscene timing and skip behavior |
| GUI and executable equivalents | HR Menus, Galaxy Map HR patch, UniWS, 4GB flag | Native engine resolutions, interactive hitboxes, text, aspect ratio, memory pressure and movie viewport |

The concrete acceptance tickets are [forced-party/early T3 #13](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/13),
[endings/holograms #14](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/14),
[minigames #15](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/15),
[K1CP Override winners #16](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/16),
[textures/blasters/models #17](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/17),
and [binary-patch equivalents #18](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/18).
They are validation work, not claims that the listed mods are broken.

## Join safety

The original join check hashes `chitin.key` and `dialog.tlk`, but only names and
sizes for module files; it omits Override, and TLK differences are warning-only.
Therefore an accepted connection does not establish mod parity. This is tracked
as [fingerprint bug #9](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/9).
Record the exact engine revision alongside resource hashes for every campaign
receipt. Prefer strict content parity for the initial baseline; any cosmetic-only
exception needs an explicit tested allowlist.

The audit covers `chitin.key`, `dialog.tlk`, `patch.erf`, and the data, lips,
modules, movies, Override, rims, streammusic, streamsounds, streamwaves and
TexturePacks trees. It excludes saves, logs, launchers, utilities, original-engine
DLLs/executables and runtime settings. Optional K2 merge inputs, external live
package roots or extra resources require their own manifest if enabled; this K1
receipt does not validate them.

## Completion gates

- [x] Final resource hashes match on the original read-only source and both test copies (2026-12-02 receipt).
- [ ] Resolve missing package versions and retain the final ordered variant choices.
- [ ] Fix and regress join fingerprint coverage (#9).
- [ ] Exercise every validation row and attach exact revision/manifest receipts.
- [ ] File individual reproducible incompatibilities and rerun affected interactions.
- [ ] Complete full modded campaign and cross-machine acceptance (#7).
- [ ] Accept any remaining limitations explicitly before calling the base stable.
