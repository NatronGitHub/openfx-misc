#!/usr/bin/env bash
# Regression test of loadtest-arm64x.sh (the Windows on Arm load test of nightly.yml and
# release.yml), offline, with a stub loadtest.sh next to a copy of the script. Each case checks the
# exit status and a message: a group that passes; a group with errors; a group whose loadtest.sh
# dies of SIGSEGV after printing nothing, once (run again: a warning, and a pass) or every time (a
# failure, with the signal and the trace); a group that printed nothing and exited with 0 (a
# failure, as a weekly run that passed with no output); a group that printed nothing and exited
# with 1 (a failure, never run again); a group whose ofxload died after it started (a failure,
# never run again); a group whose shell died after ofxload's summary line (a failure, with the
# signal and the trace); and no DIR (a usage error). The trace must be the end of the trace file,
# not xtrace lines on stderr.
# Usage: .github/tools/tests/regression/loadtest-arm64x-test.sh (from anywhere). Needs bash 4.1 or
# later first in PATH (BASH_XTRACEFD; on macOS, e.g. MacPorts' bash).
set -eo pipefail

script=$(cd "$(dirname "$0")/../.." && pwd)/loadtest-arm64x.sh
work=$(mktemp -d "${TMPDIR:-/tmp}/loadtest-arm64x-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir "$work/tools"
cp "$script" "$work/tools/"
# the stub loadtest.sh: STUB_MODE says what the Win-arm64 group with ofxload-arm64.exe does (the
# other groups pass); each of its runs is counted in $STUB_COUNT
cat > "$work/tools/loadtest.sh" <<'EOF'
#!/bin/bash
set -eo pipefail
summary() { echo "$1/X.ofx.bundle/Contents/$LOADTEST_ARCHDIR/X.ofx"; echo "  net.sf.openfx.X 1.0"; echo "1 binaries, 1 plugins, $2 errors"; }
[ "$OFXLOAD:$LOADTEST_ARCHDIR" = ./ofxload-arm64.exe:Win-arm64 ] || { summary "$1" 0; exit 0; }
echo x >> "$STUB_COUNT"
n=$(wc -l < "$STUB_COUNT")
case "$STUB_MODE" in
    pass) summary "$1" 0 ;;
    errors) summary "$1" 1; exit 1 ;;
    segv-once) [ "$n" -gt 1 ] || kill -SEGV $$; summary "$1" 0 ;;
    segv) kill -SEGV $$ ;;
    silent) ;;
    stderr-fail) echo "only on stderr" >&2; exit 1 ;;
    segv-after-summary) summary "$1" 0; kill -SEGV $$ ;;
    ofxload-died) echo "$1/X.ofx.bundle/Contents/$LOADTEST_ARCHDIR/X.ofx"; exit 139 ;;
esac
EOF
chmod +x "$work/tools/loadtest.sh"

fail=0
# check MODE EXPECTED_STATUS EXPECTED_RUNS EXPECTED_MESSAGE [TRACE]: the exit status, the runs of the
# failing group, a fixed string of the output, and with TRACE, that the line after the first "The
# end of its trace:" is a line of the trace file; and in every case, no xtrace line elsewhere (on
# stderr)
check() {
    local status=0 runs ok=1
    : > "$work/count"
    (cd "$work" && STUB_MODE=$1 STUB_COUNT="$work/count" bash tools/loadtest-arm64x.sh ${1:+dir}) > "$work/out" 2>&1 ||
        status=$?
    runs=$(wc -l < "$work/count" | tr -d ' ')
    [ "$status" = "$2" ] && [ "$runs" = "$3" ] && grep -qF -- "$4" "$work/out" || ok=0
    if [ -n "$5" ]; then
        [ "$(grep -m1 -A1 -xF 'The end of its trace:' "$work/out" | sed -n 2p | cut -c1-14)" = '+ loadtest.sh:' ] || ok=0
    fi
    # (every case: no xtrace line outside the trace's end, e.g. on stderr)
    [ "$(grep -c '^+' "$work/out")" = "$(grep -A20 -xF 'The end of its trace:' "$work/out" | grep -c '^+')" ] || ok=0
    if [ $ok = 1 ]; then
        echo "ok: ${1:-no DIR}: exit status $status, $runs runs, \"$4\"${5:+, the trace}"
    else
        echo "FAIL: ${1:-no DIR}: exit status $status, $runs runs, expected $2, $3 runs and \"$4\"${5:+ and the trace}"
        sed 's/^/    /' "$work/out"
        fail=1
    fi
}
e='load test dir: ofxload-arm64.exe, Win-arm64: loadtest.sh exited with status'
check pass 0 1 '1 binaries, 1 plugins, 0 errors'
check errors 1 1 '1 binaries, 1 plugins, 1 errors'
check segv-once 0 2 "::warning::$e 139 (killed by SIGSEGV)" trace
check segv 1 2 "::error::$e 139 (killed by SIGSEGV) without" trace
check silent 1 2 "::error::$e 0 without"
check stderr-fail 1 1 "::error::$e 1 without" trace
check ofxload-died 1 1 "::error::$e 139 (killed by SIGSEGV) without"
check segv-after-summary 1 1 "::error::$e 139 (killed by SIGSEGV), after ofxload's summary line" trace
check '' 2 0 'usage: '
exit $fail
