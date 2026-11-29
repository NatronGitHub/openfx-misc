#!/bin/bash
# Plug-in unload test used by the CI: run openfx's plugin-unload-test
# (openfx/Support/tests/regression/PluginUnloadTest.cpp, the CMake target plugin-unload-test, which
# CMakeLists.txt builds with the bundles in build/plugin-unload-test; its ctest plugin_unload_<bundle>
# runs it on the bundles of the build tree) on every *.ofx.bundle binary
# found under the given directories (default: the current directory; e.g. a CMake install prefix),
# each one twice: dlclose() must really unload it, and it must load again. Hosts that unload a
# plug-in and load it again (e.g. to rescan the plug-ins) otherwise keep its old static state.
# The binary must also have no thread-local variable: macOS never unloads such a binary
# (MH_HAS_TLV_DESCRIPTORS), and on Linux plugin-unload-test fails on its PT_TLS program header, so
# that the Linux CI catches it too. On Linux, an STB_GNU_UNIQUE symbol (a template static or an
# inline variable with default visibility, with GCC) also pins a binary. A binary whose unload is
# not checked ("unload not checked: REASON", e.g. Objective-C metadata on macOS) fails the test.
# Usage (from the top of the source tree): .github/tools/unloadtest.sh [DIR...]
# Linux and macOS (no dlopen on Windows). UNLOADTEST=<path>: another plugin-unload-test;
# UNLOADTEST_BUILD=<dir>: the CMake build tree that has it (default: build). If the program is not
# there yet, it is built (cmake --build <dir> --target plugin-unload-test).
set -eo pipefail
tools=$(dirname "$0")
. "$tools/lib.sh"

arch=$(os_arch) || { echo "unsupported OS $(uname -s)"; exit 1; }
case "$arch" in
    Linux-*|MacOS) ;;
    *) echo "unloadtest.sh: Linux and macOS only"; exit 1 ;;
esac

build=${UNLOADTEST_BUILD:-build}
unloadtest=${UNLOADTEST:-$build/plugin-unload-test}
if [ -z "$UNLOADTEST" ] && [ ! -x "$unloadtest" ]; then
    [ -f "$build/CMakeCache.txt" ] || { echo "unloadtest.sh: no CMake build tree in $build (UNLOADTEST_BUILD)"; exit 1; }
    cmake --build "$build" --target plugin-unload-test
fi
[ -x "$unloadtest" ] || { echo "unloadtest.sh: $unloadtest is not a program"; exit 1; }

# CImg.ofx is included on macOS too: its pocketfft thread pool has no thread-local variable since
# CImg/patches/pocketfft-no-thread-local.sh, so this is also the regression test of #449
# (https://github.com/NatronGitHub/openfx-misc/issues/449), on macOS and (PT_TLS) on Linux.
binaries=()
while IFS= read -r f; do
    binaries+=("$f" "$f")
done < <(ofx_binaries "$arch" "$@")
if [ ${#binaries[@]} -eq 0 ]; then
    echo "no *.ofx.bundle/Contents/$arch/*.ofx found"
    exit 1
fi
log=$(mktemp "${TMPDIR:-/tmp}/unloadtest.XXXXXX")
trap 'rm -f "$log"' EXIT
status=0
"$unloadtest" "${binaries[@]}" | tee "$log" || status=$?
if grep -q 'unload not checked:' "$log"; then
    echo "FAILED: the unload of a binary was not checked"
    [ $status -ne 0 ] || status=1
fi
echo "unloadtest.sh: $(( ${#binaries[@]} / 2 )) binaries checked (each twice)"
exit $status
