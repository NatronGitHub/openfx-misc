#!/usr/bin/env bash
# Regression test of bundle-sources.sh (the corresponding source of the distributed bundles), offline:
# - collect, with a stub of Natron's source-archive.sh that records its arguments: the upstream
#   files of the -f list (CImg.h and inpaint.h at CIMGVERSION, pocketfft's header from SupportExt,
#   and with -m the Mesa, GLU and LLVM archives of Natron's osmesa.sh pins), osmesa-install at the
#   release's tag (-g, from a local repository), -N -i openfx-misc-<commit>, and a failure when the
#   release's name has other versions than the pins;
#   and the retries of osmesa-install's git calls (a repository that can't be read fails after 3);
# - publish and prune, with the same stub and a stub gh: the repository and its URL (never another
#   repository's releases), the head commits of the recent runs that may publish bundles kept, the
#   DAYS grace for the folders of the weekly and release builds only (ci.yml's per-push ones: 2
#   days after their upload), and no prune when the list of the published commits or of those runs
#   is empty or can't be read, or the folders can't be read;
# - the workflows: every bundle-sources.sh collect has its own ARCH (two builds of one commit
#   never share a file of its folder), and the four workflows pin the same NATRON_SOURCES;
# - with SOURCE_ARCHIVE_REAL (the path of Natron's real tools/license/source-archive.sh: ci.yml
#   sets it to its sparse checkout at NATRON_SOURCES), also prune against the stub gh: the folder
#   of a commit that has no bundle left is deleted, and those of the commits that published finds
#   (a dated weekly asset, a stable asset's .SOURCES.txt, a release's archives and their
#   .SOURCES.txt, a draft release's, a release's tag), that a recent run built, or of a recent
#   weekly build are kept, and a 3-day-old per-push folder whose zip was replaced is deleted.
# Usage: .github/tools/tests/regression/bundle-sources-test.sh (from anywhere). Needs bash, git and
# cmake.
set -eo pipefail

tools=$(cd "$(dirname "$0")/../.." && pwd)
top=$(cd "$tools/../.." && pwd)
script=$tools/bundle-sources.sh
work=$(mktemp -d "${TMPDIR:-/tmp}/bundle-sources-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
# (no user or system git configuration: credential helpers, URL rewrites)
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
fail=0
ok() { echo "ok: $*"; }
bad() { echo "FAIL: $*"; fail=1; }

# the source tree: CImgVersion.mk and SupportExt's pocketfft.cmake of this checkout, with the
# SupportExtDownload.cmake that it includes
mkdir -p "$work/src/CImg" "$work/src/SupportExt/cmake"
cp "$top/CImg/CImgVersion.mk" "$work/src/CImg/"
cp "$top/SupportExt/cmake/pocketfft.cmake" "$top/SupportExt/cmake/SupportExtDownload.cmake" "$work/src/SupportExt/cmake/"
cimg=$(sed -n 's/^CIMGVERSION *= *//p' "$top/CImg/CImgVersion.mk" | tr -d '\r')
cimg_sha=$(sed -n 's/^CIMG_SHA256 *= *//p' "$top/CImg/CImgVersion.mk" | tr -d '\r')
mkdir -p "$work/bundles/Misc.ofx.bundle/Contents/MacOS"

# osmesa-install: a local repository with the release's tag
git -c init.defaultBranch=main init -q "$work/osmesa-install"
git -C "$work/osmesa-install" -c user.name=t -c user.email=t@t commit -q --allow-empty -m r2
osm=$(git -C "$work/osmesa-install" rev-parse HEAD)
git -C "$work/osmesa-install" tag osmesa-mesa-1.2.3-llvm-4.5.6-r2
# Natron: osmesa.sh's pins, in a git checkout
mkdir -p "$work/natron/tools/jenkins/include/scripts/pkg"
cat > "$work/natron/tools/jenkins/include/scripts/pkg/osmesa.sh" << EOF
OSMESA_VERSION=1.2.3
OSMESA_TAR="mesa-\${OSMESA_VERSION}.tar.xz"
OSMESA_SHA256=$(printf 'a%.0s' {1..64})
OSMESA_SITE="https://archive.mesa3d.org"
OSMESA_GLU_VERSION=9.0.1
OSMESA_GLU_TAR="glu-\${OSMESA_GLU_VERSION}.tar.gz"
OSMESA_GLU_SHA256=$(printf 'b%.0s' {1..64})
OSMESA_GLU_SITE="https://archive.mesa3d.org/glu"
OSMESA_LLVM_VERSION=4.5.6
OSMESA_LLVM_TAR="llvm-project-\${OSMESA_LLVM_VERSION}.src.tar.xz"
OSMESA_LLVM_SHA256=$(printf 'c%.0s' {1..64})
OSMESA_LLVM_SITE="https://github.com/llvm/llvm-project/releases/download/llvmorg-\${OSMESA_LLVM_VERSION}"
OSMESA_INSTALL_GIT=file://$work/osmesa-install
EOF

# the stub source-archive.sh: its arguments in SA_LOG (one per line, after a "--" line); collect
# copies its -f lists to SA_FILES and the URL and HEAD of each -g to SA_GIT, and writes -s and the
# manifest of -o; published prints STUB_PUBLISHED, or fails if STUB_PUBLISHED is "fail"
cat > "$work/source-archive.sh" << 'EOF'
#!/bin/bash
{ echo --; printf '%s\n' "$@"; } >> "$SA_LOG"
case $1 in
    collect)
        shift
        out='' s=''
        while [ $# -gt 0 ]; do
            case $1 in
                -f) cat "$2" >> "$SA_FILES"; shift 2 ;;
                -g) echo "$(git -C "$2" config --get remote.origin.url) $(git -C "$2" rev-parse HEAD)" >> "$SA_GIT"; shift 2 ;;
                -o) out=$2; shift 2 ;;
                -s) s=$2; shift 2 ;;
                -[pain]|-x) shift 2 ;;
                *) shift ;;
            esac
        done
        mkdir -p "$out"
        echo "stub SOURCES.txt" > "$s"
        printf 'id\topenfx-misc-x\n' > "$out/SOURCES-MANIFEST.txt"
        ;;
    published) [ "$STUB_PUBLISHED" != fail ] || exit 1; [ -z "$STUB_PUBLISHED" ] || printf '%s\n' $STUB_PUBLISHED ;;
esac
EOF
chmod +x "$work/source-archive.sh"
export SOURCE_ARCHIVE_SH=$work/source-archive.sh SA_LOG=$work/sa.log SA_FILES=$work/files SA_GIT=$work/git
commit=0123456789abcdef0123456789abcdef01234567
export BUNDLE_SOURCES_COMMIT=$commit
reset() { : > "$SA_LOG"; : > "$SA_FILES"; : > "$SA_GIT"; }
# has FILE LINE: FILE has the line LINE
has() { grep -qxF -- "$2" "$1"; }
tab() { local IFS=$'\t'; echo "$*"; }

# 1. collect with OSMesa
reset
if (cd "$work/src" && "$script" collect -n "$work/natron" -p windows -a x86_64-msvc -m osmesa-mesa-1.2.3-llvm-4.5.6-r2 \
        -x '^vcomp140\.dll$' -o "$work/out" "$work/bundles") > "$work/log" 2>&1; then
    ok "collect -m: exit status 0"
else
    bad "collect -m failed: $(cat "$work/log")"
fi
for line in "CImg/$cimg/CImg.h"$'\t'"$cimg_sha"$'\t'"https://raw.githubusercontent.com/dtschump/CImg/$cimg/CImg.h" \
        "$(tab mesa-1.2.3.tar.xz "$(printf 'a%.0s' {1..64})" https://archive.mesa3d.org/mesa-1.2.3.tar.xz)" \
        "$(tab glu-9.0.1.tar.gz "$(printf 'b%.0s' {1..64})" https://archive.mesa3d.org/glu/glu-9.0.1.tar.gz)" \
        "$(tab llvm-project-4.5.6.src.tar.xz "$(printf 'c%.0s' {1..64})" https://github.com/llvm/llvm-project/releases/download/llvmorg-4.5.6/llvm-project-4.5.6.src.tar.xz)"; do
    if has "$SA_FILES" "$line"; then ok "collect -f: ${line%%$'\t'*}"; else bad "collect -f lacks: $line"; fi
done
if grep -qE "^CImg/$cimg/plugins/inpaint\.h"$'\t'"[0-9a-f]{64}"$'\t'"https://raw\.githubusercontent\.com/dtschump/CImg/$cimg/plugins/inpaint\.h$" "$SA_FILES"; then
    ok "collect -f: inpaint.h"
else
    bad "collect -f lacks inpaint.h: $(cat "$SA_FILES")"
fi
if grep -qE "^pocketfft/[0-9a-f]{40}/pocketfft_hdronly\.h"$'\t'"[0-9a-f]{64}"$'\t'"https://" "$SA_FILES"; then
    ok "collect -f: pocketfft"
else
    bad "collect -f lacks pocketfft: $(cat "$SA_FILES")"
fi
if [ "$(wc -l < "$SA_FILES" | tr -d ' ')" = 6 ]; then ok "collect -f: 6 files"; else bad "collect -f: $(wc -l < "$SA_FILES") lines, not 6"; fi
if [ "$(cat "$SA_GIT")" = "file://$work/osmesa-install $osm" ]; then ok "collect -g: osmesa-install at its tag"; else bad "collect -g: $(cat "$SA_GIT")"; fi
want="-- collect -N -p windows -a x86_64-msvc -n $work/natron -i openfx-misc-$commit"
if [ "$(tr '\n' ' ' < "$SA_LOG" | cut -d' ' -f1-11)" = "$want" ] &&
   has "$SA_LOG" '^vcomp140\.dll$' && has "$SA_LOG" "$work/out/SOURCES.txt" && has "$SA_LOG" "$work/bundles"; then
    ok "collect: source-archive.sh collect -N -i openfx-misc-<commit> -x ... -o -s BUNDLE_DIR"
else
    bad "collect: $(tr '\n' ' ' < "$SA_LOG")"
fi

# 2. collect without OSMesa: no OSMesa archive, no -g
reset
(cd "$work/src" && "$script" collect -n "$work/natron" -p macos -a arm64 -o "$work/out" "$work/bundles") > "$work/log" 2>&1 ||
    bad "collect failed: $(cat "$work/log")"
if [ "$(wc -l < "$SA_FILES" | tr -d ' ')" = 3 ] && [ ! -s "$SA_GIT" ] && ! has "$SA_LOG" -g; then
    ok "collect without -m: CImg.h, inpaint.h and pocketfft only"
else
    bad "collect without -m: $(cat "$SA_FILES" "$SA_GIT")"
fi

# 3. collect -m with a release of other versions than osmesa.sh's: fails before collect
reset
if (cd "$work/src" && "$script" collect -n "$work/natron" -p macos -a arm64 -m osmesa-mesa-1.2.4-llvm-4.5.6-r2 \
        -o "$work/out" "$work/bundles") > "$work/log" 2>&1; then
    bad "collect -m with Mesa 1.2.4 (osmesa.sh: 1.2.3) succeeded"
elif grep -q "not Mesa 1.2.3 and LLVM 4.5.6" "$work/log" && ! grep -q collect "$SA_LOG"; then
    ok "collect -m with other versions than osmesa.sh's: fails"
else
    bad "collect -m with Mesa 1.2.4: $(cat "$work/log" "$SA_LOG")"
fi

# 3b. collect -m with an osmesa-install that can't be read: 3 tries, then a failure
mkdir -p "$work/natron-bad/tools/jenkins/include/scripts/pkg"
sed "s|^OSMESA_INSTALL_GIT=.*|OSMESA_INSTALL_GIT=file://$work/no-such-repository|" \
    "$work/natron/tools/jenkins/include/scripts/pkg/osmesa.sh" > "$work/natron-bad/tools/jenkins/include/scripts/pkg/osmesa.sh"
reset
if (cd "$work/src" && BUNDLE_SOURCES_RETRY_SLEEP=0 "$script" collect -n "$work/natron-bad" -p macos -a arm64 \
        -m osmesa-mesa-1.2.3-llvm-4.5.6-r2 -o "$work/out" "$work/bundles") > "$work/log" 2>&1; then
    bad "collect -m with an osmesa-install that can't be read succeeded"
elif [ "$(grep -c '^retrying in 0 s: git ls-remote' "$work/log")" = 2 ] && grep -q 'cannot list the tags of' "$work/log" &&
     ! grep -q collect "$SA_LOG"; then
    ok "collect -m with an osmesa-install that can't be read: 3 tries, then fails"
else
    bad "collect -m with an osmesa-install that can't be read: $(cat "$work/log" "$SA_LOG")"
fi

# 4. publish: this repository's releases, from its URL
reset
"$script" publish -n "$work/natron" "$work/out" > "$work/log" 2>&1 || bad "publish failed: $(cat "$work/log")"
if [ "$(tr '\n' ' ' < "$SA_LOG")" = "-- publish -R NatronGitHub/openfx-misc -n https://github.com/NatronGitHub/openfx-misc.git $work/out " ]; then
    ok "publish: source-archive.sh publish -R NatronGitHub/openfx-misc -n <its URL> DIR"
else
    bad "publish: $(tr '\n' ' ' < "$SA_LOG")"
fi

# the stub gh: the head commits of the recent runs of ci.yml (STUB_RUNS; "fail": gh fails), none of
# the other workflows; the folders of natron-sources (STUB_ASSETS "fail": gh fails); with SOURCE_ARCHIVE_REAL, the releases of case 6 (each answer as the --jq
# filter prints it; a deletion is logged in GH_DELETED); anything else fails
mkdir -p "$work/bin"
cat > "$work/bin/gh" << 'EOF'
#!/bin/bash
case "$*" in
    "run list -R NatronGitHub/openfx-misc --workflow "*" --created >="*)
        [ "$STUB_RUNS" != fail ] || exit 1
        [ "$6" != ci.yml ] || [ -z "$STUB_RUNS" ] || printf '%s\n' $STUB_RUNS ;;
    "release list "*) cat "$GH_RELEASES/list" ;;
    "api repos/{owner}/{repo}/commits/"*) cat "$GH_RELEASES/${2##*/}.commit" ;;
    "release view "*" --json assets --jq .assets[].name") cat "$GH_RELEASES/$3.assets" ;;
    "release view natron-sources "*"--json assets --jq .assets[] "*)
        [ "$STUB_ASSETS" != fail ] || exit 1
        cat "$GH_RELEASES/natron-sources.dated" ;;
    "release download "*) mkdir -p "${@: -1}"; cp "$GH_RELEASES/$3/"*.SOURCES.txt "${@: -1}/" ;;
    "release delete-asset natron-sources "*) echo "$4" >> "$GH_DELETED" ;;
    *) echo "unexpected: gh $*" >&2; exit 1 ;;
esac
EOF
chmod +x "$work/bin/gh"
# days_ago N: the UTC time N days ago, as GitHub's createdAt
days_ago() { date -u -d "-$1 days" +%Y-%m-%dT%H:%M:%SZ 2> /dev/null || date -u -v-"$1"d +%Y-%m-%dT%H:%M:%SZ; }
# prune_stub ARGS...: bundle-sources.sh prune ARGS with the stub source-archive.sh and gh (the
# folders of natron-sources: $work/stub-releases/natron-sources.dated)
mkdir -p "$work/stub-releases"
: > "$work/stub-releases/natron-sources.dated"
prune_stub() {
    PATH="$work/bin:$PATH" GH_RELEASES=$work/stub-releases BUNDLE_SOURCES_RETRY_SLEEP=0 \
        "$script" prune -n "$work/natron" "$@" > "$work/log" 2>&1
}

# 5. prune: the published commits and the recent runs' (sorted, once each), 30 days by default
reset
STUB_PUBLISHED="bbbbbbb aaaaaaa" STUB_RUNS="ccccccc aaaaaaa" prune_stub || bad "prune failed: $(cat "$work/log")"
if [ "$(tr '\n' ' ' < "$SA_LOG")" = "-- published -R NatronGitHub/openfx-misc -- prune -G -R NatronGitHub/openfx-misc -d 0 aaaaaaa bbbbbbb ccccccc " ]; then
    ok "prune: published, then prune -G -d 0 with its commits and those of the recent runs"
else
    bad "prune: $(tr '\n' ' ' < "$SA_LOG")"
fi
reset
# (the grace: f1, a weekly's folder 10 days old, and f4, a weekly's 40 days old with a per-push
# build's 1 day old, are kept 30 days; f2, a per-push folder 3 days old, and f3, a weekly's 40
# days old, are not; -d 7 keeps f4 only; f5, a per-push folder 1 day old, is kept 2 days: its zip
# may be on its way)
f1=f111111111111111111111111111111111111111 f2=f222222222222222222222222222222222222222
f3=f333333333333333333333333333333333333333 f4=f444444444444444444444444444444444444444
f5=f555555555555555555555555555555555555555
{
    echo "$(days_ago 10) openfx-misc-$f1-src.tar.xz"
    echo "$(days_ago 10) openfx-misc-$f1-sources-macos-arm64.tar.xz"
    echo "$(days_ago 10) openfx-misc-$f1-SOURCES-MANIFEST-windows-x86_64-msvc.txt"
    echo "$(days_ago 3) openfx-misc-$f2-src.tar.xz"
    echo "$(days_ago 3) openfx-misc-$f2-sources-linux-x86_64.tar.xz"
    echo "$(days_ago 3) openfx-misc-$f2-SOURCES-MANIFEST-windows-x86_64-ucrt64.txt"
    echo "$(days_ago 1) openfx-misc-$f5-src.tar.xz"
    echo "$(days_ago 1) openfx-misc-$f5-sources-windows-x86_64-ucrt64.tar.xz"
    echo "$(days_ago 40) openfx-misc-$f3-sources-windows-arm64x-msvc.tar.xz"
    echo "$(days_ago 40) openfx-misc-$f4-sources-macos-arm64.tar.xz"
    echo "$(days_ago 1) openfx-misc-$f4-sources-linux-x86_64.tar.xz"
    echo "$(days_ago 1) CImg+2Fold+2FCImg.h"
} > "$work/stub-releases/natron-sources.dated"
for d in 30 7; do
    reset
    case $d in 30) want="aaaaaaa $f1 $f4 $f5" ;; 7) want="aaaaaaa $f4 $f5" ;; esac
    STUB_PUBLISHED="aaaaaaa" STUB_RUNS='' prune_stub -d $d || bad "prune -d $d failed: $(cat "$work/log")"
    if [ "$(tr '\n' ' ' < "$SA_LOG")" = "-- published -R NatronGitHub/openfx-misc -- prune -G -R NatronGitHub/openfx-misc -d 0 $want " ]; then
        ok "prune -d $d: the weekly folders younger than $d days kept, the per-push ones younger than 2 days"
    else
        bad "prune -d $d: $(tr '\n' ' ' < "$SA_LOG")"
    fi
done
: > "$work/stub-releases/natron-sources.dated"
# (natron-sources can't be read: nothing pruned, since -d 0 leaves no age protection)
reset
if STUB_PUBLISHED="aaaaaaa" STUB_RUNS='' STUB_ASSETS=fail prune_stub; then
    bad "prune with natron-sources unreadable succeeded"
elif grep -q 'cannot read the release natron-sources: nothing pruned' "$work/log" && ! grep -q -- '^prune$' "$SA_LOG"; then
    ok "prune with natron-sources unreadable: fails, nothing pruned"
else
    bad "prune with natron-sources unreadable: $(cat "$work/log" "$SA_LOG")"
fi
# (an empty list, or published or gh run list failing: no prune, which would delete every folder,
# or the folder of a bundle on its way)
# (each case: "PUBLISHED|RUNS")
for c in "|" "fail|" "aaaaaaa|fail"; do
    reset
    p=${c%%|*} r=${c#*|}
    what="prune with published '${p:-(empty)}' and runs '${r:-(none)}'"
    if STUB_PUBLISHED=$p STUB_RUNS=$r prune_stub; then
        bad "$what succeeded"
    elif ! grep -q -- '^prune$' "$SA_LOG"; then
        ok "$what: fails, nothing pruned"
    else
        bad "$what ran prune"
    fi
done

# the workflows: every collect's ARCH (its -a, or its matrix's "sources:") is used once
wf=$top/.github/workflows
archs=$(cat "$wf/ci.yml" "$wf/nightly.yml" "$wf/release.yml" |
    sed -n -E 's/.*bundle-sources\.sh collect .* -a ([^ $]+).*/\1/p; s/^ +sources: ([^ ]+)$/\1/p')
if [ "$(printf '%s\n' "$archs" | wc -l | tr -d ' ')" -ge 9 ] && [ -z "$(printf '%s\n' "$archs" | sort | uniq -d)" ]; then
    ok "workflows: the ARCHs of collect are all different: $(tr "\n" " " <<< "$archs")"
else
    bad "workflows: the ARCHs of collect are not all different (or fewer than 9): $(tr "\n" " " <<< "$archs")"
fi
# (bundle-sources.sh's per_push_builds: the builds of ci.yml's collect, which makes only testing zips)
pp=$(sed -n 's/^per_push_builds="\(.*\)"$/\1/p' "$script")
ci=$(sed -n -E 's/.*bundle-sources\.sh collect .*-p ([a-z]+) -a ([^ $]+).*/\1-\2/p' "$wf/ci.yml" | sort | tr '\n' ' ')
if [ -n "$pp" ] && [ "$(tr ' ' '\n' <<< "$pp" | sort | tr '\n' ' ')" = "$ci" ]; then
    ok "bundle-sources.sh's per_push_builds are ci.yml's builds: $ci"
else
    bad "bundle-sources.sh's per_push_builds ($pp) are not ci.yml's builds ($ci)"
fi
pins=$(sed -n -E 's/^  NATRON_SOURCES: ([0-9a-f]{40})$/\1/p' "$wf/ci.yml" "$wf/nightly.yml" "$wf/release.yml" "$wf/natron-testing.yml")
if [ "$(printf '%s\n' "$pins" | wc -l | tr -d ' ')" = 4 ] && [ "$(printf '%s\n' "$pins" | sort -u | wc -l | tr -d ' ')" = 1 ]; then
    ok "workflows: the same NATRON_SOURCES in the four: $(printf '%s\n' "$pins" | head -n 1)"
else
    bad "workflows: NATRON_SOURCES differs, or is missing: $(tr "\n" " " <<< "$pins")"
fi

# 6. with Natron's real source-archive.sh: prune -G against the stub gh
if [ -n "$SOURCE_ARCHIVE_REAL" ]; then
    old=1111111111111111111111111111111111111111 # no bundle left: deleted
    wk=2222222222222222222222222222222222222222 # a dated weekly asset
    st=3333333333333333333333333333333333333333 # a stable asset's .SOURCES.txt
    rel=4444444444444444444444444444444444444444 # a release's archives (.SOURCES.txt) and tag
    tc=5555555555555555555555555555555555555555 # natron_testing's tag
    dr=6666666666666666666666666666666666666666 # a draft release's archive (.SOURCES.txt)
    act=7777777777777777777777777777777777777777 # a recent run's (its bundle on its way)
    r25=8888888888888888888888888888888888888888 # an old release's tag (its archive: no .SOURCES.txt)
    pp1=9999999999999999999999999999999999999999 # a per-push folder of 3 days ago, its zip replaced: deleted
    wk1=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa # yesterday's weekly folder (30 days' grace)
    g=$work/releases
    mkdir -p "$g/natron_testing" "$g/Natron-2.6.0" "$g/Natron-2.6.1"
    printf '%s\n' "natron_testing false" "Natron-2.6.1 true" "Natron-2.6.0 false" "Natron-2.5.0 false" \
        "natron-sources false" "natron-sources-upstream-1 false" > "$g/list"
    echo $tc > "$g/natron_testing.commit"
    echo $rel > "$g/Natron-2.6.0.commit"
    echo $r25 > "$g/Natron-2.5.0.commit"
    # sources_txt FILE COMMIT PLATFORM [VERSION]: a SOURCES.txt's first line
    sources_txt() { printf 'openfx-misc %s, commit %s, %s bundle:\n' "${4:-(development build)}" "$2" "$3" > "$1"; }
    printf '%s\n' openfx-misc-master-macos-arm64-20260101-${wk:0:7}.tar.gz openfx-misc-master-macos-arm64-20260101-${wk:0:7}.SOURCES.txt \
        openfx-misc-build-windows_ucrt64-testing.zip openfx-misc-build-windows_ucrt64-testing.SOURCES.txt > "$g/natron_testing.assets"
    sources_txt "$g/natron_testing/openfx-misc-build-windows_ucrt64-testing.SOURCES.txt" $st windows-x86_64-ucrt64
    sources_txt "$g/natron_testing/openfx-misc-master-macos-arm64-20260101-${wk:0:7}.SOURCES.txt" $wk macos-arm64
    # (a release: package-release.sh's names, each archive with its .SOURCES.txt)
    : > "$g/Natron-2.6.0.assets"
    for a in openfx-misc-2.6.0-linux-x86_64 openfx-misc-Shadertoy-OpenGL-2.6.0-linux-x86_64 openfx-misc-2.6.0-windows-x86_64-msvc; do
        case $a in *windows*) echo "$a.zip" ;; *) echo "$a.tar.gz" ;; esac >> "$g/Natron-2.6.0.assets"
        echo "$a.SOURCES.txt" >> "$g/Natron-2.6.0.assets"
        sources_txt "$g/Natron-2.6.0/$a.SOURCES.txt" $rel linux-x86_64-release 2.6.0
    done
    echo SHA256SUMS.txt >> "$g/Natron-2.6.0.assets"
    printf '%s\n' openfx-misc-2.6.1-linux-x86_64.tar.gz openfx-misc-2.6.1-linux-x86_64.SOURCES.txt > "$g/Natron-2.6.1.assets"
    sources_txt "$g/Natron-2.6.1/openfx-misc-2.6.1-linux-x86_64.SOURCES.txt" $dr linux-x86_64-release 2.6.1
    echo openfx-misc-2.5.0-linux-x86_64.tar.gz > "$g/Natron-2.5.0.assets"
    {
        for c in $old $wk $st $rel $dr $act $r25; do
            for f in src.tar.xz sources-macos-arm64.tar.xz SOURCES-MANIFEST-macos-arm64.txt; do
                echo "2026-01-01T00:00:00Z openfx-misc-$c-$f"
            done
        done
        echo "2026-01-01T00:00:00Z CImg+2Fold+2FCImg.h"
        # (a per-push folder of 3 days ago whose zip was replaced, deleted; yesterday's weekly, kept)
        echo "$(days_ago 3) openfx-misc-$pp1-src.tar.xz"
        echo "$(days_ago 3) openfx-misc-$pp1-sources-linux-x86_64.tar.xz"
        echo "$(days_ago 1) openfx-misc-$wk1-sources-windows-x86_64-msvc.tar.xz"
    } > "$g/natron-sources.dated"
    : > "$work/deleted"
    if PATH="$work/bin:$PATH" GH_RELEASES=$g GH_DELETED=$work/deleted STUB_RUNS=$act BUNDLE_SOURCES_RETRY_SLEEP=0 \
            SOURCE_ARCHIVE_SH=$SOURCE_ARCHIVE_REAL SOURCE_ARCHIVE_NOW=$(date +%s) GITHUB_REPOSITORY='' GH_REPO='' \
            "$script" prune -n "$work/natron" > "$work/log" 2>&1; then
        if [ "$(LC_ALL=C sort "$work/deleted" | tr '\n' ' ')" = "openfx-misc-$old-SOURCES-MANIFEST-macos-arm64.txt openfx-misc-$old-sources-macos-arm64.tar.xz openfx-misc-$old-src.tar.xz openfx-misc-$pp1-sources-linux-x86_64.tar.xz openfx-misc-$pp1-src.tar.xz " ]; then
            ok "prune (real source-archive.sh): only the folders that no bundle needs are deleted (the old one, the 3-day-old per-push one)"
        else
            bad "prune (real source-archive.sh) deleted: $(tr '\n' ' ' < "$work/deleted"); log: $(cat "$work/log")"
        fi
        # (the old release's archive has no .SOURCES.txt: a warning, its folder kept by its tag)
        if grep -q 'Natron-2.5.0: openfx-misc-2.5.0-linux-x86_64 has no SOURCES.txt' "$work/log" &&
           [ "$(grep -c 'has no SOURCES.txt' "$work/log")" = 1 ]; then
            ok "prune (real source-archive.sh): only the archive without a .SOURCES.txt is warned about"
        else
            bad "prune (real source-archive.sh): warnings: $(grep 'has no SOURCES' "$work/log")"
        fi
    else
        bad "prune (real source-archive.sh) failed: $(cat "$work/log")"
    fi
else
    echo "skip: prune with Natron's real source-archive.sh (SOURCE_ARCHIVE_REAL is not set)"
fi

if [ "$fail" != 0 ]; then echo "bundle-sources.sh tests FAILED"; exit 1; fi
echo "all bundle-sources.sh tests passed"
