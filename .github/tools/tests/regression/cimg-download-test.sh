#!/bin/bash
# Regression test of the CImg downloads (cmake/OFXMiscCImg.cmake), offline: cmake -P scripts call
# SupportExt's supportext_download() (SupportExt/cmake/SupportExtDownload.cmake, whose own retries
# SupportExt's functional_download tests) as OFXMiscCImg.cmake calls it, on file:// URLs, with no
# wait between the attempts (SUPPORTEXT_DOWNLOAD_DELAYS "0;0": 3 attempts).
# What it checks:
# - each download of OFXMiscCImg.cmake gives GitHub's URL, then the jsDelivr mirror, its own pin's
#   name (CIMG_SHA256 for CImg.h, INPAINT_SHA256 for plugins/inpaint.h) and CIMG_DOWNLOAD_BYPASS;
# - GitHub's URL missing and the mirror good: the file is fetched from the mirror at the first
#   attempt;
# - every URL missing: 3 attempts, then an error that names the pin and gives the hint
#   (-DBUILD_CIMG_PLUGINS=OFF), and no file is left;
# - a download with the wrong content (a bad pin): an error with the checksum found and the one
#   expected, and no file is left;
# - a good download succeeds at the first attempt and gives the file.
# A transient HTTP error of raw.githubusercontent.com failed a configure before the retries
# (https://github.com/NatronGitHub/openfx-misc/actions/runs/51772545713).
# Usage: .github/tools/tests/regression/cimg-download-test.sh (from anywhere; needs cmake, grep and
# the SupportExt submodule)
set -eo pipefail

top=$(cd "$(dirname "$0")/../../../.." && pwd)
module=$top/SupportExt/cmake/SupportExtDownload.cmake
cimg=$top/cmake/OFXMiscCImg.cmake
[ -f "$module" ] || { echo "FAIL: no $module (git submodule update --init --recursive)"; exit 1; }
work=$(mktemp -d "${TMPDIR:-/tmp}/cimg-download-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
fail=0

# OFXMiscCImg.cmake's hint, as it sets it
bypass_line=$(grep -E '^set\(CIMG_DOWNLOAD_BYPASS ' "$cimg" || true)
if [ -z "$bypass_line" ] || ! grep -q -- '-DBUILD_CIMG_PLUGINS=OFF' <<< "$bypass_line"; then
    echo "FAIL: $cimg sets no CIMG_DOWNLOAD_BYPASS with -DBUILD_CIMG_PLUGINS=OFF"
    fail=1
fi
# its two downloads, each from GitHub then the mirror, with the pin's name and the hint
# (each call on a line of its own, cut to its length: its NAME has parentheses)
calls=$(tr -s ' \n' '  ' < "$cimg" | sed 's/supportext_download(/\
&/g' | grep '^supportext_download(' | cut -c1-400 || true)
for f in CImg.h:CIMG_SHA256 plugins/inpaint.h:INPAINT_SHA256; do
    pin=${f#*:}
    f=${f%:*}
    # shellcheck disable=SC2016 # (the CMake variables, literally)
    if ! grep -F "URLS \"\${CIMG_URL}/$f\" \"\${CIMG_MIRROR_URL}/$f\"" <<< "$calls" |
            grep -F 'BYPASS "${CIMG_DOWNLOAD_BYPASS}"' | grep -qF "($pin of CImg/CImgVersion.mk)"; then
        echo "FAIL: $cimg has no supportext_download() of $f from CIMG_URL then CIMG_MIRROR_URL, with $pin and the hint"
        fail=1
    fi
done
grep -qE '^set\(CIMG_MIRROR_URL "https://cdn\.jsdelivr\.net/gh/dtschump/CImg@\$\{CIMGVERSION\}"\)' "$cimg" ||
    { echo "FAIL: $cimg: CIMG_MIRROR_URL is not jsDelivr's copy of CIMGVERSION"; fail=1; }

printf 'the header\n' > "$work/good.h"
good_sha=$(cmake -E sha256sum "$work/good.h" | cut -d' ' -f1)
wrong_sha=0000000000000000000000000000000000000000000000000000000000000000

# run NAME SHA256 URL...: supportext_download() of the URLs to $work/NAME.out, with OFXMiscCImg.cmake's
# hint and a NAME that names the pin; its output in $work/NAME.log, its exit status in $status
run() {
    local name=$1 sha=$2 urls="" u
    shift 2
    for u in "$@"; do urls="$urls \"$u\""; done
    cat > "$work/$name.cmake" <<CMAKE
set(SUPPORTEXT_DOWNLOAD_DELAYS 0 0)
include("$module")
$bypass_line
supportext_download(URLS $urls FILE "$work/$name.out" SHA256 "$sha"
  NAME "CImg.h at test (CIMG_SHA256 of CImg/CImgVersion.mk)" BYPASS "\${CIMG_DOWNLOAD_BYPASS}")
CMAKE
    status=0
    cmake -P "$work/$name.cmake" > "$work/$name.log" 2>&1 || status=$?
}
# expect NAME PATTERN...: each ERE PATTERN is in $work/NAME.log, its lines joined (CMake wraps the
# text of an error at spaces)
expect() {
    local name=$1 p text
    shift
    text=$(tr -s ' \n' '  ' < "$work/$name.log")
    for p in "$@"; do
        if ! grep -Eq -- "$p" <<< "$text"; then
            echo "FAIL $name: no '$p' in its output:"
            sed 's/^/  | /' "$work/$name.log"
            fail=1
        fi
    done
}
# fetches NAME N: N fetches were tried
fetches() {
    local n
    n=$(grep -c 'Fetching .* (attempt [0-9] of 3)' "$work/$1.log" || true)
    if [ "$n" != "$2" ]; then
        echo "FAIL $1: $n fetches, expected $2"
        fail=1
    fi
}
# nofile NAME: neither the file nor its partial copy is left
nofile() {
    if [ -e "$work/$1.out" ] || [ -e "$work/$1.out.part" ]; then
        echo "FAIL $1: a file was left"
        fail=1
    fi
}

run mirror "$good_sha" "file://$work/missing.h" "file://$work/good.h"
[ "$status" -eq 0 ] || { echo "FAIL mirror: cmake -P failed:"; sed 's/^/  | /' "$work/mirror.log"; fail=1; }
fetches mirror 2
expect mirror 'good\.h \(attempt 1 of 3\)'
cmp -s "$work/good.h" "$work/mirror.out" || { echo "FAIL mirror: not the mirror's file"; fail=1; }

run missing "$good_sha" "file://$work/missing.h" "file://$work/missing2.h"
[ "$status" -ne 0 ] || { echo "FAIL missing: cmake -P succeeded"; fail=1; }
fetches missing 6
expect missing 'Could not download CImg\.h at test \(CIMG_SHA256 of CImg/CImgVersion\.mk\) after 3 attempts' \
    'missing\.h: curl error' 'missing2\.h: curl error' '-DBUILD_CIMG_PLUGINS=OFF'
nofile missing

run wrong "$wrong_sha" "file://$work/good.h"
[ "$status" -ne 0 ] || { echo "FAIL wrong: cmake -P succeeded"; fail=1; }
fetches wrong 3
expect wrong "wrong file: sha256 $good_sha \([0-9]+ bytes\), expected $wrong_sha" 'CIMG_SHA256 of CImg/CImgVersion\.mk'
nofile wrong

run good "$good_sha" "file://$work/good.h"
[ "$status" -eq 0 ] || { echo "FAIL good: cmake -P failed:"; sed 's/^/  | /' "$work/good.log"; fail=1; }
fetches good 1
cmp -s "$work/good.h" "$work/good.out" || { echo "FAIL good: not the downloaded file"; fail=1; }
[ ! -e "$work/good.out.part" ] || { echo "FAIL good: the partial copy was left"; fail=1; }

if [ $fail -eq 0 ]; then
    echo "cimg-download-test: all passed"
fi
exit $fail
