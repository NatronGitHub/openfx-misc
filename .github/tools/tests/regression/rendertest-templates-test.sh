#!/bin/bash
# Regression test of .github/tools/rendertest.sh: the renders of the Templates bundle
# (rendertest.d/Templates.sh) are skipped, not failed, when the bundle is not installed (it is built
# only with -DBUILD_TEMPLATES=ON, off by default), and still run when it is.
# What it checks, on the Templates renders only (RENDERTEST_ONLY):
# - PREFIX without its Templates bundle (a copy of PREFIX's plug-in directory as links, all but
#   Templates.ofx.bundle): exit status 0, 0 failed, every render skipped ("no Templates bundle");
# - PREFIX itself, if it has the bundle: exit status 0, every render passed, none skipped. Without
#   the bundle, that check fails with --require-templates (CI, which builds it: a lost bundle must
#   not pass), and is left out with a note otherwise (a default build).
# Usage: .github/tools/tests/regression/rendertest-templates-test.sh [--require-templates] PREFIX
# (from anywhere), where PREFIX is a CMake install prefix of openfx-misc with hostDemo
# (-DOFX_BUILD_HOSTDEMO=ON), as for rendertest.sh; HOSTDEMO, if set, is passed on to rendertest.sh.
set -eo pipefail

require=0
if [ "$1" = --require-templates ]; then
    require=1
    shift
fi
if [ $# -ne 1 ] || [ ! -d "$1/OFX/Plugins" ]; then
    echo "Usage: $0 [--require-templates] PREFIX (a CMake install prefix, with OFX/Plugins)"
    exit 2
fi
prefix=$(cd "$1" && pwd)
rendertest=$(cd "$(dirname "$0")/../.." && pwd)/rendertest.sh
top=$(cd "$(dirname "$0")/../../../.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/rendertest-templates-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
export RENDERTEST_ONLY='^(SimpleFilter|MixableFilter|MaskableFilter) '
unset RENDERTEST_KEEP RENDERTEST_JOBS

# the prefix without Templates: links to its other bundles, and to its hostDemo
mkdir -p "$work/notpl/OFX/Plugins" "$work/notpl/bin"
for b in "$prefix"/OFX/Plugins/*.ofx.bundle; do
    [ "$(basename "$b")" = Templates.ofx.bundle ] || ln -s "$b" "$work/notpl/OFX/Plugins/"
done
for h in "$prefix"/bin/hostDemo "$prefix"/bin/hostDemo.exe; do
    [ ! -e "$h" ] || ln -s "$h" "$work/notpl/bin/"
done

fail=0
# check NAME DIR PATTERN: runs rendertest.sh on DIR (from the top of the source tree), which must
# exit with status 0 and print a summary line matching the extended regular expression PATTERN
check() {
    local status=0
    (cd "$top" && "$rendertest" "$2") > "$work/$1.log" 2>&1 || status=$?
    local summary
    summary=$(grep '^rendertest:' "$work/$1.log" | tail -n 1) || summary="(no summary line)"
    if [ $status = 0 ] && echo "$summary" | grep -q -E -e "$3"; then
        echo "ok    $1: $summary"
    else
        echo "FAIL  $1: exit status $status, $summary (expected /$3/)"
        tail -n 20 "$work/$1.log" | sed 's/^/  | /'
        fail=1
    fi
}

check "without Templates" "$work/notpl" \
      '^rendertest: 0 passed, 0 known bugs \(XFAIL\), 0 failed, ([1-9][0-9]*) skipped \(\1 no Templates bundle\), \1 renders'
if [ -d "$prefix/OFX/Plugins/Templates.ofx.bundle" ]; then
    check "with Templates" "$prefix" \
          '^rendertest: ([1-9][0-9]*) passed, 0 known bugs \(XFAIL\), 0 failed, 0 skipped, \1 renders'
elif [ $require = 1 ]; then
    echo "FAIL  with Templates: $prefix has no Templates bundle (--require-templates)"
    fail=1
else
    echo "note: $prefix has no Templates bundle (-DBUILD_TEMPLATES=ON): only the skips are checked"
fi
exit $fail
