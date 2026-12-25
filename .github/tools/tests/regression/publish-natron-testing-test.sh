#!/usr/bin/env bash
# Regression test of publish-natron-testing.sh (natron-testing.yml), offline, with a stub gh: a
# source run without testing artifacts. The script must succeed, with nothing published, when the
# run was skipped, or cancelled while a newer run of the same workflow on master exists (a push to
# master superseded by a newer one: natron-testing.yml run 50760812489 failed on it with "ERROR:
# nothing published"), and must still fail when the run was cancelled with no newer run, or
# completed otherwise (success or failure) without them. Each case also checks the message.
# A run with a testing artifact: its corresponding source (openfx-misc-testing/sources/) is
# published (bundle-sources.sh publish, a stub) before anything is uploaded, then its .SOURCES.txt
# before the zip; an artifact without it fails before any upload.
# Usage: .github/tools/tests/regression/publish-natron-testing-test.sh (from anywhere). Needs
# bash 4.4 or later first in PATH (on macOS, e.g. MacPorts' bash).
set -eo pipefail

script=$(cd "$(dirname "$0")/../.." && pwd)/publish-natron-testing.sh
work=$(mktemp -d "${TMPDIR:-/tmp}/publish-natron-testing-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin"
# the stub gh: the run 123 (STUB_CONCLUSION), its artifacts (STUB_ARTIFACT, or none) and the runs of
# ci.yml on master newer than it (STUB_NEWER: 124 or none; each line as the --jq filter prints it);
# an upload is logged, and fails unless it is a .SOURCES.txt; any other call is an error, and is
# logged
cat > "$work/bin/gh" <<'EOF'
#!/bin/bash
case "$*" in
    "run list "*"--workflow ci.yml --branch master "*) [ -z "$STUB_NEWER" ] || echo "$STUB_NEWER push" ;;
    *"actions/runs/"*"/artifacts"*) [ -z "$STUB_ARTIFACT" ] || echo "$STUB_ARTIFACT" ;;
    "release view natron_testing "*|"release edit natron_testing "*) echo "gh $1 $2 $3" >> "$GH_LOG" ;;
    *"releases/tags/natron_testing"*) echo 1 ;;
    "run download "*)
        a="$*"
        d=${a##* -D }
        mkdir -p "$d/openfx-misc-testing"
        for b in Misc CImg Shadertoy; do mkdir -p "$d/$b.ofx.bundle"; done
        echo readme > "$d/openfx-misc-testing/README.txt"
        if [ -n "$STUB_SOURCES" ]; then
            mkdir -p "$d/openfx-misc-testing/sources"
            echo sources > "$d/openfx-misc-testing/SOURCES.txt"
            echo manifest > "$d/openfx-misc-testing/sources/SOURCES-MANIFEST.txt"
        fi ;;
    *"releases/1/assets"*) ;;
    "release upload natron_testing "*)
        # (the .SOURCES.txt succeeds, the zip fails: the order of the two)
        echo "gh release upload ${6##*/}" >> "$GH_LOG"
        case $6 in *.SOURCES.txt) ;; *) exit 1 ;; esac ;;
    *"actions/runs/"*) echo ".github/workflows/ci.yml master push NatronGitHub/openfx-misc completed $STUB_CONCLUSION 0123456789abcdef0123456789abcdef01234567" ;;
    *) echo "gh $*" >> "$GH_LOG"; exit 1 ;;
esac
EOF
chmod +x "$work/bin/gh"

fail=0
# check CONCLUSION NEWER_RUN EXPECTED_STATUS EXPECTED_MESSAGE (a fixed string of the output)
check() {
    local status=0 what="a $1 run without testing artifacts${2:+ (newer run $2)}"
    : > "$work/gh.log"
    PATH="$work/bin:$PATH" GH_LOG="$work/gh.log" GITHUB_REPOSITORY=NatronGitHub/openfx-misc \
        STUB_CONCLUSION=$1 STUB_NEWER=$2 bash "$script" 123 > "$work/out" 2>&1 || status=$?
    if [ "$status" = "$3" ] && [ ! -s "$work/gh.log" ] && grep -qF -- "$4" "$work/out"; then
        echo "ok: $what: exit status $status, \"$4\""
    else
        echo "FAIL: $what: exit status $status, expected $3 and \"$4\""
        cat "$work/out" "$work/gh.log"
        fail=1
    fi
}
check cancelled 124 0 'a newer ci.yml run of master exists (124): nothing to publish from run 123'
check cancelled '' 1 'ERROR: nothing published'
check skipped '' 0 'run 123 was skipped: nothing to publish'
check success '' 1 'ERROR: nothing published'
check failure '' 1 'ERROR: nothing published'

# a run with the artifact of rocky9 (ci.yml): bundle-sources.sh publish first, then the zip's
# .SOURCES.txt, then the zip (whose upload the stub fails)
cat > "$work/bin/bundle-sources.sh" <<'EOF'
#!/bin/bash
echo "bundle-sources.sh $1 $2 ${3:+NATRON} ${4##*/openfx-misc-testing/}" >> "$GH_LOG"
EOF
chmod +x "$work/bin/bundle-sources.sh"
# check_sources SOURCES EXPECTED_LOG EXPECTED_MESSAGE (EXPECTED_LOG: a glob of the calls, each
# followed by "|")
check_sources() {
    local status=0 what="an artifact without its sources"
    [ -z "$1" ] || what="an artifact with its sources"
    : > "$work/gh.log"
    PATH="$work/bin:$PATH" GH_LOG="$work/gh.log" GITHUB_REPOSITORY=NatronGitHub/openfx-misc \
        BUNDLE_SOURCES_SH=$work/bin/bundle-sources.sh NATRON_CHECKOUT=$work \
        STUB_CONCLUSION=success STUB_NEWER='' STUB_ARTIFACT=openfx-misc-build-rocky9-testing STUB_SOURCES=$1 \
        bash "$script" 123 > "$work/out" 2>&1 || status=$?
    # (the calls after the release's view and edit)
    local log
    log=$({ grep -Ev '^gh release (view|edit) natron_testing' "$work/gh.log" || true; } | tr '\n' '|')
    # shellcheck disable=SC2053 # (a glob)
    if [ "$status" = 1 ] && [[ "$log" == $2 ]] && grep -qF -- "$3" "$work/out"; then
        echo "ok: $what: $(tr '\n' '|' < "$work/gh.log")"
    else
        echo "FAIL: $what: exit status $status, log $(tr '\n' '|' < "$work/gh.log"), expected $2 and \"$3\""
        cat "$work/out"
        fail=1
    fi
}
check_sources 1 'bundle-sources.sh publish -n NATRON sources|gh release upload openfx-misc-build-rocky9-testing.SOURCES.txt|gh release upload new-*-123-openfx-misc-build-rocky9-testing.zip|' \
    'run 123: .github/workflows/ci.yml'
check_sources '' '' 'has no openfx-misc-testing/SOURCES.txt and sources/'
exit $fail
