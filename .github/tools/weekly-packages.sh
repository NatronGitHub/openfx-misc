#!/bin/bash
# The dated weekly packages of one platform (nightly.yml, the weekly rules of
# https://github.com/NatronGitHub/Natron/issues/2156): the downloads that package-release.sh made
# in DIST, copied into OUT under the names that Natron's weekly_release.yml publishes on the
# natron_testing release and prunes (30 days, the two latest kept):
#   openfx-misc-<VERSION>-<PLATFORM>.<EXT>                 -> <PREFIX><VERSION>.<EXT> (the full set)
#   openfx-misc-<NAME>-<VERSION>-<PLATFORM>.<EXT>          -> <PREFIX><VERSION>-<NAME>.<EXT>
#                                                             (Shadertoy-OpenGL, DenoiseSharpen, NoOp,
#                                                             and Shadertoy-OSMesa: required on
#                                                             windows-x86_64-msvc and macos-*, which
#                                                             always build it, copied elsewhere if
#                                                             it is there)
#   openfx-misc-symbols-<PLATFORM>.<EXT>                   -> <PREFIX><VERSION>-symbols.<EXT>
#                                                             (the .pdb or dSYM files: required on
#                                                             windows-*-msvc and macos-*, copied
#                                                             elsewhere if it is there)
#   openfx-misc-<VERSION>-<PLATFORM>.SOURCES.txt           -> <PREFIX><VERSION>.SOURCES.txt
#                                                             (package-release.sh --sources: where
#                                                             the source of every archive of the
#                                                             build is; Natron's source-archive.sh
#                                                             published reads the commit there)
#   the TESTLOGs, concatenated                             -> <PREFIX><VERSION>-tests.txt
# where EXT is package-release.sh's (zip on windows-*, tar.gz on linux-* and macos-*), PREFIX is
# openfx-misc-master-<PLATFORM>- and VERSION is package-release.sh's <YYYYMMDD>-<short commit>
# (the id that weekly_release.yml's id_regex matches).
# Usage: .github/tools/weekly-packages.sh PLATFORM DIST OUT TESTLOG...
#   PLATFORM: package-release.sh's (e.g. windows-x86_64-msvc, macos-arm64); OUT: created, it must
#   not exist; TESTLOG: the output of the tests that the packages passed (at least one).
set -eo pipefail

# err MESSAGE: print "ERROR: MESSAGE" on stderr, and exit with status 1
err() { echo "ERROR: $*" >&2; exit 1; }

[ $# -ge 4 ] || { echo "usage: $0 PLATFORM DIST OUT TESTLOG..." >&2; exit 2; }
platform=$1 dist=$2 out=$3
shift 3
[ ! -e "$out" ] || err "$out exists"
case "$platform" in
    windows-*) ext=zip ;;
    linux-*|macos-*) ext=tar.gz ;;
    *) err "unknown platform $platform (linux-*, macos-*, windows-*)" ;;
esac

# the full set: openfx-misc-<YYYYMMDD>-<sha>-<PLATFORM>.<EXT>, the only name with a date after openfx-misc-
full=()
for f in "$dist"/openfx-misc-[0-9]*-"$platform.$ext"; do [ ! -f "$f" ] || full+=("$f"); done
[ ${#full[@]} = 1 ] || err "${#full[@]} full-set archives openfx-misc-<VERSION>-$platform.$ext in $dist"
version=$(basename "${full[0]}" "-$platform.$ext")
version=${version#openfx-misc-}
case "$version" in
    [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]*) ;;
    *) err "$version is not a weekly <YYYYMMDD>-<commit> version (RELEASE_TAG set?)" ;;
esac
prefix=openfx-misc-master-$platform-

mkdir -p "$out"
cp "${full[0]}" "$out/$prefix$version.$ext"
f=$dist/openfx-misc-$version-$platform.SOURCES.txt
[ -f "$f" ] || err "$f not found (package-release.sh --sources)"
cp "$f" "$out/$prefix$version.SOURCES.txt"
for name in Shadertoy-OpenGL DenoiseSharpen NoOp; do
    f=$dist/openfx-misc-$name-$version-$platform.$ext
    [ -f "$f" ] || err "$f not found"
    cp "$f" "$out/$prefix$version-$name.$ext"
done
# (package-release.sh --shadertoy-osmesa: x64 MSVC only; osmesa-install has no Arm64EC OSMesa for
# the Arm64X binaries)
f=$dist/openfx-misc-Shadertoy-OSMesa-$version-$platform.$ext
case "$platform" in windows-x86_64-msvc|macos-*) [ -f "$f" ] || err "$f not found" ;; esac
[ ! -f "$f" ] || cp "$f" "$out/$prefix$version-Shadertoy-OSMesa.$ext"
# (the .pdb files of the MSVC builds, the dSYM files of the macOS builds)
f=$dist/openfx-misc-symbols-$platform.$ext
case "$platform" in windows-*-msvc|macos-*) [ -f "$f" ] || err "$f not found" ;; esac
[ ! -f "$f" ] || cp "$f" "$out/$prefix$version-symbols.$ext"
for log in "$@"; do
    [ -f "$log" ] || err "$log not found"
    printf '==== %s\n' "$(basename "$log")"
    tr -d '\r' < "$log"
done > "$out/$prefix$version-tests.txt"
ls -l "$out"
