# Building Bonds of the Force

Follow the [engine build instructions](../doc/installation.md) for the dependencies and platform commands. Co-op also requires GameNetworkingSockets. Install it before configuring CMake and check that configuration detects it.

On Windows, the [build script](../tools/dev/build.ps1) supports a separate Ninja build directory. Build the engine, shader pack and tests together. Host and guest must use matching builds.

For installer qualification, run **Build and run tests on Windows** on
`main` with **Package the tested Windows Release runtime from main** enabled.
The workflow packages the binaries from that run after the native tests pass,
then starts the extracted engine to check that its DLLs load. Download the
`botf-windows-release-<commit>` Actions artifact and verify the portable ZIP
and engine hashes against `runtime-manifest.json` before building the installer.

Run the native test executable from the build output directory. See the [testing guide](../doc/testing.md) for test targets and fixtures. Campaign testing additionally requires a licensed KotOR installation and matching mods on each peer. [Mod compatibility](dev/mod-compatibility.md)
