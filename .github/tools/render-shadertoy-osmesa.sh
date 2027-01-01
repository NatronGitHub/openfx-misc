#!/bin/bash
# Render test of an OSMesa Shadertoy bundle with hostDemo (release.yml: Linux, macOS, and the
# Windows MSVC x64 Shadertoy, in Git for Windows' bash; nightly.yml: Windows MSVC x64; ci.yml: the
# Linux and UCRT64 Shadertoy of Natron's testing bundles, the latter in MSYS2's bash).
# smoketest.sh also renders the OSMesa Shadertoy on the CPU (see its OPENGL list); this test
# checks the output: describe it, render frame 0 in the general context, and check that the
# output is not empty. Then render each context (general, filter, generator) at each depth (byte,
# short, float), with hostDemo's two default frames (the second render of a process too), one at
# a time, each killed after 120 s, as smoketest.sh's renders but without running several at once
# (a render that hung only after it passed, while unloading the plug-in or exiting, is run once
# more, with a warning: see render below).
# Then render every preset (the "Load from Preset" choice, lib.sh's
# shadertoy_presets) at float, frame 0, quarter scale: each must compile and render without NaN
# (hostDemo fails a float output with NaN). On macOS, each architecture of the bundle that the
# machine can run (x86_64 through Rosetta, if installed) is tested, with the same architecture of
# hostDemo.
# At the end, rendertest.sh (or the command $RENDERTEST, for this script's own test) checks the values
# of its "Shadertoy CPU" renders: the two shader languages, the uniforms, and the error messages.
#
# Usage: .github/tools/render-shadertoy-osmesa.sh PLUGINS_DIR HOSTDEMO
#   PLUGINS_DIR: the directory of Shadertoy.ofx.bundle (e.g. <prefix>/OFX/Plugins)
set -eo pipefail
. "$(dirname "$0")/lib.sh"

if [ $# -ne 2 ] || [ ! -d "$1/Shadertoy.ofx.bundle" ] || [ ! -x "$2" ]; then
    sed -n '/^# Usage/,/^#   PLUGINS_DIR/p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
fi
plugins=$(cd "$1" && pwd)
# OFX_PLUGIN_PATH: a native path for hostDemo on Windows (MSYS2, Git for Windows), as smoketest.sh
plugin_path=$plugins
if command -v cygpath > /dev/null; then
    plugin_path=$(cygpath -w "$plugins")
fi
hostdemo=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
work=$(mktemp -d "${TMPDIR:-/tmp}/render-shadertoy.XXXXXX")
# (a hostDemo that did not end after its kill, on Windows, keeps its directory busy: a warning, not
# a failure, which errexit would make of a failing rm here)
trap 'rm -rf "$work" 2> /dev/null || echo "warning: $work not removed (a hostDemo that did not end after its kill may still use it)"' EXIT

# render NAME WHAT HOSTDEMO_ARG...: a Shadertoy render by hostDemo in $d (run's ARCH: $pre), killed
# after 120 s, with its output in NAME.log and its report in NAME.json (--report); on a failure,
# prints "ERROR: WHAT" and the log, and returns hostDemo's exit status (142: killed). hostDemo writes
# its report after the render and the instance's destruction, before it unloads the plug-in: a run
# killed after writing a report whose top-level "ok" is true rendered fine, then hung while
# unloading the plug-in or exiting (merge-group run 50913556129, UCRT64: the killed hostDemo did
# not even end; the likely cause, osmesa-install r4's exit handler, is fixed in r5 and later, so
# this is now a guard). Such a run is run once more, with its own log and report (NAME.2.log, NAME.2.json:
# the first process may still hold its log open), with a warning that says so; it fails if it
# hangs again. Any other failure, a timeout before the report included, fails at once.
render() {
    local name=$1 what=$2 o attempt status
    shift 2
    for attempt in 1 2; do
        o=$name
        [ "$attempt" = 1 ] || o=$name.$attempt
        status=0
        (cd "$d" && export OFX_PLUGIN_PATH=$plugin_path &&
             run_with_timeout 120 "${pre[@]}" "$hostdemo" --no-std-paths --no-cache --quiet --report "$o.json" \
                 -p net.sf.openfx.Shadertoy "$@" < /dev/null > "$o.log" 2>&1) || status=$?
        [ "$status" != 0 ] || return 0
        # (the top-level "ok" only: hostDemo's JSON puts each top-level member on a line of its own,
        # indented by two spaces; the actions and renders have their own, nested "ok")
        if [ "$status" = 142 ] && grep -Eq '^  "ok": true,?$' "$d/$o.json" 2> /dev/null; then
            echo "timeout: killed after 120s, after writing its report (the render passed): it hung while unloading the plug-in or exiting" >> "$d/$o.log"
            if [ "$attempt" = 1 ]; then
                echo "::warning::$what: $(tail -n 1 "$d/$o.log"): run once more"
                sed 's/^/  | /' "$d/$o.log"
                continue
            fi
        elif [ "$status" = 142 ]; then
            echo "timeout: killed after 120s, before writing its report" >> "$d/$o.log"
        fi
        echo "ERROR: $what:"
        sed 's/^/  | /' "$d/$o.log"
        return "$status"
    done
}

run() { # run [ARCH]: describe and render with hostDemo (macOS: as ARCH)
    local pre=() d=$work/${1:-native}
    [ -z "$1" ] || pre=(arch "-$1")
    mkdir "$d"
    echo "== Shadertoy ${1:-}"
    # (each hostDemo run is killed after 120 s, as rendertest.sh's maxsec=120: exit status 142;
    # "render:" names the run, so that a stalled job shows which one)
    echo "render: describe"
    (cd "$d" && export OFX_PLUGIN_PATH=$plugin_path &&
         run_with_timeout 120 "${pre[@]}" "$hostdemo" --no-std-paths --no-cache --quiet \
             -p net.sf.openfx.Shadertoy --describe describe.json < /dev/null) ||
        { echo "ERROR: describe: exit status $? (142: killed after 120s)"; exit 1; }
    echo "render: general, frame 0"
    (cd "$d" && export OFX_PLUGIN_PATH=$plugin_path &&
         run_with_timeout 120 "${pre[@]}" "$hostdemo" --no-std-paths --no-cache --quiet \
             -p net.sf.openfx.Shadertoy -c general --format pfm -o out --frames 0 < /dev/null) ||
        { echo "ERROR: render: exit status $? (142: killed after 120s)"; exit 1; }
    shopt -s nullglob
    local outs=("$d"/out.0*.pfm)
    shopt -u nullglob
    if [ ${#outs[@]} = 0 ]; then
        echo "ERROR: no output"
        exit 1
    fi
    local f
    for f in "${outs[@]}"; do
        # a PFM: 3 header lines, then the floats; an all-zero image means nothing was rendered
        if [ "$(tail -c +64 "$f" | LC_ALL=C tr -d '\000' | wc -c)" -eq 0 ]; then
            echo "ERROR: $f is all zeros"
            exit 1
        fi
        echo "ok: $(basename "$f") ($(wc -c < "$f" | tr -d " ") bytes)"
    done
    local i name n=0 bad=() c dp
    for c in general filter generator; do
        for dp in byte short float; do
            echo "render: $c $dp, frames 0 and 1"
            render "ctx-$c-$dp" "context $c, depth $dp" -c "$c" -d "$dp" --format pfm -o "ctx-$c-$dp" ||
                bad+=("$c $dp")
            rm -f "$d/ctx-$c-$dp".*.pfm
        done
    done
    if [ ${#bad[@]} != 0 ]; then
        echo "ERROR: ${#bad[@]} of 9 context and depth renders failed"
        exit 1
    fi
    echo "ok: the 9 context and depth renders (frames 0 and 1)"
    while IFS='|' read -r i name; do
        n=$((n + 1))
        echo "render: preset $i \"$name\""
        # (120 s each, as rendertest.sh's maxsec=120: a preset that hangs fails alone)
        render "preset-$i" "preset $i \"$name\"" -c general -d float -i iChannel0=ramp -i iChannel1=checker:8 \
            imageShaderPreset="$i" --frames 0 --scale 0.25 || bad+=("$name")
    done < <(shadertoy_presets "$plugins/Shadertoy.ofx.bundle")
    if [ $n = 0 ] || [ ${#bad[@]} != 0 ]; then
        echo "ERROR: ${#bad[@]} of $n presets failed"
        exit 1
    fi
    echo "ok: the $n presets"
}

if [ "$(uname)" = Darwin ]; then
    bin=$plugins/Shadertoy.ofx.bundle/Contents/MacOS/Shadertoy.ofx
    # (a missing binary, or none of its architectures runnable here, fails: nothing tested)
    archs=$(lipo -archs "$bin") || { echo "ERROR: $bin: no architecture (lipo -archs failed)"; exit 1; }
    tested=0
    for a in $archs; do
        if arch "-$a" /usr/bin/true 2> /dev/null; then
            run "$a"
            tested=1
        else
            echo "== Shadertoy $a: not tested (this machine can't run $a)"
        fi
    done
    [ "$tested" = 1 ] || { echo "ERROR: no architecture of $bin ($archs) runs here"; exit 1; }
else
    run
fi

# (on macOS, with the architecture that hostDemo runs as here)
echo "== Shadertoy CPU renders of rendertest.sh"
RENDERTEST_ONLY='^Shadertoy CPU' HOSTDEMO=$hostdemo "${RENDERTEST:-$(dirname "$0")/rendertest.sh}" "$plugins"
