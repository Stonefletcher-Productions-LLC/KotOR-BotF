#!/usr/bin/env bash
# Packaging-only smoke test: synthetic ELF engine and shaderpack fixture.
# Runs the real packager; does NOT build or validate the game engine or shaders.
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd -P)"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for command in cc patchelf objdump ldd tar cmp; do
    command -v "$command" >/dev/null || { echo "missing test dependency: $command" >&2; exit 1; }
done
mkdir -p "$work/fixture bin" "$work/output" "$work/extracted"
cat >"$work/engine.c" <<'C'
#include <stdio.h>
#ifdef WITH_FIXTURE_LIB
extern int package_fixture(void);
#endif
int main(void) {
#ifdef WITH_FIXTURE_LIB
    if (package_fixture() != 42) return 1;
#endif
    puts("SYNTHETIC packaging fixture: not the KotOR engine");
    return 0;
}
C
cat >"$work/library.c" <<'C'
int package_fixture(void) { return 42; }
C
cat >"$work/fixture bin/shaderpack" <<'SH'
#!/usr/bin/env bash
set -euo pipefail
[ -d "$1" ] && [ -f "$1/f_icon.glsl" ]
printf '%s\n' 'SYNTHETIC shaderpack fixture: not a shader archive' >"$2/shaderpack.erf"
SH
chmod +x "$work/fixture bin/shaderpack"

for libraries in system-only bundled; do
    if [ "$libraries" = bundled ]; then
        cc -shared -fPIC "$work/library.c" -o "$work/fixture bin/libpackagefixture.so"
        cc -DWITH_FIXTURE_LIB "$work/engine.c" -L"$work/fixture bin" -lpackagefixture \
            -Wl,-rpath,'$ORIGIN' -o "$work/fixture bin/engine"
    else
        cc "$work/engine.c" -o "$work/fixture bin/engine"
    fi
    for server in absent configured; do
        release="smoke-$libraries-$server"
        server_args=()
        if [ "$server" = configured ]; then server_args=(--server example.invalid:27020); fi
        bash "$REPO/tools/package/make_linux_package.sh" \
            --bin "$work/fixture bin" --out "$work/output" --release "$release" \
            --lib-path "$work/fixture bin" "${server_args[@]}" >"$work/package.log" 2>&1 || {
                cat "$work/package.log"; exit 1;
            }
        name="KotOR-Coop-Linux-$release"
        archive="$work/output/$name.tar.gz"
        test -s "$archive"
        tar -xzf "$archive" -C "$work/extracted"
        unpacked="$work/extracted/$name"
        # Exact bytes from repository root, checked in the extracted archive.
        cmp "$REPO/COPYING" "$unpacked/COPYING"
        cmp "$REPO/CONTRIBUTORS" "$unpacked/CONTRIBUTORS"
        cmp "$REPO/AUTHORS.md" "$unpacked/AUTHORS.md"
        cmp "$REPO/extern/libbacktrace/LICENSE" "$unpacked/licenses/libbacktrace-LICENSE.txt"
        cmp "$REPO/extern/dearimgui/LICENSE.txt" "$unpacked/licenses/dearimgui-LICENSE.txt"
        test -s "$unpacked/shaderpack.erf"
        test -x "$unpacked/play.sh"
        test -s "$unpacked/VERSION.txt"
        if [ "$server" = configured ]; then
            grep -Fx 'coop-server=example.invalid:27020' "$unpacked/coop-defaults.cfg"
        else
            if grep -q '^coop-server=' "$unpacked/coop-defaults.cfg"; then
                echo "unexpected configured server" >&2; exit 1
            fi
        fi
        if [ "$libraries" = bundled ]; then
            test -f "$unpacked/lib/libpackagefixture.so"
        else
            test -z "$(find "$unpacked/lib" -type f -print -quit)"
        fi
        # Check the actual packaged ELF rpath; no LD_LIBRARY_PATH rescue.
        test "$(patchelf --print-rpath "$unpacked/bin/engine")" = '$ORIGIN/../lib'
        env -u LD_LIBRARY_PATH "$unpacked/bin/engine"
        echo "PASS: $release archive contains exact COPYING/CONTRIBUTORS"
    done
done
echo 'PASS: synthetic Linux packaging smoke test; game/runtime not tested'
