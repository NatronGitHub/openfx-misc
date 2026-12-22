#!/bin/bash
# Windows on Arm load test of Arm64X downloads (the windows_msvc_arm jobs of nightly.yml and
# release.yml, in Git for Windows' bash on windows-11-arm). Each DIR is load-tested by loadtest.sh
# three times, one log group each: by ofxload-arm64.exe from Contents/Win-arm64 (the ARM64
# binaries) and from Contents/Win-arm64ec (the ARM64 code of the Arm64X binaries), and by
# ofxload-arm64ec.exe from Contents/Win-arm64ec (their Arm64EC code).
# Usage (from the top of the source tree, with ofxload-arm64.exe and ofxload-arm64ec.exe there):
#   .github/tools/loadtest-arm64x.sh DIR...
# A group passes when loadtest.sh exits with 0 and its output has ofxload's summary line
# ("N binaries, N plugins, N errors"): a weekly run once printed nothing for a group and passed.
# loadtest.sh runs under bash -x, its trace in a file of its own, whose end is printed when the
# group fails, with the exit status (and the signal that killed it). Git for Windows' bash on
# windows-11-arm sometimes dies before ofxload starts, after printing nothing (a "Segmentation
# fault" of loadtest.sh, or an exit with 0), with bundles that load in another group; why is not
# known. A group that printed nothing on stdout and exited with 0 or a signal is run once more,
# with a warning; it fails if it prints nothing again. A group that printed something (ofxload
# started), or exited with a status from 1 to 128, is never run again.
set -eo pipefail
tools=$(dirname "$0")
[ $# -gt 0 ] || { echo "usage: $0 DIR..." >&2; exit 2; }
work=$(mktemp -d "${TMPDIR:-/tmp}/loadtest-arm64x.XXXXXX")
trap 'rm -rf "$work"' EXIT
log=$work/group.log trace=$work/trace.log

# report LEVEL WHY: a GitHub annotation (error or warning) for the group $g, with loadtest.sh's
# exit status $rc (and its signal) and WHY, then the end of its trace
report() {
    local what="loadtest.sh exited with status $rc"
    [ "$rc" -le 128 ] || what+=" (killed by SIG$(kill -l $((rc - 128)) 2> /dev/null || echo $((rc - 128))))"
    echo "::$1::load test $g: $what$2"
    echo "The end of its trace:"
    tail -n 20 "$trace" || true
}

status=0
for d in "$@"; do
    for t in arm64:Win-arm64 arm64:Win-arm64ec arm64ec:Win-arm64ec; do
        g="$d: ofxload-${t%%:*}.exe, ${t##*:}"
        for attempt in 1 2; do
            echo "::group::$g"
            # (rc: the exit status of loadtest.sh, not tee's)
            rc=0
            OFXLOAD=./ofxload-${t%%:*}.exe LOADTEST_ARCHDIR=${t##*:} BASH_XTRACEFD=9 \
                PS4='+ ${BASH_SOURCE##*/}:$LINENO: ' bash -x "$tools/loadtest.sh" "$d" 9> "$trace" |
                tee "$log" || rc=${PIPESTATUS[0]}
            echo "::endgroup::"
            if grep -Eq $'^[0-9]+ binaries, [0-9]+ plugins, [0-9]+ errors\r?$' "$log"; then
                if [ "$rc" -gt 128 ]; then
                    report error ", after ofxload's summary line"
                fi
                # (status 1 to 128: loadtest.sh printed its ERROR lines)
                [ "$rc" = 0 ] || status=1
                break
            fi
            why=" without ofxload's \"N binaries, N plugins, N errors\" summary line"
            if [ -s "$log" ] || [ "$attempt" = 2 ] || { [ "$rc" -gt 0 ] && [ "$rc" -le 128 ]; }; then
                report error "$why"
                status=1
                break
            fi
            report warning "$why, and printed nothing (the shell died before ofxload started): run once more"
        done
    done
done
exit $status
