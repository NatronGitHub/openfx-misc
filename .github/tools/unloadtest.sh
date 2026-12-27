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
# not checked ("unload not checked: REASON": on macOS, a dylib with Objective-C metadata or an image
# with Swift metadata, which dyld never unloads) fails the test.
# Usage (from the top of the source tree): .github/tools/unloadtest.sh [--known-tls ISSUE] [DIR...]
# --known-tls ISSUE: a known failure, described at ISSUE (a URL: the issue that tracks it, or the
#   documentation of a known limitation): every binary must fail, only
#   because it has thread-local variables (and, on macOS, stays loaded for that reason), and
#   plugin-unload-test must exit with 1. The test then passes with a warning (a GitHub annotation)
#   that names ISSUE; it fails if a binary unloads (the failure is fixed: remove --known-tls), fails
#   for another reason (an "unload not checked:" line included), or the program crashes.
# DIR: a directory under which the *.ofx.bundle are searched, or a bundle.
# Linux and macOS (no dlopen on Windows). UNLOADTEST=<path>: another plugin-unload-test;
# UNLOADTEST_BUILD=<dir>: the CMake build tree that has it (default: build). If the program is not
# there yet, it is built (cmake --build <dir> --target plugin-unload-test, on
# $CMAKE_BUILD_PARALLEL_LEVEL cores, default: 4).
set -eo pipefail
tools=$(dirname "$0")
. "$tools/lib.sh"

arch=$(os_arch) || { echo "unsupported OS $(uname -s)"; exit 1; }
case "$arch" in
    Linux-*|MacOS) ;;
    *) echo "unloadtest.sh: Linux and macOS only"; exit 1 ;;
esac

known_tls=''
if [ "$1" = --known-tls ]; then
    known_tls=$2
    [ -n "$known_tls" ] || { echo "unloadtest.sh: --known-tls needs a URL (an issue, or the documentation of a known limitation)"; exit 2; }
    shift 2
fi

build=${UNLOADTEST_BUILD:-build}
unloadtest=${UNLOADTEST:-$build/plugin-unload-test}
if [ -z "$UNLOADTEST" ] && [ ! -x "$unloadtest" ]; then
    [ -f "$build/CMakeCache.txt" ] || { echo "unloadtest.sh: no CMake build tree in $build (UNLOADTEST_BUILD)"; exit 1; }
    cmake --build "$build" --target plugin-unload-test --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
fi
[ -x "$unloadtest" ] || { echo "unloadtest.sh: $unloadtest is not a program"; exit 1; }

# CImg.ofx is included on macOS too: its pocketfft thread pool has no thread-local variable since
# pocketfft 2b80f5e8 (the pin of SupportExt's cmake/pocketfft.cmake), so this is also the
# regression test of #449 (https://github.com/NatronGitHub/openfx-misc/issues/449), on macOS and
# (PT_TLS) on Linux.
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
program_status=$status # (plugin-unload-test's own: 1 when binaries failed, other values otherwise)
if grep -q 'unload not checked:' "$log"; then
    echo "FAILED: the unload of a binary was not checked"
    [ $status -ne 0 ] || status=1
fi
echo "unloadtest.sh: $(( ${#binaries[@]} / 2 )) binaries checked (each twice)"
if [ -n "$known_tls" ]; then
    # Every binary fails because of its thread-local variables, and nothing else. On macOS, a
    # binary that has them also stays loaded: there, "is still loaded after dlclose()" is accepted
    # too (on Linux it would be another pin, an STB_GNU_UNIQUE symbol, and fails). plugin-unload-test
    # must exit with 1 ("N of M binaries failed"): another status (a crash, e.g. 139) fails.
    ok=1
    if [ "$program_status" != 1 ]; then
        echo "ERROR: plugin-unload-test exited with $program_status, not 1 (binaries that failed)"
        ok=0
    fi
    while IFS= read -r f; do
        if ! grep -qF "FAILED regression: $f has thread-local variables" "$log"; then
            echo "ERROR: $f has no thread-local variables (or did not fail for them): if the failure of $known_tls is fixed, remove --known-tls"
            ok=0
        fi
    done < <(printf '%s\n' "${binaries[@]}" | sort -u)
    accepted=(-e ' has thread-local variables ')
    [ "$arch" != MacOS ] || accepted+=(-e ' is still loaded after dlclose()')
    if grep 'FAILED regression:' "$log" | grep -v -F "${accepted[@]}"; then
        echo "ERROR: the failures above are not the known one ($known_tls)"
        ok=0
    fi
    if grep 'unload not checked:' "$log"; then
        echo "ERROR: the unload of the binaries above was not checked: not the known failure ($known_tls)"
        ok=0
    fi
    if [ $ok = 0 ]; then
        echo "unloadtest.sh: not the known failure ($known_tls)"
        exit 1
    fi
    echo "::warning::known failure ($known_tls): $(printf '%s\n' "${binaries[@]}" | sort -u | wc -l | tr -d ' ') binaries have thread-local variables, so that a host can't unload them on macOS"
    exit 0
fi
exit $status
