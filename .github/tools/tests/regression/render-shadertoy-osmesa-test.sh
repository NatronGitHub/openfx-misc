#!/usr/bin/env bash
# Regression test of render-shadertoy-osmesa.sh's handling of a failed or hung render, offline,
# with a stub hostDemo and a stub Shadertoy.ofx.bundle (one preset). The stub fails or "hangs"
# (exits with 142, the status of a run killed by the time limit) in the "context generator, depth
# short" render, as in merge-group run 50913556129, where the killed hostDemo did not even end.
# Each case checks the exit status, the number of runs of that render, and a message: every render
# passes; a hang after the report says ok, once (a warning, run once more, then a pass, also when
# the first process leaves its directory impossible to remove: a warning at the cleanup) or every
# time (a failure, after a second run); a hang after an ok report, then a hang before the second
# run's report (a failure, after a second run); a hang before the report (a failure, no second
# run); an exit with 1 after an ok report (a failure, no second run); a hang after a report whose
# top-level "ok" is false, though its actions' "ok" are true (a failure, no second run); on macOS,
# a bundle without its binary (a failure, nothing rendered).
# Usage: .github/tools/tests/regression/render-shadertoy-osmesa-test.sh (from anywhere).
set -eo pipefail

script=$(cd "$(dirname "$0")/../.." && pwd)/render-shadertoy-osmesa.sh
work=$(mktemp -d "${TMPDIR:-/tmp}/render-shadertoy-osmesa-test.XXXXXX")
trap 'chmod -R u+w "$work" 2> /dev/null; rm -rf "$work"' EXIT
mkdir "$work/tmp"
export RENDERTEST=true # (the stub hostDemo can't run rendertest.sh's renders)
presets=$work/plugins/Shadertoy.ofx.bundle/Contents/Resources/presets/default
mkdir -p "$presets"
echo '"Blur/Test" "test.frag.glsl"' > "$presets/Shadertoy.txt"
: > "$presets/test.frag.glsl"
# (macOS: the script tests each architecture of the binary that the machine runs, as reported by
# lipo: one architecture of a system binary, the first that runs here, stands in for it)
if [ "$(uname)" = Darwin ]; then
    mkdir -p "$work/plugins/Shadertoy.ofx.bundle/Contents/MacOS"
    for a in $(lipo -archs /usr/bin/true); do
        if arch "-$a" /usr/bin/true 2> /dev/null; then
            lipo /usr/bin/true -thin "$a" -output "$work/plugins/Shadertoy.ofx.bundle/Contents/MacOS/Shadertoy.ofx"
            break
        fi
    done
fi
# the stub hostDemo: writes the outputs (a PFM with a non-zero float after its header) and the
# report of each render; STUB_MODE says what the "generator short" render does; its runs are
# counted in $STUB_COUNT
cat > "$work/hostDemo" <<'EOF'
#!/bin/bash
report='' out='' c='' dp=''
while [ $# -gt 0 ]; do
    case "$1" in
        --report) report=$2; shift ;;
        -o) out=$2; shift ;;
        -c) c=$2; shift ;;
        -d) dp=$2; shift ;;
    esac
    shift
done
# ok true|false: the report, laid out as hostDemo's (each top-level member on its own line,
# indented by two spaces), with nested "ok" members that are true either way
ok() {
    [ -n "$report" ] || return 0
    local st=0
    [ "$1" = true ] || st=1
    printf '{\n  "schema": "hostDemo.report",\n  "schemaVersion": 1,\n  "ok": %s,\n  "exitStatus": %s,\n  "actions": [\n    {\n      "action": "createInstance",\n      "ok": true\n    }\n  ],\n  "renders": [\n    {\n      "ok": true\n    }\n  ]\n}\n' "$1" "$st" > "$report"
}
if [ -n "$out" ]; then
    { printf 'PF\n1 1\n-1.0\n'; head -c 80 /dev/zero; printf '\001'; } > "$out.0.pfm"
fi
[ "$c:$dp" = generator:short ] || { ok true; exit 0; }
echo x >> "$STUB_COUNT"
n=$(wc -l < "$STUB_COUNT")
case "$STUB_MODE" in
    pass) ok true ;;
    hang-after-report-once) ok true; [ "$n" -gt 1 ] || exit 142 ;;
    hang-after-report) ok true; exit 142 ;;
    # (as a hostDemo that did not end after its kill, on Windows: its directory can't be removed)
    hang-after-report-once-busy) ok true; [ "$n" -gt 1 ] || { mkdir busy; : > busy/f; chmod 500 busy; exit 142; } ;;
    hang-after-report-then-before) [ "$n" -gt 1 ] || ok true; exit 142 ;;
    hang-before-report) exit 142 ;;
    fail-after-report) ok true; echo "Error: a stub failure"; exit 1 ;;
    hang-after-bad-report) ok false; exit 142 ;;
esac
EOF
chmod +x "$work/hostDemo"

fail=0
# check MODE EXPECTED_STATUS EXPECTED_RUNS EXPECTED_MESSAGE (a fixed string of the output)
check() {
    local status=0 runs
    : > "$work/count"
    STUB_MODE=$1 STUB_COUNT="$work/count" TMPDIR=$work/tmp bash "$script" "$work/plugins" "$work/hostDemo" > "$work/out" 2>&1 ||
        status=$?
    runs=$(wc -l < "$work/count" | tr -d ' ')
    if [ "$status" = "$2" ] && [ "$runs" = "$3" ] && grep -qF -- "$4" "$work/out"; then
        echo "ok: $1: exit status $status, $runs runs, \"$4\""
    else
        echo "FAIL: $1: exit status $status, $runs runs, expected $2, $3 runs and \"$4\""
        sed 's/^/    /' "$work/out"
        fail=1
    fi
}
check pass 0 1 'ok: the 1 presets'
check hang-after-report-once 0 2 '::warning::context generator, depth short: timeout: killed after 120s, after writing its report (the render passed): it hung while unloading the plug-in or exiting: run once more'
check hang-after-report-once-busy 0 2 'warning: '"$work"'/tmp/render-shadertoy.'
check hang-after-report 1 2 'ERROR: 1 of 9 context and depth renders failed'
check hang-after-report-then-before 1 2 'timeout: killed after 120s, before writing its report'
check hang-before-report 1 1 'timeout: killed after 120s, before writing its report'
check fail-after-report 1 1 'Error: a stub failure'
check hang-after-bad-report 1 1 'ERROR: context generator, depth short:'
# (macOS: a missing binary fails, with nothing tested)
if [ "$(uname)" = Darwin ]; then
    mv "$work/plugins/Shadertoy.ofx.bundle/Contents/MacOS/Shadertoy.ofx" "$work/Shadertoy.ofx"
    check pass 1 0 'Shadertoy.ofx: no architecture (lipo -archs failed)'
    mv "$work/Shadertoy.ofx" "$work/plugins/Shadertoy.ofx.bundle/Contents/MacOS/Shadertoy.ofx"
fi
exit $fail
