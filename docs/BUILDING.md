# Building Bonds of the Force

Follow the [engine build instructions](../doc/installation.md) for the dependencies and platform commands. Co-op also requires GameNetworkingSockets. Install it before configuring CMake and check that configuration detects it.

On Windows, the [build script](../tools/dev/build.ps1) supports a separate Ninja build directory. Build the engine, shader pack and tests together. Host and guest must use matching builds.

Run the native test executable from the build output directory. See the [testing guide](../doc/testing.md) for test targets and fixtures. Campaign testing additionally requires a licensed KotOR installation and matching mods on each peer. [Mod compatibility](dev/mod-compatibility.md)
