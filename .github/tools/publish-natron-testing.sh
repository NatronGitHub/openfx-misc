#!/bin/bash
# Publish Natron's testing bundles (README.md's "Natron's testing bundles"; natron-testing.yml):
# the testing artifacts of a ci.yml or nightly.yml run of master become the assets of the
# natron_testing release (a prerelease, created at the run's commit if it doesn't exist; its tag
# is never moved):
#   artifact openfx-misc-build-<PLATFORM>-testing  ->  asset openfx-misc-build-<PLATFORM>-testing.zip
# for PLATFORM rocky9 and windows_ucrt64 (ci.yml, every push to master), windows_msvc_x64,
# windows_msvc_arm64x and macos_arm64 (nightly.yml, the weekly runs). Each zip holds Misc.ofx.bundle, CImg.ofx.bundle,
# Shadertoy.ofx.bundle and openfx-misc-testing/ (README.txt with the commit, and the licenses) at
# its root. A run that lacks one of its workflow's artifacts (its job failed or was cancelled
# before the upload) leaves that asset unchanged, so the assets may come from different commits.
# The new zip is uploaded under a temporary name (new-<publisher>-<run>-<asset>: <publisher> is
# the natron-testing.yml run that publishes, GITHUB_RUN_ID), then the old asset is deleted and the
# new one renamed: the asset is missing for one API call (delete, then rename), not for the whole
# upload. Its label gives the commit, the workflow and the run. Leftover new-*-<asset> files of an
# interrupted publication are deleted by the next one, but not those of a publication still in
# progress (a manual run and an automatic one may publish the same asset at the same time). The
# release notes are rewritten at each publication, so that they list the current assets.
# The corresponding source of each zip (Natron's https://github.com/NatronGitHub/Natron/issues/3092)
# goes first: its openfx-misc-testing/sources/ (package-release.sh --sources) is published on this
# repository's natron-sources release (bundle-sources.sh publish), and a testing artifact without it
# is an error, published nowhere; then, before the zip, its openfx-misc-testing/SOURCES.txt
# replaces the asset openfx-misc-build-<PLATFORM>-testing.SOURCES.txt, from which Natron's
# source-archive.sh published reads the zip's commit (bundle-sources.sh prune, natron-testing.yml).
#
# A run cancelled before its jobs uploaded anything, when a newer run of the same workflow on
# master exists (a push to master superseded by a newer one, whose run then publishes), has
# nothing to publish: that is not an error. Any other run without testing artifacts (a cancelled
# run with no newer one included) is: it fails unless another run of the same publication
# published something.
#
# Usage: .github/tools/publish-natron-testing.sh [RUN_ID]
#   RUN_ID: a completed run of master in this repository: of ci.yml (a push or a manual run) or
#   of nightly.yml (a scheduled or manual run); a skipped run, or a cancelled one with a newer
#   run, publishes nothing. By default, the latest run of each of the two workflows that has
#   testing artifacts. A failing gh call fails.
# Needs gh, with GH_TOKEN (contents: write, actions: read) and GITHUB_REPOSITORY (owner/repo), and
# NATRON_CHECKOUT: Natron's checkout for bundle-sources.sh (tests: BUNDLE_SOURCES_SH, another
# bundle-sources.sh).
set -euo pipefail
# (a failing gh in a command substitution, e.g. in latest_run, fails too)
shopt -s inherit_errexit

tag=natron_testing
sources_sh=${BUNDLE_SOURCES_SH:-$(dirname "$0")/bundle-sources.sh}
repo=${GITHUB_REPOSITORY:?GITHUB_REPOSITORY (owner/repo) is not set}
[ $# -le 1 ] || { echo "usage: $0 [RUN_ID]"; exit 2; }

# newer_run WORKFLOW RUN: the id of a run of WORKFLOW on master (of its published events) newer
# than RUN, if any
newer_run() {
    local runs r e
    runs=$(gh run list -R "$repo" --workflow "$1" --branch master --limit 30 --json databaseId,event \
               --jq ".[] | select(.databaseId > $2) | \"\\(.databaseId) \\(.event)\"")
    while read -r r e; do
        if [ -n "$r" ] && published "$1" "$e"; then
            echo "$r"
            return
        fi
    done <<< "$runs"
}

# platforms WORKFLOW: the testing platforms that a run of WORKFLOW (its file name) uploads
platforms() {
    case "$1" in
        ci.yml) echo 'rocky9 windows_ucrt64' ;;
        nightly.yml) echo 'windows_msvc_x64 windows_msvc_arm64x macos_arm64' ;;
    esac
}
# published WORKFLOW EVENT: whether the runs of WORKFLOW for EVENT are published
published() {
    case "$1:$2" in
        ci.yml:push|ci.yml:workflow_dispatch|nightly.yml:schedule|nightly.yml:workflow_dispatch) return 0 ;;
        *) return 1 ;;
    esac
}

# testing_artifacts RUN: the names of the unexpired testing artifacts of the run
testing_artifacts() {
    gh api --paginate "repos/$repo/actions/runs/$1/artifacts" \
        --jq '.artifacts[] | select(.expired | not) | .name | select(test("^openfx-misc-build-.*-testing$"))'
}

# latest_run WORKFLOW: the latest completed, not skipped run of WORKFLOW on master (of its published
# events) that has testing artifacts, if any
latest_run() {
    local runs r e a
    runs=$(gh run list -R "$repo" --workflow "$1" --branch master --status completed --limit 30 \
               --json databaseId,event,conclusion \
               --jq '.[] | select(.conclusion != "skipped") | "\(.databaseId) \(.event)"')
    while read -r r e; do
        published "$1" "$e" || continue
        a=$(testing_artifacts "$r")
        if [ -n "$a" ]; then
            echo "$r"
            return
        fi
    done <<< "$runs"
}

if [ $# = 1 ]; then
    runs=$1
else
    runs=
    for w in ci.yml nightly.yml; do
        r=$(latest_run "$w")
        if [ -n "$r" ]; then
            runs="$runs $r"
        else
            echo "::warning::no recent $w run of master has testing artifacts"
        fi
    done
    [ -n "$runs" ] || { echo "ERROR: no recent run of master has testing artifacts"; exit 1; }
fi
for run in $runs; do
    case "$run" in ''|*[!0-9]*) echo "ERROR: bad run id '$run'"; exit 2 ;; esac
done

# asset_ids NAME: the ids of the release's assets named NAME
asset_ids() {
    gh api --paginate "repos/$repo/releases/$release_id/assets" --jq ".[] | select(.name == \"$1\") | .id"
}

# leftover_ids NAME: the ids of the temporary uploads of NAME (new-<publisher>-<run>-NAME) whose
# publisher is not in progress or queued: an interrupted publication. (An upload of an older version
# of this script, new-<run>-NAME, names a completed ci.yml or nightly.yml run: a leftover too.)
leftover_ids() {
    local id name pub st
    gh api --paginate "repos/$repo/releases/$release_id/assets" \
        --jq ".[] | select(.name | startswith(\"new-\") and endswith(\"-$1\")) | \"\\(.id) \\(.name)\"" |
        while read -r id name; do
            pub=${name#new-}
            pub=${pub%%-*}
            st=completed
            case "$pub" in
                ''|*[!0-9]*) ;;
                "$self") st=self ;;
                *) st=$(gh api "repos/$repo/actions/runs/$pub" --jq .status 2> /dev/null) || st=completed ;;
            esac
            case "$st" in
                completed|self) echo "$id" ;;
                *) echo "keeping $name: publication run $pub is $st" >&2 ;;
            esac
        done
}

release_id=''
# this publication (natron-testing.yml's run; a local run: "local", whose uploads are leftovers)
self=${GITHUB_RUN_ID:-local}
work=$(mktemp -d "${TMPDIR:-/tmp}/natron-testing.XXXXXX")
trap 'rm -rf "$work"' EXIT
date=$(date -u +%Y-%m-%d)
count=0
# the runs that should have had testing artifacts (neither skipped nor superseded)
expected=0
for run in $runs; do
    # Only the runs of ci.yml or nightly.yml on master of this repository, for their published
    # events (never a pull request, another branch, a tag or a fork)
    info=$(gh api "repos/$repo/actions/runs/$run" \
        --jq '[.path, .head_branch, .event, .head_repository.full_name, .status, (.conclusion // "none"), .head_sha] | join(" ")')
    read -r path branch event head_repo status conclusion sha <<< "$info"
    echo "run $run: $path $branch $event $head_repo $status $conclusion $sha"
    workflow=${path#.github/workflows/}
    platforms=$(platforms "$workflow")
    if [ -z "$platforms" ] || [ "$path" != ".github/workflows/$workflow" ] || [ "$branch" != master ] ||
       [ "$head_repo" != "$repo" ] || [ "$status" != completed ] || ! published "$workflow" "$event"; then
        echo "ERROR: run $run is not a completed ci.yml (push or manual) or nightly.yml (scheduled or manual) run of $repo's master"
        exit 1
    fi
    if [ "$conclusion" = skipped ]; then
        echo "run $run was skipped: nothing to publish"
        continue
    fi
    artifacts=$(testing_artifacts "$run")
    if [ -z "$artifacts" ]; then
        newer=
        [ "$conclusion" != cancelled ] || newer=$(newer_run "$workflow" "$run")
        if [ -n "$newer" ]; then
            echo "::notice::run $run was cancelled before it uploaded testing artifacts, and a newer $workflow run of master exists ($newer): nothing to publish from run $run"
        else
            expected=$((expected + 1))
            echo "run $run ($conclusion) has no testing artifacts: nothing to publish"
        fi
        continue
    fi
    expected=$((expected + 1))

    if [ -z "$release_id" ]; then
        # the notes are also rewritten when the release exists, so that they describe these assets
        notes="Self-contained openfx-misc bundles (Misc, CImg and Shadertoy), for the tests of Natron's automated build (NatronGitHub/Natron's CI). Not a release. Each zip holds the bundles at its root, and openfx-misc-testing/README.txt gives the commit they were built from.

- openfx-misc-build-rocky9-testing.zip (Linux, Rocky Linux 9) and openfx-misc-build-windows_ucrt64-testing.zip (Windows, MSYS2 UCRT64): replaced after each change of master, by [CI](https://github.com/$repo/actions/workflows/ci.yml).
- openfx-misc-build-windows_msvc_x64-testing.zip and openfx-misc-build-windows_msvc_arm64x-testing.zip (Windows, MSVC), and openfx-misc-build-macos_arm64-testing.zip (macOS 14 or later, Apple silicon): replaced every week, by the [weekly builds](https://github.com/$repo/actions/workflows/nightly.yml).
- openfx-misc-master-windows-*-msvc-<date>-<commit>* and openfx-misc-master-macos-arm64-<date>-<commit>*: the weekly Windows MSVC and macOS arm64 downloads (not testing bundles) and their test results, published by the [weekly builds](https://github.com/$repo/actions/workflows/nightly.yml); dated builds older than 30 days are deleted, except the two latest of each platform.

Source code: SOURCES.txt in each zip and archive, also as <name>.SOURCES.txt next to it; the files openfx-misc-<commit>-* of the [natron-sources](https://github.com/$repo/releases/tag/natron-sources) release, with the upstream files on the natron-sources-upstream-<N> releases, uploaded before the bundles.

They are published by [natron-testing.yml](https://github.com/$repo/actions/workflows/natron-testing.yml). See \"Natron's testing bundles\" in README.md."
        if gh release view "$tag" -R "$repo" > /dev/null 2>&1; then
            gh release edit "$tag" -R "$repo" --notes "$notes" > /dev/null
        else
            gh release create "$tag" -R "$repo" --prerelease --latest=false --target "$sha" \
                --title 'Binaries for Natron automated testing' --notes "$notes"
        fi
        release_id=$(gh api "repos/$repo/releases/tags/$tag" --jq .id)
    fi

    for p in $platforms; do
        name=openfx-misc-build-$p-testing
        if ! printf '%s\n' "$artifacts" | grep -qx "$name"; then
            echo "::warning::run $run has no artifact $name: $name.zip is not updated"
            continue
        fi
        gh run download "$run" -R "$repo" -n "$name" -D "$work/$run-$p"
        for b in Misc CImg Shadertoy; do
            [ -d "$work/$run-$p/$b.ofx.bundle" ] || { echo "ERROR: $name has no $b.ofx.bundle"; exit 1; }
        done
        [ -f "$work/$run-$p/openfx-misc-testing/README.txt" ] || { echo "ERROR: $name has no openfx-misc-testing/README.txt"; exit 1; }
        # the corresponding source first: no zip without it
        src=$work/$run-$p/openfx-misc-testing
        if [ ! -f "$src/SOURCES.txt" ] || [ ! -f "$src/sources/SOURCES-MANIFEST.txt" ]; then
            echo "ERROR: $name has no openfx-misc-testing/SOURCES.txt and sources/ (its corresponding source): not published"
            exit 1
        fi
        "$sources_sh" publish -n "${NATRON_CHECKOUT:?NATRON_CHECKOUT, the checkout of Natron, is not set}" "$src/sources"
        # then where it is, under a name that Natron's source-archive.sh published reads: before
        # the zip, so that from the zip's upload on, its commit is published (prune keeps its
        # folder); if the zip's upload then fails, the job fails, and the old zip stays with the
        # new SOURCES.txt until the next publication
        cp "$src/SOURCES.txt" "$work/$name.SOURCES.txt"
        gh release upload "$tag" -R "$repo" "$work/$name.SOURCES.txt" --clobber
        tmpname=new-$self-$run-$name.zip
        (cd "$work/$run-$p" && zip -qr -X "$work/$tmpname" .)
        # the leftovers of interrupted publications
        ids=$(leftover_ids "$name.zip")
        for id in $ids; do gh api -X DELETE "repos/$repo/releases/assets/$id"; done
        gh release upload "$tag" -R "$repo" "$work/$tmpname"
        new=$(asset_ids "$tmpname")
        [ -n "$new" ] || { echo "ERROR: $tmpname was not uploaded"; exit 1; }
        ids=$(asset_ids "$name.zip")
        for id in $ids; do gh api -X DELETE "repos/$repo/releases/assets/$id"; done
        if ! gh api -X PATCH "repos/$repo/releases/assets/$new" -f name="$name.zip" \
                -f label="$name.zip ($date, commit ${sha:0:7}, $workflow run $run)" > /dev/null; then
            echo "::error::renaming $tmpname to $name.zip failed: $name.zip is MISSING from the $tag release (run this workflow again)"
            exit 1
        fi
        echo "published $name.zip and $name.SOURCES.txt (commit $sha, $workflow run $run)"
        count=$((count + 1))
    done
done
if [ "$count" = 0 ]; then
    if [ "$expected" -gt 0 ]; then
        echo "ERROR: nothing published"
        exit 1
    fi
    echo "nothing published: every run was skipped, or cancelled and superseded by a newer run, before it uploaded testing artifacts"
fi
