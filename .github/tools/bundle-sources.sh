#!/bin/bash
# The corresponding source of openfx-misc's distributed bundles (the weekly packages and testing
# bundles on the natron_testing release, the binary releases), with Natron's
# tools/license/source-archive.sh, never a copy: the caller checks out NatronGitHub/Natron at a
# pinned commit (NATRON_SOURCES in the workflows), sparse, and gives that checkout as NATRON.
# Natron's maintainer guide, "The plug-in repositories' bundles" (sdk-source-mirror.rst), and
# https://github.com/NatronGitHub/Natron/issues/3092: each plug-in repository publishes the
# source of its bundles on its own releases, with its own GITHUB_TOKEN: the folder
# openfx-misc-<commit> on the natron-sources release of NatronGitHub/openfx-misc, the upstream files
# on its natron-sources-upstream-<N> releases. SOURCES.txt says where: those releases first, then
# Natron's SourceForge mirror (the second copy, which the maintainer uploads).
#
# Usage (from the top of the source tree, at the commit that was built):
#   .github/tools/bundle-sources.sh collect -n NATRON -p linux|macos|windows -a ARCH
#           [-m OSMESA_RELEASE] [-x ERE]... -o OUT BUNDLE_DIR...
#       Writes OUT/SOURCES.txt (the directions, which package-release.sh --sources puts into every
#       archive) and OUT/SOURCES-MANIFEST.txt (the list of every source, which publish reads):
#       source-archive.sh collect -N -i openfx-misc-<commit>. No bundle is built with Natron's SDK
#       (-N): every library that a BUNDLE_DIR bundles fails (SOURCE_ARCHIVE_STRICT), unless an ERE
#       of -x matches its name (a library under a licence that needs no source). The sources: this
#       commit with its submodules (openfx, SupportExt), Natron's tree at NATRON's commit (the
#       scripts that wrote the list), and the upstream files that the build downloads: CImg.h and
#       CImg's plugins/inpaint.h at CIMGVERSION (CImg/CImgVersion.mk, unpatched: the patches are
#       in this repository), and pocketfft's header (SupportExt's SUPPORTEXT_POCKETFFT_SOURCE);
#       with -m (the OSMesa Shadertoy), the Mesa, GLU and LLVM archives that osmesa-install's
#       release OSMESA_RELEASE was built from (Natron's osmesa.sh pins, as source-archive.sh
#       collect -M; their versions must be those of the release's name) and osmesa-install at the
#       release's tag. ARCH also names the build (x86_64-msvc, arm64x-msvc, x86_64-ucrt64, a
#       release's x86_64-release...): two builds of one commit for one platform must have
#       different ARCHs, since each has its own files in the folder openfx-misc-<commit>
#       (<commit>: the checkout's HEAD), which are never replaced (the test checks the
#       workflows' ARCHs). The osmesa-install git calls are tried 3 times.
#       SOURCE_ARCHIVE_VERSION: the version in SOURCES.txt (a release's; empty: a development
#       build).
#   .github/tools/bundle-sources.sh publish -n NATRON DIR...
#       Uploads what the releases lack, then checks every file (source-archive.sh publish): DIR is
#       an OUT of collect, all of one commit. Needs GH_TOKEN with contents: write. Run it before
#       the bundles are uploaded: no bundle without its source.
#   .github/tools/bundle-sources.sh prune -n NATRON [-d DAYS]
#       Deletes the folders openfx-misc-<commit> of natron-sources that no bundle needs any more,
#       as the bundles are pruned (source-archive.sh published, then prune -G): a folder stays as
#       long as a bundle of its commit is on the releases of NatronGitHub/openfx-misc (the dated
#       weekly packages, which Natron's weekly_release.yml deletes after 30 days, the two latest
#       of each platform kept; the stable-name testing bundles, until the next one replaces them;
#       the releases, drafts included, whose tags published lists). A folder with the files of a
#       weekly or a release build (any build but the per-push ones, per_push_builds below) also
#       stays DAYS (30) days after its newest upload; the folder of only ci.yml's per-push testing
#       bundles (two stable-name zips, replaced at each push to master) gets only ACTIVE_DAYS (2)
#       days after its newest upload (a folder just uploaded, whose zip is on its way), so that
#       natron-sources keeps few of them (each push adds 5 files; GitHub allows 1000 per release,
#       source-archive.sh 900). Nor is the folder of a commit that a run of ci.yml, nightly.yml or
#       release.yml created in the last ACTIVE_DAYS (2) days built deleted (its bundles may be on
#       their way: between nightly.yml's sources and publish jobs, or until natron-testing.yml has
#       published a ci.yml run's). Never an upstream file. Needs GH_TOKEN with contents: write and
#       actions: read.
# Tests: SOURCE_ARCHIVE_SH (another source-archive.sh), BUNDLE_SOURCES_COMMIT (the commit),
# BUNDLE_SOURCES_RETRY_SLEEP (the seconds between the tries of the network calls of collect and
# prune: 30).
# Tested by tests/regression/bundle-sources-test.sh.
set -euo pipefail

repo=NatronGitHub/openfx-misc
git_url=https://github.com/$repo.git

die() { echo "ERROR: $*" >&2; exit 1; }
usage() { sed -n '/^# Usage/,/^# Tests:/p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 2; }
tab() { local IFS=$'\t'; echo "$*"; }
# retry COMMAND...: COMMAND, tried 3 times (a network call: a transient error of GitHub must not
# fail a required check, nor a publication's prune)
retry() {
    local i
    for i in 1 2 3; do
        "$@" && return 0
        [ "$i" = 3 ] || { echo "retrying in ${BUNDLE_SOURCES_RETRY_SLEEP:-30} s: $*" >&2; sleep "${BUNDLE_SOURCES_RETRY_SLEEP:-30}"; }
    done
    return 1
}

# native PATH: PATH for a native program (cmake on Windows: a Windows path, not one of MSYS2's or
# Git for Windows' bash)
native() { if command -v cygpath > /dev/null; then cygpath -m "$1"; else echo "$1"; fi; }

# mk_var NAME: the value of NAME in CImg/CImgVersion.mk ("NAME=value" lines)
mk_var() { sed -n "s/^$1 *= *//p" CImg/CImgVersion.mk | tr -d '\r' | head -n 1; }

# upstream_files NATRON OSMESA_RELEASE OSMESA_GIT_DIR: the "<name><TAB><sha256><TAB><url>" lines of
# collect -f; with OSMESA_RELEASE, also osmesa-install at its tag, a git directory OSMESA_GIT_DIR
# (only that commit) for collect -g
upstream_files() {
    local natron=$1 rel=$2 gitdir=$3 v sha s t refs c url
    v=$(mk_var CIMGVERSION)
    [[ "$v" =~ ^[0-9a-f]{40}$ ]] || die "CImg/CImgVersion.mk: CIMGVERSION '$v' is not a commit"
    for s in CIMG_SHA256 INPAINT_SHA256; do
        [[ "$(mk_var $s)" =~ ^[0-9a-f]{64}$ ]] || die "CImg/CImgVersion.mk: no $s"
    done
    tab "CImg/$v/CImg.h" "$(mk_var CIMG_SHA256)" "https://raw.githubusercontent.com/dtschump/CImg/$v/CImg.h"
    tab "CImg/$v/plugins/inpaint.h" "$(mk_var INPAINT_SHA256)" "https://raw.githubusercontent.com/dtschump/CImg/$v/plugins/inpaint.h"
    # (SupportExt's documented property, read with cmake -P: its pin variables are internal)
    s=$(mktemp -d "${TMPDIR:-/tmp}/bundle-sources.XXXXXX")
    # shellcheck disable=SC2016 # (CMake's ${}, not the shell's)
    printf '%s\n' "include(\"$(native "$PWD")/SupportExt/cmake/pocketfft.cmake\")" \
        'get_property(_s GLOBAL PROPERTY SUPPORTEXT_POCKETFFT_SOURCE)' \
        'execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${_s}")' > "$s/pocketfft-source.cmake"
    sha=$(cmake -P "$(native "$s/pocketfft-source.cmake")" | tr -d '\r')
    rm -rf "$s"
    t=$'\t'
    [[ "$sha" =~ ^pocketfft/[^[:space:]]+${t}[0-9a-f]{64}${t}https://[^[:space:]]+$ ]] ||
        die "SupportExt: SUPPORTEXT_POCKETFFT_SOURCE is not a \"<name><TAB><sha256><TAB><url>\" line: $sha"
    echo "$sha"
    [ -n "$rel" ] || return 0
    local pins=$natron/tools/jenkins/include/scripts/pkg/osmesa.sh
    [ -f "$pins" ] || die "no $pins (the OSMesa pins): add it to the sparse checkout of Natron"
    (
        set +u
        # (the OSMESA_* assignments of osmesa.sh, Natron's own file, as source-archive.sh -M)
        eval "$(grep -E '^OSMESA_[A-Z0-9_]+=' "$pins" | tr -d '\r')"
        [[ "$rel" =~ ^osmesa-mesa-${OSMESA_VERSION//./\\.}-llvm-${OSMESA_LLVM_VERSION//./\\.}(-r[0-9]+)?$ ]] ||
            die "osmesa-install release $rel: not Mesa $OSMESA_VERSION and LLVM $OSMESA_LLVM_VERSION, the versions of $pins"
        tab "$OSMESA_TAR" "$OSMESA_SHA256" "$OSMESA_SITE/$OSMESA_TAR"
        tab "$OSMESA_GLU_TAR" "$OSMESA_GLU_SHA256" "$OSMESA_GLU_SITE/$OSMESA_GLU_TAR"
        tab "$OSMESA_LLVM_TAR" "$OSMESA_LLVM_SHA256" "$OSMESA_LLVM_SITE/$OSMESA_LLVM_TAR"
        url=${OSMESA_INSTALL_GIT:-}
        [ -n "$url" ] || die "$pins has no OSMESA_INSTALL_GIT"
        # the commit of the release's tag (its peeled commit, for an annotated tag)
        refs=$(retry git ls-remote --tags "$url" "refs/tags/$rel" "refs/tags/$rel^{}") || die "cannot list the tags of $url"
        c=$(printf '%s\n' "$refs" | sort -k2 | awk 'END { print $1 }')
        [[ "$c" =~ ^[0-9a-f]{40}$ ]] || die "no tag $rel in $url"
        # (a git directory with only that commit: collect reads its URL and HEAD)
        git -c init.defaultBranch=main init -q "$gitdir" && git -C "$gitdir" remote add origin "$url" ||
            die "cannot create $gitdir"
        retry git -C "$gitdir" fetch -q --depth 1 --filter=tree:0 origin "$c" || die "cannot fetch $c from $url"
        git -C "$gitdir" update-ref --no-deref HEAD "$c" || die "cannot set HEAD of $gitdir"
    ) || exit 1
}

cmd_collect() {
    local natron="" platform="" arch="" rel="" out="" x=() opt commit work sa g=()
    OPTIND=1
    while getopts n:p:a:m:x:o: opt; do
        case $opt in
            n) natron=$OPTARG ;; p) platform=$OPTARG ;; a) arch=$OPTARG ;; m) rel=$OPTARG ;;
            x) x+=(-x "$OPTARG") ;; o) out=$OPTARG ;; *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    [ -d "$natron" ] && [ -n "$platform" ] && [ -n "$arch" ] && [ -n "$out" ] && [ $# -gt 0 ] || usage
    [ -f CImg/CImgVersion.mk ] && [ -f SupportExt/cmake/pocketfft.cmake ] ||
        die "run it from the top of openfx-misc's source tree, with its submodules"
    # (the checkout's commit: release.yml's manual runs build a tag, not GITHUB_SHA)
    commit=${BUNDLE_SOURCES_COMMIT:-$(git rev-parse HEAD)}
    sa=${SOURCE_ARCHIVE_SH:-$natron/tools/license/source-archive.sh}
    work=$(mktemp -d "${TMPDIR:-/tmp}/bundle-sources.XXXXXX")
    # shellcheck disable=SC2064 # (work: expanded now)
    trap "rm -rf '$work'" EXIT
    upstream_files "$natron" "$rel" "$work/osmesa-install" > "$work/files.txt"
    [ -z "$rel" ] || g=(-g "$work/osmesa-install")
    SOURCE_ARCHIVE_STRICT=1 "$sa" collect -N -p "$platform" -a "$arch" -n "$natron" -i "openfx-misc-$commit" \
        -f "$work/files.txt" ${g[@]+"${g[@]}"} ${x[@]+"${x[@]}"} -o "$out" -s "$out/SOURCES.txt" "$@"
    cat "$out/SOURCES-MANIFEST.txt"
}

cmd_publish() {
    local natron="" opt
    OPTIND=1
    while getopts n: opt; do
        case $opt in n) natron=$OPTARG ;; *) usage ;; esac
    done
    shift $((OPTIND - 1))
    [ -d "$natron" ] && [ $# -gt 0 ] || usage
    "${SOURCE_ARCHIVE_SH:-$natron/tools/license/source-archive.sh}" publish -R "$repo" -n "$git_url" "$@"
}

# The <platform>-<ARCH> of the builds whose only bundles are the stable-name testing zips that each
# push to master replaces (ci.yml's collect; the test checks it): their folders get no DAYS grace
per_push_builds="linux-x86_64 windows-x86_64-ucrt64"

# days_ago N: the UTC time N days ago, as GitHub's createdAt
days_ago() { date -u -d "-$1 days" +%Y-%m-%dT%H:%M:%SZ 2> /dev/null || date -u -v-"$1"d +%Y-%m-%dT%H:%M:%SZ; }

# graced_commits DAYS: the commits of the folders of natron-sources whose newest file was uploaded
# less than DAYS days ago, if they have the files of a build other than per_push_builds, else less
# than ACTIVE_DAYS days ago (a folder just uploaded, whose bundle is on its way)
graced_commits() {
    local since since_active
    since=$(days_ago "$1")
    since_active=$(days_ago "$active_days")
    retry gh release view natron-sources -R "$repo" --json assets --jq '.assets[] | "\(.createdAt) \(.name)"' |
        sed -n -E 's/^([^ ]+) openfx-misc-([0-9a-f]{40})-(src\.tar\.xz|sources-(.+)\.tar\.xz|SOURCES-MANIFEST-(.+)\.txt)$/\1 \2 \4\5/p' |
        awk -v since="$since" -v since_active="$since_active" -v pp=" $per_push_builds " '
            { if ($1 > newest[$2]) newest[$2] = $1; if ($3 != "" && index(pp, " " $3 " ") == 0) other[$2] = 1 }
            END { for (c in newest) if (newest[c] >= (other[c] ? since : since_active)) print c }'
}

# active_commits: the head commits of the runs of ci.yml, nightly.yml and release.yml created in
# the last ACTIVE_DAYS days (every branch: a run of another branch has no folder to keep)
active_commits() {
    local since w
    since=$(days_ago "$active_days")
    for w in ci.yml nightly.yml release.yml; do
        retry gh run list -R "$repo" --workflow "$w" --created ">=$since" --limit 1000 --json headSha --jq '.[].headSha' ||
            return 1
    done
}

cmd_prune() {
    local natron="" days=30 active_days=2 opt sa commits active graced
    OPTIND=1
    while getopts n:d: opt; do
        case $opt in n) natron=$OPTARG ;; d) days=$OPTARG ;; *) usage ;; esac
    done
    shift $((OPTIND - 1))
    [ -d "$natron" ] && [ $# = 0 ] && [[ "$days" =~ ^[0-9]+$ ]] || usage
    sa=${SOURCE_ARCHIVE_SH:-$natron/tools/license/source-archive.sh}
    # (published fails on any error: never a short list for prune)
    # `published` warns about release assets that have no SOURCES.txt (bundles made before their
    # source was collected); those warnings are expected.
    commits=$("$sa" published -R "$repo") || die "cannot list the commits of the published bundles: nothing pruned"
    [ -n "$commits" ] || die "no published bundle on the releases of $repo: nothing pruned"
    active=$(active_commits) || die "cannot list the runs that may publish bundles: nothing pruned"
    graced=$(graced_commits "$days") || die "cannot read the release natron-sources: nothing pruned"
    # shellcheck disable=SC2086 # one commit per word
    commits=$(printf '%s\n' $commits $active $graced | sort -u)
    # (-d 0: the grace of DAYS is graced_commits', which leaves out the per-push folders)
    # shellcheck disable=SC2086 # one commit per word
    "$sa" prune -G -R "$repo" -d 0 $commits
}

[ $# -ge 1 ] || usage
cmd=$1
shift
case $cmd in
    collect) cmd_collect "$@" ;;
    publish) cmd_publish "$@" ;;
    prune) cmd_prune "$@" ;;
    *) usage ;;
esac
