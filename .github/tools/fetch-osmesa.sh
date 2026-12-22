#!/bin/bash
# Download and unpack a prebuilt OSMesa + LLVM of an osmesa-install binary release, for the
# OSMesa variant of Shadertoy (release.yml: macOS, Windows MSVC x64, and Linux when its asset is
# listed, else Linux builds it, build-osmesa.sh; nightly.yml: Windows MSVC x64; ci.yml: the Linux
# and UCRT64 testing bundles of Natron).
#
# Usage (from the top of the source tree):
#   .github/tools/fetch-osmesa.sh --check TAG PLATFORM   exit 0 if the asset is listed in
#                                                       .github/parameters/osmesa-install.sha256
#   .github/tools/fetch-osmesa.sh --sha TAG PLATFORM     print its pinned SHA256 (nightly.yml's
#                                                       build key), or fail if it is not listed
#   .github/tools/fetch-osmesa.sh TAG PLATFORM DEST      download, verify, unpack into DEST
# The asset is
#   https://github.com/devernay/osmesa-install/releases/download/TAG/osmesa-install-TAG-PLATFORM.tar.xz
# (PLATFORM: linux-x86_64, macos14-arm64, macos14-x86_64 (macos-arm64, macos-x86_64 before r2),
# macos-universal, windows-ucrt64-x86_64, windows-msvc-mt-x86_64 (MSVC, /MT),
# windows-msvc-md-x86_64 (MSVC, /MD)). Its SHA256 must
# be listed in .github/parameters/osmesa-install.sha256: the checksum is pinned in this repository,
# not taken from the release. The archive is expected to contain, at its top or in one top-level
# directory, the two prefixes of osmesa-install.sh:
#   osmesa/  OSMESA_PREFIX: include/GL/osmesa.h, lib/libMangledOSMesa32.a, lib/pkgconfig/osmesa.pc
#            (windows-msvc-*: lib/MangledOSMesa32.lib and lib/cmake/OSMesa/OSMesaConfig.cmake, the
#            CMake config that MSVC builds use, relocatable; no osmesa.pc)
#   llvm/    LLVM_PREFIX: bin/llvm-config (relocatable), lib/libLLVM*.a (windows-msvc-*: LLVM*.lib)
#   licenses/  the license texts of Mesa and LLVM (CMake's OSMESA_LICENSES_DIR)
# After unpacking, DEST/osmesa, DEST/llvm and DEST/licenses are these directories (OSMESA_PATH,
# LLVM_PATH and OSMESA_LICENSES_DIR), and
# osmesa.pc (not in windows-msvc-*) is made relocatable: its prefix is DEST/osmesa, and the LLVM
# flags of its Libs.private (paths of the build machine) are removed, since CMake adds LLVM's
# flags from llvm-config.
set -eo pipefail
. "$(dirname "$0")/lib.sh"

sums=$(dirname "$0")/../parameters/osmesa-install.sha256
check=0
case "$1" in
    --check) check=1; shift ;;
    --sha) check=sha; shift ;;
esac
if { [ $check != 0 ] && [ $# -ne 2 ]; } || { [ $check = 0 ] && [ $# -ne 3 ]; }; then
    sed -n '/^# Usage/,/^# The asset/p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
fi
tag=$1
platform=$2
asset=osmesa-install-$tag-$platform.tar.xz
# (OSMESA_INSTALL_DOWNLOAD_URL: another base URL, for local tests, e.g. file:///tmp/assets)
url=${OSMESA_INSTALL_DOWNLOAD_URL:-https://github.com/devernay/osmesa-install/releases/download}/$tag/$asset
# (a CR at the end of a line is ignored: a CRLF checkout on Windows)
expected=$(awk -v a="$asset" '{ sub(/\r$/, "") } $1 !~ /^#/ && ($2 == a || $2 == "*" a) { print $1 }' "$sums")
if [ -z "$expected" ]; then
    if [ $check != 1 ]; then
        echo "ERROR: $asset is not listed in $sums" >&2
        case "$platform" in
            windows-msvc-*) echo "(the Windows MSVC x64 OSMesa Shadertoy needs osmesa-install osmesa-mesa-25.0.7-llvm-19.1.7-r4 or later, the first release with MSVC archives)" >&2 ;;
        esac
    fi
    exit 1
fi
[ $check != sha ] || { echo "$expected"; exit 0; }
[ $check = 0 ] || exit 0

dest=$3
mkdir -p "$dest"
dest=$(cd "$dest" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/fetch-osmesa.XXXXXX")
trap 'rm -rf "$work"' EXIT
echo "Downloading $url"
curl -fsSL --retry 3 --retry-all-errors -o "$work/$asset" "$url"
actual=$(sha256_of "$work/$asset")
if [ "$actual" != "$expected" ]; then
    echo "ERROR: SHA256 of $asset is $actual, expected $expected ($sums)"
    exit 1
fi
mkdir "$work/x"
tar -xJf "$work/$asset" -C "$work/x"
top=$work/x
if [ ! -d "$top/osmesa" ]; then
    top=$(find "$work/x" -mindepth 1 -maxdepth 1 -type d | head -1)
fi
case "$platform" in
    windows-msvc-*) files="osmesa/include/GL/osmesa.h osmesa/lib/MangledOSMesa32.lib osmesa/lib/cmake/OSMesa/OSMesaConfig.cmake" ;;
    *) files="osmesa/include/GL/osmesa.h osmesa/lib/libMangledOSMesa32.a osmesa/lib/pkgconfig/osmesa.pc" ;;
esac
for f in $files; do
    [ -f "$top/$f" ] || { echo "ERROR: $asset has no $f"; exit 1; }
done
[ -f "$top/llvm/bin/llvm-config" ] || [ -f "$top/llvm/bin/llvm-config.exe" ] || { echo "ERROR: $asset has no llvm/bin/llvm-config"; exit 1; }
[ -n "$(ls -A "$top/licenses" 2> /dev/null)" ] || { echo "ERROR: $asset has no licenses/"; exit 1; }
rm -rf "$dest/osmesa" "$dest/llvm" "$dest/licenses"
mv "$top/osmesa" "$top/llvm" "$top/licenses" "$dest/"
case "$platform" in
    windows-msvc-*)
        # (no osmesa.pc: CMake reads lib/cmake/OSMesa, whose paths are relative to it)
        echo "OSMesa in $dest/osmesa (MSVC, CRT $(sed -n 's/^set(OSMesa_MSVC_RUNTIME_LIBRARY \(.*\))$/\1/p' "$dest/osmesa/lib/cmake/OSMesa/OSMesaConfig.cmake" | tr -d '\r')), LLVM in $dest/llvm"
        exit 0
        ;;
esac

prefix=$dest/osmesa
if command -v cygpath > /dev/null; then
    prefix=$(cygpath -m "$prefix") # Windows: a native path, for the native pkgconf and compiler
fi
pc=$dest/osmesa/lib/pkgconfig/osmesa.pc
awk -v p="$prefix" '
    /^prefix=/ { print "prefix=" p; next }
    /^Libs\.private:/ {
        out = "Libs.private:"
        for (i = 2; i <= NF; i++) {
            if ($i ~ /^-L/ || $i ~ /\// || $i ~ /^-lLLVM/) continue
            out = out " " $i
        }
        print out; next
    }
    { print }' "$pc" > "$pc.new"
mv "$pc.new" "$pc"
echo "OSMesa in $dest/osmesa, LLVM $("$dest/llvm/bin/llvm-config" --version) in $dest/llvm"
cat "$pc"
