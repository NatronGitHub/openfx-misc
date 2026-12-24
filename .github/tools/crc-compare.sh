#!/bin/bash
# Bit-identity gate: check that two builds of the plug-ins render the same output images, e.g.
# before and after a refactoring or a build change that must not change any render:
#   .github/tools/crc-compare.sh OLD_PREFIX NEW_PREFIX [ERE]
# Runs .github/tools/rendertest.sh on each install prefix (cmake --install build --prefix DIR),
# with RENDERTEST_KEEP (and RENDERTEST_ONLY=ERE if given: only the renders whose label matches),
# then compares, for each render ("label (depth)"), the CRC32 of its output at each frame and
# view (hostDemo --report), and those of its reference renders, which some checks compare it with
# (the full render of a tile case, the copy of the input of a changed: case).
# Prints each differing render, each render found on one side only, and a summary. A render is:
# - identical: the same CRC32s at each frame and view, and the same rendertest result;
# - differing (DIFF): another CRC32 at a frame or view (of the render or of a reference render),
#   or rendered on one side only (the other side skipped it, or its reference render failed);
# - checks only (CHECKS): the same CRC32s, but it passed rendertest's checks on one side only.
#   Not a failure: with the same outputs and reference outputs, only the checks that read neither
#   can change, e.g. the time limits (maxsec=) on a slower or busier machine;
# - no output (NOOUTPUT): rendered on both sides, without an output CRC32 on either (e.g. the
#   renders of an expected error, or a render that fails in both builds). Not a failure, but not
#   counted as identical;
# - not rendered (NOTRUN): skipped (no OpenGL, no generator context, no --transform-edges, no
#   Invert or no Templates bundle) or its reference render failed, on both sides. Not a failure
#   either.
# hostDemo is PREFIX/bin/hostDemo for each prefix (-DOFX_BUILD_HOSTDEMO=ON), unless $HOSTDEMO is
# set (then both runs use it); see rendertest.sh. The rendertest failures are not errors here:
# only the differences between the two runs are.
# rendertest.sh runs with RENDERTEST_MERGE_ALL=1 (every Merge operator), unless it is set.
# CRC_COMPARE_KEEP=DIR: keep the runs in DIR/old and DIR/new (rendertest's logs, reports and
# output images, RENDERTEST_KEEP_IMAGES=1) to look at the differences; by default they are deleted.
# Run from the top of the source tree. Needs python3.
# The summary counts the renders compared (identical, DIFF, CHECKS) apart from the NOOUTPUT and
# NOTRUN ones.
# Exit status: 0 if some renders were compared and none differs or is missing, 1 if any differs or
# is missing, 2 on a usage error or an unreadable kept render (a missing status, a truncated
# report, or two kept renders of one run with the same "label (depth)", which can't be told
# apart), 3 if nothing was compared (no render kept, or every render NOOUTPUT or NOTRUN: e.g.
# OpenGL renders without OpenGL).
set -eo pipefail

if [ $# -lt 2 ] || [ $# -gt 3 ]; then
    echo "Usage: $0 OLD_PREFIX NEW_PREFIX [RENDERTEST_ONLY-regex]"
    exit 2
fi
old=$1
new=$2
for d in "$old" "$new"; do
    [ -d "$d" ] || { echo "crc-compare: $d: not a directory"; exit 2; }
done
tools=$(dirname "$0")

if [ -n "$CRC_COMPARE_KEEP" ]; then
    work=$CRC_COMPARE_KEEP
    mkdir -p "$work"
    export RENDERTEST_KEEP_IMAGES=1
else
    work=$(mktemp -d "${TMPDIR:-/tmp}/crc-compare.XXXXXX")
    trap 'rm -rf "$work"' EXIT
fi
[ $# -lt 3 ] || export RENDERTEST_ONLY=$3
# every Merge operator (rendertest.sh), unless RENDERTEST_MERGE_ALL is set
export RENDERTEST_MERGE_ALL=${RENDERTEST_MERGE_ALL:-1}

for side in old new; do
    prefix=$old
    [ $side = old ] || prefix=$new
    rm -rf "${work:?}/$side"
    status=0
    RENDERTEST_KEEP="$work/$side" "$tools/rendertest.sh" "$prefix" > "$work/$side.log" 2>&1 || status=$?
    # rendertest's summary line (the last line if there is none, e.g. no render matches)
    summary=$(grep '^rendertest:' "$work/$side.log" | tail -n 1) || summary=$(tail -n 1 "$work/$side.log")
    echo "crc-compare: rendertest.sh $prefix: exit status $status, $summary"
done

python3 -I - "$work/old" "$work/new" <<'EOF'
"""Compares the output CRC32s of the renders kept by two rendertest.sh runs."""
import json
import os
import sys

RENDERED = ("ok=1", "ok=0")


def reports(path):
    """Lists the reports kept by rendertest.sh for a render: the render and its reference renders.

    Args:
        path: the directory of the render in a RENDERTEST_KEEP directory.

    Returns:
        A list of (kind, file name): "out" for report.json (the render itself), "full" for
        full.json (the full render of a tile case), "ref-CLIP" for ref-CLIP.json (the copy of the
        CLIP input of a changed:CLIP case).
    """
    found = [('out', 'report.json'), ('full', 'full.json')]
    found += [(f[:-5], f) for f in sorted(os.listdir(path))
              if f.startswith('ref-') and f.endswith('.json')]
    return found


class BadKeepError(Exception):
    """A kept render that can't be read (a bad status or report.json), or a duplicate name."""


def load(keep):
    """Reads the renders kept by a rendertest.sh run.

    Args:
        keep: the RENDERTEST_KEEP directory of the run.

    Returns:
        A dict {render name: (state, crcs)}: state is the status of the render ("ok=1", "ok=0",
        "ref=failed" or "skipped", see rendertest.sh), and crcs is {(report, time, view): output
        CRC32, or None if that render has no output}, report being a kind of reports(); empty if
        it has no report.

    Raises:
        BadKeepError: a status file is missing or malformed, a report.json can't be read, or two
            renders have the same name (one of them would not be compared).
    """
    renders = {}
    paths = {}
    if not os.path.isdir(keep):
        return renders
    for entry in sorted(os.listdir(keep)):
        path = os.path.join(keep, entry)
        try:
            with open(os.path.join(path, 'status')) as f:
                name, sep, state = f.read().strip().rpartition('|')
            if not sep or state not in RENDERED + ('ref=failed', 'skipped'):
                raise BadKeepError('%s: malformed status' % path)
            crcs = {}
            for kind, report in reports(path):
                report = os.path.join(path, report)
                if os.path.exists(report):
                    with open(report) as f:
                        for r in json.load(f).get('renders', []):
                            crcs[(kind, r.get('time'), r.get('view'))] = (
                                (r.get('output') or {}).get('crc32'))
        except (OSError, ValueError, AttributeError) as e:
            raise BadKeepError('%s: %s' % (path, e)) from e
        if name in renders:
            raise BadKeepError('%s: the render %r is also kept in %s' % (path, name, paths[name]))
        renders[name] = (state, crcs)
        paths[name] = path
    return renders


def main(old_dir, new_dir):
    """Compares two RENDERTEST_KEEP directories, prints the differences; returns the exit status."""
    try:
        old, new = load(old_dir), load(new_dir)
    except BadKeepError as e:
        print('crc-compare: error: %s' % e)
        return 2
    counts = dict.fromkeys(('identical', 'DIFF', 'CHECKS', 'NOOUTPUT', 'NOTRUN'), 0)
    for name in sorted(old.keys() & new.keys()):
        (old_state, old_crcs), (new_state, new_crcs) = old[name], new[name]
        if old_state not in RENDERED and new_state not in RENDERED:
            kind, what = 'NOTRUN', '%s -> %s' % (old_state, new_state)
        elif old_state not in RENDERED or new_state not in RENDERED:
            kind, what = 'DIFF', 'rendered on one side only: %s -> %s' % (old_state, new_state)
        else:
            diffs = ['%stime %s view %s: %s -> %s'
                     % ('' if k[0] == 'out' else k[0] + ' render ', k[1], k[2], old_crcs.get(k),
                        new_crcs.get(k))
                     for k in sorted(old_crcs.keys() | new_crcs.keys(), key=str)
                     if old_crcs.get(k) != new_crcs.get(k)]
            checks = ('rendertest checks: %s -> %s'
                      % ('pass' if old_state == 'ok=1' else 'fail',
                         'pass' if new_state == 'ok=1' else 'fail'))
            if diffs:
                kind, what = 'DIFF', '; '.join(diffs + ([checks] if old_state != new_state else []))
            elif not any(c is not None for crcs in (old_crcs, new_crcs)
                         for k, c in crcs.items() if k[0] == 'out'):
                kind, what = 'NOOUTPUT', 'no output CRC32 on either side (%s -> %s)' % (old_state,
                                                                                         new_state)
            elif old_state != new_state:
                kind, what = 'CHECKS', checks + ' (the same CRC32s)'
            else:
                kind, what = 'identical', None
        counts[kind] += 1
        if what:
            print('%-8s %s: %s' % (kind, name, what))
    only_old = sorted(old.keys() - new.keys())
    only_new = sorted(new.keys() - old.keys())
    for name in only_old:
        print('MISSING  %s: in the old run only' % name)
    for name in only_new:
        print('MISSING  %s: in the new run only' % name)
    compared = counts['identical'] + counts['DIFF'] + counts['CHECKS']
    print('crc-compare: %d renders compared (%d identical, %d differing, %d checks only); '
          'not compared: %d without output on both sides, %d not rendered on both sides (skipped '
          'or reference failed), %d missing in the new run, %d missing in the old run'
          % (compared, counts['identical'], counts['DIFF'], counts['CHECKS'], counts['NOOUTPUT'],
             counts['NOTRUN'], len(only_old), len(only_new)))
    if counts['DIFF'] or only_old or only_new:
        return 1
    if not compared:
        why = 'no render kept' if not old and not new else 'no render with an output on both sides'
        print('crc-compare: nothing compared (%s; see the rendertest.sh logs)' % why)
        return 3
    return 0


sys.exit(main(sys.argv[1], sys.argv[2]))
EOF
