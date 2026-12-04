# Building Bonds of the Force

Follow the [engine build instructions](../doc/installation.md) for the dependencies and platform commands. Co-op also requires GameNetworkingSockets. Install it before configuring CMake and check that configuration detects it.

On Windows, the [build script](../tools/dev/build.ps1) supports a separate Ninja build directory. Build the engine, shader pack and tests together. Host and guest must use matching builds. The script finds Visual Studio (any edition, including Build Tools) with vswhere. It uses the `-Root` tool layout when it exists, and otherwise a prebuilt dependency folder (`-DepsDir`, `REONE_DEPS_DIR`, or `build-paired\deps` in the main checkout), copying its DLLs next to the binaries. Builds on one PC wait for each other.

For installer qualification, run **Build and run tests on Windows** on
`main` with **Package the tested Windows Release runtime from main** enabled.
The workflow packages the binaries from that run after the native tests pass,
then starts the extracted engine to check that its DLLs load. Download the
`botf-windows-release-<commit>` Actions artifact and verify the portable ZIP
and engine hashes against `runtime-manifest.json` before building the installer.

Run the native test executable from the build output directory. See the [testing guide](../doc/testing.md) for test targets and fixtures. Campaign testing additionally requires a licensed KotOR installation and matching mods on each peer. [Mod compatibility](dev/mod-compatibility.md)

---

<p align="center">
<a href="https://stonefletcher.com"><img src="assets/brand/stonefletcher-mark.svg" width="32" alt="Stonefletcher Productions"></a><br>
<sub><b>KotOR: Bonds of the Force</b> is made by <a href="https://stonefletcher.com">Stonefletcher Productions</a><br>
<a href="../README.md">Project home</a> · <a href="https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases">Downloads</a> · <a href="https://stonefletcher.com">stonefletcher.com</a></sub>
</p>
