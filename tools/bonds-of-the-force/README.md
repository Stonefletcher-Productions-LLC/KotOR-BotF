# Bonds of the Force Installer

Windows setup for the recorded Bonds of the Force KotOR 1 profile.

Run the offline archive regression tests with Python 3.11:

    python -m unittest discover -s tools/bonds-of-the-force -p test_acquire.py -v

Run this command from the repository root. The tests use temporary synthetic
archives and do not require game files, mod downloads, or network access.

- installer.py owns the setup window, staging and verification.
- archive-catalog.json defines the inputs, their lookup paths and source links.
  Regenerate it with build_catalog.py and the private handoff records, then review the changes.
  confirmed-source-pages.json records exact-filename and extraction checks plus
  corrections confirmed against the preserved community guide.
- replay-recipe.json contains the recorded sequence and selected install actions.
  replay.py uses the original HoloPatcher build from the Unique Sith Governor
  download after checking the patcher hash. It applies the widescreen resources
  and preserves the Steam executable.
- permissions.json records which exact downloads this build may bundle. Keep
  notices and attribution in the upstream archives.
- mod-stack-manifest.json and verify-mod-stack.py come from the starter kit.
- The Windows installer ships its Orbital Dock artwork, launch scripts and START-HERE.txt. After verification, Launch Game hosts a paired campaign and Join accepts a host IP or invite. Settings and support provides game options, diagnostics and repair.

Run build.ps1 with the dated engine archive, its full commit and the tested
SHA-256 of both the archive and engine.exe, the directory containing the
approved upstream archives, and a new output directory. Use Windows Python 3.11
with PyInstaller 6.22.3. The build checks the engine archive and executable against the
tested digest, verifies bundled archive permissions and hashes, and records
the source and engine digests alongside the installer. Pass `-ZipName`
with the release filename. The build writes its matching `.sha256` file.

    .\build.ps1 -EngineZip C:\path\to\engine.zip -EngineCommit $commit -EngineExeSha256 $engineHash -EngineZipSha256 $zipHash -ApprovedArchives C:\path\to\archives -OutputDirectory C:\path\to\build -Python C:\path\to\python.exe

The Windows build uses the .NET Framework 4.x compiler for BotFLauncher.exe.
Host, join and solo launch directly. Advanced settings still use Windows
PowerShell with RemoteSigned. Build the engine package with the matching
tools/package/files scripts. A preview without signing credentials is unsigned.

For signed builds, sign engine.exe and texgen.exe in the engine build first,
then test and hash that archive. Pass -RequireSigned and -SignFile to build.ps1.
The script block receives one absolute path per call (launcher and installer).
Use the approved signing provider with timestamping and throw on failure.
The build verifies all four Authenticode signatures before creating the ZIP.
Never put signing secrets in arguments or source control.

Publish the Windows installer ZIP with a SHA-256 checksum on GitHub Releases.
Build it from the tagged installer source and the engine named in START-HERE.txt.
Before publishing, run the full replay on a clean English Steam copy, pass the
bundled resource verifier, and join a BoTF session from that game copy. Verify
an existing setup and exercise repair before shipping changes to those paths.
Include the supported base build and any manual download steps in the release
notes. Keep the raw handoff records, game files, and uncleared archives local.

With each new installer version, also update the tracker's `summary`, the
`release` gate and the newest installer receipt in `docs/tracker/snapshot.json`,
then run `node docs/tracker/build.mjs --offline --write-status` and commit the
regenerated `ROADMAPS.md` and status cards with it (issue #206). The scheduled
tracker refresh updates only issue states, not this curated text.
