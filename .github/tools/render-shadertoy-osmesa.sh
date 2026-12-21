#!/bin/bash
# Render test of an OSMesa Shadertoy bundle with hostDemo (release.yml: Linux, macOS, and the
# Windows MSVC x64 Shadertoy, in Git for Windows' bash; nightly.yml: Windows MSVC x64; ci.yml: the
# Linux and UCRT64 Shadertoy of Natron's testing bundles, the latter in MSYS2's bash).
# smoketest.sh also renders the OSMesa Shadertoy on the CPU (see its OPENGL list); this test
# checks the output: describe it, render frame 0 in the general context, and check that the
# output is not empty. Then render each context (general, filter, generator) at each depth (byte,
# short, float), with hostDemo's two default frames (the second render of a process too), one at
# a time, each killed after 120 s, as smoketest.sh's renders but without running several at once.
# Then render every preset (the "Load from Preset" choice, lib.sh's
# shadertoy_presets) at float, frame 0, quarter scale: each must compile and render without NaN
# (hostDemo fails a float output with NaN). On macOS, each architecture of the bundle that the
# machine can run (x86_64 through Rosetta, if installed) is tested, with the same architecture of
# hostDemo.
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
trap 'rm -rf "$work"' EXIT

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
    local i name status n=0 bad=() c dp
    for c in general filter generator; do
        for dp in byte short float; do
            echo "render: $c $dp, frames 0 and 1"
            status=0
            (cd "$d" && export OFX_PLUGIN_PATH=$plugin_path &&
                 run_with_timeout 120 "${pre[@]}" "$hostdemo" --no-std-paths --no-cache --quiet \
                     -p net.sf.openfx.Shadertoy -c "$c" -d "$dp" --format pfm -o "ctx-$c-$dp" \
                     < /dev/null > "ctx-$c-$dp.log" 2>&1) || status=$?
            [ "$status" != 142 ] || echo "timeout: killed after 120s" >> "$d/ctx-$c-$dp.log"
            if [ "$status" != 0 ]; then
                bad+=("$c $dp")
                echo "ERROR: context $c, depth $dp:"
                sed 's/^/  | /' "$d/ctx-$c-$dp.log"
            fi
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
        status=0
        (cd "$d" && export OFX_PLUGIN_PATH=$plugin_path &&
             run_with_timeout 120 "${pre[@]}" "$hostdemo" --no-std-paths --no-cache --quiet \
                 -p net.sf.openfx.Shadertoy -c general -d float -i iChannel0=ramp -i iChannel1=checker:8 \
                 imageShaderPreset="$i" --frames 0 --scale 0.25 < /dev/null > "preset-$i.log" 2>&1) || status=$?
        [ "$status" != 142 ] || echo "timeout: killed after 120s" >> "$d/preset-$i.log"
        if [ "$status" != 0 ]; then
            bad+=("$name")
            echo "ERROR: preset $i \"$name\":"
            sed 's/^/  | /' "$d/preset-$i.log"
        fi
    done < <(shadertoy_presets "$plugins/Shadertoy.ofx.bundle")
    if [ $n = 0 ] || [ ${#bad[@]} != 0 ]; then
        echo "ERROR: ${#bad[@]} of $n presets failed"
        exit 1
    fi
    echo "ok: the $n presets"
}

if [ "$(uname)" = Darwin ]; then
    bin=$plugins/Shadertoy.ofx.bundle/Contents/MacOS/Shadertoy.ofx
    for a in $(lipo -archs "$bin"); do
        if arch "-$a" /usr/bin/true 2> /dev/null; then
            run "$a"
        else
            echo "== Shadertoy $a: not tested (this machine can't run $a)"
        fi
    done
else
    run
fi
