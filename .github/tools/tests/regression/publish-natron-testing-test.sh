#!/usr/bin/env bash
# Regression test of publish-natron-testing.sh (natron-testing.yml), offline, with a stub gh: a
# source run without testing artifacts. The script must succeed, with nothing published, when the
# run was skipped, or cancelled while a newer run of the same workflow on master exists (a push to
# master superseded by a newer one: natron-testing.yml run 50760812489 failed on it with "ERROR:
# nothing published"), and must still fail when the run was cancelled with no newer run, or
# completed otherwise (success or failure) without them. Each case also checks the message.
# Usage: .github/tools/tests/regression/publish-natron-testing-test.sh (from anywhere). Needs
# bash 4.4 or later first in PATH (on macOS, e.g. MacPorts' bash).
set -eo pipefail

script=$(cd "$(dirname "$0")/../.." && pwd)/publish-natron-testing.sh
work=$(mktemp -d "${TMPDIR:-/tmp}/publish-natron-testing-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin"
# the stub gh: the run 123 (STUB_CONCLUSION), its artifacts (none) and the runs of ci.yml on master
# newer than it (STUB_NEWER: 124 or none; each line as the --jq filter prints it); any other call
# (an upload, a release edit) is an error, and is logged
cat > "$work/bin/gh" <<'EOF'
#!/bin/bash
case "$*" in
    "run list "*"--workflow ci.yml --branch master "*) [ -z "$STUB_NEWER" ] || echo "$STUB_NEWER push" ;;
    *"actions/runs/"*"/artifacts"*) ;;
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
exit $fail
