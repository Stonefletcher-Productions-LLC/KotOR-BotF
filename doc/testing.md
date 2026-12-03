# Testing

## Unit Tests

- Install GoogleTest with GoogleMock and configure CMake project with `-DBUILD_TESTS=ON` (enabled by default)
- Build tests: `cmake --build build --config RelWithDebInfo --target tests`
- From the build directory (`cd build`), run unit tests: `ctest -VV -C RelWithDebInfo`

For single-configuration generators, also set `-DCMAKE_BUILD_TYPE=RelWithDebInfo` when configuring.

## Portable native test runs

Copy `tests.exe` and its runtime DLLs from the build output together on Windows.
The determinism golden data and OIT shader source used by the native tests are
embedded at build time, so the copied executable needs no source checkout and
can run from an unrelated working directory. CMake regenerates these embedded
fixtures when either source file changes. Do not set `KOTOR_DETERMINISM_UPDATE`
on validation machines: that developer-only option deliberately rewrites the
source golden file and skips its comparison.

## Functional Testing

- Pick functionality or a module to test
- Examine game resources in the toolkit application
- Play using vanilla engine with saved games and cheat codes to determine expected behaviour
- Play reone in developer mode with console commands to verify behaviour
