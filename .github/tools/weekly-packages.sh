#!/bin/bash
# The dated weekly packages of one platform (nightly.yml, the weekly rules of
# https://github.com/NatronGitHub/Natron/issues/2156): the downloads that package-release.sh made
# in DIST, copied into OUT under the names that Natron's weekly_release.yml publishes on the
# natron_testing release and prunes (30 days, the two latest kept):
#   openfx-misc-<VERSION>-<PLATFORM>.zip                   -> <PREFIX><VERSION>.zip (the full set)
#   openfx-misc-<NAME>-<VERSION>-<PLATFORM>.zip            -> <PREFIX><VERSION>-<NAME>.zip
#                                                             (Shadertoy-OpenGL, DenoiseSharpen, NoOp,
#                                                             and Shadertoy-OSMesa: required on
#                                                             windows-x86_64-msvc, which always builds
#                                                             it, copied elsewhere if it is there)
#   openfx-misc-symbols-<PLATFORM>.zip                     -> <PREFIX><VERSION>-symbols.zip
#   the TESTLOGs, concatenated                             -> <PREFIX><VERSION>-tests.txt
# where PREFIX is openfx-misc-master-<PLATFORM>- and VERSION is package-release.sh's
# <YYYYMMDD>-<short commit> (the id that weekly_release.yml's id_regex matches).
# Usage: .github/tools/weekly-packages.sh PLATFORM DIST OUT TESTLOG...
#   PLATFORM: package-release.sh's (e.g. windows-x86_64-msvc); OUT: created, it must not exist;
#   TESTLOG: the output of the tests that the packages passed (at least one).
set -eo pipefail

# err MESSAGE: print "ERROR: MESSAGE" on stderr, and exit with status 1
err() { echo "ERROR: $*" >&2; exit 1; }

[ $# -ge 4 ] || { echo "usage: $0 PLATFORM DIST OUT TESTLOG..." >&2; exit 2; }
platform=$1 dist=$2 out=$3
shift 3
[ ! -e "$out" ] || err "$out exists"

# the full set: openfx-misc-<YYYYMMDD>-<sha>-<PLATFORM>.zip, the only name with a date after openfx-misc-
full=()
for f in "$dist"/openfx-misc-[0-9]*-"$platform".zip; do [ ! -f "$f" ] || full+=("$f"); done
[ ${#full[@]} = 1 ] || err "${#full[@]} full-set archives openfx-misc-<VERSION>-$platform.zip in $dist"
version=$(basename "${full[0]}" "-$platform.zip")
version=${version#openfx-misc-}
case "$version" in
    [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]*) ;;
    *) err "$version is not a weekly <YYYYMMDD>-<commit> version (RELEASE_TAG set?)" ;;
esac
prefix=openfx-misc-master-$platform-

mkdir -p "$out"
cp "${full[0]}" "$out/$prefix$version.zip"
for name in Shadertoy-OpenGL DenoiseSharpen NoOp; do
    f=$dist/openfx-misc-$name-$version-$platform.zip
    [ -f "$f" ] || err "$f not found"
    cp "$f" "$out/$prefix$version-$name.zip"
done
# (package-release.sh --shadertoy-osmesa: x64 MSVC only, osmesa-install has no MSVC OSMesa for ARM64)
f=$dist/openfx-misc-Shadertoy-OSMesa-$version-$platform.zip
[ -f "$f" ] || [ "$platform" != windows-x86_64-msvc ] || err "$f not found"
[ ! -f "$f" ] || cp "$f" "$out/$prefix$version-Shadertoy-OSMesa.zip"
f=$dist/openfx-misc-symbols-$platform.zip
[ -f "$f" ] || err "$f not found"
cp "$f" "$out/$prefix$version-symbols.zip"
for log in "$@"; do
    [ -f "$log" ] || err "$log not found"
    printf '==== %s\n' "$(basename "$log")"
    tr -d '\r' < "$log"
done > "$out/$prefix$version-tests.txt"
ls -l "$out"
