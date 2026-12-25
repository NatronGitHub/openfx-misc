#!/bin/bash
# Regression test of cimg_download() (cmake/OFXMiscCImgDownload.cmake), offline: cmake -P scripts
# download file:// URLs, with no delay between the attempts (CIMG_DOWNLOAD_DELAYS "0;0").
# What it checks:
# - a URL that can't be downloaded (a missing file) is tried 3 times, then fails with the download
#   error, "after 3 attempts" and the hint (the network), not the pin's, and leaves no file;
# - a download with the wrong content is tried 3 times too, then fails with the checksum mismatch,
#   naming the expected checksum and the pin to check, without the network hint, and leaves no file;
# - fewer than 2 delays in CIMG_DOWNLOAD_DELAYS is a clear error;
# - a good download succeeds at the first attempt and gives the file.
# A transient HTTP error of raw.githubusercontent.com failed a configure before the retries
# (https://github.com/NatronGitHub/openfx-misc/actions/runs/51772545713).
# Usage: .github/tools/tests/regression/cimg-download-test.sh (from anywhere; needs cmake and grep)
set -eo pipefail

module=$(cd "$(dirname "$0")/../../../.." && pwd)/cmake/OFXMiscCImgDownload.cmake
work=$(mktemp -d "${TMPDIR:-/tmp}/cimg-download-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
fail=0

printf 'the header\n' > "$work/good.h"
good_sha=$(cmake -E sha256sum "$work/good.h" | cut -d' ' -f1)
wrong_sha=0000000000000000000000000000000000000000000000000000000000000000

# run NAME URL SHA256 [DELAYS]: cimg_download(URL $work/NAME.out SHA256 TEST_SHA256 "the hint"), with
# CIMG_DOWNLOAD_DELAYS DELAYS (default "0 0"), its output in $work/NAME.log, its exit status in $status
run() {
    cat > "$work/$1.cmake" <<CMAKE
set(CIMG_DOWNLOAD_DELAYS ${4:-0 0})
include("$module")
cimg_download("$2" "$work/$1.out" "$3" "TEST_SHA256" "the hint")
CMAKE
    status=0
    cmake -P "$work/$1.cmake" > "$work/$1.log" 2>&1 || status=$?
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
# lacks NAME PATTERN: the ERE PATTERN is not in $work/NAME.log, its lines joined
lacks() {
    if grep -Eq -- "$2" <<< "$(tr -s ' \n' '  ' < "$work/$1.log")"; then
        echo "FAIL $1: '$2' in its output"
        fail=1
    fi
}
# attempts NAME N: N attempts were made
attempts() {
    local n
    n=$(grep -c 'Downloading .* (attempt [0-9] of 3)' "$work/$1.log" || true)
    if [ "$n" != "$2" ]; then
        echo "FAIL $1: $n attempts, expected $2"
        fail=1
    fi
}
# nofile NAME: neither the file nor its temporary copy is left
nofile() {
    if [ -e "$work/$1.out" ] || [ -e "$work/$1.out.tmp" ]; then
        echo "FAIL $1: a file was left"
        fail=1
    fi
}

run missing "file://$work/missing.h" "$good_sha"
[ "$status" -ne 0 ] || { echo "FAIL missing: cmake -P succeeded"; fail=1; }
attempts missing 3
expect missing 'could not download it' 'retrying in 0 s' 'after 3 attempts' 'the hint'
lacks missing 'check the pin'
nofile missing

run wrong "file://$work/good.h" "$wrong_sha"
[ "$status" -ne 0 ] || { echo "FAIL wrong: cmake -P succeeded"; fail=1; }
attempts wrong 3
expect wrong "checksum mismatch: got $good_sha, expected TEST_SHA256=$wrong_sha" 'after 3 attempts' \
    'not the one that TEST_SHA256 pins: check the pin'
lacks wrong 'the hint'
nofile wrong

run delays "file://$work/good.h" "$good_sha" 0
[ "$status" -ne 0 ] || { echo "FAIL delays: cmake -P succeeded"; fail=1; }
attempts delays 0
expect delays 'CIMG_DOWNLOAD_DELAYS needs 2 delays'
nofile delays

run good "file://$work/good.h" "$good_sha"
[ "$status" -eq 0 ] || { echo "FAIL good: cmake -P failed:"; sed 's/^/  | /' "$work/good.log"; fail=1; }
attempts good 1
cmp -s "$work/good.h" "$work/good.out" || { echo "FAIL good: not the downloaded file"; fail=1; }
[ ! -e "$work/good.out.tmp" ] || { echo "FAIL good: the temporary copy was left"; fail=1; }

if [ $fail -eq 0 ]; then
    echo "cimg-download-test: all passed"
fi
exit $fail
