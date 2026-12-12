#!/bin/bash
# Headless render smoke test used by the CI: build hostDemo (the OFX test host
# of the openfx submodule) and render a representative set of plugins (all the
# generators and some common filters) at the byte, short and float depths.
# Linux, macOS and Windows (MSYS2, e.g. UCRT64, with its python and a hostDemo from
# -DOFX_BUILD_HOSTDEMO=ON, which needs its expat). The checks need python3.
#
# Usage (from the top of the source tree): .github/tools/rendertest.sh [-j N] DIR...
# -j N (or RENDERTEST_JOBS=N; -j wins): run the test cases N at a time (default 1: one at a time, in
# this shell, as always). With N > 1, each case (a line of the test list below, at all its depths) runs
# in the background in a directory of its own, and its output is printed in the order of the list once
# it and the cases before it are done, so that the output and the exit status do not depend on N (only
# the times do). A case with a tight time limit (maxsec= under 60 s) runs alone, except in a debug
# build, which has no time limits.
# RENDERTEST_ONLY=ERE: only the renders whose label (the first field of the test
# list below) matches the extended regular expression ERE, e.g. ^CImgConvolve.
# RENDERTEST_TIMEOUT=N: kill a hostDemo run after N seconds (default 300).
# RENDERTEST_MERGE_ALL=1: render every Merge operator in each of the Merge operator cases (about 400 renders
# instead of 20, for .github/tools/crc-compare.sh, which sets it).
# RENDERTEST_GPU=require: fail if hostDemo can't render with OpenGL (by default, the renders with
# --gpu=opengl in their arguments are skipped then, see below).
# RENDERTEST_KEEP=DIR (an empty or new DIR, else an error: the renders of an earlier run would
# stay mixed in): keep each render's hostDemo --report JSON (with the CRC32 of each output frame
# and view), the reports of its reference renders (full.json: the full render of a tile case;
# ref-CLIP.json: the copy of the CLIP input of a changed:CLIP case) and its status in
# DIR/NNNN_label_depth_/ (report.json, full.json, ref-CLIP.json, status), instead of deleting them;
# RENDERTEST_KEEP_IMAGES=1 also keeps its output images (out.*). The status is "label (depth)|"
# followed by ok=1 or ok=0 (whether the render passed its checks, before the known bugs and the
# expected errors are applied), ref=failed (a reference render failed: not rendered, no report) or
# skipped (no OpenGL, or no generator context: not rendered, no report).
# .github/tools/crc-compare.sh uses it to check that two builds render bit-identical outputs.
# The plugins are the *.ofx.bundle found under the DIRs, e.g. a CMake install prefix
# (cmake --install build --prefix DIR). A bundle found twice is an error.
# hostDemo is $HOSTDEMO if set, else DIR/bin/hostDemo (installed by openfx-misc's
# CMake with -DOFX_BUILD_HOSTDEMO=ON), else it is built with openfx's CMake out of
# the openfx tree, in a temporary directory (or in $HOSTDEMO_BUILD_DIR, kept
# between runs if set), so that the openfx submodule stays clean; with Ninja if it is
# installed, on $CMAKE_BUILD_PARALLEL_LEVEL cores (default: 4).
#
# hostDemo renders the frames t=0 and t=1 (or --frames), both views of a stereo
# frame (hostDemo is built with the OFX_EXTENSIONS_* of the plugins), of a PAL SD project
# (720x576), at render scale 1 (or --scale), in the whole RoD (or --window), on
# synthetic inputs (-i Clip=solid:r,g,b,a|ramp|checker:N|none, RGBA unless #rgb or #alpha
# follows), with the depth and components that the clip preferences of the plugin map each
# clip to. With --multiplane (in the arguments of a render), hostDemo is a multiplane host, and
# -i Clip@Plane=spec gives an input an extra plane (openfx#331). A render fails if:
# - hostDemo fails (exit status not 0): an action failed, an image fetch
#   failed, a float output pixel was not written (hostDemo fills the float
#   output images with NaN), or the plugin crashed;
# - the --report JSON file shows a failed render, an output depth other than
#   the requested one, or an error or fatal message from the plugin;
# - the output at the first time does not have the expected mean value (mean=r,g,b,a,
#   normalized to [0,1], within 0.01 or within the tolerance given by tol=; inf or -inf for an
#   infinite mean, whose sign is checked on the output image),
#   the effect is not an identity at all times though it should be (identity:
#   the isIdentity action), is an identity at some time though its render changes
#   the input (notidentity: a host would pass the input through), does not have
#   the expected components (comps=RGBA, RGB or Alpha) or output premultiplication
#   (premult=Opaque, PreMultiplied or UnPreMultiplied: the clip preferences), is
#   constant though it should not be (nonconst), or
#   is not the same region of the full render (tile: for a --window render),
#   renders the same image at different times (framesdiffer: --frames), has a time
#   domain (the getTimeDomain action, general context) other than the expected one
#   (timedomain=min,max, or timedomain=default if the plugin lets the host use its default),
#   has values outside [lo, hi] at the first time (range=lo,hi, normalized like mean=),
#   does not have the expected output bounds at the first time (bounds=x1,y1,x2,y2: the rendered
#   pixels, the render window clipped to the RoD),
#   takes more than N seconds (maxsec=N: the whole hostDemo run; not checked in a debug build,
#   which only has the RENDERTEST_TIMEOUT kill),
#   does not have the expected maximum value (max=r,g,b,a, as mean=), e.g. the peak
#   of a blurred impulse, which gives the blur size, has values outside [lo, hi]
#   (range=lo,hi), or
#   declares another kOfxImageEffectPropSupportsMultipleClipPARs than expected in its
#   context (multipar=true or false: hostDemo --describe, with the -m of the render),
#   does not list parameter NAME in its kOfxImageEffectPropClipPreferencesSlaveParam in its context
#   (clipprefs=NAME, --describe as multipar=), does not have the minimum v for parameter NAME in its
#   context (min=NAME:v, --describe as multipar=), does not have the display range lo..hi for
#   parameter NAME in its context (display=NAME:lo,hi, --describe as multipar=), or
#   is the same image as an input (changed:Clip: the CRC32 of the output
#   must differ from the one of the input Clip, copied at the same depth by
#   Invert with no channel to process; NoOp would be simpler, but its debug
#   builds fail when rendered, since it is always an identity).
# - the parameters after the run (the results of an analysis: -s button presses
#   a push button) do not have the expected value at t=0 (value:NAME=v,...),
#   number of keys (keys:NAME=N) or first and last key times
#   (keyrange:NAME=first,last).
# The output images are not compared to reference images.
# Known plugin bugs are expected failures (XFAIL), with the message that their
# failure must show; a crash of an XFAIL render (e.g. a segmentation fault)
# is expected, and its message is in the log of that render only.
set -eo pipefail
. "$(dirname "$0")/lib.sh"

case "$(uname -s)" in
    Darwin|Linux) windows=0 ;;
    *_NT-*) windows=1 ;; # MSYS2: MINGW64_NT-*, UCRT64_NT-*, CLANG64_NT-*...
    *) echo "unsupported OS $(uname -s)"; exit 1 ;;
esac

top=$PWD
start=$(date +%s)
# -j N, else RENDERTEST_JOBS, else 1: the number of test cases that run at a time
njobs=${RENDERTEST_JOBS:-1}
if [ "${1:-}" = -j ]; then
    njobs=${2:-}
    shift 2 || shift
fi
case "$njobs" in
    ''|*[!0-9]*|0*)
        echo "rendertest: -j N (or RENDERTEST_JOBS=N): N must be a positive integer, not '$njobs'"
        exit 2
        ;;
esac
# an absolute path: the renders run in $work. An earlier run's renders would stay mixed in: a
# directory that is not empty is an error.
if [ -n "$RENDERTEST_KEEP" ]; then
    mkdir -p "$RENDERTEST_KEEP" && RENDERTEST_KEEP=$(cd "$RENDERTEST_KEEP" && pwd)
    if [ -n "$(ls -A "$RENDERTEST_KEEP")" ]; then
        echo "RENDERTEST_KEEP=$RENDERTEST_KEEP is not empty (give an empty or new directory)"
        exit 2
    fi
fi
work=$(mktemp -d "${TMPDIR:-/tmp}/rendertest.XXXXXX")
# On exit, the test cases that still run in the background (running: -j N, below) are stopped with
# their renders (each is a process group of its own; on Windows, lib.sh's kill_tree also stops the
# native hostDemo), and waited for, with their renders, before their directories are removed.
running=()
cleanup() {
    local p
    for p in ${running[@]+"${running[@]}"}; do
        kill -TERM -- "-$p" 2> /dev/null || kill -TERM "$p" 2> /dev/null || true
        [ "$windows" = 0 ] || kill_tree "$p"
    done
    [ ${#running[@]} = 0 ] || wait 2> /dev/null || true
    # (and their renders, which end a little later, at most 10 s: they may still write into $work)
    for p in ${running[@]+"${running[@]}"}; do
        for _ in $(seq 100); do
            kill -0 -- "-$p" 2> /dev/null || break
            sleep 0.1
        done
    done
    rm -rf "$work"
}
trap cleanup EXIT

# The plugin path: the directories that hold our bundles, and nothing else
# (hostDemo --no-std-paths). Skip the openfx submodule (not our plugins),
# DebugProxy (debug builds only, it wraps the plugin named by
# $OFX_DEBUGPROXY_BINARY), Test (for developers) and Shadertoy (it only renders
# with OpenGL): these two are only added for the OpenGL renders (gl_path below). The prunes
# match names, so that they also work with explicit DIRs.
if [ $# -eq 0 ]; then
    echo "Usage: $0 [-j N] DIR... (e.g. a CMake install prefix)"
    exit 2
fi
bundles=$(cd "$top" && find "$@" \( -name openfx -o -name DebugProxy \
              -o -name Test.ofx.bundle -o -name Shadertoy.ofx.bundle \) -prune -o \
              -name '*.ofx.bundle' -print -prune | sort)
dups=$(echo "$bundles" | sed 's,.*/,,' | sort | uniq -d)
if [ -n "$dups" ]; then
    echo "bundles found more than once (give the build directories of one configuration):"
    echo "$bundles" | grep -F "$dups"
    exit 1
fi
dirs=()
while IFS= read -r d; do
    [ -n "$d" ] || continue
    case "$d" in /*) ;; *) d=$top/${d#./} ;; esac
    dirs+=("$d")
done < <(echo "$bundles" | sed 's,/[^/]*$,,' | sort -u)
OFX_PLUGIN_PATH=$(IFS=:; echo "${dirs[*]}")
# The plugin path of the OpenGL renders (--gpu=opengl): also the directories of Test and Shadertoy
# (in a CMake install tree, they are already there)
gl_dirs=("${dirs[@]}")
while IFS= read -r d; do
    [ -n "$d" ] || continue
    case "$d" in /*) ;; *) d=$top/${d#./} ;; esac
    case " ${gl_dirs[*]} " in *" $d "*) ;; *) gl_dirs+=("$d") ;; esac
done < <(cd "$top" && find "$@" \( -name openfx -o -name DebugProxy \) -prune -o \
             \( -name Test.ofx.bundle -o -name Shadertoy.ofx.bundle \) -print -prune |
             sed 's,/[^/]*$,,' | sort -u)
# (a prefix with only Shadertoy or Test, e.g. a Shadertoy-only build, has only OpenGL renders)
if [ ${#gl_dirs[@]} -eq 0 ]; then
    echo "no *.ofx.bundle found in $*"
    exit 1
fi
gl_path=$(IFS=:; echo "${gl_dirs[*]}")
# Shadertoy's bundle, for its presets (below)
shadertoy_bundle=$(cd "$top" && find "$@" \( -name openfx -o -name DebugProxy \) -prune -o \
                       -name Shadertoy.ofx.bundle -print -prune | head -1)
case "$shadertoy_bundle" in ''|/*) ;; *) shadertoy_bundle=$top/${shadertoy_bundle#./} ;; esac
# Windows: a native list (C:\...;D:\...), for the native hostDemo
[ $windows = 0 ] || OFX_PLUGIN_PATH=$(cygpath -w -p "$OFX_PLUGIN_PATH")
[ $windows = 0 ] || gl_path=$(cygpath -w -p "$gl_path")
export OFX_PLUGIN_PATH
echo "OFX_PLUGIN_PATH=$OFX_PLUGIN_PATH"
# debug builds (*-debug directories, or RENDERTEST_DEBUG=1, e.g. for a CMake install
# tree) have the plugins' assertions
case ":$OFX_PLUGIN_PATH:" in *-debug:*) debug=1 ;; *) debug=0 ;; esac
[ -z "$RENDERTEST_DEBUG" ] || debug=$RENDERTEST_DEBUG

# hostDemo: $HOSTDEMO, else DIR/bin/hostDemo (a CMake install tree of openfx-misc configured
# with -DOFX_BUILD_HOSTDEMO=ON), else built here with openfx's CMake (BUILD_EXAMPLE_HOSTS;
# HostSupport needs the system expat).
if [ -z "$HOSTDEMO" ]; then
    for d in "$@"; do
        if [ -x "$d/bin/hostDemo" ]; then
            HOSTDEMO=$d/bin/hostDemo
            break
        elif [ -x "$d/bin/hostDemo.exe" ]; then
            HOSTDEMO=$d/bin/hostDemo.exe
            break
        fi
    done
fi
if [ -n "$HOSTDEMO" ]; then
    # absolute, since the renders run in $work
    HOSTDEMO=$(cd "$(dirname "$HOSTDEMO")" && pwd)/$(basename "$HOSTDEMO")
else
    # Build hostDemo with openfx's CMake, out of the openfx tree (so that the submodule stays
    # clean), with the OFX_EXTENSIONS_* that openfx-misc uses (openfx's defaults), as
    # -DOFX_BUILD_HOSTDEMO=ON does: it renders the two views of a stereo frame.
    b=${HOSTDEMO_BUILD_DIR:-$work/hostdemo}
    mkdir -p "$b"
    b=$(cd "$b" && pwd)
    # CMake's own CMAKE_BUILD_PARALLEL_LEVEL, else 4
    jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-4}
    log=$b/build.log
    # Ninja when it is installed, as every CMake build; a build directory configured earlier keeps
    # its generator (CMake can't switch it in place)
    gen=()
    command -v ninja > /dev/null && [ ! -f "$b/CMakeCache.txt" ] && gen=(-G Ninja)
    echo "Building hostDemo in $b..."
    {
        cmake -S "$top/openfx" -B "$b" "${gen[@]}" -DCMAKE_BUILD_TYPE=Release -DBUILD_EXAMPLE_HOSTS=ON &&
            cmake --build "$b" --target hostDemo --parallel "$jobs"
    } > "$log" 2>&1 || { tail -n 50 "$log"; echo "hostDemo build failed"; exit 1; }
    HOSTDEMO=$b/HostSupport/examples/hostDemo
    echo "hostDemo built in $(( $(date +%s) - start ))s"
fi
[ -x "$HOSTDEMO" ] || { echo "hostDemo not found: $HOSTDEMO"; exit 1; }

cd "$work"

# The input files (little-endian PFM, bottom row first): autocrop.pfm is a 64x48
# PF (RGB, so opaque), black except a white 32x16 rectangle at (10,8).
python3 -I - << 'EOF2'
import struct
def pfm(name, w, h, val, nc=3):
    # a W x H PF (or Pf if NC is 1) whose channel C at pixel (X, Y) is VAL(X, Y, C)
    pix = [val(x, y, c) for y in range(h) for x in range(w) for c in range(nc)]
    with open(name, "wb") as f:
        f.write(b"%s\n%d %d\n-1.0\n" % (b"PF" if nc == 3 else b"Pf", w, h) + struct.pack("<%df" % len(pix), *pix))
pfm("autocrop.pfm", 64, 48, lambda x, y, c: 1. if 10 <= x < 42 and 8 <= y < 24 else 0.)
# convsrc.pfm: a 720x576 PF (not a power of two) with pseudo-random values in [0,1), different in
# each channel; convk.pfm: a 7x5 PF kernel, positive, not symmetric, different in each channel
# (for the "conv" check: an exact linear convolution)
pfm("convsrc.pfm", 720, 576, lambda x, y, c: ((x * 7919 + y * 104729 + c * 4099) % 1009) / 1009.)
pfm("convk.pfm", 7, 5, lambda x, y, c: 1. + ((x * 3 + y * 5 + c * 7) % 11))
# vramp.pfm: a 720x576 PF vertical ramp, (y + 0.5) / 576 at row y (for the Y axis of GodRays v1 scale 0)
pfm("vramp.pfm", 720, 576, lambda x, y, c: (y + 0.5) / 576.)
# vstep.pfm, hstep.pfm: 720x576 PF steps, 1 on rows y >= 288 (vstep) or on columns x < 200 (hstep), else 0 (sums of
# samples that are exact in single precision)
pfm("vstep.pfm", 720, 576, lambda x, y, c: 1. if y >= 288 else 0.)
pfm("hstep.pfm", 720, 576, lambda x, y, c: 1. if x < 200 else 0.)
# vramp32.pfm: a 32x32 PF vertical ramp, (y + 0.5) / 32 at row y (the quarter turns at PAR 16/15, #492)
pfm("vramp32.pfm", 32, 32, lambda x, y, c: (y + 0.5) / 32.)
# impulse.pfm: a 64x48 PF, black except a white pixel at (32,24) (for the "max" check of a blur);
# delta.pfm: a 1x1 PF kernel (for the "conv" check of an output that must be its input)
pfm("impulse.pfm", 64, 48, lambda x, y, c: 1. if (x, y) == (32, 24) else 0.)
# white16x8.pfm: a 16x8 PF of 1 (a constant ZDefocus Image filter)
pfm("white16x8.pfm", 16, 8, lambda x, y, c: 1.)
# impulse256.pfm, impulse256.alpha.pfm: a 256x256 PF and its alpha, transparent black except an
# opaque white pixel at (128,128) (for large blurs: read as premultiplied, #premult, every channel
# is the kernel; read as unpremultiplied, the default, the colour is 1 where the alpha is above
# 1e-6)
pfm("impulse256.pfm", 256, 256, lambda x, y, c: 1. if (x, y) == (128, 128) else 0.)
pfm("impulse256.alpha.pfm", 256, 256, lambda x, y, c: 1. if (x, y) == (128, 128) else 0., nc=1)
# hot64.pfm, hot64.alpha.pfm: a 64x48 PF of 0.5 at alpha 1, with the colours FLT_MAX at (10,24) and
# -FLT_MAX at (18,24) at alpha 2, which premultiply to +inf and -inf (hostDemo only reads finite
# inputs); hot256.pfm, hot256.alpha.pfm: the same at 256x256, at (90,90) and (200,90);
# depthsplit64.pfm: a 64x48 PF depth, 2 at x < 20 and 1 elsewhere (for the blurs of non-finite
# values)
fmax = struct.unpack("<f", struct.pack("<I", 0x7f7fffff))[0]
pfm("hot64.pfm", 64, 48, lambda x, y, c: {(10, 24): fmax, (18, 24): -fmax}.get((x, y), 0.5))
pfm("hot64.alpha.pfm", 64, 48, lambda x, y, c: 2. if (x, y) in ((10, 24), (18, 24)) else 1., nc=1)
pfm("hot256.pfm", 256, 256, lambda x, y, c: {(90, 90): fmax, (200, 90): -fmax}.get((x, y), 0.5))
pfm("hot256.alpha.pfm", 256, 256, lambda x, y, c: 2. if (x, y) in ((90, 90), (200, 90)) else 1., nc=1)
pfm("depthsplit64.pfm", 64, 48, lambda x, y, c: 2. if x < 20 else 1.)
# big64.pfm: a 64x48 PF of 0.5, with FLT_MAX at (10,24) and (12,24), opaque (two pixels whose sum
# overflows); ends17.pfm: a 17x1 PF kernel of 0 except 1 at both ends (taps at dx = -8 and +8)
pfm("big64.pfm", 64, 48, lambda x, y, c: fmax if (x, y) in ((10, 24), (12, 24)) else 0.5)
pfm("ends17.pfm", 17, 1, lambda x, y, c: 1. if x in (0, 16) else 0.)
# impulse3.pfm: impulse.pfm times 3 (a difference above 1 for Sharpen and Soften, #313)
pfm("impulse3.pfm", 64, 48, lambda x, y, c: 3. if (x, y) == (32, 24) else 0.)
pfm("delta.pfm", 1, 1, lambda x, y, c: 1.)
# diffa.pfm, diffb.pfm: 64x48 PF solid colours (0.25,0.5,0.75) and (0.5,0.5,0.25), for Difference
# with opaque inputs (#opaque)
pfm("diffa.pfm", 64, 48, lambda x, y, c: (0.25, 0.5, 0.75)[c])
# stnan.pfm: a 64x48 PF STMap, U = 3e38 everywhere and V = (y + 0.5) / 48 (hostDemo reads only finite values: with
# UV Scale 1e300 and U Wrap Mode Repeat, U wraps to inf - floor(inf), NaN, and the footprint stays one pixel wide)
pfm("stnan.pfm", 64, 48, lambda x, y, c: (3e38, (y + 0.5) / 48., 0.)[c])
# uvjinf.pfm: a 64x48 PF UV offset map, U = 0 and V = 0.3, except U = 3e38 at pixel (5,20): at UV Scale 1e300, pixel
# (4,20) has a finite position and an infinite footprint (du/dX)
pfm("uvjinf.pfm", 64, 48, lambda x, y, c: 3e38 if (x, y, c) == (5, 20, 0) else (0., 0.3, 0.)[c])
pfm("diffb.pfm", 64, 48, lambda x, y, c: (0.5, 0.5, 0.25)[c])
# histeq.pfm: a 64x48 PF, grey 0.25 on the left half (x < 32) and 0.75 on the right; histeqm.alpha.pfm: a 64x48 Pf
# mask, 1 on the left half and 0 on the right, for HistEQCImg
pfm("histeq.pfm", 64, 48, lambda x, y, c: 0.25 if x < 32 else 0.75)
pfm("histeqm.alpha.pfm", 64, 48, lambda x, y, c: 1. if x < 32 else 0., 1)
# histeq3.pfm: a 64x48 PF, grey 0.25 at x < 16, 0.5 at 16 <= x < 32 and 0.75 at x >= 32, for HistEQCImg's levels
pfm("histeq3.pfm", 64, 48, lambda x, y, c: 0.25 if x < 16 else 0.5 if x < 32 else 0.75)
# infsrc.pfm and infsrc.alpha.pfm: histeq.pfm with alpha 1, except pixel (0,0), whose premultiplied colour
# (3e38, 5e-4, 2.5e-4) at alpha 1e-3 unpremultiplies to (inf, 0.5, 0.25): 3e41 is beyond the float range (hostDemo
# only reads finite inputs, so an infinity comes from the plug-in's unpremult)
pfm("infsrc.pfm", 64, 48, lambda x, y, c: (3e38, 5e-4, 2.5e-4)[c] if (x, y) == (0, 0) else 0.25 if x < 32 else 0.75)
pfm("infsrc.alpha.pfm", 64, 48, lambda x, y, c: 1e-3 if (x, y) == (0, 0) else 1., 1)
# kimpulse.pfm: a 64x64 PF, black except a white pixel at (32,32) (the filter kernels, #270)
pfm("kimpulse.pfm", 64, 64, lambda x, y, c: 1. if (x, y) == (32, 32) else 0.)
# mirror65.pfm: a 65x8 PF (an odd width), white at x 0 to 9, black elsewhere (Mirror at render scale 0.5)
pfm("mirror65.pfm", 65, 8, lambda x, y, c: 1. if x < 10 else 0.)
# mergea.pfm, mergeb.pfm (and their alphas, mergea.alpha.pfm, mergeb.alpha.pfm): 48x32 PF pseudo-random
# colours from -1 to 3 and alphas from -0.5 to 1.5, different in each channel; mergem.alpha.pfm: a 48x32 Pf mask
# from 0 to 1 (the Merge operators, below)
pfm("mergea.pfm", 48, 32, lambda x, y, c: -1. + 4. * ((x * 7919 + y * 104729 + c * 4099) % 101) / 100.)
pfm("mergea.alpha.pfm", 48, 32, lambda x, y, c: -0.5 + 2. * ((x * 3571 + y * 7) % 41) / 40., 1)
pfm("mergeb.pfm", 48, 32, lambda x, y, c: -1. + 4. * ((x * 104729 + y * 7919 + c * 6007) % 103) / 102.)
pfm("mergeb.alpha.pfm", 48, 32, lambda x, y, c: -0.5 + 2. * ((x * 13 + y * 3571) % 43) / 42., 1)
pfm("mergem.alpha.pfm", 48, 32, lambda x, y, c: ((x * 31 + y * 17) % 37) / 36., 1)
# bilat.pfm: a 64x48 PF, a white line at x 30 to 33 on a textured grey (0.2 to 0.3, mean 0.25), for
# the edge-preserving smoothing of the bilateral filters
pfm("bilat.pfm", 64, 48,
    lambda x, y, c: 1. if 30 <= x < 34 else 0.25 + 0.025 * ((x * 7 + y * 13) % 5 - 2))
# eqhi.pfm, eq1.pfm, eq2.pfm: 64x48 PF, x 0 to 31 a constant (1 + 2^-23, one float step above 1; exactly
# 1; 2), x 32 to 63 a ramp in x, (64 (x - 32) + 32.25) / 4095 (for EqualizeCImg's Clamp to Range)
for name, v in (("eqhi", 1. + 2.**-23), ("eq1", 1.), ("eq2", 2.)):
    pfm(name + ".pfm", 64, 48, lambda x, y, c, v=v: v if x < 32 else (64 * (x - 32) + 32.25) / 4095.)
# dsnoise.pfm (and its alpha, dsnoise.alpha.pfm): a 128x96 PF noisy picture for DenoiseSharpen, a
# horizontal ramp from 0.2 to 0.6 with a brighter 48x36 square at (40,30) (an edge in each direction,
# different in each channel), plus pseudo-random noise of amplitude 0.08 (values slightly outside
# [0,1] in a few pixels); the alpha is a vertical ramp from 0.3 to 0.9 with its own noise. 128x96 is
# large enough for the five wavelet levels of the B3 spline filter (64 pixels at the coarsest).
# dsmask.alpha.pfm: a 128x96 Pf horizontal ramp from 0 to 1 (Mask, AnalysisMask)
def dsnoise(x, y, c):
    sq = 0.3 - 0.1 * c if 40 <= x < 88 and 30 <= y < 66 else 0.
    return 0.2 + 0.4 * x / 127. + sq + 0.08 * (((x * 7919 + y * 104729 + c * 4099) % 1009) / 1009. - 0.5)
pfm("dsnoise.pfm", 128, 96, dsnoise)
pfm("dsnoise.alpha.pfm", 128, 96,
    lambda x, y, c: 0.3 + 0.6 * y / 95. + 0.06 * (((x * 104729 + y * 7919) % 1013) / 1013. - 0.5), 1)
pfm("dsmask.alpha.pfm", 128, 96, lambda x, y, c: x / 127., 1)
# dstile.pfm: a 400x200 PF black picture with two 4x4 white squares, at x 186 (inside the tile of the
# DenoiseSharpen tile case below, near its right edge) and x 300 (101 pixels to the right of the tile:
# the coefficients of the coarsest level near the tile edge depend on it with the B3 spline and an
# Adaptive Radius of 1), at y 96. Black elsewhere, so that the summed-area table of the squares of
# the coefficients is exact on the left of the tile, and the tile can match the full render bit for bit.
pfm("dstile.pfm", 400, 200, lambda x, y, c: 1. if 96 <= y < 100 and (186 <= x < 190 or 300 <= x < 304) else 0.)
# pikfg.pfm (and pikfg.alpha.pfm), pikc.pfm, pikbg.pfm: 64x48 PF for PIK, a bluescreen foreground with
# a reddish subject (a disc of radius 14 at (32,24), soft over 4 pixels) and per-pixel variations,
# its clean plate (the blue screen alone, with a vertical gradient; pikchalf.pfm is its left half) and
# a background (a diagonal ramp); the alpha of pikfg is a horizontal ramp from 0 to 1 (Source Alpha,
# Add to Inside Mask)
def pikc(x, y, c):
    return (0.1, 0.2, 0.7)[c] + 0.1 * y / 47.
def pikfg(x, y, c):
    d = ((x - 32) ** 2 + (y - 24) ** 2) ** 0.5
    a = min(1., max(0., (14. - d) / 4.))
    subject = (0.8, 0.35, 0.25)[c] + 0.05 * (((x * 7919 + y * 104729 + c * 4099) % 101) / 101. - 0.5)
    return a * subject + (1. - a) * pikc(x, y, c)
pfm("pikfg.pfm", 64, 48, pikfg)
pfm("pikfg.alpha.pfm", 64, 48, lambda x, y, c: x / 63., 1)
pfm("pikc.pfm", 64, 48, pikc)
# pikchalf.pfm: the left half of pikc.pfm (a C smaller than Fg)
pfm("pikchalf.pfm", 32, 48, pikc)
def pikbg(x, y, c):
    return (0.6, 0.4, 0.2)[c] * (x + y) / 110.
pfm("pikbg.pfm", 64, 48, pikbg)
# pikbghalf.pfm and pikbgwide.pfm: the same background, 32 and 128 pixels wide (a Bg smaller and larger
# than Fg)
pfm("pikbghalf.pfm", 32, 48, pikbg)
pfm("pikbgwide.pfm", 128, 48, pikbg)
# dirblur2ho.pfm: a 128x96 PF, pseudo-random colours whose red is 0 on every other 4x4 square (a holdout
# for DirBlur2)
pfm("dirblur2ho.pfm", 128, 96,
    lambda x, y, c: 0. if c == 0 and (x // 4 + y // 4) % 2 else ((x * 7919 + y * 104729 + c * 4099) % 1009) / 1009.)
# dirblur2a.pfm, dirblur2a.alpha.pfm: 64x48 PF, a grey of 0.5 and an alpha ramp in x, (x + 0.5) / 64 (for
# DirBlur2's channels that are not blurred)
pfm("dirblur2a.pfm", 64, 48, lambda x, y, c: 0.5)
pfm("dirblur2a.alpha.pfm", 64, 48, lambda x, y, c: (x + 0.5) / 64., 1)
# dirblur2hw.pfm: 48x48 PF, red 1 for 5 <= x < 25 (held by a Holdout on R), green 0.5 for x >= 25, blue 0 (for
# DirBlur2's Holdout walk along a horizontal ray)
pfm("dirblur2hw.pfm", 48, 48, lambda x, y, c: (1. if 5 <= x < 25 else 0., 0.5 if x >= 25 else 0., 0.)[c])
# dirblur2q.pfm: 64x48 PF, red a one-pixel checker, green (x + 0.5) / 64, blue (y + 0.5) / 48 (for DirBlur2's Quality)
pfm("dirblur2q.pfm", 64, 48, lambda x, y, c: (float((x + y) % 2), (x + 0.5) / 64., (y + 0.5) / 48.)[c])
EOF2

# check REPORT DEPTH EXPECT [CLIP=CRC32...]: check the --report JSON file of a
# hostDemo run (format: openfx/HostSupport/examples/python/README.md). EXPECT
# is one or more expectations separated by "+"; changed:Clip needs the CRC32
# of the input Clip. Prints a short description of the output at t=0, then the
# reasons of the failure, if any (exit status 1).
check() {
    python3 -I - "$@" << 'EOF'
import array, json, sys
path, depth, expects = sys.argv[1:4]
def readpfm(path):
    # (width, height, number of channels, pixels) of a little-endian float PFM file (bottom row
    # first): a PF file (3 channels, RGB), or a Pf file (1 channel, e.g. the alpha that hostDemo
    # writes to OUT.alpha.pfm). Raises ValueError on any other header or a short file.
    with open(path, "rb") as f:
        h = f.read().split(b"\n", 3)
    if len(h) != 4 or h[0].strip() not in (b"PF", b"Pf"):
        raise ValueError("%s: not a PF or Pf file" % path)
    nc = 3 if h[0].strip() == b"PF" else 1
    w, hh = (int(v) for v in h[1].split())
    a = array.array("f")
    a.frombytes(h[3][:w * hh * nc * 4])
    if len(a) != w * hh * nc:
        raise ValueError("%s: %d values, expected %dx%dx%d" % (path, len(a), w, hh, nc))
    if sys.byteorder != "little":
        a.byteswap()
    return w, hh, nc, a
def outchannels(o):
    # the values of each output channel, from hostDemo's PFM files of the output o (OUT.pfm: R, G and B, or
    # the alpha of an Alpha image; OUT.alpha.pfm: the alpha of RGBA), in the order of the components
    chans = []
    for fn in o["files"]:
        w, h, nc, a = readpfm(fn)
        chans += [a[c::nc] for c in range(nc)]
    return chans
def infsigns(o, want, kind):
    # the channels whose expected max or mean (kind) is +-inf and whose report value is null: errors if its output
    # pixels don't give that infinity (max: the largest value; mean: an infinity of that sign, and none of the other)
    inf = float("inf")
    chans = None
    errs = []
    for c, w in enumerate(want):
        if abs(w) != inf:
            continue
        if chans is None:
            chans = outchannels(o)
        if c >= len(chans):
            errs.append("channel %d: no output values to check the sign of its %s" % (c, kind))
            continue
        vals = chans[c]
        if kind == "max":
            ok = max(vals) == w
            got = "max %s" % max(vals)
        else:
            ok = w in vals and -w not in vals
            got = "infinities %s" % (",".join(str(v) for v in (inf, -inf) if v in vals) or "none")
        if not ok:
            errs.append("channel %d: %s, expected %s %s" % (c, got, kind, w))
    return errs
refs = dict(a.split("=", 1) for a in sys.argv[4:])
with open(path) as f:
    r = json.load(f)
errors = []
if not r.get("ok") or r.get("exitStatus") != 0:
    errors.append("hostDemo failed (exit status %s)" % r.get("exitStatus"))
for m in r.get("messages") or []:
    if m.get("type") in ("OfxMessageError", "OfxMessageFatal"):
        errors.append("%s %s: %s" % (m.get("kind"), m.get("type"), m.get("text")))
renders = r.get("renders") or []
nframes = int(refs.get("frames", 2))
# hostDemo is built with the OFX_EXTENSIONS_* of the plugins (by -DOFX_BUILD_HOSTDEMO=ON,
# or above with openfx's defaults): it renders views 0 and 1 of each frame (the report has no
# view count; one view with --ofx14 and --ofx11, the given views with --views). The expectations
# are checked on view 0.
nviews = int(refs.get("views", 2))
views = [k.get("view") or 0 for k in renders]
if len(renders) != nframes * nviews or views != list(range(nviews)) * nframes:
    errors.append("%d renders (views %s), expected %d frames of %d views" % (len(renders), views, nframes, nviews))
out0 = None
for k in renders:
    o = k.get("output")
    if not (k.get("render") or {}).get("ok") or not o:
        errors.append("t=%s: render failed: %s" % (k.get("time"), k.get("render")))
        continue
    if o["depth"] != depth:
        errors.append("t=%s: output depth %s, expected %s" % (k.get("time"), o["depth"], depth))
    if o["nan"]:
        errors.append("t=%s: %d unwritten (NaN) pixels" % (k.get("time"), o["nan"]))
    if refs.get("gpu") == "1" and (not k["render"].get("openGL") or k["render"].get("cpuRetry")):
        # --gpu=opengl: rendered with OpenGL, without a CPU retry
        errors.append("t=%s: not rendered with OpenGL: %s" % (k.get("time"), k.get("render")))
    if k is renders[0]:
        out0 = o
renders = [k for k in renders if not k.get("view")]
desc = ""
if out0:
    scale = {"byte": 255., "short": 65535., "float": 1.}[out0["depth"]]
    # hostDemo's mean (also min and max) of a channel is null if it has no finite value
    # (an empty image, or all NaN), and JSON writes an infinite mean as null too
    mean = [None if v is None else v / scale for v in out0["mean"]]
    fmt = lambda f, v: "null" if v is None else f % v
    desc = "%s %s mean=%s" % (out0["depth"], out0["comps"], ",".join(fmt("%.3g", v) for v in mean))
    # the tolerance of mean=. 0.01 by default: byte and short inputs and outputs
    # are quantized
    tol = 0.01
    for expect in expects.split("+"):
        if expect.startswith("tol="):
            tol = float(expect[4:])
    for expect in expects.split("+"):
        if expect.startswith("range="):
            lo, hi = (float(v) for v in expect[6:].split(","))
            mins = [None if v is None else v / scale for v in out0["min"]]
            maxs = [None if v is None else v / scale for v in out0["max"]]
            if None in mins or None in maxs or min(mins) < lo - 1e-6 or max(maxs) > hi + 1e-6:
                errors.append("t=0: values in [%s, %s], expected within [%g, %g]" % (
                    ",".join(fmt("%.4g", v) for v in mins), ",".join(fmt("%.4g", v) for v in maxs), lo, hi))
            desc += " range=%s..%s" % (fmt("%.3g", min(mins) if None not in mins else None),
                                       fmt("%.3g", max(maxs) if None not in maxs else None))
        elif expect.startswith("maxsec="):
            if "elapsed" not in refs:
                errors.append("no elapsed time")
            elif int(refs["elapsed"]) > float(expect[7:]):
                errors.append("took %ss, more than %s s" % (refs["elapsed"], expect[7:]))
            desc += " %ss" % refs.get("elapsed")
        elif expect == "nonconst":
            if out0["min"] == out0["max"]:
                errors.append("t=0: constant output, expected an image")
        elif expect.startswith("tol="):
            pass
        elif expect.startswith("max="):
            want = [float(v) for v in expect[4:].split(",")]
            got = [None if v is None else v / scale for v in out0["max"]]
            # inf, -inf: an infinite maximum, which the report writes as null (a NaN pixel fails the render), and
            # whose sign is checked on the output image
            inf = float("inf")
            if len(want) != len(got) or any((a is None) != (abs(b) == inf) or (a is not None and abs(a - b) > tol)
                                            for a, b in zip(got, want)):
                errors.append("t=0: max %s, expected %s (tolerance %g)" % (",".join("%.7g" % v if v is not None else "null" for v in got), expect[4:], tol))
            else:
                # the sign of an infinite maximum, from the output image
                errors += ["t=0: " + e for e in infsigns(out0, want, "max")]
            desc += " max=%s" % ",".join("null" if v is None else "%.3g" % v for v in got)
        elif expect.startswith("mean="):
            want = [float(v) for v in expect[5:].split(",")]
            # inf, -inf: an infinite mean, which the report writes as null (a NaN pixel fails the render), and
            # whose sign is checked on the output image
            inf = float("inf")
            if any((v is None) != (abs(w) == inf) for v, w in zip(mean, want)):
                errors.append("t=0: no mean for channel(s) %s (null: no finite value, or an infinite mean), expected %s"
                              % (",".join(str(c) for c, v in enumerate(mean) if v is None), expect[5:]))
            elif len(want) != len(mean) or any(v is not None and abs(v - w) > tol for v, w in zip(mean, want)):
                errors.append("t=0: mean %s, expected %s (tolerance %g)" % (",".join(fmt("%.7g", v) for v in mean), expect[5:], tol))
            else:
                # the sign of an infinite mean, from the output image
                errors += ["t=0: " + e for e in infsigns(out0, want, "mean")]
        elif expect == "identity":
            ids = [(k.get("isIdentity") or {}).get("identity") for k in renders]
            if not all(ids):
                errors.append("not an identity at all times: %s" % ids)
        elif expect == "notidentity":
            ids = [(k.get("isIdentity") or {}).get("identity") for k in renders]
            if any(ids):
                errors.append("an identity at some time, though the render changes the input: %s" % ids)
        elif expect.startswith("comps="):
            if out0["comps"] != expect[6:]:
                errors.append("t=0: components %s, expected %s" % (out0["comps"], expect[6:]))
        elif expect.startswith("premult="):
            # the kOfxImageEffectPropPreMultiplication values (ofxImageEffect.h)
            want = {"Opaque": "OfxImageOpaque", "PreMultiplied": "OfxImageAlphaPremultiplied",
                    "UnPreMultiplied": "OfxImageAlphaUnPremultiplied"}[expect[8:]]
            got = (r.get("clipPreferences") or {}).get("outputPremultiplication")
            if got != want:
                errors.append("output premultiplication %s, expected %s" % (got, want))
        elif expect.startswith("timedomain="):
            td = r.get("timeDomain") or {}
            rng = td.get("range")
            if expect[11:] == "default":
                if rng is not None:
                    errors.append("time domain %s, expected the host default" % rng)
            else:
                want = [float(v) for v in expect[11:].split(",")]
                if rng is None or len(rng) != 2 or any(abs(a - b) > 1e-9 for a, b in zip(rng, want)):
                    errors.append("time domain %s (%s), expected %s" % (rng, td.get("status"), expect[11:]))
            desc += " timeDomain=%s" % (",".join("%g" % v for v in rng) if rng else "default")
        elif expect.startswith("bounds="):
            # the output bounds (pixels) at the first time: the render window clipped to the RoD
            want = [int(v) for v in expect[7:].split(",")]
            if list(out0["bounds"]) != want:
                errors.append("output bounds %s, expected %s" % (out0["bounds"], want))
            desc += " bounds=%s" % ",".join(str(v) for v in out0["bounds"])
        elif expect.startswith("range="):
            # every channel of the output at the first time is within [lo, hi]
            lo, hi = (float(v) for v in expect[6:].split(","))
            if min(out0["min"]) < lo or max(out0["max"]) > hi:
                errors.append("t=0: values from %s to %s, expected all in [%g, %g]" % (out0["min"], out0["max"], lo, hi))
            desc += " range=%.4g..%.4g" % (min(out0["min"]), max(out0["max"]))
        elif expect == "framesdiffer":
            crcs = [(k.get("output") or {}).get("crc32") for k in renders]
            if len(set(crcs)) != len(crcs):
                errors.append("the same image at different times: %s" % crcs)
        elif expect == "tile":
            # the tile (render window) must be the same region of the full render, on every channel:
            # hostDemo writes the RGB of RGB and RGBA outputs to a PF file and the alpha of RGBA
            # outputs to a Pf file (.alpha.pfm), and Alpha outputs to a Pf file (bottom row first)
            with open(refs["full"]) as f:
                full = json.load(f)["renders"][0]["output"]
            tb, fb = out0["bounds"], full["bounds"]
            if not out0["files"]:
                errors.append("the tile has no output file")
            elif len(out0["files"]) != len(full["files"]):
                errors.append("the tile has %d output files, the full render %d" % (len(out0["files"]), len(full["files"])))
            diff = set()
            for tfile, ffile in zip(out0["files"], full["files"]):
                try:
                    tw, _, nc, tile = readpfm(tfile)
                    fw, _, fnc, fpix = readpfm(ffile)
                except ValueError as e:
                    errors.append("tile: %s" % e)
                    continue
                if nc != fnc:
                    errors.append("%s has %d channels, %s %d" % (tfile, nc, ffile, fnc))
                    continue
                for y in range(tb[1], tb[3]):
                    for x in range(tb[0], tb[2]):
                        i = ((y - tb[1]) * tw + x - tb[0]) * nc
                        j = ((y - fb[1]) * fw + x - fb[0]) * nc
                        # the bytes: bit-identical pixels are equal, NaN included
                        if tile[i:i + nc].tobytes() != fpix[j:j + nc].tobytes():
                            diff.add((x, y))
            if diff:
                errors.append("%d pixels of the tile %s differ from the full render" % (len(diff), tb))
            desc += " tile=%s" % ",".join(str(v) for v in tb)
        elif expect.startswith("conv="):
            # conv=SRC,KERNEL (float RGB PFM files, bottom row first): the output (RGB) must be the
            # linear convolution of SRC (at 0,0, zero outside) by KERNEL (its RGB channels, each
            # normalized by its sum), with the kernel origin at pixel (kw//2, kh//2) of KERNEL
            # (filterCenter=2, the center of its RoD), on the rendered part of the RoD. Checked on
            # every 7th pixel and on the borders of the output, within 1e-4.
            sw, sh, snc, src = readpfm(expect[5:].split(",")[0])
            kw, kh, knc, ker = readpfm(expect[5:].split(",")[1])
            ow, oh, onc, out = readpfm(out0["files"][0])
            ob = out0["bounds"]
            cx, cy = kw // 2, kh // 2
            # the output RoD is the source RoD expanded by the kernel, but hostDemo may render
            # only a part of it (the project): the pixels outside SRC are checked if rendered
            want = [-cx, -cy, sw + kw - 1 - cx, sh + kh - 1 - cy]
            if (snc, knc, onc) != (3, 3, 3):
                errors.append("conv: the source, kernel and output must be RGB (PF files), not %d, %d and %d channels"
                              % (snc, knc, onc))
            elif not (want[0] <= ob[0] < ob[2] <= want[2] and want[1] <= ob[1] < ob[3] <= want[3]):
                errors.append("output bounds %s, not within %s" % (ob, want))
            else:
                ksum = [sum(ker[c::3]) for c in range(3)]
                xs = sorted(set(range(ob[0], ob[2], 7)) | {ob[0], ob[0] + 1, ob[2] - 2, ob[2] - 1})
                ys = sorted(set(range(ob[1], ob[3], 7)) | {ob[1], ob[1] + 1, ob[3] - 2, ob[3] - 1})
                pts = {(x, y) for x in xs for y in ys}
                pts |= {(x, y) for x in range(ob[0], ob[2]) for y in (ob[1], ob[3] - 1)}
                pts |= {(x, y) for y in range(ob[1], ob[3]) for x in (ob[0], ob[2] - 1)}
                maxerr, worst = 0., None
                for x, y in pts:
                    for c in range(3):
                        v = 0.
                        for j in range(kh):
                            sy = y + cy - j
                            if 0 <= sy < sh:
                                for i in range(kw):
                                    sx = x + cx - i
                                    if 0 <= sx < sw:
                                        v += ker[(j * kw + i) * 3 + c] * src[(sy * sw + sx) * 3 + c]
                        v /= ksum[c]
                        err = abs(out[((y - ob[1]) * ow + x - ob[0]) * 3 + c] - v)
                        if err > maxerr:
                            maxerr, worst = err, (x, y, c, v)
                if maxerr > 1e-4:
                    errors.append("not the linear convolution: error %.3g at (x,y,c)=%s (expected %.6g)" %
                                  (maxerr, worst[:3], worst[3]))
                desc += " conv: max error %.2g on %d pixels" % (maxerr, len(pts))
        elif expect.startswith(("value:", "keys:", "keyrange:")):
            # the parameters after the run (analysis results): value:NAME=v,... (the
            # value at t=0; with keys, also the one of the t=0 render), keys:NAME=N (the
            # number of keys), keyrange:NAME=first,last (the first and last key times)
            kind, rest = expect.split(":", 1)
            pname, want = rest.split("=", 1)
            p = (r.get("params") or {}).get(pname)
            if p is None:
                errors.append("no parameter " + pname)
                continue
            keys = p.get("keys") or []
            if kind == "value":
                want = [float(v) for v in want.split(",")]
                def close(got):
                    # got: a number, a list, or None (no value, or NaN)
                    got = got if isinstance(got, list) else [got]
                    return (len(got) == len(want) and
                            all(a is not None and abs(a - b) <= 1e-4 * max(1., abs(b)) for a, b in zip(got, want)))
                if not close(p.get("value")):
                    errors.append("%s = %s, expected %s" % (pname, p.get("value"), rest.split("=", 1)[1]))
                k0 = [k for k in renders if k.get("time") == 0]
                if keys and k0 and not close((k0[0].get("params") or {}).get(pname)):
                    errors.append("t=0 render: %s = %s, expected %s" % (pname, (k0[0].get("params") or {}).get(pname),
                                                                       rest.split("=", 1)[1]))
                desc += " %s=%s" % (pname, ",".join("%.6g" % v for v in want))
            elif kind == "keys":
                if len(keys) != int(want):
                    errors.append("%s: %d keys, expected %s" % (pname, len(keys), want))
                desc += " %s:%dkeys" % (pname, len(keys))
            else:
                first, last = (float(v) for v in want.split(","))
                if not keys or keys[0][0] != first or keys[-1][0] != last:
                    errors.append("%s: keys at %s, expected %s..%s" % (pname, [k[0] for k in keys], first, last))
                desc += " %s:keys%s" % (pname, "%g..%g" % (keys[0][0], keys[-1][0]) if keys else "=none")
        elif expect.startswith("multipar="):
            # kOfxImageEffectPropSupportsMultipleClipPARs of the plug-in in its context (--describe)
            if refs.get("multipar") != expect[9:]:
                errors.append("supportsMultipleClipPARs %s, expected %s" % (refs.get("multipar"), expect[9:]))
        elif expect.startswith("clipprefs="):
            # kOfxImageEffectPropClipPreferencesSlaveParam of the plug-in in its context (--describe)
            if expect[10:] not in refs.get("clipprefs", "").split(","):
                errors.append("%s does not trigger the clip preferences action (%s)" % (expect[10:], refs.get("clipprefs")))
        elif expect.startswith("min="):
            # kOfxParamPropMin of a parameter in the plug-in's context (--describe)
            pname, want = expect[4:].split(":", 1)
            mins = dict(m.split(":", 1) for m in refs.get("mins", "").split(",") if ":" in m)
            if pname not in mins or abs(float(mins[pname]) - float(want)) > 1e-9 * max(1., abs(float(want))):
                errors.append("%s minimum %s, expected %s" % (pname, mins.get(pname), want))
        elif expect.startswith("display="):
            # kOfxParamPropDisplayMin and kOfxParamPropDisplayMax of a parameter in the plug-in's context
            # (--describe)
            pname, want = expect[8:].split(":", 1)
            displays = dict(m.split(":", 1) for m in refs.get("displays", "").split(";") if ":" in m)
            got = displays.get(pname)
            if got is None or any(abs(float(a) - float(b)) > 1e-9 * max(1., abs(float(b)))
                                  for a, b in zip(got.split(","), want.split(","))):
                errors.append("%s display range %s, expected %s" % (pname, got, want))
        elif expect.startswith("changed:"):
            clip = expect[8:]
            if not refs.get(clip):
                errors.append("no CRC32 for the input " + clip)
            elif out0["crc32"] == refs[clip]:
                errors.append("t=0: the output is the %s input (CRC32 %s)" % (clip, refs[clip]))
        else:
            errors.append("unknown expectation " + expect)
elif not errors:
    errors.append("no output at t=0")
print(desc)
for e in errors:
    print("  " + e)
sys.exit(1 if errors else 0)
EOF
}

# crc32 REPORT: the CRC32 of the output at t=0 in the --report JSON file
crc32() {
    python3 -I -c 'import json, sys
r = json.load(open(sys.argv[1]))
print([k for k in r["renders"] if k["time"] == 0 and not k.get("view")][0]["output"]["crc32"])' "$1" |
        tr -d '\r' # Windows: the CRLF of python's print
}

# hostdemo LOG ARGS...: run hostDemo with its output in LOG. The subshell
# keeps the shell's message about a crash (e.g. "Segmentation fault") in LOG.
# A render that takes more than RENDERTEST_TIMEOUT seconds (default 300) is killed
# (run_with_timeout; on Windows, with taskkill), so that a hang fails instead of blocking the
# test. On Windows, without MSYS2's argument conversion (as smoketest.sh): the arguments are
# relative paths or parameter values, such as the CImgExpression expressions, with "/" and ";".
RENDERTEST_TIMEOUT=${RENDERTEST_TIMEOUT:-300}
case "${RENDERTEST_GPU:-}" in
    ''|require) ;;
    *) echo "rendertest: RENDERTEST_GPU=$RENDERTEST_GPU: the only value is require"; exit 1 ;;
esac
hostdemo() {
    local log=$1 status=0
    shift
    ( [ $windows = 0 ] || export MSYS2_ARG_CONV_EXCL='*'
      run_with_timeout "$RENDERTEST_TIMEOUT" "$HOSTDEMO" --no-std-paths --no-cache --quiet "$@" ) \
        > "$log" 2>&1 || status=$?
    [ "$status" != 142 ] || echo "timeout: killed after ${RENDERTEST_TIMEOUT}s" >> "$log"
    return "$status"
}

# Does hostDemo have the generator context (-c generator, openfx#484)? Its usage says so. Without
# it, the renders in the generator context are skipped.
gen_ok=0
# (to a file, not to a pipe: a hostDemo that survives its kill would keep a pipe open, see lib.sh's
# run_with_watchdog)
( run_with_timeout "$RENDERTEST_TIMEOUT" "$HOSTDEMO" -h ) > usage.log 2>&1 || true
if grep -q 'filter|general|generator' usage.log; then
    gen_ok=1
else
    echo "note: hostDemo has no -c generator: the renders in the generator context are skipped"
fi

# Does hostDemo pass the edge handling of a folded transform to the plug-ins (--transform-edges=N,
# openfx#509)? Its usage says so. Without it, the renders with --transform-edges are skipped.
te_ok=0
if grep -q -- '--transform-edges' usage.log; then
    te_ok=1
else
    echo "note: hostDemo has no --transform-edges: the renders with folded edge handling are skipped"
fi

# Does hostDemo render with OpenGL here (--gpu=opengl: openfx#367, built with
# OFX_HOSTSUPPORT_OPENGL, with an OpenGL context)? An older hostDemo rejects the option, one built
# without it says so, one without a context warns: all name the option. A capable one only says
# that the dummy plugin is not found (lib.sh's gpu_probe_ok). Without it, the renders with
# --gpu=opengl are skipped.
gpu_ok=0
( OFX_PLUGIN_PATH=$work/none; export OFX_PLUGIN_PATH; hostdemo gpuprobe.log --gpu=opengl -p rendertest.probe ) || true
if gpu_probe_ok gpuprobe.log; then
    gpu_ok=1
    echo "hostDemo renders with OpenGL (--gpu=opengl)"
    ( run_with_timeout "$RENDERTEST_TIMEOUT" "$HOSTDEMO" --gpu-renderers ) > renderers.log 2> /dev/null || true
    sed 's/^/  /' renderers.log
else
    echo "note: hostDemo does not render with OpenGL here (--gpu=opengl): its renders are skipped"
    gpu_probe_why gpuprobe.log | sed 's/^/  | /'
    if [ "${RENDERTEST_GPU:-}" = require ]; then
        echo "rendertest: RENDERTEST_GPU=require, but hostDemo does not render with OpenGL here"
        exit 1
    fi
fi

# The renders, one per line: "label|plugin id|context|depths|expected output|
# known bug|hostDemo arguments" (no quotes in the arguments: they are split
# into words). depths: * for byte, short and float. The plugins all support
# the three depths, except the CImg plugins (float only: the other depths are
# mapped to float, which the float render already tests).
# Generators are rendered in the general context with their optional Source
# clip disconnected, and a few in the generator context too (hostDemo -c
# generator, openfx#484: skipped with an older hostDemo), where the RoD
# defaults to the project extent. Optional Mask clips are disconnected, except
# where a mask is tested.
# Parameters are set in canonical coordinates (the normalized coordinate
# system only applies to their defaults).
# Filters that could pass by copying an input are checked with changed:Clip
# (or with mean=).
# A known bug is "description~message": the render is expected to fail with
# the extended regular expression "message" in its log or in the check
# result. It is then reported as XFAIL and does not fail the test. If it
# fails otherwise, it is a FAIL; if it passes (XPASS), the test fails too, so
# that the entry is updated when the bug is fixed. A "debug:" known bug (a
# failed assertion) is only expected in debug builds. An "error:" entry is not
# a bug but an expected error (e.g. parameters that the plug-in refuses): it is
# checked in the same way, and its render passes ("ok", an expected error).
# ContactSheet (filter context): hostDemo connects every clip that has no -i, so the inputs
# after the last one of a test are disconnected with -i N=none (Center Rows depends on the last
# connected input). The clips of inputs 10 to 15 are named 10 to 15; in ContactSheet 1, they are
# named 01, 11, 21, 31, 41 and 51 (it wrote the digits in reverse order, #401).
cs_none10="10 11 12 13 14 15"
cs_none1=$(for i in $(seq 1 9) $cs_none10; do printf -- ' -i %s=none' "$i"; done)
cs1_none1=$(for i in $(seq 1 9) 01 11 21 31 41 51; do printf -- ' -i %s=none' "$i"; done)
cs_none2=$(for i in $(seq 2 9) $cs_none10; do printf -- ' -i %s=none' "$i"; done)
cs_none3=$(for i in $(seq 3 9) $cs_none10; do printf -- ' -i %s=none' "$i"; done)
# input 10 only (with Source), in ContactSheet 2 and 1
cs_only10=$(for i in $(seq 1 9) 11 12 13 14 15; do printf -- ' -i %s=none' "$i"; done)
cs1_only10=$(for i in $(seq 1 9) 11 21 31 41 51; do printf -- ' -i %s=none' "$i"; done)
tests=(
    # generators. The byte and short outputs of Constant are sRGB and Rec.709:
    # 1 and 0 are the same in all three.
    "Constant|net.sf.openfx.ConstantPlugin|general|*|mean=1,0,1,0.5||-i Source=none color=1,0,1,0.5"
    "Constant float|net.sf.openfx.ConstantPlugin|general|float|mean=0.25,0.5,0.75,1||-i Source=none color=0.25,0.5,0.75,1"
    # Output Components Alpha: the colour's alpha only
    "Constant Alpha|net.sf.openfx.ConstantPlugin|general|*|comps=Alpha+mean=0.5||-i Source=none color=1,0,1,0.5 outputComponents=Alpha"
    # a tile of an Alpha output (one-channel files: the tile check, #503)
    "Constant Alpha tile|net.sf.openfx.ConstantPlugin|general|*|comps=Alpha+mean=0.5+tile||-i Source=none color=1,0,1,0.5 outputComponents=Alpha --frames 0 --window 100,100,300,250"
    # RGB output, on a host that supports it (hostDemo --components: the default is RGBA and Alpha)
    "Constant RGB|net.sf.openfx.ConstantPlugin|general|*|comps=RGB+mean=1,0,1||--components rgba,rgb,alpha -i Source=none color=1,0,1,0.5 outputComponents=RGB"
    "CheckerBoard RGB|net.sf.openfx.CheckerBoardPlugin|general|*|comps=RGB+nonconst||--components rgba,rgb,alpha -i Source=none outputComponents=RGB"
    "CheckerBoard|net.sf.openfx.CheckerBoardPlugin|general|*|nonconst||-i Source=none"
    "ColorBars|net.sf.openfx.ColorBars|general|*|nonconst||-i Source=none"
    # Constant 1.1, Infinite (#284): an infinite RoD, so a window out of the format (as in
    # "AdjustRoD out of Source") is filled too; without Infinite it is out of the RoD
    "Constant infinite|net.sf.openfx.ConstantPlugin|general|*|mean=1,0,1,0.5||-i Source=none color=1,0,1,0.5 infinite=1 --frames 0 --window -90,-90,-10,-10"
    # CheckerBoard 2, Grid Origin Bottom Left (#285): the bottom-left 32x32 pixels are in box (0,0),
    # Color 0 (with Center, boxes of 60x64 pixels from (360,288), they are in box (-6,-5): Color 3)
    "CheckerBoard grid origin bottom left|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 0,0,32,32"
    # at render scale 0.5 (boxes of 30x32 pixels): the bottom-left 16x16 pixels are Color 0
    "CheckerBoard grid origin bottom left scale 0.5|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --scale 0.5 --frames 0 --window 0,0,16,16"
    # Extent Default with Source connected: the RoD is Source's (canonical 100,100,400,300), so box
    # (0,0) starts at pixel (93.75,100); anchored to the project corner, this window would span
    # four boxes, from (1,1) to (2,2)
    # Center with Source connected, as in 1.0: the grid is still centred on the project (360,288):
    # this window is box (-4,-2), Color 0 (centred on the Source RoD, it would be Color 3)
    "CheckerBoard grid origin center, Source RoD|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=rod:100,100,400,300 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 124,164,156,196"
    "CheckerBoard grid origin bottom left, Source RoD|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=rod:100,100,400,300 gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 96,102,128,134"
    # ColorBars 2, PAL (#286): the seven bars at intensity 0.5 fill the image, 103 or 102 pixels wide
    # (hostDemo has no RGB output, so it is RGBA, with alpha 0): each of R, G, B is 0.5 in four bars
    # (412 or 411 pixels of 720)
    "ColorBars PAL|net.sf.openfx.ColorBars|general|float|comps=RGBA+mean=0.286,0.286,0.285,0||-i Source=none PAL=1"
    # the obsolete version 1 (Natron 2.5.0)
    "CheckerBoard 1|net.sf.openfx.CheckerBoardPlugin|general|*|nonconst||-m 1 -i Source=none"
    "ColorBars 1|net.sf.openfx.ColorBars|general|*|nonconst+comps=RGBA||-m 1 -i Source=none"
    # windows that tell the versions apart (#285, #286). CheckerBoard 2 rounds the box size to whole
    # pixels at full size: 50/(768/720) = 46.875 pixels (version 1) or 47 (version 2), so pixel x=31
    # is 7.02 boxes left of the centre (360) in version 1 (box -8: Color 0) and 7 in version 2 (box
    # -7: Color 1)
    "CheckerBoard 1 box 50, not rounded|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-m 1 -i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --frames 0 --window 31,300,32,301"
    "CheckerBoard box 50, rounded|net.sf.openfx.CheckerBoardPlugin|general|*|mean=0,1,0,1||-i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --frames 0 --window 31,300,32,301"
    # at render scale 0.5, the rounded boxes are 23.5 pixels wide (47 at full size, so the grid does
    # not drift): pixel x=39 is 6 boxes left of the centre (180), box -6, Color 0 (23.4375 without
    # rounding would give box -7)
    "CheckerBoard box 50, rounded, scale 0.5|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --scale 0.5 --frames 0 --window 39,150,40,151"
    # Bottom Left with box 10: boxes of 9 (rounded) x 10 pixels from the corner, each window is one box
    "CheckerBoard bottom left box 10, box (0,0)|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 boxSize=10,10 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 0,0,9,10"
    "CheckerBoard bottom left box 10, box (1,0)|net.sf.openfx.CheckerBoardPlugin|general|*|mean=0,1,0,1||-i Source=none gridOrigin=1 boxSize=10,10 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 9,0,18,10"
    # the center line: 3 pixels wide by default in version 2 (x 359..361), 1 in version 1 (x 360);
    # next to it, the default boxes (gray 0.5 in version 2 at x=362, 0.1 in version 1 at x=359)
    "CheckerBoard centre line|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,1,0,1||-i Source=none --frames 0 --window 359,10,362,11"
    "CheckerBoard next to the centre line|net.sf.openfx.CheckerBoardPlugin|general|float|mean=0.5,0.5,0.5,1||-i Source=none --frames 0 --window 362,10,363,11"
    "CheckerBoard 1 centre line|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,1,0,1||-m 1 -i Source=none --frames 0 --window 360,10,361,11"
    "CheckerBoard 1 next to the centre line|net.sf.openfx.CheckerBoardPlugin|general|float|mean=0.1,0.1,0.1,1||-m 1 -i Source=none --frames 0 --window 359,10,360,11"
    # ColorBars 1: the 40 IRE panel (top left), opaque, in video range (0.0625 + 0.85546875 * 0.4)
    "ColorBars 1 40 IRE|net.sf.openfx.ColorBars|general|float|comps=RGBA+mean=0.405,0.405,0.405,1||-m 1 -i Source=none --frames 0 --window 10,400,30,420"
    # ColorBars 2 defaults: the -I patch and the white patch at the bottom (linear, alpha 0)
    "ColorBars -I|net.sf.openfx.ColorBars|general|float|tol=1e-4+mean=0,0.0048,0.048,0||-i Source=none --frames 0 --window 0,0,20,20"
    "ColorBars white|net.sf.openfx.ColorBars|general|float|tol=1e-4+mean=0.9911,0.9911,0.9911,0||-i Source=none --frames 0 --window 140,0,160,20"
    "ColorWheel|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none"
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "ColorWheel extent size, bounds|net.sf.openfx.ColorWheel|general|*|bounds=100,100,600,476||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 0,0,720,576"
    "ColorWheel extent size, inside|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 250,190,450,390"
    "Rand|net.sf.openfx.Noise|general|*|nonconst||-i Source=none"
    "Rectangle|net.sf.openfx.Rectangle|general|*|nonconst||-i Source=none -i Mask=none bottomLeft=100,100 size=300,200"
    "Radial|net.sf.openfx.Radial|general|*|nonconst||-i Source=none -i Mask=none"
    "Ramp|net.sf.openfx.Ramp|general|*|nonconst||-i Source=none -i Mask=none"
    "DiscBlades|net.sf.openfx.DiscBlades|general|*|nonconst||-i Source=none"
    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Constant generator|net.sf.openfx.ConstantPlugin|generator|*|mean=1,0,1,0.5+bounds=0,0,720,576||-i Source=none color=1,0,1,0.5"
    "CheckerBoard generator|net.sf.openfx.CheckerBoardPlugin|generator|*|nonconst+bounds=0,0,720,576||-i Source=none"
    "ColorBars generator|net.sf.openfx.ColorBars|generator|*|nonconst+bounds=0,0,720,576||-i Source=none"
    "ColorWheel generator|net.sf.openfx.ColorWheel|generator|*|nonconst||-i Source=none"
    "Rand generator|net.sf.openfx.Noise|generator|*|nonconst||-i Source=none"
    "Rectangle generator|net.sf.openfx.Rectangle|generator|*|nonconst||-i Source=none -i Mask=none bottomLeft=100,100 size=300,200"
    "Radial generator|net.sf.openfx.Radial|generator|*|nonconst||-i Source=none -i Mask=none"
    "Ramp generator|net.sf.openfx.Ramp|generator|*|nonconst||-i Source=none -i Mask=none"
    "DiscBlades generator|net.sf.openfx.DiscBlades|generator|*|nonconst||-i Source=none"
    # Plasma has no Source in the generator context (CImgFilter), and its Offset defaults to 0.5
    # there: the plasma is around grey, not added to an input
    "Plasma generator|net.sf.cimg.CImgPlasma|generator|float|nonconst+bounds=0,0,720,576||"
    # filters. Invert also inverts alpha by default.
    "Invert solid|net.sf.openfx.Invert|filter|*|mean=0.75,0.5,0,0||-i Source=solid:0.25,0.5,1,1 -i Mask=none"
    "Invert checker|net.sf.openfx.Invert|filter|*|nonconst+changed:Source||-i Source=checker:16 -i Mask=none"
    # Clamp (issue #294, off by default) clamps the inverted channels to [0,1]: superwhite and
    # superblack give 0 and 1 (also on byte and short inputs, where the solid is clamped)
    "Invert out of range|net.sf.openfx.Invert|filter|float|mean=-0.5,1.5,0.75,0||-i Source=solid:1.5,-0.5,0.25,1 -i Mask=none"
    "Invert clamp|net.sf.openfx.Invert|filter|*|mean=0,1,0.75,0||-i Source=solid:1.5,-0.5,0.25,1 -i Mask=none clamp=1"
    # (that case also passes without Clamp on byte and short, where the solid is clamped.) With
    # Premultiplied, a colour above alpha unpremultiplies above 1, also on byte and short: R 0.75
    # at alpha 0.5 is 1.5, inverted -0.5, clamped 0, premultiplied 0, mixed 0.5 with the source:
    # 0.375 (0.25 without Clamp). G (1, inverted 0) and B (0.5, inverted 0.5): 0.25
    "Invert clamp premult|net.sf.openfx.Invert|filter|*|mean=0.375,0.25,0.25,0.5||-i Source=solid:0.75,0.5,0.25,0.5 -i Mask=none premult=1 NatronOfxParamProcessA=0 mix=0.5 clamp=1"
    "Grade solid|net.sf.openfx.GradePlugin|filter|*|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none multiply=2,2,2,2"
    "Grade ramp masked|net.sf.openfx.GradePlugin|filter|*|nonconst+changed:Source||-i Source=ramp -i Mask=checker:32 gamma=2,2,2,2"
    "Merge over solid|net.sf.openfx.MergePlugin|filter|*|mean=0.5,0,0.5,1||-i A=solid:0.5,0,0,0.5 -i Source=solid:0,0,1,1 -i Mask=none"
    "Merge over checker|net.sf.openfx.MergePlugin|filter|*|nonconst+changed:A+changed:Source||-i A=checker:16 -i Source=ramp -i Mask=none"
    # Keyer (version 2), luminance key with the defaults (A, B, C, D = 0, 1, 1, 1): alpha is the
    # foreground key 0.625 (Intermediate output: the color is the source; no byte depth). Invert
    # (issue #280) inverts the key, before the Inside Mask (alpha >= 0.5 here) is applied, and is
    # ignored in None mode (no keying: alpha 0)
    "Keyer|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.625||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none"
    "Keyer invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.375||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none invert=1"
    "Keyer invert inside mask|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.5||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none invert=1"
    "Keyer invert None mode|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none mode=3 invert=1"
    # Saturation (max - min) / max = 0.75, Min 0.2 and Max 0.8 of (0.2, 0.4, 0.8), version 2 only
    "Keyer saturation|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.4,0.8,0.75||-i Source=solid:0.2,0.4,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=4"
    "Keyer min|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.4,0.8,0.2||-i Source=solid:0.2,0.4,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=5"
    # Color mode, key color pure red (foreground key l = 1), set without resetting A, B, C, D: the key
    # color is transparent (alpha 0) and the alpha ramps down from 1 at 0 to 0 at l (0.5 at 0.5 gray)
    "Keyer key color red|net.sf.openfx.KeyerPlugin|general|short float|mean=1,0,0,0||-i Source=solid:1,0,0,1 -i Bg=none -i InM=none -i OutM=none mode=1 keyColor=1,0,0"
    "Keyer key color red gray|net.sf.openfx.KeyerPlugin|general|short float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Bg=none -i InM=none -i OutM=none mode=1 keyColor=1,0,0"
    "Keyer max|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.4,0.8,0.8||-i Source=solid:0.2,0.4,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=6"
    # Green Screen: 1 - (G - max(R, B)) = 0.3 for (0.1, 0.8, 0.1), version 2 only
    "Keyer green screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.8,0.1,0.3||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=8"
    # Red Screen and Blue Screen: 1 - (0.8 - 0.2) = 0.4 (a swapped channel would give 1)
    "Keyer red screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.8,0.1,0.2,0.4||-i Source=solid:0.8,0.1,0.2,1 -i Bg=none -i InM=none -i OutM=none mode=7"
    "Keyer blue screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.1,0.8,0.4||-i Source=solid:0.2,0.1,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=9"
    # Picking the key color (-s: a user edit). Green Screen, key (0.1, 0.8, 0.1): A = 0.3, B = C = D = 1,
    # so a grey (key 1) is opaque. Luminance, key grey 0.5: A = -1, B = C = 0, D = 0.5, so black is opaque
    "Keyer green screen key color, grey|net.sf.openfx.KeyerPlugin|general|short float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Bg=none -i InM=none -i OutM=none mode=8 -s keyColor=0.1,0.8,0.1"
    "Keyer key color grey, black|net.sf.openfx.KeyerPlugin|general|short float|mean=0,0,0,1||-i Source=solid:0,0,0,1 -i Bg=none -i InM=none -i OutM=none -s keyColor=0.5,0.5,0.5"
    # A = B = C = 0, D = 0.5: at or below A, the key is 0, also if B <= 0 (black is transparent)
    "Keyer at A|net.sf.openfx.KeyerPlugin|general|short float|mean=0,0,0,0||-i Source=solid:0,0,0,1 -i Bg=none -i InM=none -i OutM=none softnessLower=0 center=0 softnessUpper=0.5"
    # Combine with the Source alpha 0.5: Intersect 0.625 * 0.5, Union 0.625 + 0.5 - 0.625 * 0.5;
    # in version 1, Intersect gives 0.75 * 0.5
    "Keyer combine intersect|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.3125||-i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=1"
    "Keyer combine union|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.8125||-i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=2"
    "Keyer 1 combine intersect|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.375||-m 1 -i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=1"
    # version 1 (deprecated) keeps its polarity and defaults (A = 0.5, B = C = 1): the background
    # key 0.25, alpha 0.75; inverted, 0.25
    "Keyer 1|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.75||-m 1 -i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none"
    "Keyer 1 invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.25||-m 1 -i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none invert=1"
    # Screen mode, despill 1, Unpremultiplied output: Invert inverts alpha but not the despill
    # amount, which uses the key without Invert (the colour is the same)
    "Keyer screen despill|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.141,0.1,0.341||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=2 keyColor=0,1,0 despill=1 show=2"
    "Keyer screen despill invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.141,0.1,0.659||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=2 keyColor=0,1,0 despill=1 show=2 invert=1"
    # Premult and Unpremult (R, G and B by A by default); Invert uses 1 - A (issue #295)
    "Premult|net.sf.openfx.Premult|filter|*|mean=0.0625,0.125,0.1875,0.25||-i Source=solid:0.25,0.5,0.75,0.25"
    "Premult invert|net.sf.openfx.Premult|filter|*|mean=0.1875,0.375,0.5625,0.25||-i Source=solid:0.25,0.5,0.75,0.25 invert=1"
    "Unpremult|net.sf.openfx.Unpremult|filter|*|mean=0.25,0.5,0.75,0.25||-i Source=solid:0.0625,0.125,0.1875,0.25"
    "Unpremult invert|net.sf.openfx.Unpremult|filter|*|mean=0.25,0.5,0.75,0.75||-i Source=solid:0.0625,0.125,0.1875,0.75 invert=1"
    # Invert swaps the constant channels (premultChannel 4: 0, 5: 1): Unpremult by 1 - 0 is an identity
    # (Premult is not: the hostDemo input is not PreMultiplied, and Premult changes that state)
    "Premult invert 0|net.sf.openfx.Premult|filter|*|mean=0.25,0.5,0.75,0.25||-i Source=solid:0.25,0.5,0.75,0.25 premultChannel=4 invert=1"
    "Premult invert 1|net.sf.openfx.Premult|filter|*|mean=0,0,0,0.25||-i Source=solid:0.25,0.5,0.75,0.25 premultChannel=5 invert=1"
    "Unpremult invert 0|net.sf.openfx.Unpremult|filter|*|identity+mean=0.25,0.5,0.75,0.25||-i Source=solid:0.25,0.5,0.75,0.25 premultChannel=4 invert=1"
    # Clamp Alpha (issue #295) clamps alpha to [0, 1] before multiplying: 2 gives 1 and -0.5 gives 0;
    # with Invert, 1 - 2 = -1 is clamped to 0. It is on by default in Premult 3 (the highest
    # version, which hostDemo picks); Premult 2 (-m 2, obsolete) and Clamp Alpha off multiply
    # by the raw alpha (alpha 2 doubles the colour).
    "Premult alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.25,0.5,0.75,2||-i Source=solid:0.25,0.5,0.75,2"
    "Premult 2 alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.5,1,1.5,2||-m 2 -i Source=solid:0.25,0.5,0.75,2"
    "Premult no clamp alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.5,1,1.5,2||-i Source=solid:0.25,0.5,0.75,2 clampAlpha=0"
    "Premult clamp alpha above 1|net.sf.openfx.Premult|filter|float|mean=0.25,0.5,0.75,2||-i Source=solid:0.25,0.5,0.75,2 clampAlpha=1"
    "Premult clamp alpha below 0|net.sf.openfx.Premult|filter|float|mean=0,0,0,-0.5||-i Source=solid:0.25,0.5,0.75,-0.5 clampAlpha=1"
    "Premult clamp alpha invert|net.sf.openfx.Premult|filter|float|mean=0,0,0,2||-i Source=solid:0.25,0.5,0.75,2 invert=1 clampAlpha=1"
    # Source and Output are RGBA only (issue #474): the host converts RGB and Alpha inputs to RGBA,
    # and Premult and Unpremult set Output to RGBA only in the general context. hostDemo, as Natron,
    # gives an RGB input an alpha of 1 (Opaque: passed through) and puts an Alpha input in all four
    # channels, so R, G and B are multiplied (Premult: alpha squared) or divided (Unpremult: 1) by it.
    "Premult RGB|net.sf.openfx.Premult|filter|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Premult RGB general|net.sf.openfx.Premult|general|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Premult Alpha|net.sf.openfx.Premult|filter|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
    "Premult Alpha general|net.sf.openfx.Premult|general|*|comps=RGBA+premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
    "Unpremult RGB|net.sf.openfx.Unpremult|filter|*|comps=RGBA+premult=UnPreMultiplied+mean=0.25,0.5,0.75,1||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.25#rgb"
    "Unpremult Alpha|net.sf.openfx.Unpremult|filter|*|comps=RGBA+premult=UnPreMultiplied+mean=1,1,1,0.5||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,0.5#alpha"
    "CImgBlur|net.sf.cimg.CImgBlur|filter|float|nonconst+changed:Source||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0"
    "CImgBlur expandRoD|net.sf.cimg.CImgBlur|filter|float|nonconst+changed:Source||-i Source=checker:8 -i Mask=none size=5,5"
    "Transform|net.sf.openfx.TransformPlugin|filter|*|nonconst+changed:Source||-i Source=checker:32 rotate=30 scale=0.8,0.8"
    "Crop|net.sf.openfx.CropPlugin|filter|*|nonconst+changed:Source||-i Source=ramp bottomLeft=100,100 size=400,300"
    # render windows out of the Source RoD, where the host has no Source image to give
    # (fetchImage returns NULL, issue #192): black, or the edge pixels with Nearest borders.
    # These windows are out of the project, which the full render (tile) is clipped to.
    "AdjustRoD out of Source|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0,0,0,0||-i Source=checker:16 addPixels=100,100 boundary=0 --frames 0 --window 100,590,300,670"
    "AdjustRoD Nearest out|net.sf.openfx.AdjustRoDPlugin|filter|*|nonconst+mean=0.52,0.52,0.52,0.52||-i Source=checker:16 addPixels=100,100 boundary=1 --frames 0 --window 100,590,300,670"
    "AdjustRoD Nearest corner|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=1,1,1,1||-i Source=checker:16 addPixels=100,100 boundary=1 --frames 0 --window 730,590,810,670"
    # Crop with the Format extent (640x480, PAR 1) and Reformat on a host without multiple clip PARs
    # (#435): Crop doesn't set the output PAR, and the format keeps its canonical size, 600x480 pixels
    # of the PAR of Source (768/720)
    "Crop format, single clip PAR|net.sf.openfx.CropPlugin|filter|*|multipar=false+bounds=0,0,600,480+mean=1,1,1,1||-i Source=solid:1,1,1,1 extent=0 reformat=1 blackOutside=0 --frames 0"
    # a Format with PAR 2: 1280 canonical, 1200 pixels. The softness at x = 0 was computed with PAR 2:
    # 0.163 (a pixel is the PAR wide in canonical x; 0.114 with 768/720)
    "Crop format PAR 2 softness, single clip PAR|net.sf.openfx.CropPlugin|filter|float|mean=0.1143,0.1143,0.1143,0.1143||-i Source=solid:1,1,1,1 extent=0 NatronParamFormatPar=2 reformat=1 softness=4 --frames 0 --window 0,100,1,101"
    "Crop out of Source|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-i Source=ramp bottomLeft=-100,-100 size=920,776 --frames 0 --window -90,-90,-10,-10"
    # AdjustRoD with negative amounts shrinks the RoD (#299): -100 canonical is 93.75 pixels in x, truncated to
    # 93 in version 2 (version 1: the RoD starts at 93.75, pixel 93 enclosing), and the window 0-100 of the ramp ((x + 0.5) / 720) renders the pixels 93
    # to 99, whose mean is 96.5 / 720 = 0.134 (pixels 0 to 99 without shrinking: 0.069)
    "AdjustRoD shrink|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0.134,0.134,0.134,0.134||-i Source=ramp addPixels=-100,-100 boundary=0 --frames 0 --window 0,288,100,289"
    # mixed signs, shrunk in x and enlarged by 100 in y: in the added rows (out of the Source), Nearest repeats
    # the edge row of the shrunk image (the same mean), Black is transparent black
    "AdjustRoD shrink Nearest added rows|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0.134,0.134,0.134,0.134||-i Source=ramp addPixels=-100,100 boundary=1 --frames 0 --window 0,-50,100,-49"
    "AdjustRoD shrink Black added rows|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0,0,0,0||-i Source=ramp addPixels=-100,100 boundary=0 --frames 0 --window 0,-50,100,-49"
    # version 2 truncates -16 / PAR = -16 * 720 / 768 = -15 (exact in double) to 15 whole pixels, version 1 shrinks
    # by 16 canonical, 15 pixels enclosing: in both, the window 0-20 of the ramp ((x + 0.5) / 720) renders the
    # pixels 15 to 19 (mean 17.5 / 720). The tests/nuke reference shrinks by 14 there (its PAR is a float, and
    # 16 / float(768/720) is just below 15); we don't match it to that rounding (maintainer, 2026-12-10).
    "AdjustRoD shrink whole pixels|net.sf.openfx.AdjustRoDPlugin|filter|float|tol=0.0002+mean=0.024306,0.024306,0.024306,0.024306||-i Source=ramp addPixels=-16,-16 --frames 0 --window 0,288,20,289"
    "AdjustRoD v1 shrink|net.sf.openfx.AdjustRoDPlugin|filter|float|tol=0.0002+mean=0.024306,0.024306,0.024306,0.024306||-m 1 -i Source=ramp addPixels=-16,-16 --frames 0 --window 0,288,20,289"
    # the default amount: 25 in version 2 (23 pixels in x: the window -30 to -20 renders -23 to -21, the edge
    # pixels with Nearest), 0 (an identity) in version 1
    "AdjustRoD default|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0 --window -30,288,-20,289"
    "AdjustRoD v1 default|net.sf.openfx.AdjustRoDPlugin|filter|*|identity||-m 1 -i Source=solid:1,1,1,1 --frames 0"
    # Crop softness (#298), 4 at the row 102 of a crop from y = 100 (pixel centre at d = 2.5): version 2,
    # smoothstep((d + 0.5) / (4 + 1)) = smoothstep(0.6) = 0.648; version 1, 1 - 2 (1 - d/4)^2 = 0.71875
    "Crop softness|net.sf.openfx.CropPlugin|filter|*|mean=0.648,0.648,0.648,0.648||-i Source=solid:1,1,1,1 bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,102,301,103"
    "Crop v1 softness|net.sf.openfx.CropPlugin|filter|*|mean=0.719,0.719,0.719,0.719||-m 1 -i Source=solid:1,1,1,1 bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,102,301,103"
    # a fractional edge, y = 100.99, softness 1: the row 100 is in the RoD (enclosing), but its centre is outside
    # the crop rectangle (d = -0.49). Version 2: smoothstep(0.01 / 2), about 0; version 1 without Black Outside:
    # black (it gave 2 (d/1)^2 = 0.48 before 1.1)
    "Crop softness fractional edge|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-i Source=solid:1,1,1,1 bottomLeft=100,100.99 size=400,300 softness=1 --frames 0 --window 300,100,301,101"
    "Crop v1 softness fractional edge|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-m 1 -i Source=solid:1,1,1,1 bottomLeft=100,100.99 size=400,300 softness=1 --frames 0 --window 300,100,301,101"
    # CopyRectangle softness (#282), white A over transparent B, softness 4, at the row 101 of a rectangle from
    # y = 100 (d = 1.5): version 3, smoothstep((1.5 + 0.5) / 5) = smoothstep(0.4) = 0.352; version 2, 1 pixel
    # from the edge pixel: 1/4
    "CopyRectangle softness|net.sf.openfx.CopyRectanglePlugin|general|*|mean=0.352,0.352,0.352,0.352||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,101,301,102"
    "CopyRectangle v2 softness|net.sf.openfx.CopyRectanglePlugin|general|*|mean=0.25,0.25,0.25,0.25||-m 2 -i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,101,301,102"
    # the default rectangle: the middle half of the project in version 3 (pixels 180 to 540 in x), the whole
    # project in version 2
    "CopyRectangle default outside|net.sf.openfx.CopyRectanglePlugin|general|*|mean=0,0,0,0||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none --frames 0 --window 100,288,101,289"
    "CopyRectangle default inside|net.sf.openfx.CopyRectanglePlugin|general|*|mean=1,1,1,1||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none --frames 0 --window 360,288,361,289"
    "CopyRectangle v2 default|net.sf.openfx.CopyRectanglePlugin|general|*|mean=1,1,1,1||-m 2 -i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none --frames 0 --window 100,288,101,289"
    # saturation 0: the Rec.709 luminance
    "ColorCorrect|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=0.465,0.465,0.465,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterSaturation=0,0,0,0"
    # Clamp Black (issue #272) is off by default from ColorCorrect 3, ColorMatrix 3, Saturation 3 and
    # HSVTool 2: the default node is an identity that keeps negative values; the obsolete versions
    # (-m) clamp them by default
    "ColorCorrect default negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "ColorCorrect 2 default clamp black|net.sf.openfx.ColorCorrectPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "ColorMatrix default negatives|net.sf.openfx.ColorMatrixPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "ColorMatrix 2 default clamp black|net.sf.openfx.ColorMatrixPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "Saturation default negatives|net.sf.openfx.SaturationPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "Saturation 2 default clamp black|net.sf.openfx.SaturationPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    # ColorCorrect 3 Contrast (issue #289): a negative value is multiplied by 0.18^(1 - contrast),
    # -0.25 / 0.18 for contrast 2; the positive ones are (v / 0.18)^2 * 0.18. ColorCorrect 2 keeps -0.25
    "ColorCorrect contrast negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-1.388889,1.388889,3.125,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2"
    # Gamma alone keeps the negative values (versions 3 and 2; 0.5 squares the positive ones); with Contrast 2, Gamma 0.5 squares the
    # factor: -0.25 / 0.18^2; Gamma 0 keeps them (the tests/nuke reference, the exponent 1 / gamma is 0);
    # a small gamma would give -inf: it gives -FLT_MAX
    "ColorCorrect gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,0.25,0.5625,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterGamma=0.5,0.5,0.5,0.5"
    "ColorCorrect 2 gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,0.25,0.5625,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterGamma=0.5,0.5,0.5,0.5 clampBlack=0"
    "ColorCorrect contrast gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-3+mean=-7.716049,1.929012,9.765625,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0.5,0.5,0.5,0.5"
    "ColorCorrect contrast 2 gamma 0 negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=-2,-2,-2,1||-i Source=solid:-2,-2,-2,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0,0,0,0"
    "ColorCorrect contrast 2 gamma 0.01 negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e33+mean=-3.402823e38,-3.402823e38,-3.402823e38,1||-i Source=solid:-2,-2,-2,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0.01,0.01,0.01,0.01 --frames 0 --window 0,0,1,1"
    # ColorCorrect 3 Gamma on positive values (issue #289): Gamma 0 gives 1 (0 stays 0); a gamma below 0.001
    # is 0.001: 0.999^1000, 1, 1.001^1000; beyond the float range, FLT_MAX (not inf). ColorCorrect 2: Gamma 0
    # gives 0 below 1 and FLT_MAX above 1
    "ColorCorrect gamma 0 positives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=0,1,1,1||-i Source=solid:0,0.5,2,1 -i Mask=none MasterGamma=0,0,0,0"
    "ColorCorrect 2 gamma 0 positives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=0,0,1,1||-m 2 -i Source=solid:0,0.5,1,1 -i Mask=none MasterGamma=0,0,0,0 clampBlack=0"
    "ColorCorrect 2 gamma 0 above 1|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e33+mean=3.402823e38,3.402823e38,3.402823e38,1||-m 2 -i Source=solid:2,2,2,1 -i Mask=none MasterGamma=0,0,0,0 clampBlack=0 --frames 0 --window 0,0,1,1"
    "ColorCorrect gamma 1e-6|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=2e-3+mean=0.367695,1,2.716924,1||-i Source=solid:0.999,1,1.001,1 -i Mask=none MasterGamma=1e-6,1e-6,1e-6,1e-6"
    "ColorCorrect gamma 0.001 above 1|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e33+mean=3.402823e38,3.402823e38,3.402823e38,1||-i Source=solid:2,2,2,1 -i Mask=none MasterGamma=0.001,0.001,0.001,0.001 --frames 0 --window 0,0,1,1"
    "ColorCorrect 2 contrast negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,1.388889,3.125,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2 clampBlack=0"
    # ColorMatrix Invert (issue #291, off by default) applies the inverse matrix: with R' = R + G and
    # B' = 2 B, the inverse gives R = R' - G' = 0.75 - 0.5 and B = B' / 2 = 0.25 / 2 (without
    # Invert: 1.25 and 0.5). The inverse of the identity is an identity.
    "ColorMatrix invert|net.sf.openfx.ColorMatrixPlugin|filter|*|notidentity+mean=0.25,0.5,0.125,1||-i Source=solid:0.75,0.5,0.25,1 -i Mask=none outputRed=1,1,0,0 outputBlue=0,0,2,0 invert=1"
    "ColorMatrix invert identity|net.sf.openfx.ColorMatrixPlugin|filter|*|identity+mean=0.75,0.5,0.25,1||-i Source=solid:0.75,0.5,0.25,1 -i Mask=none clampBlack=0 invert=1"
    # B unchecked: the render keeps B, so the conversion is R' = R + B, B' = B, and its inverse
    # R = R' - B' = 0.75 - 0.25 (the inverse of the matrix with its B row 2 B would give R' - B' / 2)
    "ColorMatrix invert unprocessed|net.sf.openfx.ColorMatrixPlugin|filter|*|notidentity+mean=0.5,0.5,0.25,1||-i Source=solid:0.75,0.5,0.25,1 -i Mask=none outputRed=1,0,1,0 outputBlue=0,0,2,0 NatronOfxParamProcessB=0 invert=1"
    # a matrix so close to singular (determinant about 1e-17 in double) that its inverse is
    # meaningless: the render fails with an error (an expected error, not a bug)
    "ColorMatrix invert near-singular|net.sf.openfx.ColorMatrixPlugin|filter|float|mean=0,0,0,1|error:near-singular matrix~not invertible|-i Source=solid:0.75,0.5,0.25,1 -i Mask=none outputRed=0.1,0.2,0.3,0 outputGreen=0.4,0.5,0.6,0 outputBlue=0.7,0.8,0.9,0 invert=1"
    # Saturation -1 (issue #292): a check of the formula, 2 * luma - colour, luma (Rec. 709) 0.4649.
    # It does not test the new minimum: hostDemo does not clamp parameters to their range
    "Saturation negative formula|net.sf.openfx.SaturationPlugin|filter|*|notidentity+mean=0.6798,0.4298,0.1798,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none saturation=-1"
    # HueShift: one matrix in CIE XYZ (Rec. 709 primaries, D65) on (0.5, 0.25, 0.125), whose luminance is
    # 0.294147. The defaults are an identity; Overall Saturation 0 gives the luminance (grey, tinted with the
    # Output Graypoint: here the source colour itself); the source as Input Graypoint has X = Z = 0, so it is
    # neutral (grey); Hue Rotation 180 is Overall Saturation -1 (2 luma - colour), 90 goes negative (float)
    "HueShift default|net.sf.openfx.HueShift|filter|*|identity+mean=0.5,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none"
    "HueShift overall saturation 0|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.294147,0.294147,0.294147,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0"
    "HueShift output graypoint, saturation 0|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.5,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 outGray=0.5,0.25,0.125"
    "HueShift input graypoint|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.294147,0.294147,0.294147,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none inGray=0.5,0.25,0.125"
    "HueShift hue rotation 180|net.sf.openfx.HueShift|filter|*|mean=0.088293,0.338293,0.463293,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none hueRotation=180"
    "HueShift hue rotation 90|net.sf.openfx.HueShift|filter|float|mean=-0.211599,0.449571,0.244318,1+tol=0.0001||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none hueRotation=90"
    "HueShift saturation along a green axis 0|net.sf.openfx.HueShift|filter|*|mean=0.542616,0.236756,0.130657,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none color=0,1,0 colorSaturation=0"
    "HueShift brightness 0.5|net.sf.openfx.HueShift|filter|*|mean=0.25,0.125,0.0625,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none brightness=0.5"
    "HueShift red only, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.294147,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0"
    "HueShift no channel|net.sf.openfx.HueShift|filter|*|identity+mean=0.5,0.25,0.125,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0"
    "HueShift mix 0.5, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.397073,0.272073,0.209573,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 mix=0.5"
    "HueShift mask 0.5, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.397073,0.272073,0.209573,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 saturation=0"
    # Mask From Input: a channel of the source is the mask, over the Mask input; Inject (custom layers, on a
    # multiplane host) writes the mask into the mask layer, so the render is never an identity (hostDemo
    # renders the color layer only)
    "HueShift mask from input alpha, saturation 0|net.sf.openfx.HueShift|filter|*|notidentity+mean=0.397073,0.272073,0.209573,0.5||-i Source=solid:0.5,0.25,0.125,0.5 -i Mask=solid:0,0,0,0 saturation=0 maskChannelInput=A"
    "HueShift mask from input blue, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.474268,0.255518,0.146143,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 maskChannelInput=B"
    "HueShift mask from input blue inverted, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.319878,0.288628,0.273003,1||-i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 maskChannelInput=B maskInvert=1"
    "HueShift mask from input alpha, RGB|net.sf.openfx.HueShift|filter|*|mean=0,0,0|error:the input has no alpha~Non-existent channel used for mask|--components rgba,rgb,alpha -i Source=solid:0.5,0.25,0.125,1#rgb -i Mask=none saturation=0 maskChannelInput=A"
    "HueShift multiplane, mask from input blue|net.sf.openfx.HueShift|filter|float|mean=0.474268,0.255518,0.146143,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=none saturation=0 -s maskChannelInput=Color.B"
    "HueShift multiplane, mask from another layer of the input|net.sf.openfx.HueShift|filter|float|notidentity+mean=0.397073,0.272073,0.209573,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Source@BackMotionVector=solid:0.5,0.75,0,0 -i Mask=solid:0,0,0,0 saturation=0 -s maskChannelInput=Backward.U"
    "HueShift inject, mask 0.5, saturation 0|net.sf.openfx.HueShift|filter|float|notidentity+mean=0.397073,0.272073,0.209573,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 saturation=0 inject=1"
    "HueShift inject, mix 0|net.sf.openfx.HueShift|filter|float|notidentity+mean=0.5,0.25,0.125,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 mix=0 inject=1"
    "HueShift inject without a mask, mix 0|net.sf.openfx.HueShift|filter|float|identity+mean=0.5,0.25,0.125,1||--multiplane -i Source=solid:0.5,0.25,0.125,1 -i Mask=none mix=0 inject=1"
    "HueShift unpremult, saturation 0|net.sf.openfx.HueShift|filter|*|mean=0.147073,0.147073,0.147073,0.5||-i Source=solid:0.25,0.125,0.0625,0.5 -i Mask=none saturation=0 premult=1"
    "HueShift RGB, saturation 0|net.sf.openfx.HueShift|filter|*|comps=RGB+mean=0.294147,0.294147,0.294147||--components rgba,rgb,alpha -i Source=solid:0.5,0.25,0.125,1#rgb -i Mask=none saturation=0"
    "Clamp|net.sf.openfx.Clamp|filter|*|mean=1,0,0.5,1||-i Source=solid:1.5,-0.5,0.5,1 -i Mask=none"
    # WhiteBalance. The default (source 6504 K, i.e. D65, and the working space white
    # target) is an identity in the D65 working spaces (Rec. 709, Rec. 2020)
    "WhiteBalance default|net.sf.openfx.WhiteBalance|filter|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "WhiteBalance default Rec.2020|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none workingSpace=1"
    # the same temperatures (and tints) for the source and target whites: an identity
    "WhiteBalance same whites|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none sourceTemperature=3200 sourceTint=0.01 targetWhite=0 targetTemperature=3200 targetTint=0.01"
    "WhiteBalance ramp masked|net.sf.openfx.WhiteBalance|filter|*|nonconst+changed:Source||-i Source=ramp -i Mask=checker:32 sourceTemperature=3200"
    # D65 (6504 K) to D50 (5003 K), Bradford, in XYZ (workingSpace=5): the columns of the
    # Bradford D65->D50 matrix. They are within 6.1e-4 of Lindbloom's matrix
    # (http://www.brucelindbloom.com/Eqn_ChromAdapt.html), whose whites differ slightly:
    # D65 is x=0.3127, y=0.3290 here, and D50 is on the CIE daylight locus. The expected
    # values were computed independently (Python).
    "WhiteBalance Bradford X|net.sf.openfx.WhiteBalance|filter|float|tol=2e-5+mean=1.0476843,0.0294033,-0.0092620,1||-i Source=solid:1,0,0,1 -i Mask=none workingSpace=5 targetWhite=0 targetTemperature=5003"
    "WhiteBalance Bradford Y|net.sf.openfx.WhiteBalance|filter|float|tol=2e-5+mean=0.0228019,0.9906383,0.0150977,1||-i Source=solid:0,1,0,1 -i Mask=none workingSpace=5 targetWhite=0 targetTemperature=5003"
    "WhiteBalance Bradford Z|net.sf.openfx.WhiteBalance|filter|float|tol=2e-5+mean=-0.0502026,-0.0170650,0.7515227,1||-i Source=solid:0,0,1,1 -i Mask=none workingSpace=5 targetWhite=0 targetTemperature=5003"
    # round trip in Rec. 709: the white of 3200 K with a +0.01 tint (Planckian locus, RGB with
    # Y=1 computed independently) to the working space white (the default target), and the
    # working space white (1,1,1) from D65 (6504 K) to the 3200 K white
    "WhiteBalance 3200K to working|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=1,1,1,1||-i Source=solid:1.6013659,0.903962,0.1800995,1 -i Mask=none sourceTemperature=3200 sourceTint=0.01"
    "WhiteBalance D65 to 3200K|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=1.6013659,0.903962,0.1800995,1||-i Source=solid:1,1,1,1 -i Mask=none targetWhite=0 targetTemperature=3200 targetTint=0.01"
    # a neutral color (the 3200 K white in Rec. 2020) becomes gray (the working space white,
    # the default target), keeping the luminance
    "WhiteBalance neutral|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.5,0.5,0.5,1||-i Source=solid:0.6764015,0.458127,0.1972952,1 -i Mask=none workingSpace=1 sourceWhite=1 neutral=1.3528031,0.916254,0.3945904"
    # the temperatures are clamped to the domain of the locus (Daylight: 4000-25000 K, the
    # CIE x_D(T) cubic falls below about 2244 K; Planckian: 1000-15000 K, Krystek 1985), and
    # whites that clamp to the same values are an identity. The 4000 K daylight white (Rec. 709,
    # Y=1, computed independently) becomes (1,1,1) with a 1000 K source on the Daylight locus.
    "WhiteBalance Daylight 1000K|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=1,1,1,1||-i Source=solid:1.3876891,0.935643,0.4956286,1 -i Mask=none locus=2 sourceTemperature=1000"
    "WhiteBalance Daylight clamp|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none locus=2 sourceTemperature=1000 targetWhite=0 targetTemperature=3000"
    "WhiteBalance Planckian clamp|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none locus=1 sourceTemperature=25000 targetWhite=0 targetTemperature=15000"
    # (hostDemo only accepts finite param values, so a NaN Neutral Color can't be tested here)
    # degenerate neutral colors give the identity, not NaN: a negative luminance
    "WhiteBalance neutral Y<0|net.sf.openfx.WhiteBalance|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none sourceWhite=1 neutral=-1,-1,0.5"
    # a bluish pick near DBL_MAX, whose Rec. 2020 Z (1.87e308) would overflow to inf without the
    # division by the largest component: the pixel of the same chromaticity becomes gray with
    # its luminance Y=0.2296509 (computed independently)
    "WhiteBalance neutral huge|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.2296509,0.2296509,0.2296509,1||-i Source=solid:0.2,0.2,0.7,1 -i Mask=none workingSpace=1 sourceWhite=1 neutral=0.5e308,0.5e308,1.75e308"
    # the other working spaces, adaptations and loci (expected values computed independently)
    "WhiteBalance AP1 CAT02|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.1301937,0.5979903,1.1143985,1||-i Source=solid:0.3,0.5,0.7,1 -i Mask=none workingSpace=3 adaptation=1 sourceTemperature=3200 sourceTint=-0.02 targetWhite=0 targetTemperature=7500 targetTint=0.005"
    "WhiteBalance P3 von Kries Daylight|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.2494918,0.4910365,0.9323406,1||-i Source=solid:0.3,0.5,0.7,1 -i Mask=none workingSpace=4 adaptation=2 locus=2 sourceTemperature=5000"
    "WhiteBalance AP0 XYZ scaling Planckian|net.sf.openfx.WhiteBalance|filter|float|tol=1e-5+mean=0.2238629,0.9481926,4.8613681,1||-i Source=solid:0.3,0.5,0.7,1 -i Mask=none workingSpace=2 adaptation=3 locus=1 sourceTemperature=2000"
    # Exposure (mode: 0 Stops, 1 Lights, 2 Densities, 3 Cineon; colorspace: 0 Linear, 1 Cineon). The
    # default is an identity; +1 stop doubles R, G and B (with Gang on, Green and Blue change by as
    # much as Red), and so do 7.2 printer lights, 0.18 density and 90 Cineon code values; alpha is unchanged
    "Exposure default|net.sf.openfx.ExposurePlugin|filter|*|identity+mean=0.25,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none"
    "Exposure +1 stop, ganged|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1"
    "Exposure +1 stop, ganged from Green|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 green=1"
    # Gang with an animated channel: the other two get keys too (Red keyed at t=1 then t=0: at t=1, Green
    # and Blue are +1 stop like Red, not the constant 0 of the last edit)
    "Exposure ganged keys|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-6+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red@1=1 red@0=0 --frames 1"
    # Gang adds the change, not the value: Red 1, Green 0, Blue 0, then Red 1.5 gives 1.5, 0.5, 0.5
    "Exposure ganged change|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.7071068,0.7071068,0.1767767,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 red=1 gang=1 red=1.5"
    # setting the old value back (as an undo does) takes the change back from the other two: Red 0, Green 0.5
    "Exposure ganged change back|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.25,0.7071068,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 green=0.5 gang=1 red=1 red=0"
    # a new key between two keys (linear in hostDemo: Red was 1 at t=1): the change is 0.5, not 1.5
    "Exposure ganged new key|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.7071068,0.7071068,0.1767767,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 red@0=0 red@2=2 gang=1 red@1=1.5 --frames 1"
    # Adjust In converts Red, Green and Blue (and their keys) into the new unit: +1 stop stays +1 stop as 7.2
    # lights, and back (as an undo does); keyed +1 stop at t=1 stays +1 stop as 90 code values
    "Exposure Adjust In converts|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1 mode=1"
    "Exposure Adjust In converts back|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1 mode=1 mode=0"
    "Exposure Adjust In converts keys|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red@1=1 red@0=0 mode=3 --frames 1"
    # Gang is off by default: Red alone changes only red
    "Exposure gang off by default|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 red=1"
    "Exposure gang off|net.sf.openfx.ExposurePlugin|filter|*|notidentity+mean=0.5,0.25,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none mode=0 gang=0 red=1 green=-1"
    "Exposure 7.2 lights|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=1 red=7.2"
    "Exposure 0.18 density|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=2 red=0.18"
    "Exposure 90 code values|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-5+mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=3 red=90"
    "Exposure alpha unchanged|net.sf.openfx.ExposurePlugin|filter|*|mean=0.5,1,0.25,0.5||-i Source=solid:0.25,0.5,0.125,0.5 -i Mask=none gang=1 mode=0 red=1"
    "Exposure ramp masked|net.sf.openfx.ExposurePlugin|filter|*|nonconst+changed:Source||-i Source=ramp -i Mask=checker:32 gang=1 mode=0 red=1"
    # the Cineon colorspace adds the code values / 1023 (90 / 1023 = 0.0879765)
    "Exposure Cineon colorspace|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-6+mean=0.3379765,0.5879765,0.2129765,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 colorspace=1 mode=3 red=90"
    # Black Point b: output = 2 x + (2 - 1) b / (1 - b) for +1 stop (b = 0.2: + 0.25); with b = 1 and no
    # exposure change, still an identity (b / (1 - b) is infinite)
    "Exposure black point|net.sf.openfx.ExposurePlugin|filter|float|tol=1e-6+mean=0.75,1.25,0.5,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none gang=1 mode=0 red=1 blackPoint=0.2,0.2,0.2"
    "Exposure black point 1, no change|net.sf.openfx.ExposurePlugin|filter|float|identity+mean=0.25,0.5,0.125,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=none blackPoint=1,1,1"
    # ColorTransform on the degenerate inputs that gave NaN or inf before openfx-supportext#55
    # (hue in [0,1]): HSL with l=0 and s!=0 (0/0 in hsl_to_rgb); RGB->HSI with a subnormal
    # sum (3/sum overflows, inf*0); RGB->HSL near white (2-(max+min) rounds to 0: s=inf)
    "HSLToRGB l=0|net.sf.openfx.HSLToRGB|filter|*|mean=0,0,0,1||-i Source=solid:0.3,0.5,0,1"
    "RGBToHSI subnormal|net.sf.openfx.RGBToHSI|filter|float|mean=0,1,0,1||-i Source=solid:1e-40,0,0,1"
    "RGBToHSL near white|net.sf.openfx.RGBToHSL|filter|float|mean=0.1667,1,1,1||-i Source=solid:1,1,0.99999994,1"
    # RGBToHSL outside [0,1] (#399, openfx-supportext#215): the hue comes from the unclamped channels,
    # the saturation from the colour clamped to [0,1]. (2, 0.5, 0): H = (0.5 / 2) / 6 (it was 0.917),
    # S 1, L 1; the grey (2, 2, 2): H 0, S 0 (it was 1), L 2
    "RGBToHSL out of range|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.0416667,1,1,1||-i Source=solid:2,0.5,0,1"
    "RGBToHSL grey above 1|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0,0,2,1||-i Source=solid:2,2,2,1"
    # the conventions in the ColorTransform descriptions (#296): HSV of the values as given (no
    # transfer function), hue in [0,1): (0.25,0.5,0.125) -> H = (2 - 1/3)/6, S = 0.375/0.5, V = 0.5;
    # Y'CbCr in the video range: white -> Y' = 235/255 (with the rounded coefficients: 0.921745),
    # Cb = Cr = 128/255 (Cb 0.001 lower); 601 encodes with sRGB: grey 0.5 -> R'G'B' 0.7353570
    "RGBToHSV as given|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.2777778,0.75,0.5,1||-i Source=solid:0.25,0.5,0.125,1"
    "RGBToYCbCr709 white|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=0.921745,0.5009608,0.5019608,1||-i Source=solid:1,1,1,1"
    "RGBToYCbCr601 grey|net.sf.openfx.RGBToYCbCr601|filter|float|tol=1e-5+mean=0.6944167,0.5019608,0.5019608,1||-i Source=solid:0.5,0.5,0.5,1"
    # the default Transfer Function (None, Rec.709) keeps the output: Y'PbPr 709 from the primaries
    # (Kr 0.2126390058, Kb 0.07219231534), Rec.709 OETF; the inverses give the colours back
    "RGBToYPbPr709 blue|net.sf.openfx.RGBToYPbPr709|filter|float|tol=1e-5+mean=0.0721923,0.5,-0.0458445,1||-i Source=solid:0,0,1,1"
    "YPbPrToRGB709 blue|net.sf.openfx.YPbPrToRGB709|filter|float|tol=1e-5+mean=0,0,1,1||-i Source=solid:0.0721923,0.5,-0.0458445,1"
    "HSVToRGB as given|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=0.25,0.5,0.125,1||-i Source=solid:0.2777778,0.75,0.5,1"
    # Transfer Function sRGB (= 1): the conventions of the tests/nuke reference's Colorspace (#296). Linear
    # RGB is sRGB-encoded first: (0.25,0.5,0.125) -> R'G'B' (0.5370987,0.7353570,0.3896757)
    "RGBToHSV sRGB|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.2619509,0.4715861,0.7353570,1||-i Source=solid:0.25,0.5,0.125,1 transferFunction=1"
    "RGBToHSL sRGB|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.2619509,0.3958406,0.5619649,1||-i Source=solid:0.25,0.5,0.125,1 transferFunction=1"
    # max + min < 0: R'G'B' (-0.5,-0.25,0.25) is converted negated, (0.5,0.25,-0.25): H 1/9, S 0.75/0.5,
    # V -0.5; HSVToRGB inverts it
    "RGBToHSV sRGB negative|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.1111111,1.5,-0.5,1||-i Source=solid:-0.03869969,-0.01934985,0.05087609,1 transferFunction=1"
    "HSVToRGB sRGB negative|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=-0.03869969,-0.01934985,0.05087609,1||-i Source=solid:0.1111111,1.5,-0.5,1 transferFunction=1"
    # the saturation is not clamped: R'G'B' (1.5,1.2,0.8): L 1.15, S 0.7 / (2 - 2.3)
    "RGBToHSL sRGB above 1|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.0952381,-2.3333333,1.15,1||-i Source=solid:2.537155,1.516837,0.6038273,1 transferFunction=1"
    "HSLToRGB sRGB above 1|net.sf.openfx.HSLToRGB|filter|float|tol=1e-5+mean=2.537155,1.516837,0.6038273,1||-i Source=solid:0.0952381,-2.3333333,1.15,1 transferFunction=1"
    # a negated colour whose L is below -0.5: R'G'B' (-2,-1,0.5) is converted as (2,1,-0.5), H 0.1, L -0.75,
    # and S is chosen by the signed L: 2.5 / (2 + -0.5), not 2.5 / (2 - 1.5); HSLToRGB inverts it
    "RGBToHSL sRGB negated L < -0.5|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.1,1.6666667,-0.75,1||-i Source=solid:-0.1547988,-0.07739938,0.2140411,1 transferFunction=1"
    "HSLToRGB sRGB negated L < -0.5|net.sf.openfx.HSLToRGB|filter|float|tol=1e-5+mean=-0.1547988,-0.07739938,0.2140411,1||-i Source=solid:0.1,1.6666667,-0.75,1 transferFunction=1"
    # an infinite R' (12.92 * -3e38 overflows): S is 1 and H 0, not inf / inf (NaN); V and L are infinite,
    # so there is no mean, but a NaN pixel fails the render
    "RGBToHSV sRGB infinite|net.sf.openfx.RGBToHSV|filter|float|comps=RGBA||-i Source=solid:-3e38,0.5,0,1 transferFunction=1"
    "RGBToHSL sRGB infinite|net.sf.openfx.RGBToHSL|filter|float|comps=RGBA||-i Source=solid:-3e38,0.5,0,1 transferFunction=1"
    # Y'CbCr and Y'PbPr 709 with Transfer Function sRGB: the exact BT.709 matrix, Cb and Cr centred on 0.5;
    # white -> Y' 235/255; grey 0.5 -> 16/255 + 219/255 * 0.7353570; the sRGB encoding continues below 0
    "RGBToYCbCr709 sRGB white|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=0.9215686,0.5,0.5,1||-i Source=solid:1,1,1,1 transferFunction=1"
    "RGBToYCbCr709 sRGB grey|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=0.6942870,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 transferFunction=1"
    "RGBToYCbCr709 sRGB negative|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=-0.0048523,0.8853748,-0.8974637,1||-i Source=solid:-0.2,0.3,0.5,1 transferFunction=1"
    "YCbCrToRGB709 sRGB grey|net.sf.openfx.YCbCrToRGB709|filter|float|tol=1e-5+mean=0.5,0.5,0.5,1||-i Source=solid:0.6942870,0.5,0.5,1 transferFunction=1"
    "YCbCrToRGB709 sRGB negative|net.sf.openfx.YCbCrToRGB709|filter|float|tol=1e-5+mean=-0.2,0.3,0.5,1||-i Source=solid:-0.0048523,0.8853748,-0.8974637,1 transferFunction=1"
    "RGBToYPbPr709 sRGB blue|net.sf.openfx.RGBToYPbPr709|filter|float|tol=1e-5+mean=0.0722,0.5,-0.0458471,1||-i Source=solid:0,0,1,1 transferFunction=1"
    "YPbPrToRGB709 sRGB blue|net.sf.openfx.YPbPrToRGB709|filter|float|tol=1e-5+mean=0,0,1,1||-i Source=solid:0.0722,0.5,-0.0458471,1 transferFunction=1"
    # degenerate inputs that used to give NaN (or inf) pixels, which check() rejects. Grade:
    # gamma 0 maps values above 1 to FLT_MAX (was +inf), premultiplied by alpha 0 (was NaN).
    "Grade gamma 0 alpha 0|net.sf.openfx.GradePlugin|filter|*|mean=0,0,0,0||-i Source=solid:2,0.5,1,0 -i Mask=none gamma=0,0,0,0 premult=1"
    # Grade: a small gamma (10^100 overflows the float range) is capped to FLT_MAX, as gamma 0
    "Grade gamma 0.01 alpha 0|net.sf.openfx.GradePlugin|filter|*|mean=0,0,0,0||-i Source=solid:10,10,10,0 -i Mask=none gamma=0.01,0.01,0.01,0.01 premult=1"
    # Grade (version 3 unless -m): above 1 the gamma curve is continued by its tangent at 1, as in Nuke
    # (1 + (x - 1) / gamma: 2 -> 1.5, 4 -> 2.5 with gamma 2), and Reverse is the inverse of that line.
    # Version 2 keeps the power curve above 1 (sqrt(2), sqrt(4)), so that old projects render the same.
    "Grade gamma above 1|net.sf.openfx.GradePlugin|filter|float|mean=1.5,0.5,2.5,1||-i Source=solid:2,0.25,4,1 -i Mask=none gamma=2,2,2,2"
    "Grade gamma above 1 reverse|net.sf.openfx.GradePlugin|filter|float|mean=2,0.25,4,1||-i Source=solid:1.5,0.5,2.5,1 -i Mask=none gamma=2,2,2,2 reverse=1"
    "Grade 2 gamma above 1|net.sf.openfx.GradePlugin|filter|float|mean=1.4142,0.5,2,1||-m 2 -i Source=solid:2,0.25,4,1 -i Mask=none gamma=2,2,2,2"
    # ColorCorrect: gamma 0 in the shadows (was pow(2, 1/0) = inf), whose weight is 0 at luminance 2 (was 0 * inf = NaN)
    "ColorCorrect gamma 0|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=2,2,2,1||-i Source=solid:2,2,2,1 -i Mask=none ShadowsGamma=0,0,0,0"
    "ColorCorrect gamma 0.001|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=10,10,10,1||-i Source=solid:10,10,10,1 -i Mask=none ShadowsGamma=0.001,0.001,0.001,0.001"
    # Roto: by default the shape (the Roto input) is drawn over the Source alpha only (Process A, the
    # R, G and B of the Source are kept); Premultiply multiplies the Source RGB by the shape alpha; Replace
    # draws on black in the drawn channels
    "Roto default alpha|net.sf.openfx.RotoPlugin|general|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0 -i Roto=solid:1,1,1,0.5"
    "Roto premultiply|net.sf.openfx.RotoPlugin|general|*|mean=0.25,0.25,0.25,1||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:1,1,1,0.5 premultiply=1"
    "Roto replace|net.sf.openfx.RotoPlugin|general|*|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:0.2,0.2,0.2,0.5 replace=1"
    # Premultiply with Replace and A: the output alpha is the shape alpha, the output is premultiplied
    "Roto premultiply replace|net.sf.openfx.RotoPlugin|general|*|premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:1,1,1,0.5 premultiply=1 replace=1"
    # outside the Roto RoD (no Roto image: transparent black), Replace clears the alpha and
    # Premultiply the RGB: not a pass-through
    "Roto replace outside RoD|net.sf.openfx.RotoPlugin|general|*|notidentity+mean=0.5,0.5,0.5,0||-i Source=solid:0.5,0.5,0.5,1 -i Roto=rod:100,100,200,200 replace=1 --frames 0 --window 0,0,4,4"
    "Roto premultiply outside RoD|net.sf.openfx.RotoPlugin|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Roto=rod:100,100,200,200 premultiply=1 --frames 0 --window 0,0,4,4"
    # Clip To (default No Clip, as Roto 1.0) on a Source in the left half of the project (pixels 0 to 360,
    # transparent black) and a shape on the whole project (alpha 0.5), rendered across the Source edge:
    # the output bounds are the whole window with No Clip, Format and Union BBox+Format (3), and stop at the
    # Source edge with BBox and Intersect BBox+Format (4; the option names with a space are given by index)
    "Roto default no clip|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,370,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 --frames 0 --window 350,0,370,4"
    "Roto clip to format|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,370,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=Format --frames 0 --window 350,0,370,4"
    "Roto clip to union|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,370,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=3 --frames 0 --window 350,0,370,4"
    "Roto clip to bbox|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,360,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=BBox --frames 0 --window 350,0,370,4"
    "Roto clip to intersect|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,360,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=4 --frames 0 --window 350,0,370,4"
    # ColorCorrect Mix Luminance 1 (issue #289): gain 2 doubles the color, and the same value is added to the
    # sRGB-encoded R, G and B so that the Rec. 709 luminance of the encoded values is the input one (0.70369);
    # the decoded values are (0.197154,0.516249,0.869185) (the tests/nuke reference)
    "ColorCorrect mix luminance|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0.197154,0.516249,0.869185,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterGain=2,2,2,2 mixLuminance=1"
    # Mix Luminance 0.5: half of that shift of the encoded values
    "ColorCorrect mix luminance 0.5|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0.328364,0.734999,1.159637,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterGain=2,2,2,2 mixLuminance=0.5"
    # ColorCorrect Test: the value of the tone range of the input luminance with the largest weight in red and
    # blue (shadows 0, midtones 0.25, highlights 1), the sum of the values times the weights in green:
    # midtones (luminance 0.465), shadows 0.741 and midtones 0.259 (0.03), midtones 0.352 and highlights 0.648 (0.8)
    "ColorCorrect test midtones|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=0.25,0.25,0.25,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none test=1"
    "ColorCorrect test shadows/midtones|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0,0.064815,0,1||-i Source=solid:0.03,0.03,0.03,1 -i Mask=none test=1"
    "ColorCorrect test midtones/highlights|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=1,0.736,1,1||-i Source=solid:0.8,0.8,0.8,1 -i Mask=none test=1"
    # PLogLin: the undefined conversions pass the channels through (were 1/0 and log of inf)
    "PLogLin nGamma 0|net.sf.openfx.PLogLin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none nGamma=0,0,0"
    "PLogLin linRef 0|net.sf.openfx.PLogLin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none operation=1 linRef=0,0,0"
    "PLogLin density 0|net.sf.openfx.PLogLin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none operation=1 density=0,0,0"
    # PLogLin: a tiny nGamma overflows pow (capped to FLT_MAX), premultiplied by alpha 0
    "PLogLin nGamma tiny alpha 0|net.sf.openfx.PLogLin|filter|*|mean=0,0,0,0||-i Source=solid:0.25,0.5,0.75,0 -i Mask=none nGamma=1e-6,1e-6,1e-6 premult=1"
    # Log2Lin: black and white so close that the offset rounds to 1 (was an infinite gain)
    "Log2Lin black ~ white|net.sf.openfx.Log2Lin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none black=0,0,0 white=1e-15,1e-15,1e-15"
    # Log2Lin: the offset 10^((black-white)*0.002/gamma) overflows to +inf (was NaN): pass through
    "Log2Lin offset overflow|net.sf.openfx.Log2Lin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none black=1023,1023,1023 white=0,0,0 gamma=0.001,0.001,0.001"
    # Log2Lin: the minimum gamma overflows the float range (capped to FLT_MAX), premultiplied by alpha 0
    "Log2Lin gamma min alpha 0|net.sf.openfx.Log2Lin|filter|*|mean=0,0,0,0||-i Source=solid:0.25,0.5,0.75,0 -i Mask=none gamma=0.001,0.001,0.001 premult=1"
    # PIK (version 2): the existing cases below turn RGBA Legal off (on by default since issue #281).
    # RGBA Legal: a color darker than the screen (0.1, 0.2, 0.8; Pick) has the key 0, but the alpha is
    # the luminance of the screen-subtracted color, 0.1526 (0 without it, and in version 1)
    "PIK RGBA legal|net.sf.openfx.PIK|general|float|mean=0.0753,0.1782,0.1268,0.1526||-i Fg=solid:0.1771,0.3818,0.9411,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8"
    "PIK RGBA legal off|net.sf.openfx.PIK|general|float|mean=0.0753,0.1782,0.1268,0||-i Fg=solid:0.1771,0.3818,0.9411,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=0"
    "PIK 1 RGBA legal|net.sf.openfx.PIK|general|float|mean=0.0753,0.1782,0.1268,0||-m 1 -i Fg=solid:0.1771,0.3818,0.9411,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 rgbal=1"
    # Luminance Match: a color brighter than the screen is scaled to its luminance for the alpha
    # (0.5831 without it), but the screen subtraction uses the key; with Screen Range 0.5, a dark
    # color is divided by 0.5 (alpha 0, 0.0769 without it)
    "PIK luminance match|net.sf.openfx.PIK|general|float|mean=0.2683,0.2646,0.2665,0.7415||-i Fg=solid:0.31,0.348,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1"
    "PIK screen range|net.sf.openfx.PIK|general|float|mean=0,0,0,0||-i Fg=solid:0,0,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 level=0.5"
    "PIK 1 luminance match|net.sf.openfx.PIK|general|float|mean=0.2683,0.2646,0.2665,0.5831||-m 1 -i Fg=solid:0.31,0.348,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1"
    # Autolevels: on a blue screen, red is lowered to green for the alpha (1 without it); Magenta
    # keeps red up to blue; on a green screen, Yellow keeps red, halving the part above green
    "PIK autolevels|net.sf.openfx.PIK|general|float|mean=0.8592,0,0,0.6923||-i Fg=solid:0.89,0,0.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1"
    "PIK autolevels magenta|net.sf.openfx.PIK|general|float|mean=0.8438,0,0.2308,0.5385||-i Fg=solid:0.89,0,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1 magenta=1"
    "PIK autolevels green yellow|net.sf.openfx.PIK|general|float|mean=1.1777,0.5108,0.1438,0.8885||-i Fg=solid:1.2,0.6,0.155,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.2,0.8,0.1 autolevels=1 yellow=1"
    "PIK 1 autolevels|net.sf.openfx.PIK|general|float|mean=0.89,0,0.2,1||-m 1 -i Fg=solid:0.89,0,0.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1"
    # Autolevels with weights below 0.5: red and green are also limited to blue (alpha 0.7708 without
    # Autolevels, 0.7569 when red was only lowered to green)
    "PIK autolevels weights|net.sf.openfx.PIK|general|float|mean=0.4722,0.3944,0.1778,0.7222||-i Fg=solid:0.5,0.45,0.4,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 autolevels=1 redWeight=0.2 blueGreenWeight=0.3 rgbal=0"
    # Luminance Level 0.5 (with its Enable): the blue excess is weighted by 0.5 in the luminances, so the
    # alpha of a color brighter than the screen is 0.7636 (0.8768 without the Enable, 0.6154 without
    # Luminance Match, and in version 1); only the alpha changes
    "PIK luminance level|net.sf.openfx.PIK|general|float|mean=0.5615,0.6231,0.5923,0.7636||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=1 luma=0.5 rgbal=0"
    "PIK luminance level off|net.sf.openfx.PIK|general|float|mean=0.5615,0.6231,0.5923,0.8768||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=0 luma=0.5 rgbal=0"
    # Luminance Level 1 with Screen Range 2: the blue excess of the screen color times 2 (1.2) is capped
    # at 1 (alpha 0.0769 without the cap, 0.2364 without the Enable)
    "PIK luminance level screen range 2|net.sf.openfx.PIK|general|float|mean=0.1154,0.1308,0.1231,0.1354||-i Fg=solid:0.3,0.5,1.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=1 luma=1 level=2 rgbal=0"
    # Luminance Level 0.3 on a green screen: the green excess is weighted by 0.3 (alpha 0.2777 without
    # the Enable)
    "PIK luminance level green|net.sf.openfx.PIK|general|float|mean=0.2692,0.2769,0.2846,0.388||-i Fg=solid:0.5,1.2,0.4,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.2,0.8,0.1 lmEnable=1 llEnable=1 luma=0.3 rgbal=0"
    "PIK 1 luminance level|net.sf.openfx.PIK|general|float|mean=0.5615,0.6231,0.5923,0.6154||-m 1 -i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 llEnable=1 luma=0.5"
    # A screen color with negative components: they count as 0 in the key (alpha 0.1667, 0.6875 in
    # version 1), not in the screen subtraction (red and green above 1); RGBA Legal raises alpha to 1
    "PIK negative screen color|net.sf.openfx.PIK|general|float|mean=1.0167,1.1167,0.65,1||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=solid:-0.5,-0.5,0.3,1 -i Bg=none -i InM=none -i OutM=none screenType=1"
    "PIK negative screen color RGBA legal off|net.sf.openfx.PIK|general|float|mean=1.0167,1.1167,0.65,0.1667||-i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=solid:-0.5,-0.5,0.3,1 -i Bg=none -i InM=none -i OutM=none screenType=1 rgbal=0"
    "PIK 1 negative screen color|net.sf.openfx.PIK|general|float|mean=0.7563,0.8562,0.8062,0.6875||-m 1 -i Fg=solid:0.6,0.7,0.9,1 -i PFg=none -i C=solid:-0.5,-0.5,0.3,1 -i Bg=none -i InM=none -i OutM=none screenType=1"
    # Luminance Match with a Screen Range of 0: opaque, without screen subtraction (the output is Fg)
    "PIK screen range 0|net.sf.openfx.PIK|general|float|mean=0.31,0.348,0.6,1||-i Fg=solid:0.31,0.348,0.6,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 lmEnable=1 level=0"
    # PIK: a soft screen replace color with zero Rec.709 luminance (was 0/0 = NaN where alpha
    # is raised to 1 by Clip White, or a huge color with FMA contraction, e.g. on arm64): white
    "PIK replace color lum 0|net.sf.openfx.PIK|general|float|comps=RGBA+mean=0.0045,0.0045,0.0045,1||-i Fg=solid:0,0,0.25,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0,0,1 screenClipMax=0.5 screenReplaceColor=0.072175,0,-0.2126729 rgbal=0"
    # PIK without Screen Subtraction (issue #633): the matte of Fg (0.3, 0.3, 0.56) against the Pick colour
    # (0.1, 0.2, 0.8) is 0.6, and Fg is premultiplied by it before the clip and the masks. Clip Black 0.4
    # lowers the matte to 1/3: F/3 (it was F/9/0.6). Clip White 0.5 raises it to 1, Hard Color adds 0.4 R:
    # 0.6 F + 0.4 R (it was F + 0.4 R). An outside mask of 0.5 lowers it to 0.5: F/2 (it was F/4/0.6).
    "PIK no screen subtraction clip lowers|net.sf.openfx.PIK|general|float|mean=0.1,0.1,0.1867,0.3333+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMin=0.4"
    "PIK no screen subtraction clip raises hard color|net.sf.openfx.PIK|general|float|mean=0.54,0.38,0.376,1+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMax=0.5 screenReplace=2 screenReplaceColor=0.9,0.5,0.1"
    "PIK no screen subtraction outside mask|net.sf.openfx.PIK|general|float|mean=0.15,0.15,0.28,0.5+tol=0.0005||-i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=solid:0.5,0.5,0.5,0.5 screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0"
    "PIK 1 no screen subtraction clip lowers|net.sf.openfx.PIK|general|float|mean=0.1,0.1,0.1867,0.3333+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMin=0.4"
    "PIK 1 no screen subtraction clip raises hard color|net.sf.openfx.PIK|general|float|mean=0.54,0.38,0.376,1+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0 screenClipMax=0.5 screenReplace=2 screenReplaceColor=0.9,0.5,0.1"
    "PIK 1 no screen subtraction outside mask|net.sf.openfx.PIK|general|float|mean=0.15,0.15,0.28,0.5+tol=0.0005||-m 1 -i Fg=solid:0.3,0.3,0.56,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=solid:0.5,0.5,0.5,0.5 screenType=2 color=0.1,0.2,0.8 ss=0 rgbal=0"
    # PIK with Clamp off (issue #654): Fg (0.1, 0.2, 1.2) is bluer than the Pick colour (0.1, 0.2, 0.8), so its
    # matte is -0.615. Clip Black raises it to 0, and the default Soft Color replace colour must not be added
    # for the part of the raise below 0: transparent black, with Screen Subtraction (the screen subtraction
    # leaves 0; the whole raise got the Soft Color, a colour at alpha 0) and without it (the premultiplication
    # by max(alpha, 0) gives 0).
    "PIK no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 clampAlpha=0 rgbal=0"
    "PIK no screen subtraction no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 clampAlpha=0 rgbal=0"
    "PIK 1 no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-m 1 -i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 clampAlpha=0 rgbal=0"
    "PIK 1 no screen subtraction no clamp negative matte|net.sf.openfx.PIK|general|float|mean=0,0,0,0+tol=0.0005||-m 1 -i Fg=solid:0.1,0.2,1.2,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.2,0.8 ss=0 clampAlpha=0 rgbal=0"
    # Difference: RGB from B, alpha = gain * sum of the squared RGB differences - offset, in an RGBA
    # unpremultiplied output (issue #275: RGB inputs gave an RGB output with the matte in blue;
    # hostDemo's inputs are RGBA, so the RGB case is not tested: only the RGBA output, the alpha
    # matte and the output premultiplication are checked here). Only the opaque-inputs case can
    # detect a wrong premultiplication flag: with unpremultiplied inputs, the host default is
    # already unpremultiplied
    "Difference|net.sf.openfx.DifferencePlugin|general|*|comps=RGBA+premult=UnPreMultiplied+mean=0.5,0.5,0.25,0.3125||-i A=solid:0.25,0.5,0.75,1 -i B=solid:0.5,0.5,0.25,0.3"
    # opaque inputs: the output is still unpremultiplied, since alpha is the matte
    "Difference opaque inputs|net.sf.openfx.DifferencePlugin|general|*|comps=RGBA+premult=UnPreMultiplied+mean=0.5,0.5,0.25,0.3125||-i A=file:diffa.pfm#opaque -i B=file:diffb.pfm#opaque"
    "Difference gain offset|net.sf.openfx.DifferencePlugin|general|*|comps=RGBA+mean=0.5,0.5,0.25,0.525||-i A=solid:0.25,0.5,0.75,1 -i B=solid:0.5,0.5,0.25,0.3 gain=2 offset=0.1"
    # PIK (version 2 unless -m): the Colorspace (1: Rec. 2020, 2: ACES AP0, 3: ACES AP1) also
    # gives the luminance of the Soft Color screen and inside replace colors, and the conversion of
    # Bg for Use Bg Luminance/Chroma; version 1 always used Rec. 709 there, and is kept so that old
    # projects render the same. A partial key (Clip Black/White), a colored alpha bias and replace
    # colors, and an inside mask.
    "PIK 1 AP0 soft colors|net.sf.openfx.PIK|general|float|mean=0.3371,0.2247,1.0113,0.5||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=solid:0.15,0.65,0.2,1 -i Bg=none screenType=0 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenClipMin=0.1 screenClipMax=0.6 colorspace=2 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9"
    "PIK AP0 soft colors|net.sf.openfx.PIK|general|float|mean=0.4982,0.3321,1.4946,0.5||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=solid:0.15,0.65,0.2,1 -i Bg=none screenType=0 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenClipMin=0.1 screenClipMax=0.6 colorspace=2 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"
    # the same with screenType=2 (Pick) and Rec. 2020
    "PIK 1 Rec.2020 soft colors|net.sf.openfx.PIK|general|float|mean=0.2435,0.2943,0.1309,0.52||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9"
    "PIK Rec.2020 soft colors|net.sf.openfx.PIK|general|float|mean=0.2319,0.29,0.128,0.52||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"
    # Rec. 709, or neutral (gray) replace colors: version 2 renders as version 1
    "PIK Rec.709 soft colors|net.sf.openfx.PIK|general|float|mean=0.2518,0.2974,0.133,0.52||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=0 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"
    "PIK AP0 gray soft colors|net.sf.openfx.PIK|general|float|mean=0.258,0.2649,0.2717,0.5||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=2 alphaBias=0.5,0.5,0.5 screenReplaceColor=0.7,0.7,0.7 insideReplaceColor=0.4,0.4,0.4 rgbal=0"
    # ACES AP0: bluish replace colors have a tiny or negative AP0 luminance (0,0.1,1: 6.7e-4;
    # 0,0.099,1 and 0,0,1: negative), which gave huge or negated colors (means of 14.5 and -219):
    # they are normalized with their Rec. 709 luminance, as in version 1
    "PIK AP0 bluish soft colors|net.sf.openfx.PIK|general|float|mean=0.0275,0.194,1.6536,0.5||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=2 screenReplaceColor=0,0.1,1 insideReplaceColor=0,0.099,1 rgbal=0"
    "PIK AP0 blue soft colors|net.sf.openfx.PIK|general|float|mean=0.0275,0.0343,3.2353,0.5||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=2 screenReplaceColor=0,0,1 insideReplaceColor=0,0,1 rgbal=0"
    # Use Bg Luminance and Chroma: version 2 converts Bg with the Colorspace too (version 1:
    # always Rec. 709), so that Rec. 2020 differs and Rec. 709 is the same
    "PIK 1 Rec.2020 Bg lum/chroma|net.sf.openfx.PIK|general|float|mean=0.4303,0.392,0.2097,0.52||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=solid:0.6,0.3,0.2,1 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 ubl=1 ubc=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9"
    "PIK Rec.2020 Bg lum/chroma|net.sf.openfx.PIK|general|float|mean=0.4695,0.3811,0.1991,0.52||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=solid:0.6,0.3,0.2,1 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=1 ubl=1 ubc=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"
    "PIK Rec.709 Bg lum/chroma|net.sf.openfx.PIK|general|float|mean=0.5012,0.3865,0.2059,0.52||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=solid:0.6,0.3,0.2,1 -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none screenType=2 color=0.1,0.9,0.15 screenClipMin=0.1 screenClipMax=0.6 colorspace=0 ubl=1 ubc=1 alphaBias=0.2,0.8,0.3 screenReplaceColor=0.8,0.3,0.2 insideReplaceColor=0.3,0.2,0.9 rgbal=0"
    # show=2 (Clean Plate) with a Pick screen: the screen color divided by the alpha bias, which
    # is always normalized with Rec. 709, so that all versions and colorspaces give the same output
    # Clean Plate with C disconnected and a screen type other than Pick: transparent black (#328)
    "PIK clean plate C disconnected|net.sf.openfx.PIK|general|float|notidentity+mean=0,0,0,0||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=1 show=2"
    "PIK 1 clean plate C disconnected|net.sf.openfx.PIK|general|float|notidentity+mean=0,0,0,0||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=1 show=2"
    "PIK 1 AP1 clean plate|net.sf.openfx.PIK|general|float|mean=0.3182,0.7158,0.3182,1||-m 1 -i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.9,0.15 colorspace=3 alphaBias=0.2,0.8,0.3 show=2"
    "PIK AP1 clean plate|net.sf.openfx.PIK|general|float|mean=0.3182,0.7158,0.3182,1||-i Fg=solid:0.12,0.8,0.18,1 -i PFg=none -i C=none -i Bg=none -i InM=none -i OutM=none screenType=2 color=0.1,0.9,0.15 colorspace=3 alphaBias=0.2,0.8,0.3 show=2 rgbal=0"
    # render scale 0.5 (the means are those of the full-scale renders), tiles
    # (--window: the same pixels as the full render), and a fractional time
    "Radial 2 scale 0.5|net.sf.openfx.Radial|general|*|mean=0.231,0.231,0.231,0.231||-m 2 -i Source=none -i Mask=none --scale 0.5"
    "Radial scale 0.5|net.sf.openfx.Radial|general|*|nonconst||-i Source=none -i Mask=none --scale 0.5"
    # Radial (softness 0) and Rectangle (a 200x200 shape at 100,100) over a solid Source: Invert draws Color 0 (black and
    # transparent) inside and Color 1 (white) outside; Premultiply sets the Source RGB to black outside of the
    # shape (with nothing drawn), or inside with Invert; Replace draws on black in the drawn channels (here inside
    # and outside). With Replace and an opaque Source, the output is premultiplied (UnPremultiplied without Replace).
    # Expand RoD with a connected Source (#533), as Rectangle below: Radial 3 gives the union of the Source RoD and
    # the ellipse's bounding box, with no transparent 1-pixel border; version 2 kept the border
    "Radial expand RoD over Source|net.sf.openfx.Radial|general|*|bounds=90,100,450,300||-i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Radial 2 expand RoD over Source|net.sf.openfx.Radial|general|*|bounds=90,99,451,301||-m 2 -i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Radial invert inside|net.sf.openfx.Radial|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 invert=1 --frames 0 --window 199,199,201,201"
    "Radial invert outside|net.sf.openfx.Radial|general|*|mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 invert=1 --frames 0 --window 400,400,410,410"
    "Radial premultiply outside|net.sf.openfx.Radial|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0,0,0,0 premultiply=1 --frames 0 --window 400,400,410,410"
    "Radial premultiply invert inside|net.sf.openfx.Radial|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 199,199,201,201"
    "Radial premultiply invert outside|net.sf.openfx.Radial|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 400,400,410,410"
    "Radial replace inside|net.sf.openfx.Radial|general|*|mean=0.2,0.2,0.2,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 199,199,201,201"
    "Radial replace outside|net.sf.openfx.Radial|general|*|notidentity+mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 400,400,410,410"
    "Radial premultiply replace opaque|net.sf.openfx.Radial|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1"
    "Radial premultiply opaque|net.sf.openfx.Radial|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1"
    "Rectangle invert inside|net.sf.openfx.Rectangle|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 invert=1 --frames 0 --window 199,199,201,201"
    "Rectangle invert outside|net.sf.openfx.Rectangle|general|*|mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 invert=1 --frames 0 --window 400,400,410,410"
    "Rectangle premultiply outside|net.sf.openfx.Rectangle|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0,0,0,0 premultiply=1 --frames 0 --window 400,400,410,410"
    "Rectangle premultiply invert inside|net.sf.openfx.Rectangle|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 199,199,201,201"
    "Rectangle premultiply invert outside|net.sf.openfx.Rectangle|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 400,400,410,410"
    # Expand RoD with a connected Source (#533): a rectangle that reaches the Source bottom and top edges and passes
    # its right edge (Source canonical 96,100,384,300, rectangle 192,100,480,300; PAR 16/15). Version 3 gives the
    # union of both, with no transparent 1-pixel border around the rectangle; version 2 kept the border
    "Rectangle expand RoD over Source|net.sf.openfx.Rectangle|general|*|bounds=90,100,450,300||-i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Rectangle 2 expand RoD over Source|net.sf.openfx.Rectangle|general|*|bounds=90,99,451,301||-m 2 -i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Rectangle replace inside|net.sf.openfx.Rectangle|general|*|mean=0.2,0.2,0.2,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 199,199,201,201"
    "Rectangle replace outside|net.sf.openfx.Rectangle|general|*|notidentity+mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 400,400,410,410"
    "Rectangle premultiply replace opaque|net.sf.openfx.Rectangle|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1"
    "Rectangle premultiply opaque|net.sf.openfx.Rectangle|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1"
    # Premultiply in the softness: the Source RGB times the shape weight (0.399 here, the output with Color 1 white)
    "Rectangle 2 softness weight|net.sf.openfx.Rectangle|general|float|mean=0.399,0.399,0.399,0.399||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 --frames 0 --window 110,199,111,201"
    "Rectangle softness weight|net.sf.openfx.Rectangle|general|float|mean=0.4224,0.4224,0.4224,0.4224||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 --frames 0 --window 110,199,111,201"
    # Falloff (#288), Rectangle 2: t = 16.75/37.5 = 0.4467 across the Softness (40 canonical = 37.5 pixels; x 110.5 -
    # 93.75 pixels): Linear t, Smooth0 t^2(2-t), Smooth1 t(1+t(1-t)), Smooth t^2(3-2t) (Quadratic, its default, 2t^2 =
    # 0.399 above). Rectangle 3 spans one more pixel: t = (16.75 + 0.5)/(37.5 + 1) = 0.4481, and Smooth is its default.
    "Rectangle 2 falloff linear|net.sf.openfx.Rectangle|general|float|mean=0.4467,0.4467,0.4467,0.4467+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=1 --frames 0 --window 110,199,111,201"
    "Rectangle falloff linear|net.sf.openfx.Rectangle|general|float|mean=0.4481,0.4481,0.4481,0.4481+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=1 --frames 0 --window 110,199,111,201"
    "Rectangle 2 falloff smooth0|net.sf.openfx.Rectangle|general|float|mean=0.3099,0.3099,0.3099,0.3099+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=2 --frames 0 --window 110,199,111,201"
    "Rectangle falloff smooth0|net.sf.openfx.Rectangle|general|float|mean=0.3116,0.3116,0.3116,0.3116+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=2 --frames 0 --window 110,199,111,201"
    "Rectangle 2 falloff smooth1|net.sf.openfx.Rectangle|general|float|mean=0.5571,0.5571,0.5571,0.5571+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=3 --frames 0 --window 110,199,111,201"
    "Rectangle falloff smooth1|net.sf.openfx.Rectangle|general|float|mean=0.5589,0.5589,0.5589,0.5589+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=3 --frames 0 --window 110,199,111,201"
    "Rectangle 2 falloff smooth|net.sf.openfx.Rectangle|general|float|mean=0.4203,0.4203,0.4203,0.4203+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=4 --frames 0 --window 110,199,111,201"
    "Rectangle falloff smooth|net.sf.openfx.Rectangle|general|float|mean=0.4224,0.4224,0.4224,0.4224+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=4 --frames 0 --window 110,199,111,201"
    # Radial, center (187, 199.5) and radius (93.75, 100) in pixels: Radial 2 takes pixel (187, 279) at the normalized
    # distance 0.79 (its corner nearest to the center, 278.5 - 199.5 = 79), t = (1 - 0.79) / Softness 1 = 0.21;
    # Radial 3 at its center, 0.795, t = 0.205: Quadratic 2t^2, Linear t, Smooth0 t^2(2-t), Smooth1 t(1+t(1-t)),
    # Smooth t^2(3-2t) (the default of Radial 3)
    "Radial 2 falloff quadratic|net.sf.openfx.Radial|general|float|mean=0.0882,0.0882,0.0882,0.0882+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 --frames 0 --window 187,279,188,280"
    "Radial falloff default|net.sf.openfx.Radial|general|float|mean=0.1088,0.1088,0.1088,0.1088+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 --frames 0 --window 187,279,188,280"
    "Radial falloff quadratic|net.sf.openfx.Radial|general|float|mean=0.0841,0.0841,0.0841,0.0841+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=0 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff linear|net.sf.openfx.Radial|general|float|mean=0.21,0.21,0.21,0.21+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 --frames 0 --window 187,279,188,280"
    "Radial falloff linear|net.sf.openfx.Radial|general|float|mean=0.205,0.205,0.205,0.205+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff smooth0|net.sf.openfx.Radial|general|float|mean=0.0789,0.0789,0.0789,0.0789+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=2 --frames 0 --window 187,279,188,280"
    "Radial falloff smooth0|net.sf.openfx.Radial|general|float|mean=0.0754,0.0754,0.0754,0.0754+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=2 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff smooth1|net.sf.openfx.Radial|general|float|mean=0.2448,0.2448,0.2448,0.2448+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=3 --frames 0 --window 187,279,188,280"
    "Radial falloff smooth1|net.sf.openfx.Radial|general|float|mean=0.2384,0.2384,0.2384,0.2384+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=3 --frames 0 --window 187,279,188,280"
    # Invert swaps the colors: 1 - t with Linear (0.79 in Radial 2, 0.795 in Radial 3)
    "Radial 2 falloff linear invert|net.sf.openfx.Radial|general|float|mean=0.79,0.79,0.79,0.79+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 invert=1 --frames 0 --window 187,279,188,280"
    "Radial falloff linear invert|net.sf.openfx.Radial|general|float|mean=0.795,0.795,0.795,0.795+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 invert=1 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff smooth|net.sf.openfx.Radial|general|float|mean=0.1138,0.1138,0.1138,0.1138+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=4 --frames 0 --window 187,279,188,280"
    "Radial falloff smooth|net.sf.openfx.Radial|general|float|mean=0.1088,0.1088,0.1088,0.1088+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=4 --frames 0 --window 187,279,188,280"
    "Rectangle 2 premultiply softness|net.sf.openfx.Rectangle|general|*|mean=0.1995,0.1995,0.1995,1||-m 2 -i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=40 color1=0,0,0,0 premultiply=1 --frames 0 --window 110,199,111,201"
    # Rectangle 3 with Corner Radius 40 (37.5 x 40 pixels): the straight edges keep the Softness of the rectangle
    # (pixel 110 at mid-height: 0.4224, as without a radius); in the corner, pixel (115, 120) is at d = 0.6435 of the
    # corner ellipse (u = (37.5 - 21.75)/37.5, v = (40 - 20.5)/40), 13.89 pixels inside it along its radius, over a
    # Softness of 38.88 pixels there (37.5 and 40 weighted by |u| r.x and |v| r.y): Smooth((13.89 + 0.5)/(38.88 + 1))
    # = 0.2965, less than the weight of the straight edges (0.3192)
    "Rectangle corner radius edge|net.sf.openfx.Rectangle|general|float|mean=0.4224,0.4224,0.4224,0.4224+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 cornerRadius=40,40 --frames 0 --window 110,199,111,201"
    "Rectangle corner radius corner|net.sf.openfx.Rectangle|general|float|mean=0.2965,0.2965,0.2965,0.2965+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 cornerRadius=40,40 --frames 0 --window 115,120,116,121"
    "Rectangle premultiply softness|net.sf.openfx.Rectangle|general|*|mean=0.2112,0.2112,0.2112,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=40 color1=0,0,0,0 premultiply=1 --frames 0 --window 110,199,111,201"
    # Extent = Format with no Source: the RoD is the format, also when only Color 0 is not black (here with Invert)
    "Radial 2 format invert|net.sf.openfx.Radial|general|*|nonconst+mean=0.769,0.769,0.769,0.769||-m 2 -i Source=none -i Mask=none extent=0 invert=1"
    "Radial format invert|net.sf.openfx.Radial|general|*|nonconst||-i Source=none -i Mask=none extent=0 invert=1"
    # Rectangle: the shape is the format, with a softness so that Invert draws Color 1 near its edges (it was an
    # empty RoD, a constant output)
    "Rectangle format invert|net.sf.openfx.Rectangle|general|*|nonconst||-i Source=none -i Mask=none extent=0 softness=50 invert=1"
    # a coloured transparent Color 0 (red) is drawn outside: the output is not premultiplied
    "Rectangle premultiply replace red color0|net.sf.openfx.Rectangle|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1"
    "Radial premultiply replace red color0|net.sf.openfx.Radial|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1"
    # with Invert, Color 0 (red) is drawn inside, where the alpha is 0: not premultiplied; a red Color 1 is drawn
    # outside, where the alpha is 1: premultiplied
    "Radial premultiply replace invert red color0|net.sf.openfx.Radial|general|*|premult=UnPreMultiplied||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1 invert=1"
    "Radial premultiply replace invert red color1|net.sf.openfx.Radial|general|*|premult=PreMultiplied||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color1=1,0,0,1 premultiply=1 replace=1 invert=1"
    # R is not drawn: the red of Color 0 does not count
    "Radial premultiply replace red color0 R off|net.sf.openfx.Radial|general|*|premult=PreMultiplied||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1 NatronOfxParamProcessR=0"
    "Transform scale 0.5|net.sf.openfx.TransformPlugin|filter|float|mean=0.31,0.31,0.31,0.31||-i Source=checker:32 rotate=30 scale=0.8,0.8 --scale 0.5"
    # Hosts without normalised defaults (OFX 1.1 hosts such as VEGAS, and DaVinci Resolve; hostDemo
    # --no-normalised-defaults): the default center (0.5, 0.5) is moved to the middle of the 768x576
    # (canonical) project, not left at the bottom left corner, and Center Changed stays off (issue #66,
    # SupportExt ofxsTransformDenormaliseDefaults). hostDemo sends no instanceChanged from
    # createInstance, so the Center Changed restore is not exercised here. A host with normalised
    # defaults gives the same center. A center set by the user stays (hostDemo sets it after
    # createInstance, as a user edit, so Center Changed is on).
    "Transform center, no normalised defaults|net.sf.openfx.TransformPlugin|filter|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 --frames 0 --no-normalised-defaults"
    "Transform center, normalised defaults|net.sf.openfx.TransformPlugin|filter|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 --frames 0"
    "Transform center set, no normalised defaults|net.sf.openfx.TransformPlugin|filter|float|value:center=100,50+value:transformCenterChanged=1||-i Source=checker:32 center=100,50 --frames 0 --no-normalised-defaults"
    "TransformMasked center, no normalised defaults|net.sf.openfx.TransformMaskedPlugin|general|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 -i Mask=none --frames 0 --no-normalised-defaults"
    "DirBlur center, no normalised defaults|net.sf.openfx.DirBlur|general|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 -i Mask=none --frames 0 --no-normalised-defaults"
    "GodRays center, no normalised defaults|net.sf.openfx.GodRays|filter|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 --frames 0 --no-normalised-defaults"
    "GodRays center set, no normalised defaults|net.sf.openfx.GodRays|filter|float|value:center=100,50+value:transformCenterChanged=1||-i Source=checker:32 center=100,50 --frames 0 --no-normalised-defaults"
    # A user edit of Premult (or of a channel) sets the secret premultChanged (processChanged) flag, so a
    # later Source connection keeps the value (#460). hostDemo connects the clips before setting the
    # params and sends no clip instanceChanged, so the connection itself is not exercised here (#462).
    "Quantize premult not edited|net.sf.openfx.Quantize|filter|float|value:premultChanged=0||-i Source=checker:32 --frames 0"
    "Quantize premult edited|net.sf.openfx.Quantize|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
    "PLogLin premult edited|net.sf.openfx.PLogLin|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
    "Log2Lin premult edited|net.sf.openfx.Log2Lin|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
    "Clamp channels not edited|net.sf.openfx.Clamp|filter|float|value:processChanged=0||-i Source=checker:32 --frames 0"
    "Clamp A edited|net.sf.openfx.Clamp|filter|float|value:NatronOfxParamProcessA=0+value:processChanged=1||-i Source=checker:32 NatronOfxParamProcessA=0 --frames 0"
    "ClipTest A edited|net.sf.openfx.ClipTestPlugin|filter|float|value:NatronOfxParamProcessA=1+value:processChanged=1||-i Source=checker:32 NatronOfxParamProcessA=1 --frames 0"
    # CornerPin "Set to input format" (#270): the "from" points are the input format (hostDemo's
    # PAL SD, 768x576 canonical; the project on OFX 1.4 hosts, the same here), not its RoD (rod:);
    # "Set to input rod" still copies the RoD
    "CornerPin set to input format|net.sf.openfx.CornerPinPlugin|filter|float|value:from1=0,0+value:from2=768,0+value:from3=768,576+value:from4=0,576||-i Source=rod:10,20,300,200 -s setToInputFormat --frames 0"
    # a 64x48 PFM at (100,50): its format (in canonical coordinates, x times the PAR 768/720) is not the project's
    "CornerPin set to input format, file|net.sf.openfx.CornerPinPlugin|filter|float|value:from1=106.666667,50+value:from2=174.933333,50+value:from3=174.933333,98+value:from4=106.666667,98||-i Source=file:autocrop.pfm@100,50 -s setToInputFormat --frames 0"
    "CornerPin set to input rod|net.sf.openfx.CornerPinPlugin|filter|float|value:from1=10,20+value:from2=300,20+value:from3=300,200+value:from4=10,200||-i Source=rod:10,20,300,200 -s setToInputRod --frames 0"
    # Lanczos4, Lanczos6, Sinc4 (#270): the impulse translated by 0.25 in y (the x weights are 1 and 0),
    # so each output pixel is one weight of the kernel at d = 0.75, divided by the sum of the
    # truncated kernel: Lanczos4 -0.08388 0.86861 0.233 -0.01773 (rows 31-34),
    # Lanczos6 0.03011 -0.13327 0.89277 0.27101 -0.068 0.00738 (rows 30-35), Sinc4 -0.20192 1.00962
    # 0.33654 -0.14423 (rows 31-34); with Clamp in version 1, each 1D pass is clamped to its two nearest pixels;
    # in version 2, Clamp sets the negative values to 0 and keeps the overshoot above 1, with Deringing each 1D
    # pass is clamped to the range of the values it read (#571)
    "Transform Lanczos4 impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.86861,0.86861,0.86861,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos4 --frames 0 --window 32,32,33,33"
    "Transform Lanczos4 impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=-0.08388,-0.08388,-0.08388,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos4 --frames 0 --window 32,31,33,32"
    "Transform Lanczos6 impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.89277,0.89277,0.89277,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos6 --frames 0 --window 32,32,33,33"
    "Transform Lanczos6 impulse row 30|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.03011,0.03011,0.03011,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos6 --frames 0 --window 32,30,33,31"
    "Transform Sinc4 impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1.00962,1.00962,1.00962,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 --frames 0 --window 32,32,33,33"
    "Transform Sinc4 impulse row 34|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=-0.14423,-0.14423,-0.14423,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 --frames 0 --window 32,34,33,35"
    "Transform 1 Sinc4 clamp impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1,1,1,1||-m 1 -i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,32,33,33"
    "Transform 1 Sinc4 clamp impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-m 1 -i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,31,33,32"
    "Transform Sinc4 clamp impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1.00962,1.00962,1.00962,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,32,33,33"
    "Transform Sinc4 clamp impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,31,33,32"
    "Transform Sinc4 deringing impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 deringing=1 --frames 0 --window 32,32,33,33"
    "Transform Sinc4 deringing impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 deringing=1 --frames 0 --window 32,31,33,32"
    # the 2- and 4-tap filters, the same impulse: row 32 is the weight of the next pixel at d = 0.75, row 33
    # that of the current one, times the x weight of the current pixel at d = 0 (1, but 8/9 for Mitchell,
    # 2/3 for Parzen and 1/2 for Notch, which do not interpolate): the formulas of ofxsFilter.h. Transform
    # renders this translation in two separable passes; IDistort, with a constant UV of (0, -0.25) (uvOffset
    # subtracts 0.25), samples each pixel with ofxsFilterInterpolate2D (four channels at once, float RGBA)
    "Transform Bilinear impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.75,0.75,0.75,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Bilinear --frames 0 --window 32,32,33,33"
    "Transform Bilinear impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Bilinear --frames 0 --window 32,33,33,34"
    "Transform Keys impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.86719,0.86719,0.86719,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Keys --frames 0 --window 32,32,33,33"
    "Transform Keys impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.22656,0.22656,0.22656,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Keys --frames 0 --window 32,33,33,34"
    "Transform Simon impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.87891,0.87891,0.87891,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Simon --frames 0 --window 32,32,33,33"
    "Transform Simon impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.26172,0.26172,0.26172,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Simon --frames 0 --window 32,33,33,34"
    "Transform Rifman impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.89062,0.89062,0.89062,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Rifman --frames 0 --window 32,32,33,33"
    "Transform Rifman impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.29688,0.29688,0.29688,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Rifman --frames 0 --window 32,33,33,34"
    "Transform Mitchell impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.69522,0.69522,0.69522,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Mitchell --frames 0 --window 32,32,33,33"
    "Transform Mitchell impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.22762,0.22762,0.22762,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Mitchell --frames 0 --window 32,33,33,34"
    "Transform Parzen impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.40799,0.40799,0.40799,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Parzen --frames 0 --window 32,32,33,33"
    "Transform Parzen impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.21007,0.21007,0.21007,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Parzen --frames 0 --window 32,33,33,34"
    "Transform Notch impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.24219,0.24219,0.24219,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Notch --frames 0 --window 32,32,33,33"
    "Transform Notch impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.17969,0.17969,0.17969,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Notch --frames 0 --window 32,33,33,34"
    "IDistort Bilinear impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.75,0.75,0.75,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Bilinear clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Bilinear impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Bilinear clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Keys impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.86719,0.86719,0.86719,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Keys clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Keys impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.22656,0.22656,0.22656,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Keys clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Simon impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.87891,0.87891,0.87891,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Simon clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Simon impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.26172,0.26172,0.26172,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Simon clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Rifman impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.89062,0.89062,0.89062,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Rifman clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Rifman impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.29688,0.29688,0.29688,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Rifman clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Mitchell impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.69522,0.69522,0.69522,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Mitchell clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Mitchell impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.22762,0.22762,0.22762,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Mitchell clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Parzen impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.40799,0.40799,0.40799,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Parzen clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Parzen impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.21007,0.21007,0.21007,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Parzen clamp=0 --frames 0 --window 32,33,33,34"
    "IDistort Notch impulse|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.24219,0.24219,0.24219,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Notch clamp=0 --frames 0 --window 32,32,33,33"
    "IDistort Notch impulse row 33|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.17969,0.17969,0.17969,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0,0,1 -i Mask=none uvOffset=0,0.25 filter=Notch clamp=0 --frames 0 --window 32,33,33,34"
    # a constant image stays constant (the weights sum to 1), also through CornerPin, Card3D and Reformat
    "Transform Lanczos6 rotate solid|net.sf.openfx.TransformPlugin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 rotate=30 filter=Lanczos6 --frames 0 --window 200,200,400,300"
    "CornerPin Sinc4 solid|net.sf.openfx.CornerPinPlugin|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 filter=Sinc4 to2=700,30 --frames 0 --window 200,200,400,300"
    "Card3D Lanczos4 solid|net.sf.openfx.Card3D|filter|float|multipar=true+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 filter=Lanczos4 cardRotate=0,0,10 --frames 0 --window 300,250,400,300"
    "Reformat Lanczos6 scale 0.5 solid|net.sf.openfx.Reformat|filter|float|multipar=true+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 reformatType=Scale reformatScale=0.5,0.5 filter=Lanczos6 --frames 0 --window 100,100,200,200"
    # Downscale Filtering (#270, #493): a 1-pixel checker scaled by 0.4 aliases with the supersampling
    # (Supersampling: 0.474 to 0.526); with Exact, the kernel widened by 2.5, it is uniform grey (0.4996 to 0.5004)
    "Transform prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|range=0.499,0.501||-i Source=checker:1 scale=0.4,0.4 downscaleFiltering=Exact --frames 0 --window 300,250,340,290"
    "Transform no prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.005+max=0.5263,0.5263,0.5263,0.5263||-i Source=checker:1 scale=0.4,0.4 downscaleFiltering=Supersampling --frames 0 --window 300,250,340,290"
    # Downscale Filtering is Exact (1) by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling (0) in DirBlur and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493); Transform 1 at Scale 0.4 aliases as "Transform no prefilter scale 0.4
    # checker"
    "Transform default prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|range=0.499,0.501+value:downscaleFiltering=1||-i Source=checker:1 scale=0.4,0.4 --frames 0 --window 300,250,340,290"
    "Transform 1 default no prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.005+max=0.5263,0.5263,0.5263,0.5263+value:downscaleFiltering=0||-m 1 -i Source=checker:1 scale=0.4,0.4 --frames 0 --window 300,250,340,290"
    "TransformMasked default prefilter|net.sf.openfx.TransformMaskedPlugin|general|float|value:downscaleFiltering=1||-i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "TransformMasked 1 default no prefilter|net.sf.openfx.TransformMaskedPlugin|general|float|value:downscaleFiltering=0||-m 1 -i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "DirBlur default no prefilter|net.sf.openfx.DirBlur|general|float|value:downscaleFiltering=0||-i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "CornerPin default prefilter|net.sf.openfx.CornerPinPlugin|filter|float|value:downscaleFiltering=1||-i Source=checker:1 --frames 0 --window 300,250,340,290"
    "CornerPin 1 default no prefilter|net.sf.openfx.CornerPinPlugin|filter|float|value:downscaleFiltering=0||-m 1 -i Source=checker:1 --frames 0 --window 300,250,340,290"
    "CornerPinMasked default prefilter|net.sf.openfx.CornerPinMaskedPlugin|general|float|value:downscaleFiltering=1||-i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "CornerPinMasked 1 default no prefilter|net.sf.openfx.CornerPinMaskedPlugin|general|float|value:downscaleFiltering=0||-m 1 -i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "Card3D default prefilter scale 0.4 checker|net.sf.openfx.Card3D|filter|float|range=0.499,0.501+value:downscaleFiltering=1||-i Source=checker:1 cardUniformScale=0.4 --frames 0 --window 300,250,340,290"
    "Card3D 1 default no prefilter|net.sf.openfx.Card3D|filter|float|value:downscaleFiltering=0||-m 1 -i Source=checker:1 --frames 0 --window 300,250,340,290"
    "Reformat default prefilter scale 0.4 checker|net.sf.openfx.Reformat|filter|float|range=0.499,0.501+value:downscaleFiltering=1||-i Source=checker:1 reformatType=Scale reformatScale=0.4,0.4 --frames 0 --window 100,100,140,140"
    "Reformat 2 default no prefilter|net.sf.openfx.Reformat|filter|float|value:downscaleFiltering=0||-m 2 -i Source=checker:1 --frames 0 --window 100,100,140,140"
    "Reformat 1 default no prefilter|net.sf.openfx.Reformat|filter|float|value:downscaleFiltering=0||-m 1 -i Source=checker:1 --frames 0 --window 100,100,140,140"
    # CornerPin with two pins (#270): version 2 maps them with a similarity of the pixel grid, version 1
    # with a similarity of canonical coordinates. (0,0) and (768,0) to (0,0) and (0,768) on the PAL input
    # (PAR 768/720): a rotation by 90 degrees, with a scale of 768/720 in pixels (the output RoD is
    # x -614.4..0, y 0..768 pixels) or of 1 in canonical coordinates (x -540..0 pixels, y 0..768),
    # one more pixel on each side for the filter (except y1, clipped by the window at 0); in pixels, version 1
    # scales the image down along one axis, so with Black Outside its RoD grows by one more pixel on each side,
    # where the edges fade (https://github.com/NatronGitHub/openfx-supportext/pull/387; it was -541,0,1,769)
    "CornerPin two pins pixel similarity|net.sf.openfx.CornerPinPlugin|filter|float|bounds=-616,0,1,769||-i Source=rod:0,0,768,576 enable3=0 enable4=0 from1=0,0 from2=768,0 to1=0,0 to2=0,768 --frames 0 --window -700,0,10,800"
    "CornerPin 1 two pins canonical similarity|net.sf.openfx.CornerPinPlugin|filter|float|bounds=-542,0,2,770||-m 1 -i Source=rod:0,0,768,576 enable3=0 enable4=0 from1=0,0 from2=768,0 to1=0,0 to2=0,768 --frames 0 --window -700,0,10,800"
    "Reformat prefilter scale 0.4 checker|net.sf.openfx.Reformat|filter|float|range=0.499,0.501||-i Source=checker:1 reformatType=Scale reformatScale=0.4,0.4 downscaleFiltering=Exact --frames 0 --window 100,100,140,140"
    # Feline also blurs it, less than Exact (EWA's Gaussian is narrower than the widened Cubic): 0.4904
    # to 0.5096, about a third of the supersampling's aliasing; the maximum and the value of the choice
    # (2) tell it from Exact (0.5004) and Off (0.5263)
    "Transform feline scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.0005+max=0.5096,0.5096,0.5096,0.5096+range=0.49,0.51+value:downscaleFiltering=2||-i Source=checker:1 scale=0.4,0.4 downscaleFiltering=Feline --frames 0 --window 300,250,340,290"
    "Transform prefilter tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Exact --frames 0 --window 250,200,450,330"
    # tiled renders are the same as the full render with the prefilter (the RoI covers the widened
    # kernel): anisotropic scale and rotation with the PAR of the PAL input, a perspective CornerPin,
    # DirBlur (always the blurred path), motion blur, Lanczos6 near the image edge, render scale 0.5
    # (the RoI divides by it), Reformat and Card3D (projective: the RoI takes the 16x cap)
    "Transform prefilter scale 0.5 tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.4 rotate=30 filter=Lanczos4 downscaleFiltering=Exact --scale 0.5 --frames 0 --window 140,110,210,165"
    "Reformat prefilter tile|net.sf.openfx.Reformat|filter|float|nonconst+tile||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 40,40,160,140"
    "Card3D prefilter tile|net.sf.openfx.Card3D|filter|float|nonconst+tile||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 downscaleFiltering=Exact --frames 0 --window 300,220,420,330"
    "Card3D feline tile|net.sf.openfx.Card3D|filter|float|nonconst+tile||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 downscaleFiltering=Feline --frames 0 --window 300,220,420,330"
    "Transform prefilter rotate scale tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.25,0.6 rotate=45 filter=Cubic downscaleFiltering=Exact --frames 0 --window 280,220,420,330"
    "CornerPin prefilter perspective tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Lanczos4 downscaleFiltering=Exact --frames 0 --window 320,210,440,300"
    # the two-pass (separable) prefilter of the axis-swapped transforms, in tiles: Reformat's Turn and a
    # Transform rotation by 90 degrees (https://github.com/NatronGitHub/openfx-supportext/pull/291)
    "Reformat prefilter turn tile|net.sf.openfx.Reformat|filter|float|nonconst+tile||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 turn=1 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 40,40,160,140"
    "Transform prefilter rotate 90 tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=90 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 290,200,430,380"
    # Feline (https://github.com/NatronGitHub/openfx-supportext/pull/332), in tiles: a rotated
    # anisotropic scale (rendered lazily) and a perspective (per pixel); the source RoI grows by its reach
    "Transform feline tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Feline --frames 0 --window 250,200,450,330"
    "Transform feline skew tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 skewX=1 scale=0.5,0.5 filter=Cubic downscaleFiltering=Feline --frames 0 --window 280,220,420,330"
    "CornerPin feline perspective tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Lanczos4 downscaleFiltering=Feline --frames 0 --window 320,210,440,300"
    # Rows (https://github.com/NatronGitHub/openfx-supportext/pull/349), the fourth option (index 3), in
    # each plug-in of the family: its kernels sum to 1, so a rotated solid stays solid inside the image,
    # and tiles (rendered from their RoI) match the full render
    "Transform rows rotate solid|net.sf.openfx.TransformPlugin|filter|float|value:downscaleFiltering=3+tol=1e-5+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 rotate=30 filter=Lanczos6 downscaleFiltering=Rows --frames 0 --window 300,250,420,330"
    "Transform rows tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Rows --frames 0 --window 250,200,450,330"
    "CornerPin rows perspective tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Mitchell downscaleFiltering=Rows --frames 0 --window 320,210,440,300"
    "Card3D rows tile|net.sf.openfx.Card3D|filter|float|nonconst+tile||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 downscaleFiltering=Rows --frames 0 --window 300,220,420,330"
    # Regression (https://github.com/NatronGitHub/openfx-supportext/pull/291): the linear part of a
    # rotation by 180 or 270 degrees is exactly axis-aligned (cos and sin rounded to 6e-17, not 0, gave
    # a slightly rotated matrix). The translation carried the rounding of sin and cos until the exact
    # quarter turns of https://github.com/NatronGitHub/openfx-supportext/issues/296; each case says how
    # its ties depended on it:
    # - Impulse, rotation by 180 about the origin at scale 1/4: no translation (with the default centre,
    #   its rounding decided every tie before #296, see below), and every sample falls on a pixel corner of the 1-pixel checker
    #   with the same parity, 0 (SupportExt f0260a1 gave a mix of 0 and 1, mean 0.955);
    # - Box, rotation by 270 about 360.5,288, whole frame: the centre of the output column x=67 maps
    #   exactly onto the bottom edge of the source (fy = -0.5), where the inside test of
    #   ofxsFilterTransformPixel (bounds.y1 <= fy + 0.5) is a tie: inside, the column keeps its
    #   derivatives and Box integrates the source under it; outside, it is black. The exact transform
    #   is inside. SupportExt f0260a1's x-y term (-1.8e-16 (y+0.5)) put rows 343 and up outside (mean
    #   0.497226); the snapped matrix has none, and the rounding of the y translation
    #   (-72.49999999999994, +6e-14) kept the column inside. Since the exact quarter turns of
    #   https://github.com/NatronGitHub/openfx-supportext/issues/296, fy + 0.5 is exactly 0, the tie
    #   itself, and the column is inside, as for the exact transform (the same output, #473);
    # - Impulse, rotation by 180 about the default centre (the frame centre) at scale 1/4: every
    #   sample falls on a pixel corner (the source x is 1798 - 4 x), with the same parity, 0. Before the
    #   exact quarter turns, the rounding of the translation gave a mix of 0 and 1 (mean 0.975) (#473);
    # - Impulse, rotation by 90 about the frame centre: the bounds are the exact ones (the RoD x edges,
    #   94.9333 and 673.0667, are not ties) and the output is the rotated checker (no sample of this
    #   one falls on a source pixel edge: #492 doesn't change it);
    # - Impulse, rotation by 90 about the centre of a 32x32 image at PAR 16/15 (16 * 16/15, 16), as in
    #   tests/nuke: output columns 8 and 23 sample source rows 24 and 8 exactly on their bottom edge.
    #   The double rounding of the PAR put these positions just below the edge (23.999999999999996),
    #   and Impulse took rows 23 and 7 (0.734375 and 0.234375), unlike the tests/nuke reference; a
    #   position within 1e-9 pixel of an edge is now on it (SupportExt #334, #492).
    # Card3D builds its own rotations (Rotate, and the camera's Window Roll) with the same exact sine
    # and cosine (#473); with its defaults, it renders these as Transform does.
    "Transform rotate 180 scale 0.25 impulse checker|net.sf.openfx.TransformPlugin|filter|float|range=0,0||-i Source=checker:1 rotate=180 scale=0.25,0.25 center=0,0 filter=Impulse --frames 0 --window -100,-100,-60,-60"
    # Box, a quarter turn of checker:1: at the PAR of 16/15 it scales one axis down by 15/16, so with Black
    # Outside the RoD grows by Box's reach there and the edges fade
    # (https://github.com/NatronGitHub/openfx-supportext/pull/387): the mean over the RoD is 0.4945055 (it was
    # 0.4972376)
    "Transform rotate 270 box checker|net.sf.openfx.TransformPlugin|filter|float|tol=2e-6+mean=0.4945055,0.4945055,0.4945055,0.4945055||-i Source=checker:1 rotate=270 center=360.5,288 filter=Box --frames 0"
    "Transform rotate 180 scale 0.25 centred impulse checker|net.sf.openfx.TransformPlugin|filter|float|range=0,0+bounds=269,215,451,361||-i Source=checker:1 rotate=180 scale=0.25,0.25 filter=Impulse --frames 0"
    "Transform rotate 90 centred impulse checker|net.sf.openfx.TransformPlugin|filter|float|bounds=89,0,631,576+tol=1e-6+mean=0.4981550,0.4981550,0.4981550,0.4981550||-i Source=checker:1 rotate=90 filter=Impulse --frames 0"
    "Transform rotate 90 PAR tie impulse column 8|net.sf.openfx.TransformPlugin|filter|float|tol=1e-6+mean=0.765625,0.765625,0.765625,1||-i Source=file:vramp32.pfm rotate=90 center=17.066666666666666,16 filter=Impulse --frames 0 --window 8,4,9,28"
    "Transform rotate 90 PAR tie impulse column 23|net.sf.openfx.TransformPlugin|filter|float|tol=1e-6+mean=0.265625,0.265625,0.265625,1||-i Source=file:vramp32.pfm rotate=90 center=17.066666666666666,16 filter=Impulse --frames 0 --window 23,4,24,28"
    "Card3D rotate 90 PAR tie impulse column 8|net.sf.openfx.Card3D|filter|float|tol=1e-6+mean=0.765625,0.765625,0.765625,1||-i Source=file:vramp32.pfm format=Size size=34.13333333333333,32 cardRotate=0,0,90 filter=Impulse --frames 0 --window 8,4,9,28"
    "Card3D rotate 90 PAR tie impulse column 23|net.sf.openfx.Card3D|filter|float|tol=1e-6+mean=0.265625,0.265625,0.265625,1||-i Source=file:vramp32.pfm format=Size size=34.13333333333333,32 cardRotate=0,0,90 filter=Impulse --frames 0 --window 23,4,24,28"
    "Card3D rotate 180 scale 0.25 impulse checker|net.sf.openfx.Card3D|filter|float|range=0,0+bounds=269,215,451,361||-i Source=checker:1 cardRotate=0,0,180 cardUniformScale=0.25 filter=Impulse --frames 0"
    "Card3D rotate 90 impulse checker|net.sf.openfx.Card3D|filter|float|bounds=89,0,631,576+tol=1e-6+mean=0.4981550,0.4981550,0.4981550,0.4981550||-i Source=checker:1 cardRotate=0,0,90 filter=Impulse --frames 0"
    # Regression (SupportExt #257, fixed in #261): a transform that can't be computed renders black:
    # CornerPin with collinear "to" points (before: every pixel sampled the source at the origin, at
    # its black edge, which gave mean=0.0625,0.125,0.188,0.25 here)
    # https://github.com/NatronGitHub/openfx-supportext/pull/261
    "CornerPin collinear to points|net.sf.openfx.CornerPinPlugin|filter|float|mean=0,0,0,0+range=0,0||-i Source=solid:0.25,0.5,0.75,1 to1=100,100 to2=200,100 to3=300,100 to4=400,100 --frames 0"
    "DirBlur prefilter tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=20 downscaleFiltering=Exact --frames 0 --window 280,220,420,330"
    "Transform prefilter motion blur tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 -s scale@0=0.3,0.3 -s scale@1=0.2,0.2 -s rotate@0=0 -s rotate@1=10 motionBlur=1 downscaleFiltering=Exact --frames 0 --window 280,220,420,330"
    # Feline over many transforms (its RoI grows by its reach for each): DirBlur and motion blur, in
    # tiles. Motion Blur 0.25: 13 samples per pixel instead of up to 40 (the RoI is the same; 2 to 3
    # times faster, mostly in the full render that the tile is compared with)
    "DirBlur feline tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=20 motionBlur=0.25 downscaleFiltering=Feline --frames 0 --window 280,220,420,330"
    "Transform feline motion blur tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 -s scale@0=0.3,0.3 -s scale@1=0.2,0.2 -s rotate@0=0 -s rotate@1=10 motionBlur=0.25 downscaleFiltering=Feline --frames 0 --window 280,220,420,330"
    "Transform Lanczos6 edge tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:5 translate=3,2.5 rotate=10 filter=Lanczos6 --frames 0 --window 0,0,120,90"
    # Downscale Filtering Exact, Lanczos6, tiles against the full render
    # (https://github.com/NatronGitHub/openfx-supportext/issues/281): the source RoI of each tile comes
    # from the effect's own transform (https://github.com/NatronGitHub/openfx-supportext/pull/283).
    # Black Outside on: a tile from the corner of the RoD (black, outside the transformed image) across
    # the image corner (it is clipped to the RoD). Black Outside off: a tile over the image corner.
    # Regression (https://github.com/NatronGitHub/openfx-supportext/issues/273, fixed in
    # https://github.com/NatronGitHub/openfx-supportext/pull/286): with Black Outside off, a tile of
    # the RoD whose source RoI misses the source rendered black instead of repeating the source edge
    # (the RoI now reaches the nearest edge of the source). Transform: a corner of the RoD (the
    # bounding box of the rotated image) outside the image. The CornerPin case is in the loop after
    # the table ("CornerPin perspective black outside 0 top left corner tile").
    "Transform prefilter Lanczos6 black outside tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=15 filter=Lanczos6 downscaleFiltering=Exact black_outside=1 --frames 0 --window 0,0,300,250"
    "Transform prefilter Lanczos6 edge tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=15 filter=Lanczos6 downscaleFiltering=Exact black_outside=0 --frames 0 --window 230,180,330,260"
    "Transform prefilter Lanczos6 edge RoD corner tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=15 filter=Lanczos6 downscaleFiltering=Exact black_outside=0 --frames 0 --window 234,375,254,398"
    "CornerPin prefilter Lanczos6 black outside tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=250,200 to2=470,190 to3=460,380 to4=260,370 filter=Lanczos6 downscaleFiltering=Exact black_outside=1 --frames 0 --window 0,0,300,250"
    "CornerPin prefilter Lanczos6 edge tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=250,200 to2=470,190 to3=460,380 to4=260,370 filter=Lanczos6 downscaleFiltering=Exact black_outside=0 --frames 0 --window 230,180,330,260"
    # Extend Edges (#534, https://github.com/NatronGitHub/openfx-supportext/pull/346), off by default: with Black
    # Outside off, the RoD is the transformed source RoD, here the 720x576 source scaled by 0.5 about its centre
    # (180,144,540,432). Checked, the RoD also covers the source RoD (0,0,720,576), rendered as with Black Outside
    # off: the filters clamp their taps to the source's edge, so beyond each edge its edge pixels repeat and beyond
    # each corner a wedge takes the corner pixel's colour
    # (https://github.com/NatronGitHub/openfx-supportext/pull/380): a solid source gives a solid output, also in
    # the corners outside the transformed image, and a tile there matches the full render, a rotated checker
    # included. With Black Outside on, Extend Edges changes
    # nothing. hostDemo's pixel aspect ratio is 16/15, so a translation of 200 is 187.5 pixels (the RoD ends at
    # 908), and the CornerPin "to" points at x 200 and 560 are pixels 187.5 and 525.
    "Transform extend edges default off|net.sf.openfx.TransformPlugin|filter|float|value:extendEdges=0+bounds=180,144,540,432||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=0 --frames 0"
    "Transform extend edges scale 0.5|net.sf.openfx.TransformPlugin|filter|float|bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=0 extendEdges=1 --frames 0"
    "Transform extend edges corner|net.sf.openfx.TransformPlugin|filter|float|bounds=0,0,100,80+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=0 extendEdges=1 --frames 0 --window 0,0,100,80"
    "Transform extend edges translate|net.sf.openfx.TransformPlugin|filter|float|bounds=0,0,908,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 translate=200,0 black_outside=0 extendEdges=1 --frames 0 --window -100,-100,1100,700"
    "Transform extend edges tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile+bounds=0,0,200,150||-i Source=checker:3 scale=0.5,0.5 rotate=15 filter=Lanczos6 black_outside=0 extendEdges=1 --frames 0 --window 0,0,200,150"
    # (with Black Outside, the RoD of the image scaled down grows by the filter's reach, where its edges fade:
    # https://github.com/NatronGitHub/openfx-supportext/pull/387; it was 179,143,541,433)
    "Transform extend edges black outside|net.sf.openfx.TransformPlugin|filter|float|bounds=178,141,542,435||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=1 extendEdges=1 --frames 0"
    "TransformMasked extend edges scale 0.5|net.sf.openfx.TransformMaskedPlugin|general|float|value:extendEdges=1+bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none scale=0.5,0.5 black_outside=0 extendEdges=1 --frames 0"
    "CornerPin extend edges default off|net.sf.openfx.CornerPinPlugin|filter|float|value:extendEdges=0+bounds=187,150,525,430||-i Source=solid:0.25,0.5,0.75,1 to1=200,150 to2=560,150 to3=560,430 to4=200,430 black_outside=0 --frames 0"
    "CornerPin extend edges|net.sf.openfx.CornerPinPlugin|filter|float|bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 to1=200,150 to2=560,150 to3=560,430 to4=200,430 black_outside=0 extendEdges=1 --frames 0"
    "CornerPinMasked extend edges|net.sf.openfx.CornerPinMaskedPlugin|general|float|bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none to1=200,150 to2=560,150 to3=560,430 to4=200,430 black_outside=0 extendEdges=1 --frames 0"
    "CImgBlur scale 0.5|net.sf.cimg.CImgBlur|filter|float|mean=0.497,0.497,0.497,0.497||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0 --scale 0.5"
    # filter=2: Box (FIR). The default IIR filters have an infinite support, so
    # their tiles differ slightly (up to 0.003) from the full render.
    "CImgBlur tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0 filter=2 --frames 0 --window 100,100,300,250"
    # Mirror (#301): Source is a 768x100 strip (canonical; its pixels are 0) at y 100 to 200 of the 720x576 PAL
    # format: flipped around the format, it goes to y 576-200 to 576-100; around its RoD (the default), it stays.
    "Mirror flip around format|net.sf.openfx.Mirror|filter|float|bounds=0,376,720,476||-i Source=rod:0,100,768,200 flip=1 mirrorAround=0 --frames 0"
    "Mirror flip around RoD|net.sf.openfx.Mirror|filter|float|bounds=0,100,720,200||-i Source=rod:0,100,768,200 flip=1 --frames 0"
    # autocrop.pfm (64x48, its format in hostDemo) flopped: its white rectangle (x 10 to 42, y 8 to 24) goes to
    # x 22 to 54 (64 - 42 to 64 - 10)
    "Mirror flop around format|net.sf.openfx.Mirror|filter|*|mean=1,1,1,1||-i Source=file:autocrop.pfm flop=1 mirrorAround=0 --frames 0 --window 50,10,52,12"
    "Mirror flop around format outside|net.sf.openfx.Mirror|filter|*|mean=0,0,0,1||-i Source=file:autocrop.pfm flop=1 mirrorAround=0 --frames 0 --window 12,10,14,12"
    # a 96x576 strip (canonical) at x 96 to 192 of the 768x576 PAL format, flopped: x 768-192 to 768-96, i.e. pixels
    # 540 to 630 (x 720/768); around its RoD: pixels 90 to 180
    "Mirror flop strip around format|net.sf.openfx.Mirror|filter|float|bounds=540,0,630,576||-i Source=rod:96,0,192,576 flop=1 mirrorAround=0 --frames 0"
    "Mirror flop strip around RoD|net.sf.openfx.Mirror|filter|float|bounds=90,0,180,576||-i Source=rod:96,0,192,576 flop=1 --frames 0"
    # render scale 0.5, mirror65.pfm (65x8 pixels at that scale, white at x 0 to 9): flopped, pixel x goes to 64 - x,
    # so the white columns are 55 to 64. This checks the axis at a render scale with an odd image width; the format
    # (130 pixels at scale 1) still falls on whole pixels there, so the processor's black fill beyond the source is
    # not reached
    "Mirror flop around format, scale 0.5|net.sf.openfx.Mirror|filter|*|mean=1,1,1,1||-i Source=file:mirror65.pfm flop=1 mirrorAround=0 --scale 0.5 --frames 0 --window 60,2,62,4"
    "Mirror flop around format, scale 0.5, outside|net.sf.openfx.Mirror|filter|*|mean=0,0,0,1||-i Source=file:mirror65.pfm flop=1 mirrorAround=0 --scale 0.5 --frames 0 --window 52,2,54,4"
    # Merge 3 (#277) matches the tests/nuke reference (MergeV3 in Merge.cpp); Merge 2 (and 1) keep their results.
    # Alpha masking, multiply, A (0.4, a 0.5) and B (0.3, b 0.6): A(1-b) + B(1-a) + AB = 0.16 + 0.15 + 0.12 = 0.43,
    # alpha a+b-ab = 0.8 (Merge 2: AB = 0.12); B transparent: A, unchanged (Merge 2: 0)
    # Merge 1 and 2 on Alpha-only images: B's R checkbox controls the alpha; with it unchecked, A over B
    # is A's alpha, 0.5 (#328). Merge 3 uses B's A checkbox.
    "Merge 2 Alpha-only B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0.5||-m 2 -i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    "Merge 1 Alpha-only B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0.5||-m 1 -i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    # A disconnected, Alpha-only: Merge 2 uses B's R checkbox for the alpha (off: 0); Merge 3 its A checkbox (B)
    "Merge 2 Alpha-only A disconnected B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0||-m 2 -i A=none -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    "Merge Alpha-only A disconnected B R off|net.sf.openfx.MergePlugin|filter|float|identity+comps=Alpha+mean=0.6||-i A=none -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    "Merge Alpha-only B R off|net.sf.openfx.MergePlugin|filter|float|notidentity+comps=Alpha+mean=0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha BChannelsR=0 -i Mask=none --frames 0"
    # Regression (SupportExt #253, fixed in #267): an HSL mode on Alpha-only images gives the alpha
    # union a + b - ab (before: the colour formula, a + b - 2ab, here 0.498 in byte, 0.5 in float)
    # https://github.com/NatronGitHub/openfx-supportext/pull/267
    "Merge hue Alpha-only|net.sf.openfx.MergePlugin|filter|*|notidentity+comps=Alpha+mean=0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.3,0.3,0.3,0.6#alpha operation=hue -i Mask=none --frames 0"
    # Regression (SupportExt #254, fixed in #267): 8-bit merge results are rounded to nearest, not
    # truncated. Roto merges its 8-bit pixels with the integer merge functions (Merge itself merges
    # in float): black at alpha 0.5 (128) over opaque grey 0.5 (128) is 128 * 127/255 = 63.75, so 64
    # (0.251; before: 63, 0.247)
    # https://github.com/NatronGitHub/openfx-supportext/pull/267
    "Roto byte rounding|net.sf.openfx.RotoPlugin|general|byte|tol=0.001+mean=0.251,0.251,0.251,1||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:0,0,0,0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0"
    # Regression (SupportExt #254, fixed in #262): an 8-bit merge result above 255 is clamped:
    # unpremultiplied white at alpha 0.5 over white is 255 + 127 = 382, so 255 (before: it wrapped
    # to 126, 0.494)
    # https://github.com/NatronGitHub/openfx-supportext/pull/262
    "Roto byte clamp|net.sf.openfx.RotoPlugin|general|byte|tol=0.001+mean=1,1,1,1||-i Source=solid:1,1,1,1 -i Roto=solid:1,1,1,0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0"
    # Regression (SupportExt #255, fixed in #267): Dissolve's unmasked 8-bit blend is rounded as the
    # masked one: black to white at 0.5 is 127.5, so 128 (0.502; before: 127, 0.498)
    # https://github.com/NatronGitHub/openfx-supportext/pull/267
    "Dissolve byte rounding|net.sf.openfx.DissolvePlugin|general|byte|tol=0.001+mean=0.502,0.502,0.502,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,1 -i Mask=none which=0.5 --frames 0"
    "Merge alpha masking multiply|net.sf.openfx.MergePlugin|filter|float|mean=0.43,0.43,0.43,0.8||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    "Merge 2 alpha masking multiply|net.sf.openfx.MergePlugin|filter|float|mean=0.12,0.12,0.12,0.8||-m 2 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    "Merge 1 alpha masking multiply|net.sf.openfx.MergePlugin|filter|float|mean=0.12,0.12,0.12,0.8||-m 1 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    "Merge alpha masking multiply, B transparent|net.sf.openfx.MergePlugin|filter|float|mean=0.4,0.4,0.4,0.5||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0,0,0,0 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    # overlay, the same inputs: A(1-b) + B(1-a) + T, with T = ab - 2(a-A)(b-B) = 0.3 - 2 x 0.1 x 0.3 = 0.24 (2B = b):
    # 0.16 + 0.15 + 0.24 = 0.55 (Merge 2: overlay(0.4, 0.3) = 2AB = 0.24), alpha 0.8
    "Merge alpha masking overlay|net.sf.openfx.MergePlugin|filter|float|mean=0.55,0.55,0.55,0.8||-i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=overlay screenAlpha=1 -i Mask=none --frames 0"
    "Merge 2 alpha masking overlay|net.sf.openfx.MergePlugin|filter|float|mean=0.24,0.24,0.24,0.8||-m 2 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6 operation=overlay screenAlpha=1 -i Mask=none --frames 0"
    "Merge 2 alpha masking multiply, B transparent|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,0.5||-m 2 -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0,0,0,0 operation=multiply screenAlpha=1 -i Mask=none --frames 0"
    # over, a = 1.44 clamped to 1 in "A+B(1-a)": A (0.5), and alpha 1.44 (Merge 2: 0.5 + 0.25(1 - 1.44) = 0.39, alpha 1)
    "Merge over alpha above 1|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1.44||-i A=solid:0.5,0.5,0.5,1.44 -i Source=solid:0.25,0.25,0.25,1 -i Mask=none --frames 0"
    "Merge 2 over alpha above 1|net.sf.openfx.MergePlugin|filter|float|mean=0.39,0.39,0.39,1||-m 2 -i A=solid:0.5,0.5,0.5,1.44 -i Source=solid:0.25,0.25,0.25,1 -i Mask=none --frames 0"
    "Merge 1 over alpha above 1|net.sf.openfx.MergePlugin|filter|float|mean=0.39,0.39,0.39,1||-m 1 -i A=solid:0.5,0.5,0.5,1.44 -i Source=solid:0.25,0.25,0.25,1 -i Mask=none --frames 0"
    # divide, "A/B if B>0, otherwise A": B = 0 gives A (Merge 2: 0); alpha 1/1
    "Merge divide by 0|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1||-i A=solid:0.5,0.5,0.5,1 -i Source=solid:0,0,0,1 operation=divide -i Mask=none --frames 0"
    "Merge 2 divide by 0|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-m 2 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0,0,0,1 operation=divide -i Mask=none --frames 0"
    "Merge 1 divide by 0|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-m 1 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0,0,0,1 operation=divide -i Mask=none --frames 0"
    # soft-light, 2AB+BB(1-AB) if AB<1, otherwise 2AB: A = B = 0.5 gives 0.5 + 0.25 x 0.75 = 0.6875, alpha (AB = 1) 2
    # (Merge 2, W3C: 0.5, alpha 1)
    "Merge soft-light|net.sf.openfx.MergePlugin|filter|float|mean=0.6875,0.6875,0.6875,2||-i A=solid:0.5,0.5,0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=soft-light -i Mask=none --frames 0"
    "Merge 2 soft-light|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1||-m 2 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=soft-light -i Mask=none --frames 0"
    "Merge 1 soft-light|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,1||-m 1 -i A=solid:0.5,0.5,0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=soft-light -i Mask=none --frames 0"
    # outside [0, 1]: screen A+B-AB if 0<A<1 and 0<B<1, otherwise max(A,B), A 2, B 0.5: 2 (Merge 2: 1.5);
    # hard-light 1-2(1-A)(1-B) (2A >= 1) with A,B <= 1, A 0.75, B 1.5: 1 (Merge 2: screen(2A-1, B) = 1.25), alpha 1;
    # overlay, the same with A and B swapped, A = B = 1.5: 1 (Merge 2: max(2B-1, A) = 2);
    # geometric 2AB/(A+B) if A,B>0, otherwise 0, A 1, B -0.5: 0 (Merge 2: -2); color-dodge 1 if A>=1, A 1.5,
    # B 0.5: 1 (Merge 2: A); color-burn 0 if A<=0, A -0.5, B 0.5: 0 (Merge 2: A); exclusion A+B-2AB if A,B>=0,
    # otherwise A+B, A -0.5, B 0.5: 0 (Merge 2: A+B-2AB = 0.5), alpha 1+1-2 = 0
    "Merge screen above 1|net.sf.openfx.MergePlugin|filter|float|mean=2,2,2,1||-i A=solid:2,2,2,1 -i Source=solid:0.5,0.5,0.5,1 operation=screen -i Mask=none --frames 0"
    "Merge 2 screen above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 2 -i A=solid:2,2,2,1 -i Source=solid:0.5,0.5,0.5,1 operation=screen -i Mask=none --frames 0"
    "Merge hard-light above 1|net.sf.openfx.MergePlugin|filter|float|mean=1,1,1,1||-i A=solid:0.75,0.75,0.75,1 -i Source=solid:1.5,1.5,1.5,1 operation=hard-light -i Mask=none --frames 0"
    "Merge overlay above 1|net.sf.openfx.MergePlugin|filter|float|mean=1,1,1,1||-i A=solid:1.5,1.5,1.5,1 -i Source=solid:1.5,1.5,1.5,1 operation=overlay -i Mask=none --frames 0"
    "Merge geometric negative|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-i A=solid:1,1,1,1 -i Source=solid:-0.5,-0.5,-0.5,1 operation=geometric -i Mask=none --frames 0"
    "Merge color-dodge above 1|net.sf.openfx.MergePlugin|filter|float|mean=1,1,1,1||-i A=solid:1.5,1.5,1.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-dodge -i Mask=none --frames 0"
    "Merge color-burn negative|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,1||-i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-burn -i Mask=none --frames 0"
    "Merge exclusion negative|net.sf.openfx.MergePlugin|filter|float|mean=0,0,0,0||-i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=exclusion -i Mask=none --frames 0"
    "Merge 2 exclusion negative|net.sf.openfx.MergePlugin|filter|float|mean=0.5,0.5,0.5,0||-m 2 -i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=exclusion -i Mask=none --frames 0"
    "Merge 2 hard-light above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.25,1.25,1.25,1||-m 2 -i A=solid:0.75,0.75,0.75,1 -i Source=solid:1.5,1.5,1.5,1 operation=hard-light -i Mask=none --frames 0"
    "Merge 2 overlay above 1|net.sf.openfx.MergePlugin|filter|float|mean=2,2,2,1||-m 2 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:1.5,1.5,1.5,1 operation=overlay -i Mask=none --frames 0"
    "Merge 2 geometric negative|net.sf.openfx.MergePlugin|filter|float|mean=-2,-2,-2,1||-m 2 -i A=solid:1,1,1,1 -i Source=solid:-0.5,-0.5,-0.5,1 operation=geometric -i Mask=none --frames 0"
    "Merge 2 color-dodge above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 2 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-dodge -i Mask=none --frames 0"
    "Merge 2 color-burn negative|net.sf.openfx.MergePlugin|filter|float|mean=-0.5,-0.5,-0.5,1||-m 2 -i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-burn -i Mask=none --frames 0"
    "Merge 1 screen above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 1 -i A=solid:2,2,2,1 -i Source=solid:0.5,0.5,0.5,1 operation=screen -i Mask=none --frames 0"
    "Merge 1 hard-light above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.25,1.25,1.25,1||-m 1 -i A=solid:0.75,0.75,0.75,1 -i Source=solid:1.5,1.5,1.5,1 operation=hard-light -i Mask=none --frames 0"
    "Merge 1 overlay above 1|net.sf.openfx.MergePlugin|filter|float|mean=2,2,2,1||-m 1 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:1.5,1.5,1.5,1 operation=overlay -i Mask=none --frames 0"
    "Merge 1 geometric negative|net.sf.openfx.MergePlugin|filter|float|mean=-2,-2,-2,1||-m 1 -i A=solid:1,1,1,1 -i Source=solid:-0.5,-0.5,-0.5,1 operation=geometric -i Mask=none --frames 0"
    "Merge 1 color-dodge above 1|net.sf.openfx.MergePlugin|filter|float|mean=1.5,1.5,1.5,1||-m 1 -i A=solid:1.5,1.5,1.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-dodge -i Mask=none --frames 0"
    "Merge 1 color-burn negative|net.sf.openfx.MergePlugin|filter|float|mean=-0.5,-0.5,-0.5,1||-m 1 -i A=solid:-0.5,-0.5,-0.5,1 -i Source=solid:0.5,0.5,0.5,1 operation=color-burn -i Mask=none --frames 0"
    "Merge tile|net.sf.openfx.MergePlugin|filter|float|nonconst+tile||-i A=checker:16 -i Source=ramp -i Mask=none --frames 0 --window 50,60,250,200"
    # Merge "Range From" (#277): in the general context, Merge 3 passes B's frame range by default, or
    # A's (hostDemo's inputs all have the frames 0 to 25, so this only checks which input is used, by
    # disconnecting the other); the host default if that input is disconnected, in the filter context,
    # and in Merge 2 (no parameter: Natron 2.5 projects keep their frame range)
    "Merge range from B|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-i A=none -i B=ramp -i Mask=none --frames 0"
    "Merge range from B, no B|net.sf.openfx.MergePlugin|general|float|timedomain=default||-i A=checker:16 -i B=none -i Mask=none --frames 0"
    "Merge range from A|net.sf.openfx.MergePlugin|general|float|timedomain=0,25||-i A=checker:16 -i B=none -i Mask=none rangeFrom=A --frames 0"
    "Merge range from A, no A|net.sf.openfx.MergePlugin|general|float|timedomain=default||-i A=none -i B=ramp -i Mask=none rangeFrom=A --frames 0"
    "Merge range, filter context (host default: getTimeDomain is general context only)|net.sf.openfx.MergePlugin|filter|float|timedomain=default||-i A=checker:16 -i Source=ramp -i Mask=none --frames 0"
    "Merge 2 range, host default|net.sf.openfx.MergePlugin|general|float|timedomain=default||-m 2 -i A=checker:16 -i B=ramp -i Mask=none --frames 0"
    # Merge in the general context (#487): Alpha inputs alone give an Alpha Output (A over B, alpha 0.5 +
    # 0.6 x 0.5 = 0.8); an Alpha A with an RGBA B gives RGBA, with A mapped to RGBA by the host (hostDemo
    # maps Alpha to (a, a, a, a): 0.5 + 0.3 x 0.5 = 0.65).
    "Merge general Alpha inputs|net.sf.openfx.MergePlugin|general|float|comps=Alpha+mean=0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"
    "Merge general Alpha A, RGBA B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.65,0.65,0.65,0.8||-i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.3,0.3,0.3,0.6 -i Mask=none --frames 0"
    # A host that doesn't remap the inputs (hostDemo --keep-components=inputs, openfx#478): Merge reads each
    # input in the Output's components (before, the render failed with kOfxStatErrImageFormat). An unmapped
    # Alpha input is (0, 0, 0, a), so its RGB is 0, not the (a, a, a, a) of hostDemo's own mapping above:
    # an Alpha A over an RGBA B is 0 + 0.3 x 0.5 = 0.15 (0.65 mapped), alpha 0.8; an RGBA A over an Alpha B
    # is 0.4 + 0 x 0.5 = 0.4, alpha 0.8. An unmapped RGB B is opaque: 0.4 + 0.3 x 0.5 = 0.55, alpha 1. In the
    # filter context, the Output has the Source's components (Alpha), and an unmapped RGBA A gives its alpha:
    # 0.5 + 0.6 x 0.5 = 0.8.
    "Merge general unmapped Alpha A, RGBA B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.15,0.15,0.15,0.8||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.3,0.3,0.3,0.6 -i Mask=none --frames 0"
    "Merge general RGBA A, unmapped Alpha B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.4,0.4,0.4,0.8||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"
    "Merge general RGBA A, unmapped RGB B|net.sf.openfx.MergePlugin|general|*|comps=RGBA+mean=0.55,0.55,0.55,1||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#rgb -i Mask=none --frames 0"
    "Merge filter unmapped RGBA A, Alpha Source|net.sf.openfx.MergePlugin|filter|*|comps=Alpha+mean=0.8||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5 -i Source=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"
    # ReConverge (checked on view 0, the left view): Shift Both, disparity 11 and offset 3: each
    # half is truncated separately (trunc(5.5) + trunc(1.5) = 6, where
    # trunc((11 + 3) / 2) would give 7), so the left view is shifted right by 6 pixels: the first
    # 6 of the 10 columns are black (mean 0.3 with 7). The disparity is a float image. Then tiles,
    # with a disparity (the source RoI is the horizontal band) and without one (the RoI is the
    # shifted render window).
    "ReConverge both per half|net.sf.openfx.reConvergePlugin|general|float|mean=0.4,0.4,0.4,0.4||-i Source=solid:1,1,1,1 -i Disparity=solid:11,0,0,1 convergeMode=2 offset=3 --frames 0 --window 0,0,10,10"
    "ReConverge tile|net.sf.openfx.reConvergePlugin|general|float|nonconst+tile||-i Source=ramp -i Disparity=solid:-2.75,0,0,1 convergeMode=2 offset=-3 --frames 0 --window 100,60,300,200"
    "ReConverge tile no disparity|net.sf.openfx.reConvergePlugin|general|*|nonconst+tile||-i Source=ramp -i Disparity=none convergeMode=1 offset=37.5 --frames 0 --window 100,60,300,200"
    # The view params (#311), on hostDemo's default input at frame 4: view 0 is (4,0,0,1), view 1
    # (0,4,4,1). With --ofx14, hostDemo has one view (view 0) and the view params change nothing. A
    # view index beyond the host's views (7) is its last view (1).
    "OneView default|net.sf.openfx.oneViewPlugin|filter|float|mean=4,0,0,1||-i Source=default --frames 4 --window 0,0,8,8"
    "OneView view 1|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,4,1||-i Source=default view=1 --frames 4 --window 0,0,8,8"
    "OneView view 7|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,4,1||-i Source=default view=7 --frames 4 --window 0,0,8,8"
    "OneView view 1 one view|net.sf.openfx.oneViewPlugin|filter|float|mean=4,0,0,1||--ofx14 -i Source=default view=1 --frames 4 --window 0,0,8,8"
    # Anaglyph's red is the luminance of the left view (0.2126*4 = 0.8504 for view 0, 3.1496 for
    # view 1), green and blue that of the right view.
    "Anaglyph default views|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=0.8504,3.1496,3.1496,1||-i Source=default --frames 4 --window 0,0,8,8"
    "Anaglyph views 1 0|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,0.8504,0.8504,1||-i Source=default views=1,0 --frames 4 --window 0,0,8,8"
    "Anaglyph views 7 0|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,0.8504,0.8504,1||-i Source=default views=7,0 --frames 4 --window 0,0,8,8"
    "Anaglyph views 1 1|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,3.1496,3.1496,1||-i Source=default views=1,1 --frames 4 --window 0,0,8,8"
    "Anaglyph views 1 0 one view|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=0.8504,0.8504,0.8504,1||--ofx14 -i Source=default views=1,0 --frames 4 --window 0,0,8,8"
    "MixViews 0.25|net.sf.openfx.mixViewsPlugin|filter|float|mean=3,1,1,1||-i Source=default mix=0.25 --frames 4 --window 0,0,8,8"
    "MixViews 0.25 views 1 0|net.sf.openfx.mixViewsPlugin|filter|float|mean=1,3,3,1||-i Source=default views=1,0 mix=0.25 --frames 4 --window 0,0,8,8"
    "MixViews 0.25 views 1 0 one view|net.sf.openfx.mixViewsPlugin|filter|float|mean=4,0,0,1||--ofx14 -i Source=default views=1,0 mix=0.25 --frames 4 --window 0,0,8,8"
    # SideBySide: the window is in View 1's half
    "SideBySide default views|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||-i Source=default --frames 4 --window 0,0,8,8"
    "SideBySide views 1 0|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default view1=1 view2=0 --frames 4 --window 0,0,8,8"
    "SideBySide swap|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default -s swap --frames 4 --window 0,0,8,8"
    "SideBySide views 1 0 one view|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||--ofx14 -i Source=default view1=1 view2=0 --frames 4 --window 0,0,8,8"
    # SideBySide vertical, two views of 576 rows: view 2 (cyan) in rows 0-575, a black row 576, then
    # view 1 (red) from row 577, cut at row 1152 (its top row is not shown)
    "SideBySide vertical, last row of view 2|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default vertical=1 --frames 4 --window 0,575,8,576"
    "SideBySide vertical, the row between the views|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,0,0,0||-i Source=default vertical=1 --frames 4 --window 0,576,8,577"
    "SideBySide vertical, second row of view 1|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||-i Source=default vertical=1 --frames 4 --window 0,578,8,579"
    "SideBySide vertical, top row|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||-i Source=default vertical=1 --frames 4 --window 0,1151,8,1152"
    "SideBySide views 7 0|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default view1=7 view2=0 --frames 4 --window 0,0,8,8"
    # Three views (hostDemo --views): view 2 is (0,4,0,1) at frame 4. Anaglyph's red is then
    # 0.7152*4 = 2.8608. SideBySide with views of different sizes: view 2 (center, 32x32 canonical,
    # 30 pixels wide) on the left, then view 1 (right, cyan) from x = 30.
    "OneView 3 views, view 2|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,0,1||--views=left,right,center -i Source=default view=2 --frames 4 --window 0,0,8,8"
    "OneView 3 views, view 7|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,0,1||--views=left,right,center -i Source=default view=7 --frames 4 --window 0,0,8,8"
    "Anaglyph 3 views, views 2 0|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=2.8608,0.8504,0.8504,1||--views=left,right,center -i Source=default views=2,0 --frames 4 --window 0,0,8,8"
    "MixViews 3 views, views 2 1, 0.25|net.sf.openfx.mixViewsPlugin|filter|float|mean=0,4,1,1||--views=left,right,center -i Source=default views=2,1 mix=0.25 --frames 4 --window 0,0,8,8"
    "SideBySide 3 views, views 2 0|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,0,1||--views=left,right,center -i Source=default view1=2 view2=0 --frames 4 --window 0,0,8,8"
    "SideBySide 3 views of different sizes, view 2|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,0,1||--views=left:64x64,right:128x32,center:32x32 -i Source=default view1=2 view2=1 --frames 4 --window 20,20,28,28"
    "SideBySide 3 views of different sizes, view 1|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||--views=left:64x64,right:128x32,center:32x32 -i Source=default view1=2 view2=1 --frames 4 --window 40,20,48,28"
    # With --view-params, hostDemo has the view chooser and view pair params, so the plug-ins
    # define them instead of their index fallback; the values are the same view indices.
    "OneView view 1 view params|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,4,1||--view-params -i Source=default view=1 --frames 4 --window 0,0,8,8"
    "OneView view 1 view params one view|net.sf.openfx.oneViewPlugin|filter|float|mean=4,0,0,1||--view-params --ofx14 -i Source=default view=1 --frames 4 --window 0,0,8,8"
    "Anaglyph views 1 0 view params|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,0.8504,0.8504,1||--view-params -i Source=default views=1,0 --frames 4 --window 0,0,8,8"
    "MixViews 0.25 views 1 0 view params|net.sf.openfx.mixViewsPlugin|filter|float|mean=1,3,3,1||--view-params -i Source=default views=1,0 mix=0.25 --frames 4 --window 0,0,8,8"
    "SideBySide views 1 0 view params|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||--view-params -i Source=default view1=1 view2=0 --frames 4 --window 0,0,8,8"
    "SideBySide swap view params|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||--view-params -i Source=default -s swap --frames 4 --window 0,0,8,8"
    "OneView 3 views, view 2, view params|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,0,1||--views=left,right,center --view-params -i Source=default view=2 --frames 4 --window 0,0,8,8"
    "Anaglyph 3 views, views 2 0, view params|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=2.8608,0.8504,0.8504,1||--views=left,right,center --view-params -i Source=default views=2,0 --frames 4 --window 0,0,8,8"
    "SideBySide 3 views, views 2 0, view params|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,0,1||--views=left,right,center --view-params -i Source=default view1=2 view2=0 --frames 4 --window 0,0,8,8"
    "Rand t=0,0.5|net.sf.openfx.Noise|general|float|nonconst+framesdiffer||-i Source=none --frames 0,0.5"
    # Shuffle (version 4 unless -m) swaps R and B (outputR=8: B.b, outputB=6:
    # B.r; 0-3: A.r-A.a, 6-9: B.r-B.a). After the first test, the A and B
    # inputs differ, so that reading A for B (or B for A) fails.
    "Shuffle|net.sf.openfx.ShufflePlugin|general|*|mean=0.75,0.5,0.25,1||-i A=solid:0.25,0.5,0.75,1 -i B=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle B|net.sf.openfx.ShufflePlugin|general|float|mean=0.75,0.5,0.25,1||-i A=ramp -i B=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle RGB|net.sf.openfx.ShufflePlugin|general|*|comps=RGB+mean=0.75,0.5,0.25||--components rgba,rgb,alpha -i A=solid:0.25,0.5,0.75,1 -i B=solid:0.25,0.5,0.75,1 outputR=8 outputB=6 outputComponents=RGB"
    # ErodeBlur 4 remaps and clamps the values (here only the alpha, the default) even when the blur
    # does nothing (size 0.25: (0.5 - 0.125) / 0.875), and the Blur Alpha Threshold zeroes the alpha
    # even when a box-type filter does not blur (issue #324); with the default (Quasi-Gaussian)
    # filter and a tiny size, the render skips the threshold: an identity.
    "ErodeBlur 4 small|eu.cimg.ErodeBlur|filter|float|notidentity+mean=0.5,0.5,0.5,0.4286||-m 4 -i Source=solid:0.5,0.5,0.5,0.5 -i Mask=none size=0.25"
    # ErodeBlur 4 with equal thresholds (#497; a NaN pixel fails the render): size -0.25 with Blur 3 gives
    # 0 and 0, so a transparent alpha stays 0; size 0.25 with Blur 3 gives 1 and 1, so an opaque alpha stays
    # 1 (the triangle filter of width 0.5 does not reach the next pixel center, even at the image edge)
    "ErodeBlur 4 equal thresholds dilate|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0||-m 4 -i Source=solid:0.5,0.5,0.5,0 -i Mask=none size=-0.25 blur=3"
    "ErodeBlur 4 equal thresholds erode|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,1||-m 4 -i Source=solid:0.5,0.5,0.5,1 -i Mask=none size=0.25 blur=3"
    # ErodeBlur 5 (#433): on a uniform image the blur does nothing (the edge pixels are repeated), so
    # the alpha is remapped by the thresholds of the radius r = sqrt(|size|/PAR * |size|) (PAR 16/15):
    # defaults (dilate, size 1, r = 0.968): thresholds 0.119263 - 0.109473/r and (1+r-r^2)/(1+3r) - d r^2
    # (d = 1/4 - 0.119263 - 0.124277), 0.1 -> 0.3726; erode, size 3 (r = 2.905), Blur 0.5: 1 - (0.119263 +
    # 0.124277/r), moved halfway to 0.5, and 1 - (0.119263 - 0.109473/r), 0.8 -> 0.5253; size 0.25 (r = 0.242,
    # the low threshold clamped to 0): 0.6 -> 0.4166. Size 0 is an identity.
    "ErodeBlur defaults|eu.cimg.ErodeBlur|filter|float|notidentity+mean=0.5,0.5,0.5,0.3726+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.1 -i Mask=none"
    "ErodeBlur size 3 blur 0.5|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0.5253+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.8 -i Mask=none size=3,3 blur=0.5"
    "ErodeBlur size 0.25|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0.4166+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.6 -i Mask=none size=0.25,0.25"
    "ErodeBlur size 0|eu.cimg.ErodeBlur|filter|float|identity+mean=0.5,0.5,0.5,0.6||-i Source=solid:0.5,0.5,0.5,0.6 -i Mask=none size=0,0"
    "ErodeBlur tile|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=-2.5,-2.5 blur=0.3 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 100,100,300,250"
    # Some tiles process R, G and B as well (the RGB of the full render is then filtered too), the
    # others only alpha, the default (the tile check compares every channel). Quality (#490): the
    # reduced blur is the same in a tile (its blocks are aligned on the pixel coordinates), inside
    # the image, along its right edge and at its bottom right corner (the windows stay in the
    # project, as the full render), at render scale 1 (factors 3 and 2) and 0.5 (factor 2); the
    # means, strictly between 0 and 1, show that the result is not uniform; per-axis sizes of
    # different signs (#491)
    "ErodeBlur tile quality|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.2478,0.2478,0.2478,0.2478+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=10 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 101,99,301,251"
    "ErodeBlur tile quality right edge|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.2535,0.2535,0.2535,0.2535+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=10 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 640,200,720,300"
    "ErodeBlur tile quality bottom right corner|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.0820,0.0820,0.0820,0.0820+tol=0.001||-i Source=checker:64 -i Mask=none size=12,8 quality=10 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 640,0,720,80"
    "ErodeBlur tile quality scale 0.5|eu.cimg.ErodeBlur|filter|float|nonconst+tile+mean=0.6671,0.6671,0.6671,0.6671+tol=0.001||-i Source=checker:64 -i Mask=none size=-6,-6 quality=4 --scale 0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 51,49,151,125"
    "ErodeBlur tile signs differ|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:16 -i Mask=none size=3,-2 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 100,100,300,250"
    # ErodeBlur 5: an axis of size 0 is not blurred. With size 4,0, the edges between rows are kept as they are
    # (a window across one, far from the edges between columns, keeps a mean of 0.5), and the edges between
    # columns are eroded
    "ErodeBlur size 4,0 keeps the y edges|eu.cimg.ErodeBlur|filter|float|mean=0.5,0.5,0.5,0.5+tol=1e-6||-i Source=checker:64 -i Mask=none size=4,0 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 20,56,44,72"
    "ErodeBlur size 4,0 erodes the x edges|eu.cimg.ErodeBlur|filter|float|mean=0.2676,0.2676,0.2676,0.2676+tol=0.001||-i Source=checker:64 -i Mask=none size=4,0 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 56,20,72,44"
    "ErodeBlur tile scale 0.5|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=1.5,1.5 --scale 0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 50,50,150,125"
    # The default channels (alpha only, #503): the tile check compares the filtered alpha. An Alpha
    # input gives an Alpha output (one-channel files), an RGB input an RGB output (no alpha file).
    "ErodeBlur tile alpha|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=-2.5,-2.5 blur=0.3 --frames 0 --window 100,100,300,250"
    "ErodeBlur tile quality alpha|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:64 -i Mask=none size=12,8 quality=10 --frames 0 --window 101,99,301,251"
    "ErodeBlur tile quality scale 0.5 alpha|eu.cimg.ErodeBlur|filter|float|nonconst+tile||-i Source=checker:64 -i Mask=none size=-6,-6 quality=4 --scale 0.5 --frames 0 --window 51,49,151,125"
    "ErodeBlur tile Alpha input|eu.cimg.ErodeBlur|filter|float|comps=Alpha+nonconst+tile||-i Source=checker:8#alpha -i Mask=none size=-2.5,-2.5 blur=0.3 --frames 0 --window 100,100,300,250"
    "ErodeBlur tile RGB input|eu.cimg.ErodeBlur|filter|float|comps=RGB+nonconst+tile||-i Source=checker:8#rgb -i Mask=none size=-2.5,-2.5 blur=0.3 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 100,100,300,250"
    "CImgBlur alpha threshold|net.sf.cimg.CImgBlur|filter|float|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none alphaThreshold=0.6 filter=2"
    "CImgBlur size 0|net.sf.cimg.CImgBlur|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none alphaThreshold=0.6"
    # Blur, Laplacian, Sharpen and Soften 5 (#312, #313): the default FIR Gaussian, w(i) = 2^(-(2i/size)^2) for
    # |i| <= 1.5*size, normalized; on the impulse, blurred in y only (x size 0): the centre is w(0), 1/1.125 for
    # size 1, 0.093968 for size 10. Below size 2/3 the FIR Gaussian does nothing (an identity); the IIR Gaussian
    # of version 4 blurs from size 0.24. Sharpen and Soften 5 add Amount times the difference d = 1 - w(0),
    # with its magnitude reduced by the Minimum and clamped to the Maximum; version 4 adds Amount times d.
    "CImgBlur FIR impulse|net.sf.cimg.CImgBlur|filter|float|tol=1e-4+mean=0.093968,0.093968,0.093968,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,10 --frames 0 --window 32,24,33,25"
    "CImgBlur FIR small|net.sf.cimg.CImgBlur|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=0.5,0.5"
    "CImgBlur 4 small|net.sf.cimg.CImgBlur|filter|float|notidentity+mean=0.25,0.5,0.75,0.5||-m 4 -i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=0.5,0.5"
    "CImgBlur FIR tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur FIR tile derivatives|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=4,4 orderX=1 orderY=2 expandRoD=0 --frames 0 --window 100,100,300,250"
    # Quality: with a Quality, Box, Triangle and Quadratic (filter=2, 3, 4) are blurred on the image reduced by
    # an integer factor (8 at size 40, Quality 5; 6 at size 24, Quality 4), which reads two reduced pixels
    # more than the kernel: a tile must match the full render, also near the edges of an expanded RoD, with the
    # Nearest boundary, and at render scale 1/2
    "CImgBlur Box Quality tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Triangle Quality tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=3 quality=5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Quadratic Quality tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=4 quality=5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Box Quality even tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=24,24 filter=2 quality=4 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Box Quality expandRoD tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 --frames 0 --window 0,0,200,150"
    "CImgBlur Quadratic Quality Nearest tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,20 filter=4 quality=5 boundary=1 --frames 0 --window 0,0,200,150"
    "CImgBlur Triangle Quality scale 0.5 tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=3 quality=5 --scale 0.5 --frames 0 --window 0,0,150,120"
    "CImgLaplacian FIR impulse|net.sf.cimg.CImgLaplacian|filter|float|tol=1e-4+mean=0.11111,0.11111,0.11111,0||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"
    # below size 2/3, the FIR Gaussian does not blur: Laplacian 5 is 0 everywhere, while Laplacian 4 (IIR) is not
    "CImgLaplacian FIR small|net.sf.cimg.CImgLaplacian|filter|float|tol=1e-6+max=0,0,0,0||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    "CImgLaplacian 4 small|net.sf.cimg.CImgLaplacian|filter|float|nonconst||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    "CImgSharpen FIR impulse|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.11111,1.11111,1.11111,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"
    "CImgSharpen maximum|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.05,1.05,1.05,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 maximum=0.05 --frames 0 --window 32,24,33,25"
    "CImgSharpen minimum|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.01111,1.01111,1.01111,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 minimum=0.1 --frames 0 --window 32,24,33,25"
    "CImgSharpen 4 box|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.66667,1.66667,1.66667,1||-m 4 -i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    # a difference of 3 - 1 = 2 (box of 3 on a peak of 3): clamped to the Maximum 1 in version 5, not in version 4
    "CImgSharpen box above 1|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=4,4,4,1||-i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSharpen 4 box above 1|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=5,5,5,1||-m 4 -i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    # the default FIR Gaussian does not blur below size 2/3 (an identity); the IIR Gaussian of version 4 does
    "CImgSharpen FIR small|net.sf.cimg.CImgSharpen|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=0.5,0.5"
    "CImgSharpen 4 small|net.sf.cimg.CImgSharpen|filter|float|notidentity||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    "CImgSharpen maximum 0|net.sf.cimg.CImgSharpen|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none maximum=0"
    "CImgSoften FIR impulse|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=0.94444,0.94444,0.94444,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"
    "CImgSoften 4 box|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=0.66667,0.66667,0.66667,1||-m 4 -i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSoften box above 1|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=2.5,2.5,2.5,1||-i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSoften 4 box above 1|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=2,2,2,1||-m 4 -i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSoften FIR small|net.sf.cimg.CImgSoften|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=0.5,0.5"
    "CImgSoften 4 small|net.sf.cimg.CImgSoften|filter|float|notidentity||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    # ErodeCImg and DilateCImg 3: the default size is 0 (an identity); version 2 erodes or dilates by 1.
    # DilateCImg size (1, 2) spreads the impulse at (32, 24) to (31, 22).
    "CImgDilate defaults|net.sf.cimg.CImgDilate|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgDilate 2 defaults|net.sf.cimg.CImgDilate|filter|float|notidentity+changed:Source||-m 2 -i Source=checker:8 -i Mask=none"
    "CImgDilate size 1,2|net.sf.cimg.CImgDilate|filter|float|mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=1,2 --frames 0 --window 31,22,32,23"
    "CImgErode defaults|net.sf.cimg.CImgErode|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgErode 2 defaults|net.sf.cimg.CImgErode|filter|float|notidentity+changed:Source||-m 2 -i Source=checker:8 -i Mask=none"
    # ErodeCImg and DilateCImg 3: fractional sizes in canonical units, each radius rounded half away from 0 (x
    # divided by the PAR, 768/720): DilateCImg 0.5 is a radius of 0 in x (0.47) and 1 in y, so the impulse at
    # (32, 24) spreads to (32, 23) but not to (31, 24); a size of 0.4 is an identity (version 2: 0 and 1 are).
    "CImgDilate size 0.5 y|net.sf.cimg.CImgDilate|filter|float|mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 32,23,33,24"
    "CImgDilate size 0.5 x|net.sf.cimg.CImgDilate|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 31,24,32,25"
    "CImgDilate size -1.5 erodes|net.sf.cimg.CImgDilate|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=-1.5,-1.5 --frames 0 --window 32,24,33,25"
    "CImgErode size 0.4|net.sf.cimg.CImgErode|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none size=0.4,0.4"
    "CImgErode tile|net.sf.cimg.CImgErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 --frames 0 --window 100,100,300,250"
    # MedianCImg 3: the size is a radius per axis, default 3 (a 7x7 box), rounded half up (0.4 is an identity);
    # version 2: one integer radius, default 1.
    "CImgMedian defaults|net.sf.cimg.CImgMedian|filter|float|notidentity+changed:Source||-i Source=file:impulse.pfm -i Mask=none"
    "CImgMedian impulse|net.sf.cimg.CImgMedian|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=0,1 --frames 0 --window 32,24,33,25"
    "CImgMedian size 0.4|net.sf.cimg.CImgMedian|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none size=0.4,0.4"
    # 0.5 rounds up to a radius of 1 (no PAR): a 1x3 box removes the impulse at (32, 24)
    "CImgMedian size 0.5 impulse|net.sf.cimg.CImgMedian|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=0,0.5 --frames 0 --window 32,24,33,25"
    "CImgMedian tile|net.sf.cimg.CImgMedian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=3,1 threshold=0.5 --frames 0 --window 100,100,300,250"
    # at render scale 0.5, the radii are the scaled sizes rounded half up (size 3,1: 2,1; ErodeCImg 2.5,-1.5:
    # 1,1 after the PAR); tiles must render as the full image
    "CImgMedian scale 0.5 tile|net.sf.cimg.CImgMedian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=3,1 --scale 0.5 --frames 0 --window 50,50,150,125"
    "CImgErode scale 0.5 tile|net.sf.cimg.CImgErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 --scale 0.5 --frames 0 --window 50,50,150,125"
    # EqualizeCImg 2.1 (default levels 4096, Min 0, Max 1) on eq*.pfm: half a constant, half a ramp of 32 values
    # u_k = (64 k + 32.25) / 4095 (48 pixels each). The histogram counts u_k in level floor(4096 u_k) = 64 k + 32,
    # and equalize() looks it up in that level: u_k becomes 48 (k + 1) / counted. Clamp to Range
    # (the default) counts the constant as Max (1): counted = 3072, u_k becomes (k + 1) / 64, the constant 1, and
    # the mean is (1536 + 48 * 528 / 64) / 3072 = 0.62890625, the same for 1 + 2^-23, 1 and 2 (their clamped
    # value). Unchecked, 1 + 2^-23 and 2 are not counted: counted = 1536 and u_k becomes (k + 1) / 32; they are
    # left unchanged, a mean of (1536 + 792) / 3072 + 2^-24 = 0.7578125 (1 + 2^-23) and
    # (3072 + 792) / 3072 = 1.2578125 (2); 1 is counted (0.62890625).
    # With 2 levels, a uniform 0.6 is counted in level 1 and becomes 1 (CImg 4.1.1 looked it up one level lower,
    # level 0, and gave 0, #586). A uniform 0.6 above Max 0.5, Clamp to Range unchecked, is left unchanged
    # (4.1.1 looked it up in the last level, which is empty here since nothing is counted, and gave Min, 0). NaN
    # values are left unchanged too: see
    # the CImgExpression equalize() cases (hostDemo inputs must be finite).
    "CImgEqualize above max|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eqhi.pfm"
    "CImgEqualize max|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eq1.pfm"
    "CImgEqualize 2|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eq2.pfm"
    "CImgEqualize above max no clamp|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.7578125,0.7578125,0.7578125,1||-i Source=file:eqhi.pfm clampToRange=0"
    "CImgEqualize max no clamp|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=0.62890625,0.62890625,0.62890625,1||-i Source=file:eq1.pfm clampToRange=0"
    "CImgEqualize 2 no clamp|net.sf.cimg.CImgEqualize|filter|float|tol=1e-6+mean=1.2578125,1.2578125,1.2578125,1||-i Source=file:eq2.pfm clampToRange=0"
    "CImgEqualize 2 levels, uniform|net.sf.cimg.CImgEqualize|filter|float|mean=1,1,1,1||-i Source=solid:0.6,0.6,0.6,1 nb_levels=2"
    "CImgEqualize 2 levels, above max no clamp|net.sf.cimg.CImgEqualize|filter|float|mean=0.6,0.6,0.6,1||-i Source=solid:0.6,0.6,0.6,1 nb_levels=2 max_value=0.5 clampToRange=0"
    # FilterErodeCImg: the alpha channel only by default; size 0 (box) is an identity; DilateCImg-like spread of
    # the impulse at (32, 24) with size -1 (box): the x weight of the next pixel is 2/PAR/2 + 0.5 - 1 = 0.9375
    "CImgFilterErode defaults|net.sf.cimg.CImgFilterErode|filter|float|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgFilterErode size 0|net.sf.cimg.CImgFilterErode|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none size=0,0"
    "CImgFilterErode dilate impulse x|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-4+mean=0.9375,0.9375,0.9375,1||-i Source=file:impulse.pfm -i Mask=none size=-1,-1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 31,24,32,25"
    # fractional sizes are not rounded: size -0.5 (box) is D = 2 in y, so the next pixel has the weight 0.5
    "CImgFilterErode dilate impulse 0.5 y|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-4+mean=0.5,0.5,0.5,1||-i Source=file:impulse.pfm -i Mask=none size=-0.5,-0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 32,23,33,24"
    "CImgFilterErode tile|net.sf.cimg.CImgFilterErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 filter=3 NatronOfxParamProcessR=1 --frames 0 --window 100,100,300,250"
    "CImgFilterErode scale 0.5 tile|net.sf.cimg.CImgFilterErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=3,1 filter=2 NatronOfxParamProcessR=1 --scale 0.5 --frames 0 --window 50,50,150,125"
    # FilterErodeCImg on values near the largest float (+-3.4e38; hostDemo rejects infinite inputs): the
    # weighted terms 1 - w*(1-v) and w*v stay finite and the centre weight 1 gives v itself, so the output is
    # the input (a NaN output pixel would fail hostDemo)
    "CImgFilterErode erode huge|net.sf.cimg.CImgFilterErode|filter|float|tol=1e33+mean=-3.4e38,0.5,0.5,1||-i Source=solid:-3.4e38,0.5,0.5,1 -i Mask=none size=0.5,0.5 NatronOfxParamProcessR=1"
    "CImgFilterErode dilate huge|net.sf.cimg.CImgFilterErode|filter|float|tol=1e33+mean=3.4e38,0.5,0.5,1||-i Source=solid:3.4e38,0.5,0.5,1 -i Mask=none size=-0.5,-0.5 NatronOfxParamProcessR=1"
    # ErodeSmoothCImg (obsolete, hidden from the menus) still loads and renders
    "CImgErodeSmooth obsolete|net.sf.cimg.CImgErodeSmooth|filter|float|notidentity+changed:Source||-i Source=checker:8 -i Mask=none size=5,5"
    # ErodeSmoothCImg leaves the impulse at (32, 24) unchanged with box widths of 1 or less (Quadratic, the
    # default; x: 1/PAR) and with Gaussian sizes below 0.24 (Quasi-Gaussian; x: 0.23/PAR); with sizes of
    # different signs, y is not processed: size 5,-5 does not dilate the impulse in y, so (32, 23) stays black
    "CImgErodeSmooth size 1 quadratic|net.sf.cimg.CImgErodeSmooth|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=1,1 --frames 0 --window 32,24,33,25"
    "CImgErodeSmooth size 0.23 quasi-gaussian|net.sf.cimg.CImgErodeSmooth|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=0.23,0.23 filter=0 --frames 0 --window 32,24,33,25"
    "CImgErodeSmooth signs differ|net.sf.cimg.CImgErodeSmooth|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=5,-5 filter=2 --frames 0 --window 32,23,33,24"
    # (no NaN or infinite input: hostDemo rejects non-finite solids and PFM files; the MedianCImg history
    # comment documents NaNs)
    "CImgMedian 2 defaults|net.sf.cimg.CImgMedian|filter|float|notidentity+changed:Source||-m 2 -i Source=file:impulse.pfm -i Mask=none"
    "CImgMedian 2 size 1 impulse|net.sf.cimg.CImgMedian|filter|float|mean=0,0,0,1||-m 2 -i Source=file:impulse.pfm -i Mask=none --frames 0 --window 32,24,33,25"
    # EdgeExtend merges the image over its blurred version even when the size is too small to blur:
    # A over A is not A where alpha < 1 (5 slices: alpha 1 - 0.5^32, RGB 0.5 * alpha), not an identity (issue #337)
    "EdgeExtend small|eu.cimg.EdgeExtend|filter|float|notidentity+mean=0.5,1,1.5,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none edgeExtendSize=0.1"
    # FrameBlend, one frame (relative range -1..-1, at t=1: frame 0 of the default pattern, which
    # changes with time, so that the render reads the right frame; view 0 is red): not a copy of that frame with Mix, a mask, an unprocessed channel (from
    # the current frame; with Mix 1 and no mask, it was 0), Product with Decay (the frame times
    # 1 - decay), or Average on float images (-0 and infinite values); Min, and Average on byte
    # images, copy it (issue #325). Version 2, Frame Interval 2: the one-frame range blends that
    # frame (frame 1 at t=2), as version 2.0 passed it through (it rendered black).
    "FrameBlend one frame mix|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.5,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 mix=0.5 --frames 1"
    "FrameBlend one frame mask|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.5,0,0,1||-i Source=default -i FgM=none -i Mask=solid:0.5,0.5,0.5,0.5 frameRange=-1,-1 --frames 1"
    "FrameBlend one frame no A|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i FgM=none -i Mask=none frameRange=-1,-1 NatronOfxParamProcessA=0"
    "FrameBlend one frame product|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i FgM=none -i Mask=none frameRange=-1,-1 operation=Product decay=0.5"
    # Product of one frame with Decay 0: a copy on byte and short images (maxValue * A / maxValue,
    # issue #335), not on float images (where the render is kept, though 1 * A is exact)
    "FrameBlend one frame product no decay|net.sf.openfx.FrameBlend|filter|byte short|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i FgM=none -i Mask=none frameRange=-1,-1 operation=Product"
    "FrameBlend one frame product no decay float|net.sf.openfx.FrameBlend|filter|float|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i FgM=none -i Mask=none frameRange=-1,-1 operation=Product"
    "FrameBlend one frame min|net.sf.openfx.FrameBlend|filter|*|identity+mean=0.002,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 operation=Min --frames 1"
    "FrameBlend one frame average byte|net.sf.openfx.FrameBlend|filter|byte|identity+mean=0.002,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 --frames 1"
    "FrameBlend one frame average float|net.sf.openfx.FrameBlend|filter|float|notidentity+mean=0.002,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 --frames 1"
    # Product of 2 frames of 0.5: 0.25 at all depths (it was almost 0 on byte and short images, issue #335)
    "FrameBlend Product|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.25,0.25,0.25,0.25||-i Source=solid:0.5,0.5,0.5,0.5 -i FgM=none -i Mask=none operation=Product frameRange=-1,0"
    "FrameBlend 2 one frame interval 2|net.sf.openfx.FrameBlend|filter|*|mean=0.998,0,0,1||-m 2 -i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 frameInterval=2 --frames 2"
    # LensDistortion 3DE Anamorphic 4 with zero coefficients: Squeeze 1 (the default) is an
    # identity, another squeeze is not (issue #326; it tested Squeeze 0)
    "LensDistortion 3DE Anamorphic 4 default|net.sf.openfx.LensDistortion|general|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 model=6"
    "LensDistortion 3DE Anamorphic 4 squeeze 2|net.sf.openfx.LensDistortion|general|float|notidentity||-i Source=checker:16 model=6 tde4_Squeeze_X=2 direction=0"
    # Squeeze-X 0 maps the image to its center column: the RoI (Distort) and the RoD (Undistort)
    # are zero-wide before their margin, which aborted debug builds (issue #336). Distort: each
    # output pixel samples the center column of the source, so the output is the solid colour
    "LensDistortion 3DE Anamorphic 4 squeeze 0|net.sf.openfx.LensDistortion|general|*|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 model=6 tde4_Squeeze_X=0 direction=0"
    "LensDistortion 3DE Anamorphic 4 squeeze 0 undistort|net.sf.openfx.LensDistortion|general|float|notidentity||-i Source=checker:16 model=6 tde4_Squeeze_X=0 direction=1"
    # Rectangle and Radial with Process A on an opaque Source make the Output UnPremultiplied, also
    # with Mix 0 (issue #328)
    "Rectangle opaque mix 0|net.sf.openfx.Rectangle|general|*|notidentity||-i Source=file:convsrc.pfm#opaque -i Mask=none mix=0"
    "Radial opaque mix 0|net.sf.openfx.Radial|general|*|notidentity||-i Source=file:convsrc.pfm#opaque -i Mask=none mix=0"
    # AddMix: A x lutA(a) + B x lutB(a), a the alpha of A (0.25), alpha 1 - lutB(a) (1 - alpha of B); the
    # default curves (a, 1 - a) without parametric parameters, and through hostDemo's parametric suite
    "AddMix default|net.sf.openfx.AddMix|general|*|notidentity+mean=0.35,0.325,0.525,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix default, parametric curves|net.sf.openfx.AddMix|general|*|notidentity+mean=0.35,0.325,0.525,0.625||--parametric -i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    # Premultiplied: A / a x lutA(a) = A, plus B x 0.75; where the alpha of A is 0, A is added
    "AddMix premultiplied|net.sf.openfx.AddMix|general|*|mean=0.95,0.4,0.75,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none premultiplied=1"
    "AddMix premultiplied, A alpha 0|net.sf.openfx.AddMix|general|*|mean=0.5,0.6,0.7,0.5||-i A=solid:0.3,0.2,0.1,0 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none premultiplied=1"
    # Nonlinear: x / (1 + x) before the merge, u / (1 - u) after it (alpha is not compressed)
    "AddMix nonlinear|net.sf.openfx.AddMix|general|*|mean=0.309091,0.310638,0.512727,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1"
    "AddMix nonlinear, premultiplied|net.sf.openfx.AddMix|general|float|mean=0.460870,0.4,0.717073,0.625+tol=0.0001||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1 premultiplied=1"
    # Nonlinear and Premultiplied at an alpha of A of 0 and 0.0001 (below 1/1024): a positive A gives
    # lutA(a) A / (a + A) (0 at alpha 0), a negative one lutA(1/1024) A * 1024, as the reference does
    "AddMix nonlinear, premultiplied, A alpha 0|net.sf.openfx.AddMix|general|float|mean=0.2,0.4,0.081081,0.5+tol=0.00001||-i A=solid:0.5,0.0002,-0.3,0 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1 premultiplied=1"
    "AddMix nonlinear, premultiplied, A alpha 0.0001|net.sf.openfx.AddMix|general|float|mean=0.200120,0.400075,0.081037,0.50005+tol=0.00001||-i A=solid:0.5,0.0002,-0.3,0.0001 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none nonlinear=1 premultiplied=1"
    # the channels: A's alpha off (a = 0: B), B none (A x 0.25, alpha 0.25), output RGB (B's alpha), nothing
    # written (an identity)
    "AddMix A alpha off|net.sf.openfx.AddMix|general|*|notidentity+mean=0.2,0.4,0.6,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none AChannelsA=0"
    "AddMix B none|net.sf.openfx.AddMix|general|*|mean=0.2,0.025,0.075,0.25||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none BChannelsR=0 BChannelsG=0 BChannelsB=0 BChannelsA=0"
    "AddMix output RGB|net.sf.openfx.AddMix|general|*|mean=0.35,0.325,0.525,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none OutputChannelsA=0"
    "AddMix nothing written|net.sf.openfx.AddMix|general|*|identity+mean=0.2,0.4,0.6,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none OutputChannelsR=0 OutputChannelsG=0 OutputChannelsB=0 OutputChannelsA=0"
    # mask and mix blend with B; A or B disconnected
    "AddMix mask 0.5|net.sf.openfx.AddMix|general|*|mean=0.275,0.3625,0.5625,0.5625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=solid:0.5,0.5,0.5,0.5"
    # Invert Mask: a mask of 0.25 weighs the result by 0.75, B + 0.75 (default - B); Fringe: a mask of 0.2
    # weighs it by 4 x 0.2 x 0.8 = 0.64 (0.2 without Fringe), B + 0.64 (default - B).
    "AddMix mask 0.25 inverted|net.sf.openfx.AddMix|general|*|mean=0.3125,0.34375,0.54375,0.59375||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=solid:0.25,0.25,0.25,0.25 maskInvert=1"
    "AddMix mask 0.2 with fringe|net.sf.openfx.AddMix|general|*|mean=0.296,0.352,0.552,0.58||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=solid:0.2,0.2,0.2,0.2 maskFringe=1"
    "AddMix mix 0|net.sf.openfx.AddMix|general|*|identity+mean=0.2,0.4,0.6,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none mix=0"
    "AddMix A disconnected|net.sf.openfx.AddMix|general|*|mean=0.2,0.4,0.6,0.5||-i A=none -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix B disconnected|net.sf.openfx.AddMix|general|*|mean=0.2,0.025,0.075,0.25||-i A=solid:0.8,0.1,0.3,0.25 -i B=none -i Mask=none"
    # RGB inputs (as Merge, issue #487): the output is RGBA, and an RGB input is opaque whatever the other
    # input is. An RGB A has alpha 1, so lutA = 1 and lutB = 0: the output is A, alpha 1. An RGB B has alpha
    # 1: an RGBA A (alpha 0.25) over it gives the default case's colors, alpha 1 - 0.75 x (1 - 1) = 1.
    "AddMix RGB A, RGBA B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.8,0.1,0.3,1||-i A=solid:0.8,0.1,0.3,0.25#rgb -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix RGB A, RGB B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.8,0.1,0.3,1||-i A=solid:0.8,0.1,0.3,0.25#rgb -i B=solid:0.2,0.4,0.6,0.5#rgb -i Mask=none"
    "AddMix RGBA A, RGB B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.35,0.325,0.525,1||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#rgb -i Mask=none"
    # A host that doesn't remap the inputs (hostDemo --keep-components=inputs): AddMix reads each input in its
    # own components (before, an input with other components than the Output failed with kOfxStatErrImageFormat).
    "AddMix unmapped RGB A, RGBA B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.8,0.1,0.3,1||--keep-components=inputs -i A=solid:0.8,0.1,0.3,0.25#rgb -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    "AddMix RGBA A, unmapped RGB B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.35,0.325,0.525,1||--keep-components=inputs -i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#rgb -i Mask=none"
    # Alpha inputs (as Merge): an Alpha input is (0, 0, 0, a). An Alpha A (0.25) gives B x 0.75, alpha
    # 1 - 0.75 x (1 - 0.5) = 0.625; an Alpha B (0.5) gives A x 0.25 + 0, alpha 0.625.
    "AddMix Alpha A, RGBA B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.15,0.3,0.45,0.625||-i A=solid:0.8,0.1,0.3,0.25#alpha -i B=solid:0.2,0.4,0.6,0.5 -i Mask=none"
    # Mix 0 with an Alpha B: rendered (not the identity, which the host would convert), (0, 0, 0, 0.5).
    "AddMix Alpha B, mix 0|net.sf.openfx.AddMix|general|*|notidentity+comps=RGBA+mean=0,0,0,0.5||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#alpha -i Mask=none mix=0"
    "AddMix RGBA A, Alpha B|net.sf.openfx.AddMix|general|*|comps=RGBA+mean=0.2,0.025,0.075,0.625||-i A=solid:0.8,0.1,0.3,0.25 -i B=solid:0.2,0.4,0.6,0.5#alpha -i Mask=none"
    # the box: the union of A's and B's (canonical 96 is pixel 90 at PAR 16/15)
    "AddMix bbox union|net.sf.openfx.AddMix|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none --frames 0"
    # Copy: by default B with the alpha of A; A disconnected: B (an identity); B disconnected: black with A's alpha
    "Copy default|net.sf.openfx.CopyPlugin|general|*|notidentity+comps=RGBA+mean=0.5,0.6,0.7,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy A none|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0.8||-i A=none -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy B none|net.sf.openfx.CopyPlugin|general|*|comps=RGBA+mean=0,0,0,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=none -i Mask=none"
    # each pair reads A (no chaining), None writes 0, the later pair into a channel wins
    "Copy pairs|net.sf.openfx.CopyPlugin|general|*|mean=0.3,0.1,0,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none from0=G to0=R from1=None to1=B from2=B to2=R from3=R to3=G"
    "Copy Layer Copy RGBA|net.sf.openfx.CopyPlugin|general|*|mean=0.1,0.2,0.3,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGBA"
    "Copy Layer Copy RGB, A alpha only|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0.8||-i A=solid:0.1,0.2,0.3,0.4#alpha -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGB"
    # the components: those of B and the channels written
    "Copy RGB B|net.sf.openfx.CopyPlugin|general|*|comps=RGBA+premult=UnPreMultiplied+mean=0.5,0.6,0.7,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none"
    # an RGB output on a host that supports it (hostDemo --components: the default is RGBA and Alpha,
    # where the output is RGBA)
    "Copy RGB B, Layer Copy RGB|net.sf.openfx.CopyPlugin|general|*|comps=RGB+premult=Opaque+mean=0.1,0.2,0.3||--components rgba,rgb,alpha -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none to0=None layerCopy=RGB"
    "Copy RGB B, Layer Copy RGB, RGBA host|net.sf.openfx.CopyPlugin|general|*|comps=RGBA+mean=0.1,0.2,0.3,0||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none to0=None layerCopy=RGB"
    # mask and mix: the copy mixed with B by mask times mix
    "Copy mask|net.sf.openfx.CopyPlugin|general|*|notidentity+mean=0.3,0.4,0.5,0.6||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0.5,0.5,0.5,0.5 to0=None layerCopy=RGBA"
    "Copy mix|net.sf.openfx.CopyPlugin|general|*|notidentity+mean=0.3,0.4,0.5,0.6||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGBA mix=0.5"
    "Copy mask and mix|net.sf.openfx.CopyPlugin|general|*|mean=0.4,0.5,0.6,0.7||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0.5,0.5,0.5,0.5 to0=None layerCopy=RGBA mix=0.5"
    "Copy inverted mask|net.sf.openfx.CopyPlugin|general|*|mean=0.42,0.52,0.62,0.72||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0.8,0.8,0.8,0.8 to0=None layerCopy=RGBA maskInvert=1"
    "Copy mix 0|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none mix=0"
    # a mix of 0 with an RGB B: the output is B, but RGBA (the alpha is written), so not an identity
    "Copy mix 0, RGB B|net.sf.openfx.CopyPlugin|general|*|notidentity+comps=RGBA+mean=0.5,0.6,0.7,0||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none mix=0"
    # A disconnected: copying a channel into itself, or Layer Copy, changes nothing, also with
    # (Un)premult by an alpha of 0; the defaults with an RGB B give B with an alpha of 0
    "Copy A none, red into red, unpremult|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0||-i A=none -i B=solid:0.5,0.6,0.7,0 -i Mask=none from0=R to0=R unpremult=A"
    "Copy A none, Layer Copy RGBA, unpremult|net.sf.openfx.CopyPlugin|general|*|identity+mean=0.5,0.6,0.7,0||-i A=none -i B=solid:0.5,0.6,0.7,0 -i Mask=none to0=None layerCopy=RGBA unpremult=A"
    "Copy A none, RGB B|net.sf.openfx.CopyPlugin|general|*|notidentity+comps=RGBA+mean=0.5,0.6,0.7,0||-i A=none -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none"
    # the mask from B's alpha (0.8), over the Mask input
    "Copy mask from B|net.sf.openfx.CopyPlugin|general|*|mean=0.18,0.28,0.38,0.48||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=solid:0,0,0,0 to0=None layerCopy=RGBA maskChannelInput=A"
    # unpremult by B's alpha (0.8): the copied channels times 0.8 (inverted: 0.2); alpha is not copied
    "Copy unpremult|net.sf.openfx.CopyPlugin|general|*|mean=0.08,0.16,0.24,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGB unpremult=A"
    "Copy unpremult inverted|net.sf.openfx.CopyPlugin|general|*|mean=0.02,0.04,0.06,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGB unpremult=A premultInvert=1"
    "Copy unpremult by green|net.sf.openfx.CopyPlugin|general|*|mean=0.06,0.6,0.18,0.24||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None layerCopy=RGBA unpremult=G"
    # the errors of the reference host: a channel that is not in A, or not in B for unpremult or the mask
    "Copy missing channel|net.sf.openfx.CopyPlugin|general|*|mean=0,0,0,0|error:A has no alpha~Missing input channel|-i A=solid:0.1,0.2,0.3,0.4#rgb -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=R"
    "Copy unpremult missing channel|net.sf.openfx.CopyPlugin|general|*|mean=0,0,0,0|error:B has no alpha~Non-existent channel used for unpremult|-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none unpremult=A"
    "Copy mask missing channel|net.sf.openfx.CopyPlugin|general|*|mean=0,0,0,0|error:B has no alpha~Non-existent channel used for mask|-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,1#rgb -i Mask=none maskChannelInput=A"
    # neither input connected: the default alpha is in neither (B is black RGB), as in the reference (float:
    # hostDemo fails a byte or short render that has no input)
    "Copy nothing connected|net.sf.openfx.CopyPlugin|general|float|mean=0,0,0,0|error:no input~Missing input channel|-i A=none -i B=none -i Mask=none"
    # Range From: B's frame range, A's or the union (hostDemo gives every clip the same range)
    "Copy range from B|net.sf.openfx.CopyPlugin|general|float|timedomain=0,25||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy range from all|net.sf.openfx.CopyPlugin|general|float|timedomain=0,25||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none rangeFrom=All"
    # Metadata From: the premultiplication state of B (hostDemo's solid inputs are unpremultiplied), A's
    # (opaque) or, with All, A's
    "Copy metadata from B|net.sf.openfx.CopyPlugin|general|float|premult=UnPreMultiplied+mean=0.5,0.6,0.7,0.8||-i A=file:diffa.pfm#opaque -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None"
    "Copy metadata from A|net.sf.openfx.CopyPlugin|general|float|premult=Opaque+mean=0.5,0.6,0.7,0.8||-i A=file:diffa.pfm#opaque -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None metadataFrom=A"
    "Copy metadata from all|net.sf.openfx.CopyPlugin|general|float|premult=Opaque+mean=0.5,0.6,0.7,0.8||-i A=file:diffa.pfm#opaque -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none to0=None metadataFrom=All"
    # Set BBox to (canonical 96 is pixel 90 at PAR 16/15): the union, also when nothing is copied; B's, A's
    # (B's with A disconnected). The "values" cases (64x48 files, A at 0,0, B at 200,200) check that an
    # input reads 0 outside its own box.
    "Copy bbox Union|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none --frames 0"
    "Copy bbox Union, nothing copied|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none to0=None --frames 0"
    "Copy bbox B|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=180,192,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none bbox=B --frames 0"
    "Copy bbox A|net.sf.openfx.CopyPlugin|general|*|notidentity+bounds=0,0,90,96||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -i Mask=none bbox=A --frames 0"
    "Copy bbox A, A none|net.sf.openfx.CopyPlugin|general|*|identity+bounds=180,192,270,288||-i A=none -i B=rod:192,192,288,288 -i Mask=none bbox=A --frames 0"
    "Copy bbox Union, B none|net.sf.openfx.CopyPlugin|general|*|bounds=0,0,90,96||-i A=rod:0,0,96,96 -i B=none -i Mask=none --frames 0"
    "Copy bbox Union, values|net.sf.openfx.CopyPlugin|general|float|bounds=0,0,264,248+tol=1e-3+mean=0.02346,0.02346,0.01173,0.04692||-i A=file:diffa.pfm@0,0 -i B=file:diffb.pfm@200,200 -i Mask=none --frames 0"
    "Copy bbox B, values|net.sf.openfx.CopyPlugin|general|float|bounds=200,200,264,248+mean=0.5,0.5,0.25,0||-i A=file:diffa.pfm@0,0 -i B=file:diffb.pfm@200,200 -i Mask=none bbox=B --frames 0"
    "Copy bbox A, values|net.sf.openfx.CopyPlugin|general|float|bounds=0,0,64,48+mean=0,0,0,1||-i A=file:diffa.pfm@0,0 -i B=file:diffb.pfm@200,200 -i Mask=none bbox=A --frames 0"
    # a multiplane host (hostDemo --multiplane renders the color layer): the Copy and To menus list
    # the channels of the layers of A and of B (by label), Layer Copy Layer the layers of A
    "Copy multiplane default|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.4||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none"
    "Copy multiplane, another layer into alpha|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.25||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i A@BackMotionVector=solid:0.25,0.75,0,0 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s from0=Backward.U"
    "Copy multiplane, A lacks the layer|net.sf.openfx.CopyPlugin|general|float|mean=0,0,0,0|error:A has no backward motion~Missing input channel|--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s from0=Backward.U"
    # writing another layer leaves the color layer as B has it, but is not an identity
    "Copy multiplane, alpha into another layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.8||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.25,0.75,0,0 -i Mask=none -s to0=Backward.U"
    "Copy multiplane, Layer Copy Layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.4||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i A@BackMotionVector=solid:0.25,0.75,0,0 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s layerCopyLayer=Backward.Motion"
    # (Un)premult and Mask From B by a channel of another layer of B (U is 0.5)
    "Copy multiplane, unpremult by another layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.05,0.1,0.15,0.8||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.5,0.75,0,0 -i Mask=none -s to0=Color.R -s from0=Color.R layerCopy=RGB -s unpremult=Backward.U"
    "Copy multiplane, mask from another layer|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.3,0.4,0.5,0.6||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.5,0.75,0,0 -i Mask=none -s to0=Color.R -s from0=Color.R layerCopy=RGBA -s maskChannelInput=Backward.U"
    "Copy multiplane, unpremult by a layer B lacks|net.sf.openfx.CopyPlugin|general|float|mean=0,0,0,0|error:B has no backward motion~Non-existent channel used for unpremult|--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 -i Mask=none -s unpremult=Backward.U"
    # A disconnected: another layer of B into alpha
    "Copy multiplane, A none, B's other layer into alpha|net.sf.openfx.CopyPlugin|general|float|notidentity+mean=0.5,0.6,0.7,0.25||--multiplane -i A=none -i B=solid:0.5,0.6,0.7,0.8 -i B@BackMotionVector=solid:0.25,0.75,0,0 -i Mask=none -s from0=Backward.U"
    # the default: the B input (identity)
    "Shuffle default|net.sf.openfx.ShufflePlugin|general|*|multipar=false+mean=0.5,0.6,0.7,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8"
    "Shuffle A and B|net.sf.openfx.ShufflePlugin|general|*|mean=0.3,0.6,0.1,0.8||-i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 outputR=2 outputG=7 outputB=0 outputA=9"
    # LayerRename: hostDemo has no multiplane suite, so it is an identity
    # (the planes themselves can only be tested in Natron)
    "LayerRename|net.sf.openfx.LayerRename|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 find=scene. renameColor=1"
    # B (the default input) disconnected: A gives the depth of the images
    "Shuffle B none|net.sf.openfx.ShufflePlugin|general|*|mean=0.3,0.2,0.1,0.4||-i A=solid:0.1,0.2,0.3,0.4 -i B=none outputR=2 outputG=1 outputB=0 outputA=3"
    # The bounding box (canonical 96 is pixel 90 at PAR 16/15): in version 4 it has B when B is connected, even
    # if every channel is read from A (0 to 3: A.r to A.a) or only constants (5: 1), also in the filter
    # context; B disconnected: A's (an identity on A). Versions 2 and 3 keep the box of the inputs that are
    # read: by default, version 2 reads A, and version 3 reads B, which it swaps with A on hosts without the
    # multiplane suites, so both are an identity on A; reading only A's channels in another order (not an
    # identity) gives A's box, without B.
    "Shuffle bbox, all from A|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=0,0,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=0 outputG=1 outputB=2 outputA=3 --frames 0"
    "Shuffle bbox, all from A, B none|net.sf.openfx.ShufflePlugin|general|*|identity+bounds=0,0,90,96||-i A=rod:0,0,96,96 -i B=none outputR=0 outputG=1 outputB=2 outputA=3 --frames 0"
    "Shuffle bbox, constant outputs|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=180,192,270,288||-i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=5 outputG=5 outputB=5 outputA=5 --frames 0"
    "Shuffle filter bbox, constant outputs|net.sf.openfx.ShufflePlugin|filter|*|notidentity+bounds=180,192,270,288||-i Source=rod:192,192,288,288 outputR=5 outputG=5 outputB=5 outputA=5 --frames 0"
    "Shuffle 2 bbox, all from A|net.sf.openfx.ShufflePlugin|general|*|identity+bounds=0,0,90,96||-m 2 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 --frames 0"
    "Shuffle 3 bbox, all from A|net.sf.openfx.ShufflePlugin|general|*|identity+bounds=0,0,90,96||-m 3 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 --frames 0"
    "Shuffle 2 bbox, A swizzled|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=0,0,90,96||-m 2 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=1 outputG=0 outputB=2 outputA=3 --frames 0"
    "Shuffle 3 bbox, A swizzled|net.sf.openfx.ShufflePlugin|general|*|notidentity+bounds=0,0,90,96||-m 3 -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 outputR=1 outputG=0 outputB=2 outputA=3 --frames 0"
    "Shuffle multiplane bbox, all from A|net.sf.openfx.ShufflePlugin|general|float|notidentity+bounds=0,0,270,288||--multiplane -i A=rod:0,0,96,96 -i B=rod:192,192,288,288 -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=A.Color.A --frames 0"
    # Shuffle 3 swaps A and B on hosts without the multiplane suites: kept, so
    # that version 3 projects render the same
    "Shuffle 3 A and B|net.sf.openfx.ShufflePlugin|general|*|mean=0.7,0.2,0.5,0.4||-m 3 -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 outputR=2 outputG=7 outputB=0 outputA=9"
    "Shuffle 3 B none|net.sf.openfx.ShufflePlugin|general|*|mean=0,0,0,0||-m 3 -i A=solid:0.1,0.2,0.3,0.4 -i B=none outputR=2 outputG=1 outputB=0 outputA=3"
    "Shuffle 2 A and B|net.sf.openfx.ShufflePlugin|general|*|mean=0.3,0.6,0.1,0.8||-m 2 -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8 outputR=2 outputG=7 outputB=0 outputA=9"
    "Shuffle 3 default|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0.4||-m 3 -i A=solid:0.1,0.2,0.3,0.4 -i B=solid:0.5,0.6,0.7,0.8"
    # the filter context: the A and B channels both read Source (so these tests
    # cannot detect an A/B swap). The Output components are those of Source
    # (RGBA in hostDemo), whatever outputComponents (1: RGB).
    "Shuffle filter|net.sf.openfx.ShufflePlugin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1"
    "Shuffle filter swap|net.sf.openfx.ShufflePlugin|filter|*|mean=0.75,0.5,0.25,1||-i Source=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle 3 filter|net.sf.openfx.ShufflePlugin|filter|float|mean=0.75,0.5,0.25,1||-m 3 -i Source=solid:0.25,0.5,0.75,1 outputR=8 outputB=6"
    "Shuffle 2 filter|net.sf.openfx.ShufflePlugin|filter|float|mean=0.75,0.5,0.25,1||-m 2 -i Source=solid:0.25,0.5,0.75,1 outputR=2 outputB=0"
    "Shuffle filter comps|net.sf.openfx.ShufflePlugin|filter|*|comps=RGBA+mean=0.75,0.5,0.25,1||-i Source=solid:0.25,0.5,0.75,1 outputComponents=1 outputR=8 outputB=6"
    # a multiplane host (hostDemo --multiplane, openfx#331; the menus list the channels by label).
    # hostDemo is a multiplane host without Natron's extension (kFnOfxImageEffectPropMultiPlanar
    # only): the channel menus list all the planes of A, then of B, so index 6 is A.DisparityRight.X;
    # Shuffle 4 finds its defaults by label (#405), the other tests set them by label.
    # The defaults are B's color channels:
    "Shuffle multiplane default|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0.4||--multiplane -i A=solid:0.5,0.6,0.7,0.8 -i B=solid:0.1,0.2,0.3,0.4"
    # an Alpha output with the defaults: B's alpha, not an identity of the RGBA input B (it was:
    # R, G and B, which an Alpha output does not get, were checked too)
    "Shuffle multiplane Alpha output|net.sf.openfx.ShufflePlugin|general|float|notidentity+comps=Alpha+mean=0.4||--multiplane -i A=solid:0.5,0.6,0.7,0.8 -i B=solid:0.1,0.2,0.3,0.4 outputComponents=Alpha"
    # Shuffle 3 keeps the fixed indices: R 6 A.DisparityRight.X, G 7 A.DisparityRight.Y (A has no disparity: 0),
    # B 8 A.Backward.U, A 9 A.Backward.V (A's backward motion vectors)
    "Shuffle 3 multiplane default|net.sf.openfx.ShufflePlugin|general|float|mean=0,0,0.25,0.75||-m 3 --multiplane -i A=solid:0.5,0.6,0.7,0.8 -i A@BackMotionVector=solid:0.25,0.75,0,0 -i B=solid:0.1,0.2,0.3,0.4"
    # R, G, B from B's color plane and A from another plane (B's backward motion vectors, whose U
    # is the first value of the solid) is not an identity of B: the alpha is that channel (#268)
    "Shuffle multiplane A from another plane|net.sf.openfx.ShufflePlugin|general|float|notidentity+mean=0.1,0.2,0.3,0.25||--multiplane -i A=solid:0.5,0.6,0.7,0.8 -i B=solid:0.1,0.2,0.3,0.4 -i B@BackMotionVector=solid:0.25,0.75,0,0 -s outputR=B.Color.R -s outputG=B.Color.G -s outputB=B.Color.B -s outputA=B.Backward.U"
    # R, G, B from an RGB input (B, #rgb: openfx#330) and A from an Alpha-only input (A, #alpha:
    # hostDemo makes all four channels the solid's alpha, 0.4, so the distinct R, G, B values must
    # not show): the output alpha is that of A. Regression guards for the #375 scenario only: the
    # #375 bug (the alpha was 1) shows on Natron (NatronRenderer results in #375), not in hostDemo,
    # which has no dynamic choices: its output plane is SupportExt's hard-coded RGBA plane, which
    # the old test already handled. The second case (no multiplane suites, outputA=3 is A.a) never
    # used that code path.
    "Shuffle multiplane alpha-only A|net.sf.openfx.ShufflePlugin|general|float|notidentity+comps=RGBA+mean=0.1,0.2,0.3,0.4||--multiplane -i A=solid:0.9,0.8,0.7,0.4#alpha -i B=solid:0.1,0.2,0.3,1#rgb -s outputR=B.Color.R -s outputG=B.Color.G -s outputB=B.Color.B -s outputA=A.Color.A"
    "Shuffle alpha-only A|net.sf.openfx.ShufflePlugin|general|*|notidentity+comps=RGBA+mean=0.1,0.2,0.3,0.4||-i A=solid:0.9,0.8,0.7,0.4#alpha -i B=solid:0.1,0.2,0.3,1#rgb outputA=3"
    # a disconnected input reads 0 in every channel, alpha included, as the OFX spec says of a
    # missing image (black and transparent) (#504, SupportExt #326): the alpha from the disconnected
    # B, or the colour from the disconnected A, is 0 (it was 1 for the alpha on multiplane hosts), in
    # version 4 and in the obsolete versions 3 and 2
    "Shuffle multiplane B none, alpha from B|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0||--multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=none -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle 3 multiplane B none, alpha from B|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0||-m 3 --multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=none -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle 2 multiplane B none, alpha from B|net.sf.openfx.ShufflePlugin|general|float|mean=0.1,0.2,0.3,0||-m 2 --multiplane -i A=solid:0.1,0.2,0.3,0.4 -i B=none -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle multiplane A none, colour from A|net.sf.openfx.ShufflePlugin|general|float|mean=0,0,0,0.8||--multiplane -i A=none -i B=solid:0.5,0.6,0.7,0.8 -s outputR=A.Color.R -s outputG=A.Color.G -s outputB=A.Color.B -s outputA=B.Color.A"
    "Shuffle multiplane A none, alpha from A|net.sf.openfx.ShufflePlugin|general|float|mean=0.5,0.6,0.7,0||--multiplane -i A=none -i B=solid:0.5,0.6,0.7,0.8 -s outputA=A.Color.A"
    # isIdentity is false where the render does not copy the input (a host would pass the input
    # through instead of rendering). KeyMix: out of A, but in the mask, the output is
    # B * (1 - mask * mix), here 0, not B (issue #321).
    "KeyMix out of A|net.sf.openfx.KeyMix|filter|*|notidentity+mean=0,0,0,0||-i A=file:autocrop.pfm -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,1 --frames 0 --window 100,100,200,200"
    # no mask (Mask disconnected): the mask is 0, the output is B
    "KeyMix no mask|net.sf.openfx.KeyMix|filter|*|identity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    # A disconnected, inverted mask 0.5: B * 0.5; inverted mask, out of its RoD: the mask is 1, A
    "KeyMix no A inverted|net.sf.openfx.KeyMix|filter|*|notidentity+mean=0.125,0.25,0.375,0.5||-i A=none -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:0.5,0.5,0.5,0.5 maskInvert=1"
    "KeyMix inverted out of mask|net.sf.openfx.KeyMix|filter|*|notidentity+mean=1,1,1,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm maskInvert=1 --frames 0 --window 100,100,200,200"
    "KeyMix out of mask|net.sf.openfx.KeyMix|filter|*|identity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm --frames 0 --window 100,100,200,200"
    # without multi-resolution (--ofx11), ofxsMaskRoDExcludesRenderWindow() skips its test (SupportExt
    # #232): the same output, but not an identity
    "KeyMix out of mask, OFX 1.1 host|net.sf.openfx.KeyMix|filter|float|notidentity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm --frames 0 --window 100,100,200,200 --ofx11"
    # SpriteSheet (#434): the output is the sprite (64x64 pixels, RoD 0,0-64,64), black outside it, where a
    # host without multi-resolution (--ofx11) renders the project too (it showed the neighbouring sprites)
    "SpriteSheet sprite|net.sf.openfx.SpriteSheet|filter|*|bounds=0,0,64,64+mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0"
    "SpriteSheet sprite, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0 --window 10,10,20,20 --ofx11"
    # sprite 12 (11 columns of 64 pixels in 720) is in the second row and column, at 64,448 in the source:
    # above it (x inside, y outside), the source has the sprite of the row above
    "SpriteSheet above the sprite, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=0,0,0,0||-i Source=solid:1,1,1,1 spriteRange=12,12 --frames 0 --window 10,100,20,110 --ofx11"
    "SpriteSheet right of the sprite, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=0,0,0,0||-i Source=solid:1,1,1,1 --frames 0 --window 100,10,110,20 --ofx11"
    # the window 60-70 straddles the right edge (x = 64): 4 columns of 10 inside
    "SpriteSheet sprite edge, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=0.4,0.4,0.4,0.4||-i Source=solid:1,1,1,1 --frames 0 --window 60,10,70,20 --ofx11"
    # at render scale 0.5, a sprite of 63 pixels covers 32 pixels (the RoD, enclosing): the last one is inside
    "SpriteSheet odd sprite at scale 0.5|net.sf.openfx.SpriteSheet|filter|*|bounds=0,0,32,32+mean=1,1,1,1||-i Source=solid:1,1,1,1 spriteSize=63,63 --scale 0.5 --frames 0"
    # KeyMix Bounding Box (issue #278), with autocrop.pfm (64x48, 1/6 white: 512 pixels, opaque) as inputs
    # and a mask: only the chosen bounding box is rendered. Union: B at (0,0) and A at (100,50) give
    # the box (0,0)-(164,98), 0.5 * 512 + 0.5 * 512 white in 164 * 98 pixels: 0.0319 (B or A alone
    # would give 0.0833). B (RGB): 0.5 * A + 0.5 * B = 0.5 + 0.5/6 in the B box. A, with alpha from
    # B: A in the A box. Where the output is B (no A channel), the RoD is B's whatever the choice:
    # B in its box, 1/6 (the A RoD, the project frame, would give 0.0012)
    "KeyMix bbox union|net.sf.openfx.KeyMix|filter|*|tol=0.002+mean=0.0319,0.0319,0.0319,0.1911||-i A=file:autocrop.pfm@100,50 -i Source=file:autocrop.pfm -i Mask=solid:0.5,0.5,0.5,0.5"
    "KeyMix bbox B|net.sf.openfx.KeyMix|filter|*|mean=0.5833,0.5833,0.5833,1||-i A=solid:1,1,1,1 -i Source=file:autocrop.pfm -i Mask=solid:0.5,0.5,0.5,0.5 bbox=1"
    "KeyMix bbox A|net.sf.openfx.KeyMix|filter|*|mean=0.1667,0.1667,0.1667,1||-i A=file:autocrop.pfm -i Source=solid:0,0,0,1 -i Mask=solid:1,1,1,1 bbox=2 NatronOfxParamProcessA=0"
    "KeyMix bbox A no channel|net.sf.openfx.KeyMix|filter|*|identity+mean=0.1667,0.1667,0.1667,1||-i A=solid:1,1,1,1 -i Source=file:autocrop.pfm -i Mask=solid:1,1,1,1 bbox=2 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=0"
    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "KeyMix general RGB with mask|net.sf.openfx.KeyMix|general|*|comps=RGB+mean=1,1,1||--components rgba,rgb,alpha -i A=solid:1,1,1,1#rgb -i B=solid:0.25,0.5,0.75,1#rgb -i Mask=solid:1,1,1,1 --frames 0"
    "CopyRectangle RGB with mask|net.sf.openfx.CopyRectanglePlugin|general|*|comps=RGB+mean=1,1,1||--components rgba,rgb,alpha -i A=solid:1,1,1,1#rgb -i B=solid:0,0,0,1#rgb -i Mask=solid:1,1,1,1 --frames 0 --window 360,288,361,289"
    "Dissolve general RGB with mask|net.sf.openfx.DissolvePlugin|general|*|comps=RGB+mean=0.5,0.5,0.5||--components rgba,rgb,alpha -i 0=solid:0,0,0,1#rgb -i 1=solid:1,1,1,1#rgb -i Mask=solid:1,1,1,1 which=0.5 --frames 0"
    "IDistort RGB with mask|net.sf.openfx.IDistort|general|float|comps=RGB+mean=0.25,0.5,0.75||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,1#rgb -i UV=solid:0,0,0,1#rgb -i Mask=solid:1,1,1,1 --frames 0"
    "STMap RGB with mask|net.sf.openfx.STMap|general|float|comps=RGB+mean=0.25,0.5,0.75||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,1#rgb -i UV=solid:0.5,0.5,0,1#rgb -i Mask=solid:1,1,1,1 --frames 0"
    "LensDistortion RGB with mask|net.sf.openfx.LensDistortion|general|*|comps=RGB+mean=0.25,0.5,0.75||--components rgba,rgb,alpha -i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=solid:1,1,1,1 --frames 0"
    # HSVTool (issue #322): the default Output Alpha (Hue, full range) sets alpha to 1, even with Mix
    # 0; Clamp Black (on by default in HSVTool 1, issue #272) clamps float images; a gain other than 1 adjusts (saturation
    # 2/3 -> 0.5 here); outside the mask, a non-Source Output Alpha is 0. With Output Alpha = Source,
    # the alpha is the source alpha (it was 0), also with Premultiply.
    "HSVTool default alpha|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none"
    "HSVTool mix 0 alpha|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none mix=0"
    "HSVTool clamp black|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=1"
    "HSVTool 1 default clamp black|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 1 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none outputAlpha=0"
    "HSVTool default negatives|net.sf.openfx.HSVToolPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0"
    "HSVTool gain|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.375,0.5625,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 saturationAdjustmentGain=0"
    "HSVTool out of mask|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm -i HMask=none -i SMask=none -i BMask=none hueRotation=120 --frames 0 --window 100,100,200,200"
    # no adjustment, Output Alpha = Source: an identity (Clamp Black does not change byte images)
    "HSVTool no clamp|net.sf.openfx.HSVToolPlugin|filter|*|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0"
    "HSVTool clamp byte|net.sf.openfx.HSVToolPlugin|filter|byte|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0"
    # Output Alpha = Source: an identity with Mix 0 (even with Clamp Black on float), or outside the mask
    "HSVTool source mix 0|net.sf.openfx.HSVToolPlugin|filter|*|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 hueRotation=120 mix=0"
    "HSVTool source out of mask|net.sf.openfx.HSVToolPlugin|filter|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 hueRotation=120 --frames 0 --window 100,100,200,200"
    # byte, Premultiply, Clamp White: a colour above its alpha is clamped (R 0.5 / 0.25 = 2 -> 1)
    "HSVTool clamp white premult|net.sf.openfx.HSVToolPlugin|filter|byte|notidentity+mean=0.25,0.25,0.25,0.25||-i Source=solid:0.5,0.25,0.25,0.25 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 clampWhite=1 premult=1"
    "HSVTool source alpha|net.sf.openfx.HSVToolPlugin|filter|*|mean=0.75,0.25,0.5,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 hueRotation=120"
    "HSVTool premult|net.sf.openfx.HSVToolPlugin|filter|*|mean=0.375,0.125,0.25,0.5||-i Source=solid:0.125,0.25,0.375,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 premult=1 hueRotation=120"
    # Set Saturation and Set Brightness (issue #293, off by default): (0.25, 0.5, 0.75) is HSV (210, 2/3,
    # 0.75); saturation set to 0.2 gives min = 0.75 * (1 - 0.2) = 0.6, and G halfway at hue 210 (an
    # offset of 0.2 would give a saturation of 0.867); brightness set to 0.5 gives max 0.5, min
    # 0.5 / 3 (an offset would give 1.25)
    "HSVTool set saturation|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.6,0.675,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setSaturation=1 saturationAdjustment=0.2"
    "HSVTool set brightness|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.16667,0.33333,0.5,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setBrightness=1 brightnessAdjustment=0.5"
    # The adjustments are weighted by the Output Alpha coefficient (issue #293): the saturation range
    # (0, 0.5) with rolloff 0.5 gives (0.25, 0.5, 0.75) a saturation coefficient of 2/3 and a hue
    # coefficient of 1. With Output Alpha = Hue, the saturation is set to 0.2 (alpha 1); version 1
    # weights by min(all), 2/3: saturation 2/3 + 2/3 * (0.2 - 2/3) = 0.35556, min 0.48333, G 0.61667.
    "HSVTool set saturation, rolloff, output hue|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.6,0.675,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=1 clampBlack=0 setSaturation=1 saturationAdjustment=0.2 saturationRange=0,0.5 saturationRangeRolloff=0.5"
    "HSVTool 1 set saturation, rolloff, output hue|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.48333,0.61667,0.75,1||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none outputAlpha=1 clampBlack=0 setSaturation=1 saturationAdjustment=0.2 saturationRange=0,0.5 saturationRangeRolloff=0.5"
    # Output Alpha = Source weights by the hue coefficient (1): the saturation is set to 0.2, alpha kept
    "HSVTool set saturation, rolloff, output source|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.6,0.675,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setSaturation=1 saturationAdjustment=0.2 saturationRange=0,0.5 saturationRangeRolloff=0.5"
    # Set Brightness -0.5 in the brightness rolloff (0.6, 0.9), Output Alpha = Brightness: weight and alpha
    # 0.5, brightness 0.75 + 0.5 * (-0.5 - 0.75) = 0.125 (a target clamped to 0 would give 0.375), colour
    # 1/6 times the source
    "HSVTool set brightness negative, rolloff|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0.041667,0.083333,0.125,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=3 clampBlack=0 setBrightness=1 brightnessAdjustment=-0.5 brightnessRange=0.9,1.1 brightnessRangeRolloff=0.3"
    # The adjusted brightness is clamped to zero (issue #293); version 1 clamps it only with Set Brightness:
    # an offset of -1 gives the brightness -0.25, and the colour -1/3 times the source
    "HSVTool set brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0,0,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 setBrightness=1 brightnessAdjustment=-0.5"
    "HSVTool brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0,0,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=none -i SMask=none -i BMask=none outputAlpha=0 clampBlack=0 brightnessAdjustment=-1"
    "HSVTool 1 set brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=0,0,0,1||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none outputAlpha=0 clampBlack=0 setBrightness=1 brightnessAdjustment=-0.5"
    "HSVTool 1 brightness negative|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=-0.08333,-0.16667,-0.25,1||-m 1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none outputAlpha=0 clampBlack=0 brightnessAdjustment=-1"
    # Version 1 on the negative colour (-0.1, -0.2, -0.3) (saturation -2, brightness -0.1) within the
    # extended ranges: hue rotation 30 clamps the saturation to 0, and the brightness stays -0.1 (grey)
    "HSVTool 1 negative colour, hue rotation|net.sf.openfx.HSVToolPlugin|filter|float|notidentity+mean=-0.1,-0.1,-0.1,1||-m 1 -i Source=solid:-0.1,-0.2,-0.3,1 -i Mask=none outputAlpha=0 clampBlack=0 saturationRange=-3,1 brightnessRange=-1,1 hueRotation=30"
    # HMask, SMask and BMask inputs (issues #293, #495): the alpha of each one scales the hue, saturation or
    # brightness coefficient (the other two inputs are disconnected). HMask 0.5: the hue rotation 90 becomes
    # 45 (hue 255) and the output alpha (Hue) is 0.5. Inverted, 0.25: 1 - 0.25 = 0.75, rotation 67.5 (hue
    # 277.5), alpha 0.75 (not inverted, 0.25 would give hue 232.5). SMask with Output Alpha = Hue: the
    # saturation coefficient does not weight the adjustments (rotation 90, hue 300), alpha 1. BMask, Output
    # Alpha = Brightness, Set Brightness 0.5: brightness 0.75 + 0.5 * (0.5 - 0.75) = 0.625, alpha 0.5. Version
    # 1 has no such inputs.
    "HSVTool hue mask|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.375,0.25,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=solid:1,1,1,0.5#alpha -i SMask=none -i BMask=none hueRotation=90"
    "HSVTool hue mask inverted|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.5625,0.25,0.75,0.75||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=solid:1,1,1,0.25#alpha -i SMask=none -i BMask=none hueRotation=90 hueMaskInvert=1"
    # Invert of Output Alpha (issue #495): HMask 0.25 gives the hue coefficient 0.25 (rotation 22.5, hue
    # 232.5), and the written alpha is 1 - 0.25
    "HSVTool output alpha inverted|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.3125,0.75,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=solid:1,1,1,0.25#alpha -i SMask=none -i BMask=none hueRotation=90 outputAlphaInvert=1"
    # The output alpha of byte images is rounded: the inverted hue mask 1 - 128/255 = 127/255 is written as
    # 127 (truncated, 255 * a = 126.99998 gave 126); no adjustment, the colours are copied
    "HSVTool output alpha rounding|net.sf.openfx.HSVToolPlugin|filter|byte|mean=0.25098,0.50196,0.74902,0.49804+tol=0.002||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=solid:1,1,1,0.5#alpha -i SMask=none -i BMask=none hueMaskInvert=1"
    "HSVTool saturation mask, output hue|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.75,0.25,0.75,1||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=solid:1,1,1,0.5#alpha -i BMask=none hueRotation=90"
    "HSVTool brightness mask, output brightness|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.20833,0.41667,0.625,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none -i HMask=none -i SMask=none -i BMask=solid:1,1,1,0.5#alpha outputAlpha=3 setBrightness=1 brightnessAdjustment=0.5"
    # The Mask still masks the whole effect: HMask 0.5 gives the hue (255) of (0.375, 0.25, 0.75), mixed
    # half with Source by the Mask 0.5
    "HSVTool hue mask and mask|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.3125,0.375,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,0.5#alpha -i HMask=solid:1,1,1,0.5#alpha -i SMask=none -i BMask=none outputAlpha=0 hueRotation=90"
    # Outside the HMask image (autocrop.pfm is 64x48), the hue coefficient is 0: no rotation, and the output
    # alpha (Hue) is 0
    "HSVTool hue mask outside|net.sf.openfx.HSVToolPlugin|filter|*|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none -i HMask=file:autocrop.pfm -i SMask=none -i BMask=none hueRotation=120 --frames 0 --window 100,100,200,200"
    # DenoiseSharpen, RGB color model, R unchecked: B is denoised (issue #323)
    "DenoiseSharpen B, not R|net.sf.openfx.DenoiseSharpen|filter|float|notidentity+changed:Source||--frames 0 -i Source=file:convsrc.pfm -i Mask=none analysisLock=1 colorModel=3 NatronOfxParamProcessR=0 crbbNoiseLevelHigh=0.02"
    # ImageStatistics: the analysis buttons (pressed with -s, instanceChanged with
    # kOfxChangeUserEdited) set keys at the analyzed frames; the output is the input.
    # hostDemo's input frame range is 0..25. HSVL: hue in degrees, L=(min+max)/2. The ramp is (x+0.5)/720.
    "ImageStatistics frame|net.sf.openfx.ImageStatistics|filter|float|mean=0.25,0.5,0.75,1+value:statMean=0.25,0.5,0.75,1+keys:statMean=1+keys:statHSVLMean=0+value:autoCropMode=0||-i Source=solid:0.25,0.5,0.75,1 -s analyzeFrame"
    "ImageStatistics frame t=1|net.sf.openfx.ImageStatistics|filter|float|value:statMax=0.999306,0.999306,0.999306,0.999306+keys:statMax=1+keyrange:statMax=1,1||-i Source=ramp -s analyzeFrame@1"
    "ImageStatistics HSVL|net.sf.openfx.ImageStatistics|filter|float|value:statHSVLMean=210,0.666667,0.75,0.5+keys:statHSVLMean=1+keys:statMean=0||-i Source=solid:0.25,0.5,0.75,1 -s analyzeFrameHSVL"
    "ImageStatistics sequence|net.sf.openfx.ImageStatistics|filter|float|keys:statMean=26+keyrange:statMean=0,25||--frames 0,1,2 -i Source=ramp -s analyzeSequence"
    # Custom with Frame Range 1-1 (its default) starts from the input range
    "ImageStatistics custom|net.sf.openfx.ImageStatistics|filter|float|value:frameRange=0,25||-i Source=ramp sequenceRange=Custom"
    "ImageStatistics custom 5-7|net.sf.openfx.ImageStatistics|filter|float|keys:statMean=3+keyrange:statMean=5,7||-i Source=ramp frameRange=5,7 sequenceRange=Custom -s analyzeSequence"
    # the box of the non-black pixels, in canonical coordinates: the file pixels
    # (110,58)-(142,74) at the project PAR 768/720 (x * 16/15). RGBA: the
    # pixels are opaque, so the box is the whole input (100,50)-(164,98).
    "ImageStatistics auto crop|net.sf.openfx.ImageStatistics|filter|float|value:autoCropBottomLeft=117.333333,58+value:autoCropSize=34.133333,16+keys:autoCropSize=1||-i Source=file:autocrop.pfm@100,50 -s analyzeFrameAutoCrop"
    "ImageStatistics auto crop RGBA|net.sf.openfx.ImageStatistics|filter|float|value:autoCropBottomLeft=106.666667,50+value:autoCropSize=68.266667,48||-i Source=file:autocrop.pfm@100,50 autoCropMode=RGBA -s analyzeFrameAutoCrop"
    # Degenerate inputs that used to give NaN or infinite values (NaN audit): the outputs must be
    # finite (a NaN output pixel fails hostDemo). A 2-pixel analysis (size 1x1 at PAR 768/720) has
    # no skewness and kurtosis: 0 (it was infinity).
    "ImageStatistics 2 pixels|net.sf.openfx.ImageStatistics|filter|float|value:statSkewness=0,0,0,0+value:statKurtosis=0,0,0,0||-i Source=ramp restrictToRectangle=1 bottomLeft=100,100 size=1,1 -s analyzeFrame"
    # Any render scale (issue #66: OFX 1.1 hosts such as VEGAS cannot be refused one; getRoD and
    # isIdentity used to fail): below full resolution the effect is an identity and analyzes
    # nothing. hostDemo presses the button at render scale 1, so the key is set.
    "ImageStatistics scale 0.5|net.sf.openfx.ImageStatistics|filter|*|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 --scale 0.5"
    "ImageStatistics frame scale 0.5|net.sf.openfx.ImageStatistics|filter|float|identity+mean=0.25,0.5,0.75,1+value:statMean=0.25,0.5,0.75,1+keys:statMean=1||-i Source=solid:0.25,0.5,0.75,1 -s analyzeFrame --scale 0.5"
    # LensDistortion 5 (#302): Direction defaults to Undistort (version 4, obsolete: Distort). The
    # STMap output of the Nuke model with K1 0.05 and the center at 0.5,0, in the window x 100-200, y
    # 250-330: mean u 0.1692 (Undistort) or 0.2401 (Distort).
    "LensDistortion default undistort|net.sf.openfx.LensDistortion|general|float|mean=0.1692,0.5037,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 outputMode=STMap --frames 0 --window 100,250,200,330"
    # LensDistortion 5: with the Lens Spherical (the default), Squeeze, Twist, Scale and Asymmetric have no effect,
    # as in the tests/nuke reference (the cases below set Anamorphic, lens=1)
    "LensDistortion spherical lens ignores squeeze|net.sf.openfx.LensDistortion|general|float|mean=0.1692,0.5037,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 anamorphicSqueeze=2 anamorphicTwist=30 anamorphicScale=1.5,1 asymmetricDistortion=0.1,0.05 outputMode=STMap --frames 0 --window 100,250,200,330"
    # a spherical lens with K1 and K2 at 0 is an identity, whatever its anamorphic parameters
    "LensDistortion spherical lens k 0 identity|net.sf.openfx.LensDistortion|general|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=checker:16 anamorphicSqueeze=2 anamorphicTwist=30 anamorphicScale=1.5,1 asymmetricDistortion=0.1,0.05 --frames 0"
    "LensDistortion 4 default distort|net.sf.openfx.LensDistortion|general|float|mean=0.2401,0.5033,1,1||-m 4 -i Source=checker:16 k1=0.05 center=0.5,0 outputMode=STMap --frames 0 --window 100,250,200,330"
    # LensDistortion 5 Twist 30 and Scale 1.5,1 (no radial distortion, center 0.5,0, Distort): the STMap is
    # the scale along the twisted axes about the center, mean u 0.0116 and v 0.3521 in the same window
    "LensDistortion twist scale|net.sf.openfx.LensDistortion|general|float|mean=0.0116,0.3521,1,1||-i Source=checker:16 center=0.5,0 anamorphicTwist=30 anamorphicScale=1.5,1 direction=0 outputMode=STMap --frames 0 --window 100,250,200,330 lens=1"
    # Undistort (the default) with Twist and Scale: K1 0.05, center 0.5,0, in the same window, mean u, v
    # -0.0598, 1.1396 (Twist 45, Scale 2,0.5) and 0.2538, 0.5700 (Twist 20, Scale 1.2,0.9); the linear part
    # is inverted in closed form (Newton alone did not converge with Twist 45 and Scale 2,0.5)
    "LensDistortion undistort twist 45 scale 2,0.5|net.sf.openfx.LensDistortion|general|float|mean=-0.0598,1.1396,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 anamorphicTwist=45 anamorphicScale=2,0.5 outputMode=STMap --frames 0 --window 100,250,200,330 lens=1"
    "LensDistortion undistort twist 20 scale 1.2,0.9|net.sf.openfx.LensDistortion|general|float|mean=0.2538,0.57,1,1||-i Source=checker:16 k1=0.05 center=0.5,0 anamorphicTwist=20 anamorphicScale=1.2,0.9 outputMode=STMap --frames 0 --window 100,250,200,330 lens=1"
    # LensDistortion 5 (#302): where the model minifies (Scale 3, or 1/3 with Undistort: three source pixels
    # per output pixel), the filter's kernel is stretched over the footprint of the output pixel, so a
    # one-pixel checker averages to 0.5. The filter's ordinary interpolation (version 4, here with a K1 of
    # -0.3) gives values from 0 to 1. No case has an upstream (concatenated) transform: hostDemo does not
    # concatenate; a minifying one also stretches the kernel (the footprint is in the original source).
    "LensDistortion minify distort|net.sf.openfx.LensDistortion|general|float|range=0.45,0.55+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 anamorphicScale=3,3 direction=0 --frames 0 --window 300,250,400,330 lens=1"
    "LensDistortion minify undistort|net.sf.openfx.LensDistortion|general|float|range=0.45,0.55+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 anamorphicScale=0.333333,0.333333 --frames 0 --window 300,250,400,330 lens=1"
    "LensDistortion 4 minify distort|net.sf.openfx.LensDistortion|general|float|max=1,1,1,1||-m 4 -i Source=checker:1 k1=-0.3 direction=0 --frames 0 --window 300,250,400,330"
    # the same at render scale 0.5 (checker:2 is one pixel at that scale), and with Box (the mean over the
    # 3x3-pixel footprint: 4/9 or 5/9). Impulse stays a point sample.
    "LensDistortion minify scale 0.5|net.sf.openfx.LensDistortion|general|float|range=0.45,0.55+mean=0.5,0.5,0.5,0.5||-i Source=checker:2 anamorphicScale=3,3 direction=0 --scale 0.5 --frames 0 --window 150,125,200,165 lens=1"
    "LensDistortion minify box|net.sf.openfx.LensDistortion|general|float|range=0.44,0.56+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 anamorphicScale=3,3 direction=0 filter=Box --frames 0 --window 300,250,400,330 lens=1"
    # tiled renders are the same as the full render where the kernel is stretched (the RoI covers it), with
    # Cubic and Keys (radius 2), Distort and Undistort
    "LensDistortion minify tile|net.sf.openfx.LensDistortion|general|float|nonconst+tile||-i Source=checker:3 k1=0.1 anamorphicScale=3,2.5 direction=0 --frames 0 --window 300,250,400,330 lens=1"
    "LensDistortion minify keys tile|net.sf.openfx.LensDistortion|general|float|nonconst+tile||-i Source=checker:3 k1=-0.2 anamorphicTwist=30 anamorphicScale=2.5,3 direction=0 filter=Keys --frames 0 --window 250,200,420,330 lens=1"
    "LensDistortion minify undistort tile|net.sf.openfx.LensDistortion|general|float|nonconst+tile||-i Source=checker:3 k1=0.05 anamorphicScale=0.35,0.4 filter=Keys --frames 0 --window 280,220,420,330 lens=1"
    # LensDistortion STMap output (u, v, 1, 1): PFBarrel squeeze 0, 3DE Classic filmback width 0 and
    # 3DE Standard cylindric bending b=-2 (sqrt(1+b)) gave a NaN RoD (nothing rendered). Models: 1
    # PFBarrel, 2 3DE Classic, 5 3DE4 Radial Standard Degree 4.
    "LensDistortion PFBarrel squeeze 0|net.sf.openfx.LensDistortion|general|float|mean=0.5,0.5,1,1||-i Source=checker:16 model=1 pfSqueeze=0 outputMode=STMap direction=0"
    "LensDistortion 3DE filmback 0|net.sf.openfx.LensDistortion|general|float|mean=0.5,0.5,1,1||-i Source=checker:16 model=2 tde4_filmback_width_cm=0 outputMode=STMap direction=0"
    "LensDistortion 3DE b=-2|net.sf.openfx.LensDistortion|general|float|mean=0.5,0.5,1,1||-i Source=checker:16 model=5 tde4_B_Cylindric_Bending=-2 outputMode=STMap direction=0"
    # IDistort and STMap (#303), float (the UV input has the output depth, and only float UV values
    # are supported). Version 3 does not multiply the output by the UV alpha; version 2 (-m 2,
    # obsolete) does.
    "IDistort UV alpha|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0.5 -i Mask=none"
    "IDistort v2 UV alpha|net.sf.openfx.IDistort|general|float|mean=0.25,0.25,0.25,0.5||-m 2 -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0.5 -i Mask=none"
    "STMap UV alpha|net.sf.openfx.STMap|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.5,0.5,0,0.5 -i Mask=none"
    "STMap v2 UV alpha|net.sf.openfx.STMap|general|float|mean=0.25,0.25,0.25,0.5||-m 2 -i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.5,0.5,0,0.5 -i Mask=none"
    # Multiple clip PARs (#435): STMap sets the output PAR to that of UV (only on hosts that support
    # multiple clip PARs, not hostDemo), and reads Source in its own pixels; IDistort and LensDistortion
    # need a single PAR, so they don't set it
    "STMap multiple clip PARs|net.sf.openfx.STMap|general|float|multipar=true+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0.5,0.5,0,1 -i Mask=none --frames 0"
    "Switch multiple clip PARs|net.sf.openfx.switchPlugin|general|*|multipar=true+mean=0.5,0.5,0.5,1||-i 0=solid:0.5,0.5,0.5,1 -i 1=solid:1,1,1,1 --frames 0"
    "IDistort single clip PAR|net.sf.openfx.IDistort|general|float|multipar=false+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,1 -i Mask=none --frames 0"
    # LensDistortion with the Format extent (640x480, PAR 1) on a host without multiple clip PARs (#435):
    # the output keeps the PAR of Source (768/720), and the format its canonical size, 600x480 pixels.
    # The STMap output of the identity model at x = 300 is U = 300.5 / 600 (300.5 / 640 = 0.4695 when the
    # model used the 640 pixels of the format)
    # with a Format PAR of 2: 1280 canonical, 1200 pixels, U = 300.5 / 1200 (it was 300.5 / 640)
    "LensDistortion format PAR 2, single clip PAR|net.sf.openfx.LensDistortion|general|float|tol=1e-4+mean=0.25042,0.41771,1,1||-i Source=checker:16 extent=0 NatronParamFormatPar=2 outputMode=STMap --frames 0 --window 300,200,301,201"
    "LensDistortion format, single clip PAR|net.sf.openfx.LensDistortion|general|float|multipar=false+tol=1e-4+mean=0.50083,0.41771,1,1||-i Source=checker:16 extent=0 outputMode=STMap --frames 0 --window 300,200,301,201"
    # Blur Channel B = 4 (square) pixels, across the edge of a 64-pixel checker at x=64: the pixels x=64
    # and 65 are white without blur (Blur Scale 0). The blur along x is 4 / PAR = 3.75 pixels (hostDemo's
    # PAR is 768/720), so with the Box filter (filter=1) the sampled area is 4.75 pixels wide: 2.875/4.75
    # and 3.875/4.75 white (mean 0.7105; version 2, in x pixels: 5 pixels wide, 3/5 and 4/5, mean 0.7).
    # The default Cubic filter is a separable kernel 4.75 pixels wide along x, at that exact width: the white part
    # of the normalized kernel weights gives a mean of 0.6983 (0.6922 with the scale rounded to 13/64, 4.923
    # pixels, as the tests/nuke reference does). tile: the render
    # window matches the full render (the UV RoI includes the pixels around the window).
    "IDistort blur box|net.sf.openfx.IDistort|general|float|tile+mean=0.7105,0.7105,0.7105,0.7105||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort v2 blur box|net.sf.openfx.IDistort|general|float|mean=0.7,0.7,0.7,0.7||-m 2 -i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --frames 0 --window 64,10,66,20"
    "IDistort blur cubic|net.sf.openfx.IDistort|general|float|tile+tol=2e-3+mean=0.6983,0.6983,0.6983,0.6983||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 --frames 0 --window 64,10,66,20"
    # the same with a sub-pixel U of 0.3: U is in square pixels, so it moves the sample by 0.3 / PAR = 0.28125
    # pixels. The kernel is evaluated at the exact width and offset of each tap, which gives 0.7483 (the tests/nuke
    # reference rounds the scale to 13/64, which gives 0.7406, and the offsets to 1/64 steps of the kernel's unit
    # width, which gives 0.74503)
    "IDistort blur cubic sub-pixel|net.sf.openfx.IDistort|general|float|tile+tol=1e-4+mean=0.7483,0.7483,0.7483,0.7483||-i Source=checker:64 -i UV=solid:0.3,0,4,1 -i Mask=none channelBlur=2 --frames 0 --window 64,10,66,20"
    # a sheared footprint with a blur: V = 1440 x (ramp - 0.5), so dv/dX = 2, and the blur is 2 x the ramp
    # (about 1 pixel here). Each axis gets the length of its own row of the blurred footprint: along x, 1 + 0.91
    # (dx/dY is 0), which gives 0.1385 near this checker edge (the tests/nuke reference gives the longer row,
    # along y, its length hypot(1 + 0.97, 2), and x the footprint's area divided by it: 0.0797)
    "IDistort blur shear|net.sf.openfx.IDistort|general|float|tile+tol=1e-3+mean=0.1385,0.1385,0.1385,0.1385||-i Source=checker:16 -i UV=ramp -i Mask=none uvOffset=0.5,0.5 uvScale=0,1440 channelBlur=2 blurScale=2 --frames 0 --window 350,100,352,102"
    "IDistort blur scale 0|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 blurScale=0 filter=1 --frames 0 --window 64,10,66,20"
    # the same at render scale 0.5: the blur is in full-scale pixels, so the Box area is 1 + 1.875 pixels
    # wide at x=32 and 33 (the edge is at x=32): 1.9375/2.875 and 1 white (mean 0.837; 0.7 if the blur
    # ignored the scale)
    "IDistort blur scale 0.5|net.sf.openfx.IDistort|general|float|mean=0.837,0.837,0.837,0.837||-i Source=checker:64 -i UV=solid:0,0,4,1 -i Mask=none channelBlur=2 filter=1 --scale 0.5 --frames 0 --window 32,5,34,10"
    # a huge blur (1e30, unpremultiplied by alpha 1e-30: inf without the clamp to the source size) is
    # finite: the average of the solid source, with the Box and the Cubic filters
    "IDistort blur huge|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 filter=1 --frames 0 --window 300,300,302,302"
    "IDistort blur huge cubic|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 --frames 0 --window 300,300,302,302"
    # a full-width band of 64 rows with that blur: the taps per pixel are bounded (at most 64 x 64,
    # or O(1) for Box). The Cubic band renders in about 5 s in a release build (the full frame, 9
    # times the rows, took 32 s, and 4.5 minutes in a debug build): maxsec=20 keeps the 4x margin of
    # the full frame's 120 s, for slower runners, and fails if the taps per pixel grow 4 times.
    "IDistort blur huge band|net.sf.openfx.IDistort|general|float|maxsec=20+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 --frames 0 --window 0,256,720,320"
    "IDistort blur huge box band|net.sf.openfx.IDistort|general|float|maxsec=20+mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,1,1e-30 -i Mask=none channelBlur=2 unpremultUV=1 blurScale=1e30 filter=1 --frames 0 --window 0,256,720,320"
    # Box with a blur, Black Outside off (the default): the sampled area far outside the image (U = -1000)
    # repeats the edge pixels (a solid 0.5), it is not black
    "IDistort blur box outside|net.sf.openfx.IDistort|general|float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:-1000,0,4,1 -i Mask=none channelBlur=2 filter=1 black_outside=0 --frames 0 --window 300,300,302,302"
    # a blur of 128 square pixels (a Cubic kernel 1 + 128/PAR = 121 pixels wide along x, with a tap every
    # 4 pixels, each the mean of its 4-pixel cell centred on the tap), 40 pixels right of the edge of a
    # 512-pixel checker at x=512: the white part of the kernel is 0.8034 (another width gives another value)
    "IDistort blur 128|net.sf.openfx.IDistort|general|float|tol=1e-3+mean=0.8034,0.8034,0.8034,0.8034||-i Source=checker:512 -i UV=solid:0,0,128,1 -i Mask=none channelBlur=2 --frames 0 --window 552,300,553,301"
    # a blur of 64 square pixels on a 1-pixel checker: the kernel (61 pixels wide along x, 65 along y) is
    # sampled every 2 x 3 pixels, each tap the mean of its 2x3 cell (a summed-area table), so the output is
    # 0.5 everywhere (point samples every 2 pixels would read only white or only black)
    "IDistort blur 64 checker 1|net.sf.openfx.IDistort|general|float|range=0.499,0.501+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 -i UV=solid:0,0,64,1 -i Mask=none channelBlur=2 --frames 0 --window 200,200,232,232"
    # Clamp with Black Outside: at x=0, a Rifman kernel 1 + 8/PAR = 8.5 pixels wide reads 0.5588 of white (0.5625
    # with its scale rounded to 8/64: 8 pixels)
    # (the rest is the black outside), and the clamp to the values read (black included) keeps it
    "IDistort blur clamp black outside|net.sf.openfx.IDistort|general|float|tol=2e-3+mean=0.5588,0.5588,0.5588,0.5588||-i Source=solid:1,1,1,1 -i UV=solid:0,0,8,1 -i Mask=none channelBlur=2 filter=6 clamp=1 black_outside=1 --frames 0 --window 0,100,1,101"
    # Clamp with the separable blur: Rifman's negative lobes would ring around the edges; clamped, the
    # values are within the source's [0, 1]
    "IDistort blur clamp|net.sf.openfx.IDistort|general|float|range=0,1||-i Source=checker:16 -i UV=solid:0,0,6,1 -i Mask=none channelBlur=2 filter=6 clamp=1 --frames 0 --window 40,40,120,120"
    # a blur that varies (blur = 8 x the ramp), rendered in a window: the tile matches the full render
    "IDistort blur ramp tile|net.sf.openfx.IDistort|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none channelBlur=2 blurScale=8 --frames 0 --window 100,100,300,250"
    # a blur that varies (B of the ramp x 40: about 20 here, 40 at the right edge) with large UV gradients
    # (U and V = 14400 x (ramp - 0.5): du/dx = dv/dx = 20), on a 1-pixel checker: the kernels here are about
    # 80 taps wide along x and y (the samples stay inside the image here), so they are strided (2 x 2 cells). Cells
    # read 0.5 (point taps with a stride of 2 would read one colour of the checker: 0 or 1), and the tile
    # matches the full render, whatever blur the rest of the frame has.
    "IDistort blur stride tile|net.sf.openfx.IDistort|general|float|tile+range=0.45,0.55+tol=0.02+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 -i UV=ramp -i Mask=none uvOffset=0.5,0.5 uvScale=14400,14400 channelBlur=2 blurScale=40 --frames 0 --window 350,200,370,230"
    # Premultiplied (unpremultUV) with a UV alpha of 0: no UV, transparent black (version 3; version 2 multiplies by 0)
    "IDistort unpremult alpha 0|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0 -i Mask=none unpremultUV=1 --frames 0"
    "STMap unpremult alpha 0|net.sf.openfx.STMap|general|float|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i UV=solid:0,0,0,0 -i Mask=none unpremultUV=1 --frames 0"
    # Premultiplied with a fractional UV alpha (#271): the UV values, premultiplied by 0.25, are divided by it
    # (exactly: a power of two), so these sample as "IDistort sub-pixel U through the PAR" and "STMap
    # sub-pixel" below (unchecked: 0.25 x the offset or position)
    "IDistort premultiplied alpha 0.25|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0.08,0,0,0.25 -i Mask=none unpremultUV=1 filter=2 --frames 0 --window 63,10,64,11"
    "STMap premultiplied alpha 0.25|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.300003,0.300003,0.300003,0.300003||-i Source=checker:64 -i UV=solid:0.00364583325,0.0276909725,0,0.25 -i Mask=none unpremultUV=1 filter=2 --frames 0 --window 10,63,11,64"
    # STMap and IDistort 3 without a blur (#302): where the UV map minifies (U scaled by 3.3, a ramp UV: 3.3
    # source pixels per output pixel along x), the filter's kernel is stretched over the footprint, so a
    # one-pixel checker averages to about 0.5 (supersampling gave up to 0.12 away from it); tiled renders are
    # the same as the full render. Version 2 (obsolete) is unchanged.
    "STMap minify|net.sf.openfx.STMap|general|float|range=0.45,0.55||-i Source=checker:1 -i UV=ramp -i Mask=none uvScale=3.3,1 --frames 0 --window 50,250,150,260"
    "STMap minify tile|net.sf.openfx.STMap|general|float|nonconst+tile||-i Source=checker:3 -i UV=ramp -i Mask=none uvScale=3.3,1 filter=Keys --frames 0 --window 60,200,160,300"
    "IDistort minify|net.sf.openfx.IDistort|general|float|range=0.45,0.55||-i Source=checker:1 -i UV=ramp -i Mask=none uvScale=1650,0 --frames 0 --window 50,250,150,260"
    "IDistort minify tile|net.sf.openfx.IDistort|general|float|nonconst+tile||-i Source=checker:3 -i UV=ramp -i Mask=none uvScale=1650,300 filter=Keys --frames 0 --window 60,200,160,300"
    # IDistort 3.0 takes U in square pixels: U = 4 moves by 4/PAR = 3.75 pixels along x, so with the
    # Bilinear filter (filter=2) pixel 60 samples x = 64.25, 0.75 white; version 2 samples 64.5, white
    "IDistort U square pixels|net.sf.openfx.IDistort|general|float|mean=0.75,0.75,0.75,0.75||-i Source=checker:64 -i UV=solid:4,0,0,1 -i Mask=none filter=2 --frames 0 --window 60,10,61,11"
    "IDistort v2 U pixels|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-m 2 -i Source=checker:64 -i UV=solid:4,0,0,1 -i Mask=none filter=2 --frames 0 --window 60,10,61,11"
    # IDistort 3.0 without a blur samples at the exact position (the tests/nuke reference rounds it to 1/64
    # pixel, a precision limit not copied). V = 0.3: pixel 63 (black, white above) samples y = 63.8, so Bilinear
    # (filter=2) gives 0.3, as version 2.
    "IDistort sub-pixel|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    "IDistort v2 sub-pixel|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-m 2 -i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    # U = 0.32 is divided by the PAR (16/15): pixel 63 (black, white on its right) samples x = 63.8; and at
    # --scale 0.5, V = 0.6 is 0.3 pixel: pixel 31 (the edge is at 32) samples y = 31.8
    "IDistort sub-pixel U through the PAR|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0.32,0,0,1 -i Mask=none filter=2 --frames 0 --window 63,10,64,11"
    "IDistort sub-pixel scale 0.5|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.6,0,1 -i Mask=none filter=2 --scale 0.5 --frames 0 --window 5,31,6,32"
    # STMap 3.0 likewise: V = 0.11076389 samples y = 576 V = 63.800003, so 0.300003, as version 2
    "STMap sub-pixel|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.300003,0.300003,0.300003,0.300003||-i Source=checker:64 -i UV=solid:0.014583333,0.11076389,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    "STMap v2 sub-pixel|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.300003,0.300003,0.300003,0.300003||-m 2 -i Source=checker:64 -i UV=solid:0.014583333,0.11076389,0,1 -i Mask=none filter=2 --frames 0 --window 10,63,11,64"
    # Box (filter=1) where the map magnifies averages the pixel's area: pixel 63 samples y = 63.8, so 0.3, as
    # version 2
    "IDistort box magnified|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=1 --frames 0 --window 10,63,11,64"
    "IDistort v2 box magnified|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=0.3,0.3,0.3,0.3||-m 2 -i Source=checker:64 -i UV=solid:0,0.3,0,1 -i Mask=none filter=1 --frames 0 --window 10,63,11,64"
    # Box (no blur) at a NaN position with a footprint of one pixel (stnan.pfm): the pixels render as with the other
    # filters, where ofxsFilterInterpolate2DSuper's Box integrated a NaN area (a debug build asserts, a release build
    # left the 9 pixels unwritten); in every version. Version 3 (Black Outside off by default) gives the edge pixel,
    # version 2 (on) black
    "STMap box NaN position|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0.3333333,0.3333333,0.3333333,0.3333333||-i Source=checker:16 -i UV=file:stnan.pfm -i Mask=none uvScale=1e300,1 wrapU=1 filter=1 --frames 0 --window 19,19,22,22"
    "STMap v2 box NaN position|net.sf.openfx.STMap|general|float|tol=1e-6+mean=0,0,0,0||-m 2 -i Source=checker:16 -i UV=file:stnan.pfm -i Mask=none uvScale=1e300,1 wrapU=1 filter=1 --frames 0 --window 19,19,22,22"
    # Box at a finite position with an infinite footprint (uvjinf.pfm, pixel (4,20)): the per-pixel interpolation,
    # where boxBlurSample got an infinite box (and version 2's ofxsFilterInterpolate2DSuper an infinite area); the
    # white pixel at the position (master's version 2 rendered the same, so this only guards the result)
    "IDistort box infinite footprint|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=1,1,1,1||-i Source=checker:16 -i UV=file:uvjinf.pfm -i Mask=none uvScale=1e300,1e300 filter=1 --frames 0 --window 4,20,5,21"
    "IDistort v2 box infinite footprint|net.sf.openfx.IDistort|general|float|tol=1e-6+mean=1,1,1,1||-m 2 -i Source=checker:16 -i UV=file:uvjinf.pfm -i Mask=none uvScale=1e300,1e300 filter=1 --frames 0 --window 4,20,5,21"
    # a huge blur (3e38 at Blur Scale 100) with Box: capped at the largest blur, the mean of the frame around
    # the pixel (finite)
    "IDistort box blur huge|net.sf.openfx.IDistort|general|float|tol=1e-4+mean=0.3870393,0.3870393,0.3870393,0.3870393||-i Source=checker:16 -i UV=solid:0,0.3,3e38,1 -i Mask=none filter=1 channelBlur=2 blurScale=100 --frames 0 --window 19,19,22,22"
    # where the map minifies, Box is the mean over the footprint: a tile matches the full render
    "STMap minify tile box|net.sf.openfx.STMap|general|float|nonconst+tile||-i Source=checker:3 -i UV=ramp -i Mask=none uvScale=3.3,1 filter=1 --frames 0 --window 60,200,160,300"
    # where the map minifies (#302), the kernel is stretched over the footprint: U = 3 (ramp - 0.0001), so
    # pixel 100 samples x = 301.284 with a footprint of 3 pixels, on checker:2 (V = 0: the bottom row, repeated
    # below), with the kernel read at the exact width and arguments (0.400798 with the width rounded to 64/21 and the
    # arguments to 1/64; 0.402444 with only the width rounded)
    "STMap minify 3 value|net.sf.openfx.STMap|general|float|tol=1e-5+mean=0.394667,0.394667,0.394667,0.394667||-i Source=checker:2 -i UV=ramp -i Mask=none uvScale=3,0 uvOffset=0.0001,0 black_outside=0 --frames 0 --window 100,10,101,11"
    # Impulse (filter=0) takes the pixel that contains the position plus 1e-4 pixel (#467), a tie-break for
    # float UV maps aimed at pixel edges: V = 0.49995 samples y = 63.99995, which takes pixel 64 (white), and
    # V = 0.495 samples y = 63.995, which takes pixel 63 (black), as version 2
    "IDistort impulse tie-break at an edge|net.sf.openfx.IDistort|general|float|mean=1,1,1,1||-i Source=checker:64 -i UV=solid:0,0.49995,0,1 -i Mask=none filter=0 --frames 0 --window 10,63,11,64"
    "IDistort impulse near an edge|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||-i Source=checker:64 -i UV=solid:0,0.495,0,1 -i Mask=none filter=0 --frames 0 --window 10,63,11,64"
    "IDistort v2 impulse near an edge|net.sf.openfx.IDistort|general|float|mean=0,0,0,0||-m 2 -i Source=checker:64 -i UV=solid:0,0.495,0,1 -i Mask=none filter=0 --frames 0 --window 10,63,11,64"
    # VectorBlur (uniform, Motion Amount 1): a vertical vector of 4 pixels (UV Offset, no UV input) spreads the impulse over rows 30-34 with the
    # weights 1/8, 1/4, 1/4, 1/4, 1/8; the vector read from a UV input at the Source's depth (0.5 times 8); the mask
    # and the mix; the region of definition grown by UV Offset (half of 4) and Grow RoD (3); tiles, with vectors that
    # change across the picture
    "VectorBlur impulse|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur impulse row 34|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.125,0.125,0.125,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,34,33,35"
    "VectorBlur UV at the Source depth|net.sf.openfx.VectorBlur|general|*|mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0.5,0,1 -i Mask=none motionAmount=8,8 blurType=Uniform --frames 0 --window 32,32,33,33"
    # without a UV input, the U and V Channel choices are ignored, even the constant 1: the move is UV Offset only
    "VectorBlur no UV, V Channel 1|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 channelV=5 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur mask 0.5|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.625,0.625,0.625,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=solid:0.5,0.5,0.5,0.5 uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur mix 0.5|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.625,0.625,0.625,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 mix=0.5 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur Grow RoD|net.sf.openfx.VectorBlur|general|float|bounds=93,95,375,305||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none uvOffset=0,4 growBbox=0,3 motionAmount=1,1 blurType=Uniform --frames 0"
    # a half-pixel growth: Shutter Offset -0.25 moves the segments of (0, 2) by half a pixel up, and the sides are
    # rounded outwards (y 100 - 1 + 0.5 = 99.5 down to 99, 300 + 1 + 0.5 = 301.5 up to 302)
    "VectorBlur RoD rounded outwards|net.sf.openfx.VectorBlur|general|float|bounds=93,99,375,302||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none uvOffset=0,2 shutterOffset=-0.25 motionAmount=1,1 blurType=Uniform --frames 0"
    # Soft Lines spreads every pixel over 3 by 3 pixels: the region of definition grows by one pixel
    "VectorBlur Soft Lines RoD|net.sf.openfx.VectorBlur|general|float|bounds=92,99,376,301||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none softLines=1 --frames 0"
    # a Source beyond the format on every side: the output stays within the format, unless the mix lets the Source
    # through (UV Offset 3,1 and Grow RoD 2.4 do not grow it beyond the Source)
    "VectorBlur beyond the format|net.sf.openfx.VectorBlur|general|float|bounds=0,0,720,576||-i Source=rod:-21.333333333333332,-10,789.3333333333334,590 -i UV=none -i Mask=none uvOffset=3,1 growBbox=2.4,2.4 motionAmount=1,1 blurType=Uniform --frames 0 --window -30,-20,760,610"
    "VectorBlur mix 0.5 beyond the format|net.sf.openfx.VectorBlur|general|float|bounds=-20,-10,740,590||-i Source=rod:-21.333333333333332,-10,789.3333333333334,590 -i UV=none -i Mask=none uvOffset=3,1 growBbox=2.4,2.4 mix=0.5 motionAmount=1,1 blurType=Uniform --frames 0 --window -30,-20,760,610"
    # a Source entirely beyond the right and the top of the format draws nothing: with the mix, the output is the
    # Source where it shows through (without the mix, the region of definition is empty)
    "VectorBlur mix 0.5 outside the format|net.sf.openfx.VectorBlur|general|float|bounds=800,600,900,700||-i Source=rod:853.3333333333334,600,960,700 -i UV=none -i Mask=none uvOffset=3,1 mix=0.5 motionAmount=1,1 blurType=Uniform --frames 0 --window 700,560,1000,720"
    # the constant 0 as Alpha: every pixel has alpha 0, so no pixel moves, and the colours are not weighed by it:
    # the impulse stays whole
    "VectorBlur Alpha constant 0|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=solid:12,0,0,1 -i Mask=none alpha=4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur tile|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 blurType=Uniform --frames 0 --window 100,100,300,250"
    # an Alpha image (the ramp's alpha, UV.a): a window renders the same pixels as the full frame, at
    # every depth and at render scale 0.5
    "VectorBlur Alpha tile|net.sf.openfx.VectorBlur|general|*|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 alpha=3 blurType=Uniform --frames 0 --window 100,100,300,250"
    "VectorBlur Alpha tile scale 0.5|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 alpha=3 --scale 0.5 blurType=Uniform --frames 0 --window 50,50,150,125"
    # the default gaussian weights, Blur UV and Soft Lines: a window renders the same pixels as the full frame; Blur UV
    # reads the vectors of the whole Source (its UVs output: vectors of 6 to 7 pixels that change every 8 pixels,
    # blurred across the window's left edge, one pixel past a change)
    "VectorBlur gaussian Blur UV Soft Lines tile|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 alpha=3 blurUV=Linear softLines=1 --frames 0 --window 100,100,300,250"
    "VectorBlur Blur UV UVs tile|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=checker:8 -i Mask=none uvOffset=6,0 motionAmount=2,2 blurUV=Uniform output=1 --frames 0 --window 105,101,305,251"
    # VectorBlur, Blur UV Uniform with Invert UV at Shutter Offset 0 (UVs output): U is 5 at x = 88 to 95 and 4 at
    # x = 96 to 103 (checker:8 plus UV Offset 4, V the constant 0), 4.6875 and 3.75 pixels at the PAR of 16/15. Each
    # pixel spreads its vector backwards over [-u, 0] from its centre, so x = 93 receives (from x = 93 to 97) a mean
    # of 60/13 = 4.615385; without Invert UV it would receive only the 5s of x = 88 to 93 (5)
    "VectorBlur Invert UV, Shutter Offset 0|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=4.615385,0,0,0||-i Source=checker:8 -i UV=checker:8 -i Mask=none channelV=4 uvOffset=4,0 motionAmount=1,1 blurUV=Uniform invertUV=1 shutterOffset=0 output=1 --frames 0 --window 93,100,94,101"
    # VectorBlur, a Source of 360x288 pixels (the view's size) in the 720x576 format, vectors (12, 0): the pixels
    # of the format right of the Source are still black pixels of weight 1, so the segments that reach them fade; and
    # the segments are cut at the format's edges, not at the Source's, so a checker just inside the Source's right edge
    # keeps the taps beyond it (the means of a 1-D model of the rows)
    "VectorBlur still pixels outside the Source|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.088286,0.088286,0.088286,0.088286||--views=main:384x288 -i Source=solid:1,1,1,1 -i UV=solid:12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform growBbox=16,0 --frames 0 --window 360,100,372,101"
    "VectorBlur cut at the format's edges|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.262945,0.262945,0.262945,0.262945||--views=main:384x288 -i Source=checker:8 -i UV=solid:12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform growBbox=16,0 --frames 0 --window 350,100,360,101"
    # VectorBlur, the cut at the four edges of the format: vectors of 12 (square) pixels, Normalize off (each
    # pixel is the sum of the weights it receives, so the cut's factor shows), 8 pixels at each edge. The four edges
    # are cut alike, so the left and right edges give the same mean, and so do the bottom and top edges. The PAL pixel
    # aspect (768/720) makes the vectors along x 11.25 pixels long, hence the two means (a 1-D model of the cut:
    # 0.993541 along x, 0.988438 along y)
    "VectorBlur cut at the left edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.993541,0.993541,0.993541,0.993541||-i Source=solid:1,1,1,1 -i UV=solid:-12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 0,100,8,101"
    "VectorBlur cut at the right edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.993541,0.993541,0.993541,0.993541||-i Source=solid:1,1,1,1 -i UV=solid:12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 712,100,720,101"
    "VectorBlur cut at the bottom edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.988438,0.988438,0.988438,0.988438||-i Source=solid:1,1,1,1 -i UV=solid:0,-12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 100,0,101,8"
    "VectorBlur cut at the top edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.988438,0.988438,0.988438,0.988438||-i Source=solid:1,1,1,1 -i UV=solid:0,12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 100,568,101,576"
    # The same along the other axis: diagonal vectors (12, 8) with Shutter Offset 0 (the segments start at their
    # pixel), whose other axis goes beyond the bottom, top, left or right edge, are cut there too, alike. A model of
    # the cut gives a mean of 1.435415 for the bottom and top rows and 1.402928 for the left and right columns
    "VectorBlur cut at the bottom edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.435415,1.435415,1.435415,1.435415||-i Source=solid:1,1,1,1 -i UV=solid:12,-8,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 100,0,101,8"
    "VectorBlur cut at the top edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.435415,1.435415,1.435415,1.435415||-i Source=solid:1,1,1,1 -i UV=solid:12,8,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 100,568,101,576"
    "VectorBlur cut at the left edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.402928,1.402928,1.402928,1.402928||-i Source=solid:1,1,1,1 -i UV=solid:-8,12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 0,100,8,101"
    "VectorBlur cut at the right edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.402928,1.402928,1.402928,1.402928||-i Source=solid:1,1,1,1 -i UV=solid:8,12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 712,100,720,101"
    # Soft Lines at Motion Amount 0 (the default): every pixel is spread over 3 by 3, so it is no identity
    "VectorBlur Soft Lines at Motion Amount 0|net.sf.openfx.VectorBlur|general|float|notidentity+tol=1e-6+mean=0.111111,0.111111,0.111111,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none softLines=1 --frames 0 --window 32,32,33,33"
    # without Blur Inside, Soft Lines does not spread the still pixels: an identity at Motion Amount 0
    "VectorBlur Soft Lines without Blur Inside at Motion Amount 0|net.sf.openfx.VectorBlur|general|float|identity+tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none softLines=1 blurInside=0 --frames 0 --window 32,32,33,33"
    # nor when no pixel can move (no UV input, UV Offset 0), whatever Motion Amount is
    "VectorBlur Soft Lines without Blur Inside, nothing moves|net.sf.openfx.VectorBlur|general|float|identity+bounds=93,100,375,300||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none softLines=1 blurInside=0 motionAmount=1,1 --frames 0"
    # a short gaussian segment far from its pixel (0.70 to 0.71 pixel above it, a deviation of 1.6e-3 pixel):
    # the impulse moves to the pixel above, and its own pixel gets nothing (the weights do not underflow)
    "VectorBlur gaussian of a short far segment|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,0.01 shutterOffset=70 motionFalloff=0.08 motionAmount=1,1 --frames 0 --window 32,33,33,34"
    "VectorBlur gaussian of a short far segment, its pixel|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0,0,0,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,0.01 shutterOffset=70 motionFalloff=0.08 motionAmount=1,1 --frames 0 --window 32,32,33,33"
    # a gaussian of no width: a segment of 1e-8 pixel (deviation 4e-10 pixel) puts all its weight, 1, on the pixel
    # at its middle, 2 pixels along x and 1 along y (the slope 0.5), here without Normalize
    "VectorBlur gaussian of no width|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=1e-8,0.5e-8 shutterOffset=2e8 motionFalloff=0.08 motionAmount=1,1 normalize=0 --frames 0 --window 34,33,35,34"
    "VectorBlur gaussian of no width, its pixel|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0,0,0,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=1e-8,0.5e-8 shutterOffset=2e8 motionFalloff=0.08 motionAmount=1,1 normalize=0 --frames 0 --window 32,32,33,33"
    # FrameBlend Min/Max where no frame is used (FgM > 0 everywhere): 0 (it was +-infinity)
    "FrameBlend Min no frame|net.sf.openfx.FrameBlend|filter|*|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i FgM=solid:1,1,1,1 -i Mask=none operation=Min"
    # Product where no frame is used: the initial value, white (it was almost black on byte and short images, issue #335)
    "FrameBlend Product no frame|net.sf.openfx.FrameBlend|filter|*|mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,1 -i FgM=solid:1,1,1,1 -i Mask=none operation=Product"
    "FrameBlend Max no frame|net.sf.openfx.FrameBlend|filter|*|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i FgM=solid:1,1,1,1 -i Mask=none operation=Max"
    "FrameBlend Min|net.sf.openfx.FrameBlend|filter|*|mean=0.5,0.25,0.75,1||-i Source=solid:0.5,0.25,0.75,1 -i FgM=none -i Mask=none operation=Min frameRange=-2,0"
    # Retime (#309), general context, float, on hostDemo's default input (frames 0 to 25, red = t in
    # view 0, with the time drawn in black: tol=0.05). hostDemo has parametric parameters only with
    # --parametric, which rendertest does not pass yet (#569), so the time domain is set by Duration
    # (the speed is used on hosts with a Warp curve, e.g. Natron).
    "Retime speed 1|net.sf.openfx.Retime|general|float|identity+timedomain=0,25+tol=0.05+mean=10,0,0,1||--frames 10"
    # (version 2's default filter is Box, which blends frames at speed 2: Linear here)
    "Retime speed 2|net.sf.openfx.Retime|general|float|identity+timedomain=0,25+tol=0.05+mean=20,0,0,1||filter=2 speed=2 --frames 10"
    # Duration counts the input as whole frames in version 2 (26 frames at Duration 2: 0 to 51; at 0.5,
    # 13 frames: 0 to 12), and its length (25) in version 1 (0 to 50)
    "Retime duration 2|net.sf.openfx.Retime|general|float|identity+timedomain=0,51+tol=0.05+mean=5,0,0,1||filter=2 speed=0.5 duration=2 --frames 10"
    "Retime duration 0.5|net.sf.openfx.Retime|general|float|timedomain=0,12||speed=2 duration=0.5 --frames 0"
    "Retime v1 duration 2|net.sf.openfx.Retime|general|float|timedomain=0,50||-m 1 speed=0.5 duration=2 --frames 0"
    # Box filter (filter=3): the source frames from the output time to Shutter (default 1) frames after
    # it, source frame n covering n to n+1. At speed 1, the input frame; at speed 10, t=2 covers the
    # source frames 20 to 29, a tenth each, and 26 to 29 are transparent black (After = Black): the
    # mean is 0.1 x 0.998 x (20+...+25) = 13.47 (the time drawn in black: 0.998), alpha 0.6; at speed
    # 0.5, t=21 covers the source times 10.5 to 11: frame 10 only; with Shutter 2 at speed 2, t=5
    # covers the frames 10 to 13 (mean 11.5 x 0.998).
    "Retime Box speed 1|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=3 --frames 10"
    "Retime Box speed 10|net.sf.openfx.Retime|general|float|tol=0.05+mean=13.47,0,0,0.6||filter=3 speed=10 after=2 --frames 2"
    "Retime Box speed 0.5|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=3 speed=0.5 --frames 21"
    # Reverse input (version 2): the input reversed as whole frames, so Box at speed 1 and t = 0 covers source
    # times 25 to 26 (frame 25, mean 24.949); at speed 2, frames 24 and 25 (mean 24.5 x 0.998). Version 1
    # (Box not released) reverses around frame 25: t = 0 covers 24 to 25 (frame 24)
    "Retime reverse Box|net.sf.openfx.Retime|general|float|identity+tol=0.005+mean=24.949,0,0,1||filter=3 reverseInput=1 --frames 0"
    "Retime reverse Box speed 2|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=24.45,0,0,1||filter=3 speed=2 reverseInput=1 --frames 0"
    "Retime v1 reverse Box|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=23.95,0,0,1||-m 1 filter=3 reverseInput=1 --frames 0"
    "Retime Box shutter 2|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=11.48,0,0,1||filter=3 speed=2 shutter=2 --frames 5"
    # Timing: Input frame (timing=1), keys 0 at t=0 and 10 at t=20 on the Input frame (lookup): t=11 shows
    # input frame 5.5, and Box covers 5.5 to 6.5 (Shutter input frames from it: half frame 5, half frame 6,
    # mean 5.5 x 0.998; the Speed rule, to the input frame at t=12, would give frame 5 only); Linear blends
    # frames 7 and 8 at 7.25. Before and After are not used: -3 and 30, outside the input (0 to 25), are read
    # as they are, not Black or Loop. The time domain is the host's default (the input's), whatever Duration
    # (hostDemo has parametric parameters only with --parametric, which rendertest does not pass yet, #569).
    # Input frame is set before Timing here: setting Timing keys an Input frame that was never set (below).
    "Retime input frame keys Box|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=5.49,0,0,1||-s lookup@0=0 -s lookup@20=10 timing=1 --frames 11"
    "Retime input frame Linear|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=7.24,0,0,1||lookup=7.25 timing=1 filter=2 shutter=2 --frames 3"
    "Retime input frame before Black ignored|net.sf.openfx.Retime|general|float|tol=0.05+mean=-2.99,0,0,1||lookup=-3 timing=1 before=2 --frames 0"
    "Retime input frame after Loop ignored|net.sf.openfx.Retime|general|float|tol=0.05+mean=29.94,0,0,1||lookup=30 timing=1 after=3 --frames 0"
    # Setting Timing to Input frame (#598) keys an Input frame that was never set (no keys, value 0) to the
    # identity over the input frame range (hostDemo's: 0 to 25), as the reference's menu node: t=10 shows input
    # frame 10. An Input frame already set is kept (7 at t=3: input frame 7, an identity). hostDemo cannot
    # disconnect Source (Natron-Tests' plugins/openfx-misc covers the project range of a disconnected or
    # one-frame input).
    "Retime input frame default keys|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1+keys:lookup=2+keyrange:lookup=0,25||timing=1 --frames 10"
    "Retime input frame set is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=6.99,0,0,1+keys:lookup=0+value:lookup=7||lookup=7 timing=1 --frames 3"
    # Only the first switch keys Input frame (#618), through the hidden lookupInitialised: a value set by the user
    # is kept even at 0 without keys (input frame 0 at t=10); the first switch keys Input frame and marks it
    # initialised, and a second switch keeps the keys; an Input frame found set with the flag unset (7, as a
    # project saved before the flag loads) is kept and marked; with the flag set (a project saved after it), a
    # switch keeps an Input frame at 0 without keys.
    "Retime input frame set to 0 is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=0,0,0,1+keys:lookup=0+value:lookup=0+value:lookupInitialised=1||lookup=0 timing=1 --frames 10"
    "Retime input frame keyed once|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1+keys:lookup=2+keyrange:lookup=0,25+value:lookupInitialised=1||timing=1 timing=0 timing=1 --frames 10"
    "Retime input frame found set is marked|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=6.99,0,0,1+keys:lookup=0+value:lookup=7+value:lookupInitialised=1||lookup=7 lookupInitialised=0 timing=1 --frames 3"
    "Retime input frame initialised is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=0,0,0,1+keys:lookup=0+value:lookup=0+value:lookupInitialised=1||lookupInitialised=1 timing=1 --frames 10"
    "Retime filter timing triggers clip preferences|net.sf.openfx.Retime|filter|float|clipprefs=timing||--frames 0"
    # Shutter has no range, as the reference's shutter and length (negative: back from the output time), and a
    # 0 to 1 slider
    "Retime shutter range|net.sf.openfx.Retime|filter|float|min=shutter:-1.7976931348623157e308+display=shutter:0,1||--frames 0"
    "Retime input frame time domain|net.sf.openfx.Retime|general|float|timedomain=default+clipprefs=timing||timing=1 duration=2 --frames 0"
    # FrameHold Set to Current Frame (#307), on the same default input: pressed at t=7, First Frame is 7
    # and every frame shows frame 7; with First Frame animated (keys at 0 and 20), it adds a key at 7.
    # Pressed at t=40, the value is clamped to the last input frame, 25. (Setting First Frame when the Source
    # is connected is only done on Natron >= 2.6, and hostDemo connects no clip.)
    "FrameHold Set to Current Frame|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=7,0,0,1+value:firstFrame=7+keys:firstFrame=0+value:firstFrameInitialised=1||-s setToCurrentFrame@7"
    "FrameHold Set to Current Frame key|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=7,0,0,1+value:firstFrame=3+keys:firstFrame=3+keyrange:firstFrame=0,20||-s firstFrame@0=3 -s firstFrame@20=3 -s setToCurrentFrame@7 --frames 7"
    "FrameHold Set to Current Frame clamped|net.sf.openfx.FrameHold|general|float|identity+value:firstFrame=25||-s setToCurrentFrame@40"
    # animated and clamped: keys at 0 and 50 (value 3), pressed at t=40: a key at 40 (not at 25) with value
    # 25, so the render at t=40 is frame 25 (a key at 25 would give about 11.8 at t=40); the time drawn in
    # black makes the mean of frame 25 24.949
    "FrameHold Set to Current Frame key clamped|net.sf.openfx.FrameHold|general|float|identity+tol=0.005+mean=24.949,0,0,1+keys:firstFrame=3+keyrange:firstFrame=0,50||-s firstFrame@0=3 -s firstFrame@50=3 -s setToCurrentFrame@40 --frames 40"
    # FrameRange (#400): a Frame Range set by the user, or by Reset (the input range, 0 to 25), is marked as
    # set, so that connecting the Source never replaces it (only done on Natron >= 2.6)
    "FrameRange set|net.sf.openfx.FrameRange|general|float|value:frameRange=10,20+value:frameRangeInitialised=1||-s frameRange=10,20 --frames 15"
    "FrameRange Reset|net.sf.openfx.FrameRange|general|float|value:frameRange=0,25+value:frameRangeInitialised=1||-s reset --frames 15"
    # (hostDemo never sends the clip changed action, so the update on connect is not exercised here: the range
    # stays at its default, not marked as set)
    "FrameRange default|net.sf.openfx.FrameRange|general|float|value:frameRange=1,1+value:frameRangeInitialised=0||--frames 1"
    # TimeOffset (#306), version 2, offset 5.5 at t = 10: Whole Frames (the default) truncates it to 5, frame 5;
    # Fractional Time gives 4.5. Version 1 (an integer offset): 5 gives frame 5
    "TimeOffset Whole Frames|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5,0,0,1||timeOffset=5.5 --frames 10"
    "TimeOffset Fractional Time|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=4.5,0,0,1||timeOffset=5.5 roundingMode=1 --frames 10"
    "TimeOffset v1|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5,0,0,1||-m 1 timeOffset=5 --frames 10"
    # at a fractional time (motion blur, a retime downstream), Whole Frames does not round the time: offset 5
    # at t = 10.25 shows the input at 5.25 (as version 1)
    "TimeOffset fractional time|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5.25,0,0,1||timeOffset=5 --frames 10.25"
    "TimeOffset v1 fractional time|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5.25,0,0,1||-m 1 timeOffset=5 --frames 10.25"
    # Retime Nearest (#309), speed 0.5 at t = 21: source time 10.5; version 2 takes the frame at the middle of
    # the Box interval (10.5 to 11: frame 10), version 1 the nearest frame, half frames rounded up (frame 11);
    # at speed 2, t = 10: the interval 20 to 22, frame 21 (mean 21 x 0.998; version 1: frame 20)
    "Retime Nearest|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=1 speed=0.5 --frames 21"
    "Retime v1 Nearest|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=11,0,0,1||-m 1 filter=1 speed=0.5 --frames 21"
    "Retime Nearest speed 2|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=20.96,0,0,1||filter=1 speed=2 --frames 10"
    "Retime v1 Nearest speed 2|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=20,0,0,1||-m 1 filter=1 speed=2 --frames 10"
    # the defaults: version 2, Box (frames 20 and 21 at speed 2, t = 10: not an identity) and After = Hold
    # (frame 25 at t = 30, whose time drawn in black makes the mean 24.949); version 1, Linear (frame 20 at
    # speed 2) and After = Original (frame 30)
    "Retime default Box|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=20.46,0,0,1||speed=2 --frames 10"
    "Retime v1 default Linear|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=20,0,0,1||-m 1 speed=2 --frames 10"
    "Retime default After Hold|net.sf.openfx.Retime|general|float|identity+tol=0.005+mean=24.949,0,0,1||--frames 30"
    "Retime v1 default After Original|net.sf.openfx.Retime|general|float|identity+tol=0.1+mean=30,0,0,1||-m 1 --frames 30"
    # GodRays with gamma 0 computed pow(x, 1/0) of x = 1 up to rounding: the colors were 1 (or
    # infinite). Version 1 interpolates them geometrically from fromColor to toColor (its Gamma is a power
    # mean of the two colors, the geometric mean at 0); version 2 takes the limit as Gamma tends to 0, a
    # geometric decrease from fromColor to toColor with a floor of 0, as a negative Gamma does (the tests/nuke
    # reference draws every color 1 there, a defect not copied)
    "GodRays v1 gamma 0|net.sf.openfx.GodRays|filter|float|mean=0.209,0.264,0.310,0.351||-m 1 -i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.5 gamma=0,0,0,0"
    # version 2, Gamma 0: the floor is 0, so an alpha To Color of 0.01, below Gamma 2's floor of 0.0316, is
    # reached geometrically (Gamma 2 would floor it); red to blue, above every floor, are the colors of Gamma 2
    # ("GodRays scale -1 colors": 0.2548, 0.2962, 0.3321)
    "GodRays gamma 0|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2548,0.2962,0.3321,0.1154||-i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.01 gamma=0,0,0,0 black_outside=0"
    "GodRays gamma 2 floor|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2548,0.2962,0.3321,0.1479||-i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.01 gamma=2,2,2,2 black_outside=0"
    # version 1 keeps the colors of Natron 2.5 with a Gamma other than 1 (the power mean of fromColor and
    # toColor): the same render as before
    "GodRays v1 gamma 2|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.3005,0.3282,0.3538,0.3786||-m 1 -i Source=checker:16 scale=0.7,0.7 fromColor=1,1,1,1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2"
    # version 2 with Black Outside off: the edge pixels of the source repeat beyond it, under the window
    # across the left edge of the source
    "GodRays black outside off|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2705,0.2705,0.2705,0.2705||-i Source=checker:32 center=360,288 scale=0.5,0.5 black_outside=0 --window -32,200,32,264"
    "GodRays black outside on|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.0213,0.0213,0.0213,0.0213||-i Source=checker:32 center=360,288 scale=0.5,0.5 black_outside=1 --window -32,200,32,264"
    # GodRays 1 colors with a power that overflows (From Color 11, Gamma 300: 11^300 is beyond DBL_MAX) rendered
    # inf; they are the same power mean, computed relative to the larger color
    "GodRays v1 gamma 300|net.sf.openfx.GodRays|filter|float|range=1,11+mean=10.94,10.94,10.94,10.94||-m 1 -i Source=solid:1,1,1,1 scale=0.7,0.7 fromColor=11,11,11,11 toColor=1,1,1,1 gamma=300,300,300,300 --frames 0"
    # ... and with powers that underflow (From 0.5, To 0.1, Gamma 2000: both powers are 0): 2.5.0 rendered them
    # black; the power mean is 0.5 alpha^(1/2000), at least 0.4989 (alpha at least about 0.013)
    "GodRays v1 gamma 2000 underflow|net.sf.openfx.GodRays|filter|float|range=0.498,0.5||-m 1 -i Source=solid:1,1,1,1 scale=0.7,0.7 fromColor=0.5,0.5,0.5,0.5 toColor=0.1,0.1,0.1,0.1 gamma=2000,2000,2000,2000 --frames 0"
    # GodRays 2 with a Steps of 0 or less (one image, the source) or an identity transform (every image is the
    # source) renders the source times the mean color of its images (with Max, the largest): From Color alone at
    # Steps 0 (0.5 x 2), and 0.5 times the mean of c^(k/32), k < 32, for the identity (as "GodRays channels RGB").
    # Version 1 passes the source through at Steps 0.
    "GodRays steps 0 From Color|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,0.5 steps=0 fromColor=2,2,2,2 black_outside=0 --frames 0"
    "GodRays steps -1 From Color|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,0.5 steps=-1 fromColor=2,2,2,2 black_outside=0 --frames 0"
    "GodRays v1 steps 0 identity|net.sf.openfx.GodRays|filter|float|identity+mean=0.5,0.5,0.5,0.5||-m 1 -i Source=solid:0.5,0.5,0.5,0.5 steps=0 fromColor=2,2,2,2 --frames 0"
    "GodRays identity transform colors|net.sf.openfx.GodRays|filter|float|notidentity+tol=0.001+mean=0.2548,0.2962,0.3321,0.3646||-i Source=solid:0.5,0.5,0.5,0.5 scale=1,1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2 black_outside=0 --frames 0"
    "GodRays identity transform colors 1|net.sf.openfx.GodRays|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,0.5 scale=1,1 --frames 0"
    # GodRays 2 Box where a pass scales down (Scale 0.25 on a one-pixel checker, Steps 1: the mean of the
    # source and of a copy): the footprint average, 0.5 in the copy, so 0.25 to 0.75; Impulse, the nearest pixel,
    # gives 0 to 0.5 there
    "GodRays box scale 0.25 checker|net.sf.openfx.GodRays|filter|float|range=0.24,0.76+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=0.25,0.25 steps=1 filter=1 --frames 0 --window 300,250,340,290"
    "GodRays impulse scale 0.25 checker|net.sf.openfx.GodRays|filter|float|range=0,0.5+mean=0.25,0.25,0.25,0.25||-i Source=checker:1 center=360,288 scale=0.25,0.25 steps=1 filter=0 --frames 0 --window 300,250,340,290"
    # Box weights each pixel by how much of the footprint covers it, at the exact width (not widened to one pixel), so
    # that it differs from Bilinear and Impulse. Steps 1 averages the source with one copy scaled by sqrt(Scale) about
    # the center (pixel 337.5, 288 at the PAR 768/720); at the output pixel (361, 289), the source is 0. Magnified
    # (Scale 2): the copy samples (354.4706, 289.0607) with a footprint of 1/sqrt(2): Box covers pixel 354 on x, and
    # rows 288 and 289 by 0.2929 and 0.4142, so 0.5 x 0.5858 = 0.292893 (Bilinear: 0.278544; Impulse: pixel (354, 289),
    # 0.5). Scaled down (Scale 0.5): a footprint of sqrt(2), at (371.4411, 290.1213): Box 0.267767, Bilinear (its tent
    # widened to sqrt(2)) 0.256702, Impulse 0.5.
    "GodRays box scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.292893,0.292893,0.292893,0.292893||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=1 --frames 0 --window 361,289,362,290"
    "GodRays bilinear scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.278544,0.278544,0.278544,0.278544||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    "GodRays impulse scale 2 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=2,2 steps=1 filter=0 --frames 0 --window 361,289,362,290"
    "GodRays box scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.267767,0.267767,0.267767,0.267767||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=1 --frames 0 --window 361,289,362,290"
    "GodRays bilinear scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.256702,0.256702,0.256702,0.256702||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    "GodRays impulse scale 0.5 checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5||-i Source=checker:1 center=360,288 scale=0.5,0.5 steps=1 filter=0 --frames 0 --window 361,289,362,290"
    # GodRays 2 with Invert: each pass's copy is transformed by the inverse transform, so Scale 2 inverted renders as
    # Scale 0.5 (the bilinear case above: 0.256702; not inverted, Scale 2 gives 0.278544)
    "GodRays bilinear scale 2 invert checker|net.sf.openfx.GodRays|filter|float|tol=1e-5+mean=0.256702,0.256702,0.256702,0.256702||-i Source=checker:1 center=360,288 scale=2,2 invert=1 steps=1 filter=2 --frames 0 --window 361,289,362,290"
    # GodRays 1 with a negative Scale flips the rays through the light (the scale goes linearly from 1 through 0
    # to -1): not an identity (its absolute value, 1, would be)
    "GodRays v1 scale -1 flips|net.sf.openfx.GodRays|filter|float|notidentity+nonconst+mean=0.1142,0.1142,0.1142,0.1142||-m 1 -i Source=ramp center=200,150 scale=-1,-1 black_outside=1 --frames 0"
    # GodRays 2 takes the absolute value of a negative Scale: Scale -1 is the identity transform, so the output
    # is the source times the mean color, on a solid 0.5: 0.5 times the mean of c^(k/32), k < 32 (0.2548,
    # 0.2962, 0.3321, 0.3646 for c = 0.2 ... 0.5, as "GodRays channels RGB"); Gamma 2 leaves them unchanged,
    # where version 1's power mean differs; and Scale -0.5 renders as 0.5 on the ramp
    "GodRays scale -1 colors|net.sf.openfx.GodRays|filter|float|tol=0.001+mean=0.2548,0.2962,0.3321,0.3646||-i Source=solid:0.5,0.5,0.5,0.5 scale=-1,-1 toColor=0.2,0.3,0.4,0.5 gamma=2,2,2,2 black_outside=0 --frames 0"
    "GodRays scale -0.5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.2763953,0.2763953,0.2763953,0.2763953||-i Source=ramp center=200,150 scale=-0.5,-0.5 --frames 0"
    "GodRays scale 0.5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.2763953,0.2763953,0.2763953,0.2763953||-i Source=ramp center=200,150 scale=0.5,0.5 --frames 0"
    # GodRays with scale 0 clamped it to 1e-4 and interpolated it geometrically (scales down to 1.3e-4,
    # each supersampled over up to 81x81 pixels per output pixel: minutes per frame, Natron#1005, and a
    # mean of 0.926 here, mostly the edge of the ramp). It is now interpolated linearly from 1 to 0, like
    # a negative scale: the mean of ramp(center + (p - center) * 32 / k) over k = 1..32 is 0.641. Version 1
    # only (version 2 renders a Scale below 1e-5 as 1e-5, geometrically), whose tiles give the window
    "GodRays v1 scale 0|net.sf.openfx.GodRays|filter|float|mean=0.641,0.641,0.641,0.641||-m 1 -i Source=ramp center=200,150 scale=0,0 --window 280,200,312,232 black_outside=0"
    # Version 2 renders Scale 0 as 1e-5, interpolated geometrically like any other Scale (image k of the 32 is at
    # the scale 1e-5^(k/32)): the same render as Scale 1e-5, and as -1e-6 (its absolute value, below the floor).
    # With Black Outside, the copies that shrink towards the center are black around it: a mean of 0.0304553
    "GodRays scale 0|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=0,0 --frames 0"
    "GodRays scale 1e-5|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=1e-5,1e-5 --frames 0"
    "GodRays scale -1e-6|net.sf.openfx.GodRays|filter|float|nonconst+tol=1e-6+mean=0.0304553,0.0304553,0.0304553,0.0304553||-i Source=ramp center=200,150 scale=-1e-6,-1e-6 --frames 0"
    # The same on the Y axis, with a vertical ramp (any X scale gives the same result): scale 0 on Y
    # only, and with uniform scaling (Y takes the X scale). The mean of
    # vramp(center + (p - center) * 32 / k) over k = 1..32 is 0.578 (the old code gave 0.907)
    "GodRays v1 scale 0 Y|net.sf.openfx.GodRays|filter|float|mean=0.578,0.578,0.578,1||-m 1 -i Source=file:vramp.pfm center=200,150 scale=5,0 --window 280,200,312,232 black_outside=0"
    "GodRays v1 scale 0 uniform|net.sf.openfx.GodRays|filter|float|mean=0.578,0.578,0.578,1||-m 1 -i Source=file:vramp.pfm center=200,150 uniform=1 scale=0,5 --window 280,200,312,232 black_outside=0"
    # DirBlur2: tiles of each type (Linear near the edge, which it repeats; Radial in the corner, black
    # outside; Zoom with a holdout), at render scale 1 and 0.5; on a white solid, Pixel Offset 1 makes the
    # first of the 5 samples of each pixel black: 0.8, alpha kept (A is off by default); with Mix 0.5 or a
    # mask of 0.5, 0.9. The default centre and target are (320, 240) and (480, 240) in pixels: x times the
    # PAR 768/720 of the project (341.33 and 512), with or without normalised defaults.
    "DirBlur2 defaults tile|net.sf.openfx.DirBlur2|filter|*|nonconst+tile||-i Source=checker:4 --frames 0 --window 300,200,420,300"
    "DirBlur2 Linear edge tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=20 angle=30 pixelAspect=0.5 --frames 0 --window 0,0,100,80"
    "DirBlur2 Linear target tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear useTarget=1 center=100,100 target=300,500 length=12 samples=2 --frames 0 --window 200,200,300,280"
    "DirBlur2 Radial corner tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Radial length=10 quality=2 --frames 0 --window 600,450,720,576"
    "DirBlur2 Zoom holdout tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=file:dirblur2ho.pfm holdout=R center=68,48 length=30 --frames 0 --window 70,30,110,70"
    "DirBlur2 Linear edge tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=20 angle=30 --scale 0.5 --frames 0 --window 0,0,50,40"
    "DirBlur2 Radial corner tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Radial length=10 center=300,200 --scale 0.5 --frames 0 --window 300,225,360,288"
    "DirBlur2 Zoom tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 length=30 center=100,80 --scale 0.5 --frames 0 --window 150,100,210,150"
    "DirBlur2 pixel offset|net.sf.openfx.DirBlur2|filter|*|mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 pixelOffset=1 --frames 0"
    "DirBlur2 pixel offset mix 0.5|net.sf.openfx.DirBlur2|filter|float|mean=0.9,0.9,0.9,1||-i Source=solid:1,1,1,1 pixelOffset=1 mix=0.5 --frames 0"
    "DirBlur2 pixel offset mask 0.5|net.sf.openfx.DirBlur2|general|float|mean=0.9,0.9,0.9,1||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 pixelOffset=1 --frames 0"
    "DirBlur2 mix 0|net.sf.openfx.DirBlur2|filter|float|identity||-i Source=checker:4 mix=0 --frames 0"
    # The limit of 32768 samples per pixel, on Sources of zeros and ones (exact sums), just under and just over it
    # (above it, the samples are spread over the whole arc or length; the first 32768 samples alone would give
    # 0.5754, 0.2140 and 0.2991 in the three cap cases, and all the samples wanted 0.5406452, 0.2125103 and
    # 0.2962963: the cap cases are pinned at 1e-7). Radial about 200 pixels from the centre (360.53, 288.5), Length
    # 1000 (one pixel of arc apart divided by Samples): Samples 8, just under the limit; Samples 9, about 35000
    # wanted, 32768 spread over the arc (Samples 8.5 already reaches the limit)
    "DirBlur2 Radial under the limit|net.sf.openfx.DirBlur2|filter|float|tol=1e-4+mean=0.5406408,0.5406408,0.5406408,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=8 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"
    "DirBlur2 Radial cap|net.sf.openfx.DirBlur2|filter|float|tol=1e-7+mean=0.5406437,0.5406437,0.5406437,1||-i Source=file:vstep.pfm type=Radial length=1000 samples=9 center=360.53333333333333,288.5 --frames 0 --window 558,286,562,290"
    # Linear, Length 1000, up, on row 500 of the rows y >= 288 (below row 0, the format repeats it): Samples 32,
    # 32000 samples; Samples 33, 32768 spread over the length
    "DirBlur2 Linear under the limit|net.sf.openfx.DirBlur2|filter|float|tol=1e-4+mean=0.2125313,0.2125313,0.2125313,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=32 angle=0 --frames 0 --window 358,500,362,501"
    "DirBlur2 Linear cap|net.sf.openfx.DirBlur2|filter|float|tol=1e-7+mean=0.2125244,0.2125244,0.2125244,1||-i Source=file:vstep.pfm type=Linear length=1000 samples=33 angle=0 --frames 0 --window 358,500,362,501"
    # Zoom, 675 pixels right of the centre (canonical -399.47 at the PAR 1.0667, the centre of pixel -375), on the
    # columns x < 200: Samples 48,
    # 32400 samples; Samples 49, 32768 spread over the 675 pixels
    "DirBlur2 Zoom under the limit|net.sf.openfx.DirBlur2|filter|float|tol=1e-4+mean=0.2962963,0.2962963,0.2962963,1||-i Source=file:hstep.pfm length=1000 samples=48 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"
    "DirBlur2 Zoom cap|net.sf.openfx.DirBlur2|filter|float|tol=1e-7+mean=0.2962952,0.2962952,0.2962952,1||-i Source=file:hstep.pfm length=1000 samples=49 center=-399.46666666666667,288.5 --frames 0 --window 300,288,301,289"
    # The samples are summed in double precision: Linear, Length 100, Samples 128 (a step of 1/128, 12800 samples),
    # 16 bits, on 0.3 (19661 / 65535; a single-precision sum is not exact)
    "DirBlur2 short sums|net.sf.openfx.DirBlur2|filter|short|tol=1e-6+mean=0.3000076,0.3000076,0.3000076,0.3000076||-i Source=solid:0.3,0.3,0.3,0.3 type=Linear length=100 samples=128 --frames 0 --window 358,500,362,501"
    # A negative Pixel Offset adds samples beyond the length: the region of interest covers them (a tile is the same as the
    # whole image)
    "DirBlur2 Zoom negative pixel offset tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 pixelOffset=-40 --frames 0 --window 560,230,640,250"
    # The default Center and Target are canonical, (320, 240) and (480, 240), whatever the project's PAR (here
    # 1.0667)
    "DirBlur2 default positions|net.sf.openfx.DirBlur2|filter|float|value:center=320,240+value:target=480,240||-i Source=checker:32 --frames 0"
    # Pixel Offset 1: a pixel closer to the centre than one step is its own first sample, as any pixel, black (half
    # a pixel from the centre), except at the centre, which has no direction, where it is kept (a pixel is sampled at
    # its centre: x 8 is 7.5 pixels at the PAR 768/720, the centre of pixel 7, and y 10.5 that of row 10); at render
    # scale 0.5, (16, 21) is the centre of pixel (7, 10), of the full-size pixels 14 and 15, 20 and 21
    "DirBlur2 pixel offset near the centre|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur2 pixel offset at the centre|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=8,10.5 length=6 pixelOffset=1 --frames 0 --window 7,10,8,11"
    "DirBlur2 pixel offset at the centre scale 0.5|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=1,1,1,1||-i Source=solid:1,1,1,1 center=16,21 length=6 pixelOffset=1 --scale 0.5 --frames 0 --window 7,10,8,11"
    # Pixel Offset -2: the pixel near the centre gets its 2 added samples, as any pixel (3 samples divided by 1)
    "DirBlur2 negative pixel offset near the centre|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=3,3,3,1||-i Source=solid:1,1,1,1 center=8,11 length=6 pixelOffset=-2 --frames 0 --window 7,10,8,11"
    # Pixel Offset at render scale 0.5: the same share of the samples is left out as at scale 1 (4 of 5)
    "DirBlur2 pixel offset scale 0.5|net.sf.openfx.DirBlur2|filter|float|mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 length=10 pixelOffset=2 --scale 0.5 --frames 0 --window 0,0,20,20"
    # Linear keeps the channels that are not blurred (alpha, by default): the ramp of dirblur2a.alpha.pfm, a mean
    # of 0.5 (not the value of its left edge, 1 / 128); with Use Target and Target on Center, there is no blur
    # (an identity); Pixel Aspect 0 is 1e-6: Linear, Angle 270, on hstep.pfm (1 for x < 200), takes its samples
    # a million pixels to the right of x = 300 for each pixel, that is on the right edge of the format, 0
    "DirBlur2 Linear alpha kept|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0.5,0.5,0.5,0.5||-i Source=file:dirblur2a.pfm+dirblur2a.alpha.pfm type=Linear length=20 angle=90 --frames 0 --window 0,0,64,48"
    "DirBlur2 Linear Target on Center|net.sf.openfx.DirBlur2|filter|float|identity||-i Source=checker:4 type=Linear useTarget=1 center=100,100 target=100,100 length=20"
    "DirBlur2 Pixel Aspect 0|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:hstep.pfm type=Linear length=10 angle=270 pixelAspect=0 --frames 0 --window 300,288,301,289"
    # Zoom, Pixel Offset -2 on a white solid, a pixel 200 rows above the centre (a vertical ray): the 2 added
    # samples are kept, 7 samples divided by 5, 1.4. Zoom, Holdout R on dirblur2hw.pfm, a horizontal ray from x = 10
    # to the centre at x = 20: every pixel up to one pixel past the centre is held, so the walk stops with no sample,
    # 0 (the held pixels end at x = 25, and the green beyond is not reached)
    "DirBlur2 negative pixel offset vertical|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=1.4,1.4,1.4,1||-i Source=solid:1,1,1,1 center=384,100 length=5 pixelOffset=-2 --frames 0 --window 360,300,361,301"
    "DirBlur2 holdout horizontal stop|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=file:dirblur2hw.pfm holdout=R center=21.8666667,24.5 length=5 --frames 0 --window 10,24,11,25"
    # Quality 2, Length 0: the Source made 2 times smaller (each pixel the mean of 2 by 2 pixels: 0.5 for the
    # checker) and enlarged bilinearly, centred on both axes (the ramps come back unchanged, not moved by half a
    # pixel: 10.5 / 64 and 20.5 / 48 at pixel 10,20); Quality 3 by tiles, at render scale 1 and 0.5
    "DirBlur2 Quality 2 centred|net.sf.openfx.DirBlur2|filter|float|notidentity+tol=1e-6+mean=0.5,0.1640625,0.4270833,1||-i Source=file:dirblur2q.pfm length=0 quality=2 --frames 0 --window 10,20,11,21"
    "DirBlur2 Quality 3 tile|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 90,60,150,110"
    "DirBlur2 Quality 3 tile off the grid|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 length=20 quality=3 center=100,80 --frames 0 --window 91,61,150,110"
    "DirBlur2 Quality 3 Linear tile scale 0.5|net.sf.openfx.DirBlur2|filter|float|nonconst+tile||-i Source=checker:4 type=Linear length=30 angle=30 quality=3 --scale 0.5 --frames 0 --window 0,0,60,50"
    # An infinite Source at Quality 2 and 3 (Zoom and Linear: with Radial or a Holdout, Zoom reads the whole
    # Source, which hostDemo cannot make, also at Quality 1): the shrunk region stays finite, black here
    "DirBlur2 Quality 2 Zoom infinite Source|net.sf.openfx.DirBlur2|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 length=10 quality=2 --frames 0 --window 0,0,8,8"
    "DirBlur2 Quality 3 Linear infinite Source|net.sf.openfx.DirBlur2|filter|float|tol=0+mean=0,0,0,0||-i Source=rod:-2147483648,-2147483648,2147483647,2147483647 type=Linear length=10 quality=3 --frames 0 --window 0,0,8,8"
    # Radial on the vertical line through the centre: a pixel there is its own first sample, as everywhere (Length
    # 0.5, one sample: dirblur2q.pfm at (7, 21), green 7.5 / 64; turned as if pi / 2 pixels right of the line, it
    # read (9, 21), green 9.5 / 64). x 8 is the centre of pixel 7 at the PAR 768/720
    "DirBlur2 Radial centre column|net.sf.openfx.DirBlur2|filter|float|tol=1e-6+mean=0,0.1171875,0.4479167,1||-i Source=file:dirblur2q.pfm type=Radial length=0.5 center=8,15.5 --frames 0 --window 7,21,8,22"
    # Zoom, Length 5, Samples 7, on the grey 0.5 of dirblur2a.pfm (64x48 from 0, 0), centre far to the right on
    # row 24 and far above on column 10: the pixels 5 left of and 5 below the Source, (-5, 24) and (10, -5), read it
    # with their last 3 of 35 samples (0.0428571, alpha 0: not blurred, outside of the Source); the region of
    # definition holds them (it stopped 4 pixels from the Source on those sides)
    "DirBlur2 Zoom region left|net.sf.openfx.DirBlur2|filter|float|bounds=-5,24,-4,25+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblur2a.pfm -i Mask=none length=5 samples=7 center=213.8666667,24.5 --frames 0 --window -5,24,-4,25"
    "DirBlur2 Zoom region bottom|net.sf.openfx.DirBlur2|filter|float|bounds=10,-5,11,-4+tol=1e-6+mean=0.0428571,0.0428571,0.0428571,0||-i Source=file:dirblur2a.pfm -i Mask=none length=5 samples=7 center=11.2,200.5 --frames 0 --window 10,-5,11,-4"
    # Linear, Length 5, Angle 270 (to the left), on dirblur2a.pfm (64x48 from 0, 0): the region grows by 6 pixels
    # (the length rounded down, plus one) along x and by 1 along y, as at any angle (it grew by 5 and 0, from Angle
    # - 270 degrees); the render window, the region clipped to the project, starts at 0, 0
    "DirBlur2 Linear region angle 270|net.sf.openfx.DirBlur2|filter|float|bounds=0,0,70,49||-i Source=file:dirblur2a.pfm -i Mask=none type=Linear length=5 angle=270 --frames 0"
    # Linear, Pixel Aspect 0.5, Length 10, Angle 90 (to the right) on dirblur2a.pfm: the 10 samples are 2 pixels
    # apart, so (78, 24), 15 pixels right of the Source, still reads it (its last samples are 18 pixels back; the
    # format of a file input is its box, whose edge pixels Linear reads beyond it: 0.5; alpha 0: not blurred,
    # outside of the Source); the region of definition holds it (it grew by 11 pixels, the length without the
    # division by Pixel Aspect)
    "DirBlur2 Linear region Pixel Aspect 0.5|net.sf.openfx.DirBlur2|filter|float|bounds=78,24,79,25+tol=1e-6+mean=0.5,0.5,0.5,0||-i Source=file:dirblur2a.pfm -i Mask=none type=Linear length=10 angle=90 pixelAspect=0.5 --frames 0 --window 78,24,79,25"
    # Radial, Pixel Aspect 2, Length 90, Samples 4, centred on pixel (16, 16) of dirblur2a.pfm (x 17.6 at the PAR
    # 768/720): the samples of a pixel are on an ellipse twice as high as it is wide, and (17, -55) reads the
    # Source with 75 of its 447 (0.0838926); the region of definition holds it (it was the box of a circle, down
    # to y = -41)
    "DirBlur2 Radial region Pixel Aspect 2|net.sf.openfx.DirBlur2|filter|float|bounds=17,-55,18,-54+tol=1e-6+mean=0.0838926,0.0838926,0.0838926,0||-i Source=file:dirblur2a.pfm -i Mask=none type=Radial length=90 samples=4 pixelAspect=2 center=17.6,16.5 --frames 0 --window 17,-55,18,-54"
    # DirBlur2Bare (obsolete): Quality only divides Length and Center, at full resolution: Length 0 is an
    # identity (DirBlur2 shrinks and enlarges, above), and Length 10 with Quality 2 takes 5 samples, the first one
    # black with Pixel Offset 1 (0.8; 10 samples would give 0.9)
    "DirBlur2Bare Quality 2 Length 0|net.sf.openfx.DirBlur2Bare|filter|float|identity||-i Source=file:dirblur2q.pfm length=0 quality=2 --frames 0"
    "DirBlur2Bare pixel offset Quality 2|net.sf.openfx.DirBlur2Bare|filter|float|tol=1e-6+mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 length=10 pixelOffset=1 quality=2 --frames 0 --window 0,0,20,20"
    # SupportExt#185: with Mix < 1 and no mask, the RoD of TransformMasked and CornerPinMasked was the
    # transformed one, without the source, which the output blends with, and the RoI did not fetch
    # the source under the output. Translated by 200 (187.5 pixels at the PAR 768/720), the output is
    # now the whole project: 0.5 (half the source) on the left 187.5 pixels, 1 elsewhere, a mean of
    # 0.870 (it was 0.824 and 0.857: no left part, and only half the source on part of the right)
    "TransformMasked mix 0.5|net.sf.openfx.TransformMaskedPlugin|general|*|mean=0.870,0.870,0.870,0.870+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=none translate=200,0 mix=0.5"
    "CornerPinMasked mix 0.5|net.sf.openfx.CornerPinMaskedPlugin|general|*|mean=0.870,0.870,0.870,0.870+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=none to1=200,0 to2=920,0 to3=920,576 to4=200,576 mix=0.5"
    # #573: TransformMasked 2 weights the transformed image by mask x Mix clamped to [0, 1], at every Mix; version 1
    # by mask x Mix, Mix clamped to [0, 1]. Translated by 200, the transformed image covers 0.740 of the project (0
    # elsewhere) over the source 1: a weight w gives a mean of 1 - 0.260 w (mask 2: w = 1 in version 2, 2 in version
    # 1; mask -1: 0 and -1; mask 0.5 at Mix 1.5: 0.75 and 0.5)
    "TransformMasked mask 2|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.740,0.740,0.740,0.740+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:2,2,2,2 translate=200,0 --frames 0"
    "TransformMasked 1 mask 2|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.479,0.479,0.479,0.479+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:2,2,2,2 translate=200,0 --frames 0"
    "TransformMasked mask -1|net.sf.openfx.TransformMaskedPlugin|general|float|mean=1,1,1,1+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:-1,-1,-1,-1 translate=200,0 --frames 0"
    "TransformMasked 1 mask -1|net.sf.openfx.TransformMaskedPlugin|general|float|mean=1.260,1.260,1.260,1.260+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:-1,-1,-1,-1 translate=200,0 --frames 0"
    "TransformMasked mask 0.5 mix 1.5|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.805,0.805,0.805,0.805+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 translate=200,0 mix=1.5 --frames 0"
    "TransformMasked 1 mask 0.5 mix 1.5|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.870,0.870,0.870,0.870+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 translate=200,0 mix=1.5 --frames 0"
    # SupportExt#184: DirBlur with Motion Blur 0 rendered 0.999 of the transform (a 337.16 pixel
    # translation instead of 337.5 here). The mean of the shifted ramp on the window is 162.5/720
    # (it was 0.226291)
    "DirBlur motion blur 0|net.sf.openfx.DirBlur|general|float|mean=0.225694,0.225694,0.225694,0.225694+tol=0.0001||-i Source=ramp -i Mask=none translate=360,0 motionBlur=0 --window 400,100,600,200"
    # SupportExt#205-#207 (part of #273): a huge shutter (hosts may not clamp to the 1000-frame range) gives an
    # infinite RoD; the RoD loop, which samples the shutter every quarter frame, did not end before #207
    "Transform shutter 1e30|net.sf.openfx.TransformPlugin|filter|float|nonconst||-i Source=ramp motionBlur=1 shutter=1e30"
    "TransformMasked shutter 1e30|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst||-i Source=ramp -i Mask=none motionBlur=1 shutter=1e30"
    # Rand with density 0 computed 0/0 for its noise level
    "Rand density 0|net.sf.openfx.Noise|general|*|mean=0,0,0,0||-i Source=none density=0"
    "ImageStatistics auto crop seq|net.sf.openfx.ImageStatistics|filter|float|value:autoCropSize=34.133333,16+keys:autoCropBottomLeft=26+keys:autoCropSize=26+keyrange:autoCropSize=0,25||-i Source=file:autocrop.pfm@100,50 -s analyzeSequenceAutoCrop"
    # CImg fixes that openfx-gmic's patches of CImg 4.0.7 backported, upstream since CImg 4.0.8.
    # A math parser macro whose body ends with an argument (GreycLab/CImg#496: read past the end
    # of the body).
    "CImgExpression macro|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=f(a)=0.25+a;f(0.25)"
    # J() with linear interpolation and periodic boundaries, and cubic and Neumann, 500 pixels
    # below the image: the Source values; cubic and Dirichlet, half a pixel right: zero, except in
    # the top 76 rows (GreycLab/CImg#498; without the fix, a segmentation fault)
    "CImgExpression J periodic|net.sf.cimg.CImgExpression|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=J(0,-500,0,1,2)"
    "CImgExpression J Neumann|net.sf.cimg.CImgExpression|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=J(0,-500,0,2,1)"
    "CImgExpression J Dirichlet|net.sf.cimg.CImgExpression|filter|float|mean=0.033,0.066,0.099,0.132||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=J(0.5,-500,0,2,0)"
    # #297: X and Y are the pixel coordinates in the full-size image, at any render scale and wherever the
    # processed region starts (x and y are buffer indices at the render scale). Pixel centres map to pixel
    # centres: at scale 0.5, X=2x+0.5, so the mean of X/720 on the 360 columns is 359.5/720, and of Y/576
    # on the 288 rows 287.5/576, as at scale 1 (x/720 would give 179.5/720). The expression also gives
    # alpha (c=3: Y).
    "CImgExpression X Y scale 0.5|net.sf.cimg.CImgExpression|filter|float|mean=0.499306,0.499132,0.499306,0.499132+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=if(c%2,Y/576,X/720) --scale 0.5"
    "CImgExpression X Y|net.sf.cimg.CImgExpression|filter|float|mean=0.499306,0.499132,0.499306,0.499132+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=if(c%2,Y/576,X/720)"
    # an input whose RoD starts at 100,50 (the 64x48 autocrop.pfm, opaque): CImgExpression does not
    # support multi-resolution, so hostDemo pads its input to the 720x576 project (openfx #359; with
    # --ofx11 too, where no clip has another size than the project): X and Y cover the project, and
    # the means of X/1000 and Y/1000 are 359.5/1000 and 287.5/1000 (an unpadded input would give
    # 131.5/1000 and 73.5/1000). CImgFilter's path for an input RoD that does not start at 0,0 (x1 != 0,
    # without multi-resolution) is no longer reachable with hostDemo.
    "CImgExpression X Y offset, padded|net.sf.cimg.CImgExpression|filter|float|mean=0.3595,0.2875,0.3595,0.2875+tol=0.0001||-i Source=file:autocrop.pfm@100,50 -i Mask=none expression=if(c%2,Y/1000,X/1000)"
    # an expression that defines its own X keeps it: no scalar X in front of a vector X (the
    # arguments are split on spaces, so "const X" cannot be given here)
    "CImgExpression vector X|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=X=[0.5,0.25];X[0]"
    # the '*' (parallel evaluation) prefix stays the first character of the expression
    "CImgExpression * prefix|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=*0.5"
    # Math parser fixes that openfx-gmic's patches of CImg 4.0.8 backported, upstream since CImg
    # 4.1.0. '+', '-', '*' and '/' fused with the last opcode of an operand that is an assignment,
    # and so rewrote the variable (openfx-gmic#232, GreycLab/CImg#502, #508): y must be 2x (mean 719
    # on the 720 columns; NaN with the bug), 2i (i with it), and i/2 (i with it)
    "CImgExpression assign in + operand|net.sf.cimg.CImgExpression|filter|float|mean=719,719,719,719||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=1+(y=x*2);y"
    "CImgExpression assign in - operand|net.sf.cimg.CImgExpression|filter|float|mean=0.5,1,1.5,2||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=1-(y=i*2);y"
    "CImgExpression assign in * operand|net.sf.cimg.CImgExpression|filter|float|mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=2*(y=i/2);y"
    "CImgExpression assign in / operand|net.sf.cimg.CImgExpression|filter|float|mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=z=(y=i/2)/3;y"
    # openfx-gmic#245 (GreycLab/CImg#505, #511): '(V)=f(V,...)' wrote into V while f() read it
    # (2,2,4,4 instead of 2,1,4,3), and '(A)=B' after 'B=sort(A)' took B's slot (size 0 instead of 3)
    "CImgExpression (V)= aliasing|net.sf.cimg.CImgExpression|filter|float|mean=0.5,0.25,1,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=A=[1,2,3,4];B=[0,1,1,0];(A)=mul(A,B,2);A[c]/4"
    "CImgExpression (V)= in place|net.sf.cimg.CImgExpression|filter|float|mean=0.75,0.75,0.75,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=A=[3,1,2];B=sort(A);(A)=B;size(B)/4"
    # openfx-gmic#246 (GreycLab/CImg#512): same() of two N-value vectors wrote its result into slot
    # N, which may be a live temporary: sin(1) + 1 (2 with the bug). The issue's vector36 is
    # slot 36 in a bare CImg parser; CImgExpression first defines T and K (X and Y only when used),
    # so a is slot 37 and sin(a) slot 38: vector38. T and K must stay small integers (render time 0,
    # scale 1), or they take constant slots and the case no longer reaches the bug
    "CImgExpression same() result slot|net.sf.cimg.CImgExpression|filter|float|mean=1.841471,1.841471,1.841471,1.841471+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=a=1;sin(a)+same(vector38(a),vector38(a))"
    # CImg 4.1.1 (https://github.com/GreycLab/CImg/issues/513): in a string literal, \x not followed
    # by a hex digit gives x (120/255); CImg 4.1.0 gave the next character twice, the first one
    # lowercased ('\xG' was "gG": 103/255)
    "CImgExpression string \\x without hex digits|net.sf.cimg.CImgExpression|filter|float|mean=0.470588,0.470588,0.470588,0.470588+tol=0.0001||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=s='\\xG';s[0]/255"
    # equalize() of the math parser (#586, https://github.com/GreycLab/CImg/issues/516): a NaN value is left
    # unchanged (CImg 4.1.1 converted it to int, which is undefined: on ARM it became the first level, 0 here), and
    # a value is looked up in the level it was counted in (with 2 levels, 0.6 becomes 1; 4.1.1 gave 0)
    "CImgExpression equalize() NaN|net.sf.cimg.CImgExpression|filter|float|mean=1,1,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=E=equalize([0/0,0.6],2,0,1);isnan(E[0])"
    "CImgExpression equalize() level|net.sf.cimg.CImgExpression|filter|float|mean=1,1,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none expression=E=equalize([0.6,0.6],2,0,1);E[0]"
    # HistEQCImg on histeq.pfm (halves 0.25 and 0.75). Mode Input Range (mode=0) maps the left
    # half to 0.5 (half the pixels are at or below it, in [0.25, 0.75]) and keeps the right one. A
    # uniform image is kept, and so is any image with NbLevels 0 (a value saved before NbLevels had a
    # minimum of 1). On histeq3.pfm (0.25, 0.5 and 0.75 on a quarter, a quarter and a half) with 2
    # levels, 0.5 is counted in level 1 with 0.75 and becomes 0.75, 0.25 becomes 0.375: a mean of
    # 0.65625 (CImg 4.1.1 looked 0.5 up in level 0 and gave 0.375, a mean of 0.5625, #586).
    "CImgHistEQ Input Range|net.sf.cimg.CImgHistEQ|filter|float|mean=0.625,0.625,0.625,1||-i Source=file:histeq.pfm -i Mask=none mode=0"
    "CImgHistEQ Input Range, 2 levels|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-6+mean=0.65625,0.65625,0.65625,1||-i Source=file:histeq3.pfm -i Mask=none mode=0 nb_levels=2"
    "CImgHistEQ Input Range, uniform|net.sf.cimg.CImgHistEQ|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none mode=0"
    "CImgHistEQ Input Range, NbLevels 0|net.sf.cimg.CImgHistEQ|filter|float|mean=0.5,0.5,0.5,1||-i Source=file:histeq.pfm -i Mask=none mode=0 nb_levels=0"
    # Mode Fraction (mode=1, the default) maps the left half to 0.5 and the right one to 1, and a
    # uniform image to 1 (scaled by 1 / 0.75); NbLevels 1 maps everything to 1, and so does NbLevels
    # 0 (taken as 1). Masked by the alpha histeqm.alpha.pfm (the left half), Fraction counts the
    # left half only (it becomes 1, the right half is kept), or the right half only with Invert (it
    # becomes 1); a mask of 0.5 counts every pixel and blends the result half-way (0.375 and 0.875).
    # With Input Range instead, every max= below would be 0.75, and the means 0.625, except
    # NbLevels 1 (0.75) and 0 (0.5).
    "CImgHistEQ defaults|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.75,0.75,0.75,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none"
    "CImgHistEQ Fraction|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.75,0.75,0.75,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none mode=1"
    "CImgHistEQ Fraction, uniform|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.333333,0.666667,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none mode=1"
    "CImgHistEQ Fraction, NbLevels 1|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none mode=1 nb_levels=1"
    "CImgHistEQ Fraction, NbLevels 0|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:histeq.pfm -i Mask=none mode=1 nb_levels=0"
    "CImgHistEQ Fraction, mask|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.875,0.875,0.875,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=file:histeq.pfm+histeqm.alpha.pfm mode=1"
    "CImgHistEQ Fraction, inverted mask|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.625,0.625,0.625,1+max=1,1,1,1||-i Source=file:histeq.pfm -i Mask=file:histeq.pfm+histeqm.alpha.pfm mode=1 maskInvert=1"
    "CImgHistEQ Fraction, mask 0.5|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-4+mean=0.625,0.625,0.625,1+max=0.875,0.875,0.875,1||-i Source=file:histeq.pfm -i Mask=solid:0.5,0.5,0.5,0.5 mode=1"
    # An infinite input (openfx-misc#601): pixel (0,0) of infsrc.pfm unpremultiplies to (inf, 0.5, 0.25) at alpha
    # 1e-3. HistEQCImg (which renders the whole image, ignoring --window) leaves it out of the range and unchanged,
    # and premultiplies it back to (inf, 5e-4, 2.5e-4), so that the mean of red is infinite; green and blue
    # equalize as histeq.pfm (the infinity gave FLT_MAX, which squashed every other pixel into the first level, and
    # Input Range gave a NaN pixel)
    "CImgHistEQ Input Range, infinity|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-3+mean=inf,0.625,0.625,1+max=inf,0.75,0.75,1||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none mode=0 premult=1 --frames 0"
    "CImgHistEQ Fraction, infinity|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-3+mean=inf,0.75,0.75,1+max=inf,1,1,1||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 --frames 0"
    "CImgHistEQ v2 infinity|net.sf.cimg.CImgHistEQ|filter|float|tol=1e-3+mean=inf,0.625,0.625,1+max=inf,0.75,0.75,1||-m 2 -i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 --frames 0"
    # The colour plug-ins keep the infinity, and give no NaN where their formula meets it: a zero matrix
    # coefficient (ColorMatrix, WhiteBalance with XYZ Scaling in XYZ), Multiply by 0, Saturation 2 ((1 - s) l + s v
    # is -inf + inf in red: the limit is +inf, and -inf in green and blue), a suppression of the infinite channel
    # (ColorSuppress Red 1: inf - inf, whose limit is the largest other channel, 0.5; Red 0.5 stays infinite), the
    # Preserve Luminance shift (the limit of the difference of the luminances, +inf where the infinite red is
    # suppressed, so that every channel is +inf), Saturation 1 (0 inf: the input) and Saturation 0 with the Maximum
    # luminance (the luminance, +inf). The sign of an expected infinity is checked on the output image.
    "ColorMatrix infinity|net.sf.openfx.ColorMatrixPlugin|filter|float|tol=1e-6+max=inf,0.0005,0.0005,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 outputBlue=0,0,2,0 --frames 0 --window 0,0,1,1"
    "WhiteBalance infinity|net.sf.openfx.WhiteBalance|filter|float|tol=1e-6+max=inf,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 workingSpace=5 adaptation=3 sourceTemperature=3200 NatronOfxParamProcessB=0 --frames 0 --window 0,0,1,1"
    "Multiply by 0 infinity|net.sf.openfx.MultiplyPlugin|filter|float|tol=1e-6+max=0,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 value=0,1,1,1 --frames 0 --window 0,0,1,1"
    "Saturation 2 infinity|net.sf.openfx.SaturationPlugin|filter|float|max=inf,-inf,-inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=2 --frames 0 --window 0,0,1,1"
    "Saturation 1 infinity|net.sf.openfx.SaturationPlugin|filter|float|tol=1e-6+max=inf,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=1 --frames 0 --window 0,0,1,1"
    "Saturation 0 Maximum infinity|net.sf.openfx.SaturationPlugin|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=0 luminanceMath=6 --frames 0 --window 0,0,1,1"
    "ColorSuppress red 1 infinity|net.sf.openfx.ColorSuppress|filter|float|tol=1e-6+max=0.0005,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=1 --frames 0 --window 0,0,1,1"
    "ColorSuppress red 0.5 infinity|net.sf.openfx.ColorSuppress|filter|float|tol=1e-6+max=inf,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=0.5 --frames 0 --window 0,0,1,1"
    "ColorSuppress red 1 preserve luminance infinity|net.sf.openfx.ColorSuppress|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=1 preserveLuma=1 --frames 0 --window 0,0,1,1"
    "ColorSuppress red 0.5 preserve luminance infinity|net.sf.openfx.ColorSuppress|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 redSuppress=0.5 preserveLuma=1 --frames 0 --window 0,0,1,1"
    # A merge beyond the float range is +inf, not FLT_MAX (openfx-supportext#395): Merge Plus (versions 3 and 2),
    # Roto's over, FrameBlend's Sum
    "Merge plus overflow|net.sf.openfx.MergePlugin|filter|float|max=inf,0,0,1||-i A=solid:3e38,0,0,0.5 -i Source=solid:3e38,0,0,0.5 -i Mask=none operation=plus --frames 0 --window 0,0,1,1"
    "Merge 2 plus overflow|net.sf.openfx.MergePlugin|filter|float|max=inf,0,0,1||-m 2 -i A=solid:3e38,0,0,0.5 -i Source=solid:3e38,0,0,0.5 -i Mask=none operation=plus --frames 0 --window 0,0,1,1"
    "Roto over overflow|net.sf.openfx.RotoPlugin|general|float|max=inf,0,0,0.75||-i Source=solid:3e38,0,0,0.5 -i Roto=solid:3e38,0,0,0.5 NatronOfxParamProcessR=1 --frames 0 --window 0,0,1,1"
    "FrameBlend sum overflow|net.sf.openfx.FrameBlend|filter|float|max=inf,0,0,2||-i Source=solid:3e38,0,0,1 -i FgM=none -i Mask=none frameRange=-1,0 operation=Sum --frames 1 --window 0,0,1,1"
    # symmetric_eigen() on the rank-deficient structure tensors of flat images and ramps
    # (GreycLab/gmic#221: NaN eigenvectors when the compiler contracts to FMAs): no NaN
    # output pixels (the float outputs are checked for NaN)
    "CImgSmooth flat|net.sf.cimg.CImgSmooth|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgSmooth ramp|net.sf.cimg.CImgSmooth|filter|float|mean=0.5,0.5,0.5,0.5+nonconst||-i Source=ramp -i Mask=none"
    "CImgSharpenShock flat|net.sf.cimg.CImgSharpenShock|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgSharpenShock ramp|net.sf.cimg.CImgSharpenShock|filter|float|nonconst||-i Source=ramp -i Mask=none"
    # The bilateral filters on bilat.pfm (a white line on a textured grey, mean 0.296875): they
    # smooth the texture (0.2 to 0.3) and keep the line. The values (and tol=0.001) hold for CImg
    # 4.0.8 and for CImg 4.1.0's new bilateral grid (GreycLab/CImg ab3f97ce), whose pixels differ by
    # up to 2.2e-3 here (BilateralGuided). range= fails on an identity (the input's 0.2), max= on a
    # plain blur (a Gaussian of the same size gives 0.37 with sigma_s=10, 0.75 with 2), mean= on a
    # broken output.
    "CImgBilateral edge|net.sf.cimg.CImgBilateral|filter|float|tol=0.001+mean=0.297,0.297,0.297,1+max=1,1,1,1+range=0.245,1.001||-i Source=file:bilat.pfm -i Mask=none sigma_r=0.1"
    "CImgBilateralGuided edge|net.sf.cimg.CImgBilateralGuided|general|float|tol=0.001+mean=0.297,0.297,0.297,1+max=1,1,1,1+range=0.245,1.001||-i Source=file:bilat.pfm -i Guide=file:bilat.pfm sigma_r=0.1"
    # RollingGuidance removes the details smaller than sigma_s: with the default 10 it removes the
    # 4-pixel line too, so 2 here
    "CImgRollingGuidance edge|net.sf.cimg.CImgRollingGuidance|filter|float|tol=0.001+mean=0.297,0.297,0.297,1+max=1,1,1,1+range=0.24,1.001||-i Source=file:bilat.pfm -i Mask=none sigma_r=0.1 sigma_s=2"
    # EdgeDetectCImg on a white pixel at (32,24), Separate channels into the processed channels
    # (output=0): Sobel (1-2-1 kernels, not normalized from version 5, issue #314) gives 2 next to
    # it and sqrt(2) on the diagonal; Prewitt (1-1-1 kernels, appended as filter 8) gives 1 and
    # sqrt(2). Threshold sets the edges below it to 0. Version 4 normalizes the kernels: Sobel / 8
    # gives 2/8, Prewitt / 6 gives 1/6.
    "EdgeDetectCImg Sobel impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=2,2,2,1||-i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 output=0 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt impulse diagonal|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=1.414214,1.414214,1.414214,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 --frames 0 --window 33,25,34,26"
    "EdgeDetectCImg Sobel threshold|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 output=0 threshold=2.5 --frames 0 --window 33,24,34,25"
    # threshold 1.2 on the two pixels (33,24) and (33,25): 1 is removed, sqrt(2) is kept, so the
    # mean is sqrt(2)/2 (without the threshold, (1 + sqrt(2)) / 2 = 1.2071)
    "EdgeDetectCImg Prewitt threshold|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.707107,0.707107,0.707107,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 threshold=1.2 --frames 0 --window 33,24,34,26"
    "EdgeDetectCImg 4 Sobel impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.25,0.25,0.25,1||-m 4 -i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg 4 Prewitt impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.166667,0.166667,0.166667,1||-m 4 -i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 --frames 0 --window 33,24,34,25"
    # version 5 with Normalize: the version 4 values (Sobel 2/8, Prewitt 1/6 and sqrt(2)/6)
    "EdgeDetectCImg Sobel normalize impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.25,0.25,0.25,1||-i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 output=0 normalize=1 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt normalize impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.166667,0.166667,0.166667,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 normalize=1 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt normalize impulse diagonal|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.235702,0.235702,0.235702,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 normalize=1 --frames 0 --window 33,25,34,26"
    # Normalize with the defaults (Sum into alpha): 3 * 2/8 next to the pixel
    "EdgeDetectCImg alpha normalize|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,0.75||-i Source=file:impulse.pfm -i Mask=none normalize=1 --frames 0 --window 33,24,34,25"
    # version 4 defaults (Gaussian, Tensor, the edges in the processed channels): with blur size 0,
    # centred differences, 1/2 in each of R, G and B next to the pixel, so sqrt(3 * (1/2)^2)
    "EdgeDetectCImg 4 defaults impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.866025,0.866025,0.866025,1||-m 4 -i Source=file:impulse.pfm -i Mask=none --frames 0 --window 33,24,34,25"
    # Sum on a single channel (R only, the edges in R): |gx| + |gy| = 2 on the diagonal (Separate: sqrt(2))
    "EdgeDetectCImg Sum one channel|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=2,0,0,1||-i Source=file:impulse.pfm -i Mask=none output=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 --frames 0 --window 33,25,34,26"
    # Version 5 defaults (Sobel, Sum, Alpha output, R, G and B processed): one matte in alpha, the
    # sum over R, G and B of |gx| + |gy|, 3 * 2 = 6 next to the pixel and on the diagonal; R, G and
    # B are kept. Separate with the Alpha output: the sum of the per-channel magnitudes, 3 * 2 next
    # to the pixel and 3 * sqrt(2) on the diagonal. An RGB input gets an alpha channel (general
    # context), and the output is unpremultiplied.
    "EdgeDetectCImg alpha impulse|eu.cimg.EdgeDetect|general|float|tol=1e-4+comps=RGBA+premult=UnPreMultiplied+mean=0,0,0,6||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha impulse diagonal|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,6||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 33,25,34,26"
    "EdgeDetectCImg alpha impulse centre|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=1,1,1,0||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 32,24,33,25"
    "EdgeDetectCImg alpha Separate diagonal|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,4.242641||-i Source=file:impulse.pfm -i Mask=none multiChannel=0 --frames 0 --window 33,25,34,26"
    "EdgeDetectCImg alpha threshold|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,0||-i Source=file:impulse.pfm -i Mask=none threshold=6.5 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha RGB solid|eu.cimg.EdgeDetect|general|float|tol=1e-4+comps=RGBA+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=none"
    # in the filter context, an RGB input cannot get an alpha channel: an identity
    "EdgeDetectCImg alpha filter RGB|eu.cimg.EdgeDetect|filter|float|identity+tol=1e-4+comps=RGB+mean=0.25,0.5,0.75||-i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=none"
    # an Alpha input: the edges of alpha with Process A (0 on a solid), else an identity
    "EdgeDetectCImg alpha Alpha input|eu.cimg.EdgeDetect|general|float|notidentity+tol=1e-4+comps=Alpha+mean=0||-i Source=solid:0.4,0.4,0.4,0.4#alpha -i Mask=none NatronOfxParamProcessA=1"
    "EdgeDetectCImg alpha Alpha input, A off|eu.cimg.EdgeDetect|general|float|identity+tol=1e-4+comps=Alpha+mean=0.4||-i Source=solid:0.4,0.4,0.4,0.4#alpha -i Mask=none"
    # the other multi-channel operations with the Alpha output, next to the pixel: Max 2, RMS 2,
    # Tensor sqrt(3 * 2^2)
    "EdgeDetectCImg alpha Max|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,2||-i Source=file:impulse.pfm -i Mask=none multiChannel=2 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha RMS|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,2||-i Source=file:impulse.pfm -i Mask=none multiChannel=1 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha Tensor|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,3.464102||-i Source=file:impulse.pfm -i Mask=none multiChannel=3 --frames 0 --window 33,24,34,25"
    # Mix 0.5 with the Alpha output: half the matte (6) and half the source alpha (1)
    "EdgeDetectCImg alpha mix|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,3.5||-i Source=file:impulse.pfm -i Mask=none mix=0.5 --frames 0 --window 33,24,34,25"
    # a premultiplied RGBA input with Unpremult on: the colours are kept, not premultiplied by the
    # new alpha (0 on a solid)
    "EdgeDetectCImg alpha premultiplied|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0.2,0.4,0.6,0||-i Source=solid:0.2,0.4,0.6,0.5 -i Mask=none premult=1"
    # a 64x48 input at (100,50) of the PAL format: with the Alpha output, the RoD is the input's
    # (the colours outside it are not extended); version 4 (the edges in R, G, B) expands it by 4
    "EdgeDetectCImg alpha sub-format RoD|eu.cimg.EdgeDetect|general|float|bounds=100,50,164,98||-i Source=file:impulse.pfm@100,50 -i Mask=none --frames 0"
    "EdgeDetectCImg 4 sub-format RoD|eu.cimg.EdgeDetect|general|float|bounds=96,46,168,102||-m 4 -i Source=file:impulse.pfm@100,50 -i Mask=none --frames 0"
    # FFT convolution of a 720x576 image (not a power of two: with FFTW or pocketfft, the FFT is
    # not padded to 1024x1024) by a 7x5 kernel, different in each channel (Filter Channel RGBA):
    # the exact linear convolution, without a CImg "non 2^N dimension" error, whatever the FFT
    # library (CImgFFTConvolve.h)
    "CImgConvolve 720x576|net.sf.cimg.CImgConvolve|filter|float|conv=convsrc.pfm,convk.pfm||--frames 0 -i Source=file:convsrc.pfm -i Filter=file:convk.pfm -i Mask=none filterCenter=2 filterChannel=0"
    # The default Filter Channel is Alpha: a single kernel for all channels. The 7x5 kernel above
    # has a different colour in each channel and an alpha of 1, so the impulse becomes a 7x5 box
    # of 1/35 = 0.028571 in every channel (with RGBA, the centers of the normalized colour
    # kernels: 0.0439, 0.0240 and 0.0047)
    "CImgConvolve default Filter Channel|net.sf.cimg.CImgConvolve|filter|float|tol=1e-6+mean=0.028571,0.028571,0.028571,1||--frames 0 -i Source=file:impulse.pfm -i Filter=file:convk.pfm -i Mask=none filterCenter=2 --window 32,24,33,25"
    # Two FLT_MAX pixels (big64.pfm, at x = 10 and 12), whose sum overflows the FFT (which gave NaN
    # everywhere), only reach the pixels whose kernel weight for them is not zero: with the taps of
    # ends17.pfm at dx = -8 and +8 (normalized, 1/2 each), (18,24) is (FLT_MAX + 0.5)/2, and
    # (19,24), whose taps are 11 and 27, stays 0.5
    "CImgConvolve two FLT_MAX pixels, tap|net.sf.cimg.CImgConvolve|filter|float|tol=1e33+mean=1.70141e38,1.70141e38,1.70141e38,1||--frames 0 -i Source=file:big64.pfm -i Filter=file:ends17.pfm -i Mask=none filterCenter=2 filterChannel=0 --window 18,24,19,25"
    "CImgConvolve two FLT_MAX pixels, no tap|net.sf.cimg.CImgConvolve|filter|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:big64.pfm -i Filter=file:ends17.pfm -i Mask=none filterCenter=2 filterChannel=0 --window 19,24,20,25"
    # ZDefocus (NatronGitHub/openfx-misc#266). A sharp sky (disparity 0) with -Direct
    # and a Focus Point (the image center) on the sky: the output is the input (without
    # Blur Inside).
    "CImgZDefocus sky focus|net.sf.cimg.CImgZDefocus|general|float|conv=convsrc.pfm,delta.pfm||--frames 0 -i Source=file:convsrc.pfm -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none depthType=4 useFocusPoint=1 blurInside=0"
    # The Focus Point default (0.5, 0.5 normalised) is the middle of the 768x576 (canonical)
    # project, also on a host without normalised defaults (OFX 1.1 hosts such as VEGAS; hostDemo
    # --no-normalised-defaults, and --ofx11, which implies it): SupportExt's
    # ofxsNormalisedDefaults.h (#66, #416)
    "CImgZDefocus focus point, no normalised defaults|net.sf.cimg.CImgZDefocus|general|float|value:focusPoint=384,288||--frames 0 -i Source=checker:32 -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none --no-normalised-defaults"
    "CImgZDefocus focus point, normalised defaults|net.sf.cimg.CImgZDefocus|general|float|value:focusPoint=384,288||--frames 0 -i Source=checker:32 -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none"
    "CImgZDefocus focus point, OFX 1.1 host|net.sf.cimg.CImgZDefocus|general|float|value:focusPoint=384,288||--frames 0 -i Source=checker:32 -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none --ofx11"
    # A depth map with a focus of 0: the radius is Size*|1 - 0/z| = Size everywhere. Size 2 is
    # kernel level 12 of 40 at Maximum Size 20 (floor(40.5*(sqrt((2 - r0)/M) + r0/M)), with
    # r0 = 10/23 and M = 20 - r0), whose kernel radius is the mean of the radii at its step
    # boundaries, (R(12/40.5) + R(13/40.5))/2 = 2.0428 (R(u) = r0 + M*(u - r0/M)^2): the Disc
    # filter, the ellipse of y radius 2.0428 - 0.5 = 1.5428 and x radius 1.5428*720/768 (the PAL
    # pixel aspect ratio), each pixel weighing the fraction of its area inside it, normalized:
    # its center weight is 0.142642
    "CImgZDefocus depth focus 0|net.sf.cimg.CImgZDefocus|general|float|max=0.142642,0.142642,0.142642,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:3,3,3,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=0 size=2 maxSize=20 blurInside=0"
    # -Direct: blur radius = Size*|d - d_f| = 10*0.2 = 2 pixels, the disc of level 12
    # (as above), whose center weight is 0.142642 (Disparity would give a radius of
    # 10*(0.3/0.1 - 1) = 20 pixels, the last level: 0.0010)
    "CImgZDefocus disparity offset|net.sf.cimg.CImgZDefocus|general|float|max=0.142642,0.142642,0.142642,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.3,0.3,0.3,1 -i Filter=none -i Mask=none depthType=4 useFocusPoint=0 focus=0.1 size=10 maxSize=20"
    # Blur Inside (on by default): an in-focus impulse gets the 3x3 kernel
    # [1/8, 3/4, 1/8]^2, whose center weight is 0.5625
    "CImgZDefocus blur inside|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=2"
    # Blur Inside blurs every pixel that the defocus does not blur: a pixel just out of focus
    # (radius 0.05, kernel level 0, which is not blurred) gets it too, as one in focus
    "CImgZDefocus blur inside, slightly out of focus|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2.01,2.01,2.01,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=2 size=10 maxSize=20"
    # Bloom Gain: a highlight of the last level (a blur of 20*(1 - 1/4) = 15, beyond Maximum Size
    # 10) gets the full gain, 4; one of an unblurred level 0 (a blur of 20*(1 - 1/1.01) = 0.198)
    # none. The constant Source stays constant through the normalized blur.
    "CImgZDefocus bloom, last level|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=4,4,4,1||--frames 0 -i Source=solid:1,1,1,1 -i Depth=solid:4,4,4,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=10 bloom=1 bloomThreshold=0.5 bloomGain=4"
    "CImgZDefocus bloom, level 0|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=1,1,1,1||--frames 0 -i Source=solid:1,1,1,1 -i Depth=solid:1.01,1.01,1.01,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=10 bloom=1 bloomThreshold=0.5 bloomGain=4"
    # A disparity map with a focus of 0: the ratio disparity/focus is infinite, so every pixel with
    # a disparity above 0 is blurred by Maximum Size, the last level (4 of 4 at Maximum Size 2),
    # of radius r0 + (M - r0)^2/M = 1.2512 pixels: center weight 0.601671 (2 pixels: 0.1426)
    "CImgZDefocus disparity focus 0|net.sf.cimg.CImgZDefocus|general|float|max=0.601671,0.601671,0.601671,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.5,0.5,0.5,1 -i Filter=none -i Mask=none depthType=2 useFocusPoint=0 focus=0 size=1 maxSize=2 blurInside=0"
    # At Maximum Size 10/23 (0.4348) or less, every blur is at kernel level 0 (no blur): without
    # Blur Inside, the effect is an identity (the defaults blur a disparity above 0 by Maximum Size)
    "CImgZDefocus Maximum Size 0.43|net.sf.cimg.CImgZDefocus|general|float|identity+max=1,1,1,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none maxSize=0.43 blurInside=0"
    # Level 0 of radius at most 1 is not blurred, and gets Blur Inside: with 5 layers and curve 0 at
    # Maximum Size 10, level 0 spans the blur radii up to (10 - 10/23)/5.5 = 1.74 and has the radius
    # 0.87, and a blur of 10*(1 - 1/1.0526316) = 0.5 is in it: the impulse gets the 3x3 kernel
    # [1/8, 3/4, 1/8]^2 (a Disc of that radius would leave it at 1)
    "CImgZDefocus level 0 of radius 0.87|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:1.0526316,1.0526316,1.0526316,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=10 maxSize=10 autoLayerSpacing=0 layers=5 layerCurve=0"
    # The Depth of Field is a dead zone, subtracted from the normalized defocus:
    # radius = Size*(|1 - d/d_f| - dof/2) = 10*(1.667 - 0.305) = 13.6 pixels, level 34 of 40, of
    # radius 13.904: center weight 0.00190 (without the depth of focus, 16.7 pixels, level 37:
    # 0.00136)
    "CImgZDefocus depth of focus|net.sf.cimg.CImgZDefocus|general|float|max=0.00190,0.00190,0.00190,1+tol=0.00002||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.8,0.8,0.8,1 -i Filter=none -i Mask=none depthType=2 useFocusPoint=0 focus=0.3 depthOfFocus=0.61 size=10 maxSize=20"
    # The Disc filter on an impulse, at the blur radius 4 (Size*|1 - focus/depth| = 8*|1 - 1/2|):
    # kernel level 15 of 50 at Maximum Size 40, of radius 3.90384 (see "depth focus 0"). Its edge
    # is the ellipse of y radius 3.40384 and x radius 3.40384*720/768, and each pixel weighs the
    # fraction of its area inside it (the area of its intersection with the ellipse), normalized:
    # the peak is 0.029305, and the pixel (2, 3) from the center, on the edge, is 0.005366
    "CImgZDefocus disc edge|net.sf.cimg.CImgZDefocus|general|float|max=0.029305,0.029305,0.029305,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40"
    "CImgZDefocus disc edge, edge pixel|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.005366,0.005366,0.005366,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 34,27,35,28"
    # The Disc at the blur radius 120 (Size*|1 - focus/depth| = 240*|1 - 1/2|; level 48 of 50 at
    # Maximum Size 130, of radius 119.11966) takes the FFT path: the same kernel as above (x radius
    # 119.11966*720/768), normalized: the peak is 0.0000241305, and the pixel 119 above the center,
    # on the edge, is 0.0000028778 (one pixel off: 0 or 0.0000241305); the tiles are the same as
    # the full render
    "CImgZDefocus disc, FFT|net.sf.cimg.CImgZDefocus|general|float|tile+tol=1e-8+max=0.0000241305,0.0000241305,0.0000241305,0.0000241305||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=240 maxSize=130 blurInside=0"
    "CImgZDefocus disc, FFT, edge pixel|net.sf.cimg.CImgZDefocus|general|float|tol=1e-8+mean=0.0000028778,0.0000028778,0.0000028778,0.0000028778||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=240 maxSize=130 blurInside=0 --window 128,247,129,248"
    # The same, unpremultiplied: the colour is 1 where the alpha is above 1e-6, and 0 elsewhere
    # (the FFT's round-off there, divided by the alpha, gave colours up to 5880). The mean colour
    # is the fraction of the pixels whose alpha is above 1e-6: 41805 of the 65536 kernel weights
    # above, normalized, exceed 1e-6, 0.637894 (a pixel is 1.5e-5), which pins the threshold: a
    # lower one counts more pixels, and 2.5e-5 (above the peak alpha) gives 0
    "CImgZDefocus disc, FFT, unpremultiplied|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+max=1,1,1,0.0000241305+mean=0.637894,0.637894,0.637894,0.0000152588||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=240 maxSize=130 blurInside=0"
    # An infinite pixel of the premultiplied Source (+inf and -inf: hot64.pfm) only reaches the
    # pixels whose kernel covers it, as with a direct convolution, where it gives +-inf (kept
    # infinite by the output; the alpha 2 of the hot pixel adds its kernel weight to the alpha
    # 1 there), and the constant 0.5 around stays 0.5 beyond it. The Disc of
    # radius 4 (as for "disc edge", |dx| <= 3 and |dy| <= 3 at the pixel aspect ratio of PAL), on
    # the direct path: its prefix sums spread them over the rest of the row (inf - inf is NaN).
    # Along the row, the last pixel of the +inf disc, (13,24), the first of the -inf one, (15,24),
    # the pixel between them, and the rest of the row to the right; along the column, the last
    # pixel in, (10,27), and the first out
    "CImgZDefocus non-finite pixels, disc, last in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.019915||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 13,24,14,25"
    "CImgZDefocus non-finite pixels, disc, -inf|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=-inf,-inf,-inf,1.019915||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 15,24,16,25"
    "CImgZDefocus non-finite pixels, disc, between|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 14,24,15,25"
    "CImgZDefocus non-finite pixels, disc, right|net.sf.cimg.CImgZDefocus|general|float|range=0.4999,1.0001||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 22,24,64,25"
    "CImgZDefocus non-finite pixels, disc, column in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.026077||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 10,27,11,28"
    "CImgZDefocus non-finite pixels, disc, column out|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 10,28,11,29"
    # The Disc of radius 40 (Size 80 at Maximum Size 130), on the FFT path (the FFT routine of
    # ConvolveCImg), which leaves the non-finite pixels out of the FFT and adds them back over
    # their kernel: the +inf at (90,90) covers x 52 to 128 and y 49 to 131, and the -inf at (200,90)
    # starts at x 162 (without the add-back, the pixels inside would be about 0.5; an inf in the
    # FFT spread NaN over the whole image). The last pixel in along the row, every pixel between
    # the two discs, the first pixel of the -inf one, and the last pixel in and the first out along
    # the column. The alpha 2 of a hot pixel adds its kernel weight to the alpha 1 of the pixels
    # it reaches: 1.000139 along the row, 1.000046 at the end of the column
    "CImgZDefocus non-finite pixels, disc, FFT, last in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.000139||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 128,90,129,91"
    "CImgZDefocus non-finite pixels, disc, FFT, between|net.sf.cimg.CImgZDefocus|general|float|range=0.4999,1.0001||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 129,90,162,91"
    "CImgZDefocus non-finite pixels, disc, FFT, -inf|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=-inf,-inf,-inf,1.000139||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 162,90,163,91"
    "CImgZDefocus non-finite pixels, disc, FFT, column in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.000046||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 90,131,91,132"
    "CImgZDefocus non-finite pixels, disc, FFT, column out|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 90,132,91,133"
    # An opaque in-focus pixel hides the blurred farther slice behind it, even where that is
    # infinite (0 * inf is NaN): the -inf at (18,24), at depth 2 (x < 20, blurred by the Disc of
    # radius 4), reaches (21,24), in focus at depth 1, which keeps its 0.5
    "CImgZDefocus non-finite pixels, hidden|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=file:depthsplit64.pfm -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 blurInside=0 --window 21,24,22,25"
    # A colour that the Bloom boosts beyond the float range is infinite, and stays within its
    # kernel: FLT_MAX (big64.pfm, opaque, at x = 10 and 12) times the gain 4 of the last level is
    # +inf, blurred by the Disc of the last level (radius 3.13 at Maximum Size 4, |dx| <= 3), up
    # to (15,24); the rest of the row stays 0.5 (a clamp to FLT_MAX gave finite sums too large
    # for the prefix sums, 0.382 to the right of the discs)
    "CImgZDefocus bloom beyond the float range, last in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=inf,inf,inf,1||--frames 0 -i Source=file:big64.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=4 bloom=1 bloomThreshold=0.8 bloomGain=4 --window 15,24,16,25"
    "CImgZDefocus bloom beyond the float range, right|net.sf.cimg.CImgZDefocus|general|float|range=0.4999,1.0001||--frames 0 -i Source=file:big64.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=4 bloom=1 bloomThreshold=0.8 bloomGain=4 --window 16,24,64,25"
    # Edge-repeat boundary conditions: outside of the Source, its edge pixels are repeated. The
    # vertical ramp (y + 0.5)/32, blurred by the Gaussian (Filter Shape 0) at the blur radius 4 (the
    # kernel of level 15, of radius 3.90384, as for "disc edge": a standard deviation of
    # 3.90384/sqrt(8), |dy| <= 3): row 0 is (0.5 + sum_{s>0} K(s)*s)/32 = 0.031600 (a normalized
    # convolution, which ignores the pixels outside, gives about 0.0403); the tile is the same as the
    # full render
    "CImgZDefocus edge repeat|net.sf.cimg.CImgZDefocus|general|float|tile+tol=1e-5+mean=0.031600,0.031600,0.031600,1||--frames 0 -i Source=file:vramp32.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 filterShape=0 --window 0,0,32,1"
    # Size is canonical: on the PAL pixels (aspect ratio 768/720), the blur is an ellipse whose x
    # radius is the y radius divided by the aspect ratio. The Gaussian (Filter Shape 0) at the blur radius
    # 6 (Size 12), level 19 of 50 at Maximum Size 40, of radius 6.00696, on an impulse: |dx| <= 5
    # with a standard deviation of 5.63153/sqrt(8), |dy| <= 6 with 6.00696/sqrt(8), so the peak is
    # 0.037913 (a circle in pixels: about 0.0355), the pixel 6 to the right is 0 (circle: about
    # 0.00065), and the pixel 6 above is 0.000701
    "CImgZDefocus PAR ellipse|net.sf.cimg.CImgZDefocus|general|float|max=0.037913,0.037913,0.037913,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=12 maxSize=40 filterShape=0"
    "CImgZDefocus PAR ellipse, x radius|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0,0,0,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=12 maxSize=40 filterShape=0 --window 38,24,39,25"
    "CImgZDefocus PAR ellipse, y radius|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.000701,0.000701,0.000701,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=12 maxSize=40 filterShape=0 --window 32,30,33,31"
    # The defaults (Far = 0, focus 0, Size 5, Maximum Size 10, Disc): a disparity above 0 is
    # blurred by Maximum Size, the last level (20 of 20), the Disc of radius r0 + (M - r0)^2/M =
    # 9.1502 on the PAL pixels (as for "disc edge"): peak 0.004538 (Depth would blur it by Size,
    # a Gaussian would have another peak)
    "CImgZDefocus defaults|net.sf.cimg.CImgZDefocus|general|float|max=0.004538,0.004538,0.004538,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none"
    # The defaults at a disparity of 0 (the sky): blurred by Size, the blur radius 5, level 15 of
    # 20, the Disc of radius 5.2710: peak 0.014916
    "CImgZDefocus defaults, sky|net.sf.cimg.CImgZDefocus|general|float|max=0.014916,0.014916,0.014916,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none"
    # The Filter Shape Setup output: the Disc filter at the center of its 255x255 image, of peak 1
    "CImgZDefocus filter shape setup|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=1,1,1,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 --window 127,127,128,128"
    # The Bladed filter's setup: Inner Brightness (0.8) at the center, and its catadioptric hole.
    "CImgZDefocus bladed filter shape setup|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.8,0.8,0.8,0.8||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 filterType=1 --window 127,127,128,128"
    "CImgZDefocus bladed catadioptric hole|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0,0,0,0||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 filterType=1 catadioptric=1 --window 127,127,128,128"
    # Image filter, Impulse, on a constant 16 x 8 Filter, at a blur radius of 10 (the level radius
    # 10.09): the Filter's larger dimension spans 2*10.09 = 20.18 pixels (1.261 pixels per Filter
    # pixel), the other one 10.09, and each kernel pixel samples the nearest Filter pixel, so the
    # impulse gives a box of 21 x 11 pixels of 1/231, centered (x 22 to 42, y 19 to 29)
    "CImgZDefocus image, impulse, constant Filter|net.sf.cimg.CImgZDefocus|general|float|max=0.004329,0.004329,0.004329,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=0"
    "CImgZDefocus image, impulse, constant Filter, box corner|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.004329,0.004329,0.004329,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=0 --window 42,29,43,30"
    "CImgZDefocus image, impulse, constant Filter, beyond the box|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0,0,0,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=0 --window 43,24,44,25"
    # Lanczos6 rings below 0 beyond the edges of the resampled Filter (-0.000525 at 43,28), and
    # Clamp Image Filter clamps the kernel to 0
    "CImgZDefocus image, Lanczos6, ringing|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=-0.000525,-0.000525,-0.000525,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=10 --window 43,28,44,29"
    "CImgZDefocus image, Lanczos6, Clamp Image Filter|net.sf.cimg.CImgZDefocus|general|float|range=-1e-6,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=10 clampImageFilter=1"
    # A Mask of 0: the Source is unchanged (the impulse keeps its peak of 1)
    "CImgZDefocus mask 0|net.sf.cimg.CImgZDefocus|general|float|max=1,1,1,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=solid:0,0,0,0"
    # TimeBlur (#273), Divisions 1, Shutter 1, Centered at t = 10: version 2 shows the input at the current
    # time (frame 10), version 1 at the start of the shutter range (t = 9.5)
    "TimeBlur divisions 1|net.sf.openfx.TimeBlur|filter|float|identity+tol=0.05+mean=10,0,0,1||division=1 shutter=1 shutterOffset=0 --frames 10"
    "TimeBlur 1 divisions 1|net.sf.openfx.TimeBlur|filter|float|identity+tol=0.05+mean=9.48,0,0,1||-m 1 division=1 shutter=1 shutterOffset=0 --frames 10"
    # TimeDissolve, In 1 and Out 10 (the defaults): the In and Out frames are part of the dissolve
    # (issue #320). The curve abscissa is 0 at the frame before In and 1 at the frame after Out:
    # frame 0 is A, frame 11 is B, and with the smoothstep curve (hostDemo has parametric parameters
    # only with --parametric, which rendertest does not pass yet, #569) frame 1 has 3x^2-2x^3 = 0.0233
    # of B (x = 1/11), frame 10 has 0.9767 of B. Byte images truncate (0.0233 gives 5/255): tolerance
    # 0.005 in byte, 0.0005 in short and float.
    "TimeDissolve before In|net.sf.openfx.TimeDissolvePlugin|filter|*|identity+mean=0,0,0,1||-i A=solid:0,0,0,1 -i Source=solid:1,1,1,1 --frames 0"
    "TimeDissolve at In|net.sf.openfx.TimeDissolvePlugin|filter|byte|mean=0.0233,0.0233,0.0233,1+tol=0.005||-i A=solid:0,0,0,1 -i Source=solid:1,1,1,1 --frames 1"
    "TimeDissolve at In|net.sf.openfx.TimeDissolvePlugin|filter|short float|mean=0.02329,0.02329,0.02329,1+tol=0.0005||-i A=solid:0,0,0,1 -i Source=solid:1,1,1,1 --frames 1"
    "TimeDissolve at Out|net.sf.openfx.TimeDissolvePlugin|filter|byte|mean=0.9767,0.9767,0.9767,1+tol=0.005||-i A=solid:0,0,0,1 -i Source=solid:1,1,1,1 --frames 10"
    "TimeDissolve at Out|net.sf.openfx.TimeDissolvePlugin|filter|short float|mean=0.97671,0.97671,0.97671,1+tol=0.0005||-i A=solid:0,0,0,1 -i Source=solid:1,1,1,1 --frames 10"
    "TimeDissolve after Out|net.sf.openfx.TimeDissolvePlugin|filter|*|identity+mean=1,1,1,1||-i A=solid:0,0,0,1 -i Source=solid:1,1,1,1 --frames 11"
    # the A input at the same time (hostDemo's default pattern: red = t at t > 1, except the text),
    # at frame 5 weighted by 1 - 0.432 (x = 5/11)
    "TimeDissolve default input|net.sf.openfx.TimeDissolvePlugin|filter|float|mean=2.834,0,0,1+framesdiffer||-i A=default -i Source=solid:0,0,0,1 --frames 5,1,10"
    # an unconnected input (#535): no image, transparent black, and none of its components or depth (debug
    # builds asserted on them, in the constructor and in render)
    "TimeDissolve A disconnected at In|net.sf.openfx.TimeDissolvePlugin|filter|short float|mean=0.02329,0.02329,0.02329,0.02329+tol=0.0005||-i A=none -i Source=solid:1,1,1,1 --frames 1"
    # AppendClip (issue #319), on hostDemo's default pattern (clip 1, frames 0 to 25: red = t except
    # the text, 0.002 at t=0, 1 - 0.002 at t=1, float only above 1) then a solid (clip 2): the first
    # frame of the first clip is at First Frame (frame 1 shows its frame 0), clip 2 follows its last
    # frame (frame 26 shows frame 25 of clip 1, frame 27 frame 0 of clip 2).
    "AppendClip first frame|net.sf.openfx.AppendClip|general|float|identity+mean=0.002,0,0,1+framesdiffer||-i 1=default -i 2=solid:0.5,0.5,0.5,1 --frames 1,2,26"
    "AppendClip first frame 5|net.sf.openfx.AppendClip|general|float|identity+mean=0.002,0,0,1+framesdiffer||-i 1=default -i 2=solid:0.5,0.5,0.5,1 firstFrame=5 --frames 5,6,30"
    "AppendClip end of clip 1|net.sf.openfx.AppendClip|general|float|identity+mean=24.949,0,0,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 --frames 26"
    "AppendClip start of clip 2|net.sf.openfx.AppendClip|general|*|identity+mean=0.5,0.5,0.5,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 --frames 27"
    # clip 2 unconnected (#535): debug builds asserted on its components when the instance was created
    "AppendClip clip 2 disconnected|net.sf.openfx.AppendClip|general|*|identity+mean=1,1,1,1||-i 1=solid:1,1,1,1 -i 2=none --frames 1"
    # quadratic fades over N frames (version 2): (1/(N+1))^2... (N/(N+1))^2; Fade In 3 at frames 1 and 3
    # (1/16 and 9/16), then not faded; version 1: linear, 1/(N+1)... N/(N+1)
    "AppendClip fade in 3 first|net.sf.openfx.AppendClip|general|*|mean=0.0625,0.0625,0.0625,0.0625||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 1"
    "AppendClip fade in 3 last|net.sf.openfx.AppendClip|general|*|mean=0.5625,0.5625,0.5625,0.5625||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 3"
    "AppendClip fade in 3 after|net.sf.openfx.AppendClip|general|*|identity+mean=1,1,1,1||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 4"
    "AppendClip 1 fade in 3 first|net.sf.openfx.AppendClip|general|*|mean=0.25,0.25,0.25,0.25||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 1"
    "AppendClip 1 fade in 3 last|net.sf.openfx.AppendClip|general|*|mean=0.75,0.75,0.75,0.75||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 3"
    # Fade Out 2: frame 50 is not faded, frame 51 is at (2/3)^2, the last frame (52) at (1/3)^2 (version 1:
    # 2/3 and 1/3)
    "AppendClip fade out 2 before|net.sf.openfx.AppendClip|general|*|identity+mean=0.5,0.5,0.5,1||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 50"
    "AppendClip fade out 2 first|net.sf.openfx.AppendClip|general|*|mean=0.2222,0.2222,0.2222,0.4444||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 51"
    "AppendClip fade out 2 last|net.sf.openfx.AppendClip|general|*|mean=0.0556,0.0556,0.0556,0.1111||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 52"
    "AppendClip 1 fade out 2 first|net.sf.openfx.AppendClip|general|*|mean=0.3333,0.3333,0.3333,0.6667||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 51"
    "AppendClip 1 fade out 2 last|net.sf.openfx.AppendClip|general|*|mean=0.1667,0.1667,0.1667,0.3333||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 52"
    # Cross Dissolve 4: the last 4 frames of clip 1 (frames 23 to 26) overlap the first 4 of clip 2;
    # clip 2 is weighted by the smoothstep of 0.2 (0.104) at frame 23 and of 0.8 (0.896) at frame 26, clip 1
    # (its frame 22, then 25, mean 21.956 and 24.949) by 1 minus that; version 1: linear, 0.2 and 0.8
    "AppendClip dissolve 4 first|net.sf.openfx.AppendClip|general|float|mean=19.725,0.052,0.052,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 23"
    "AppendClip dissolve 4 last|net.sf.openfx.AppendClip|general|float|mean=3.043,0.448,0.448,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 26"
    "AppendClip 1 dissolve 4 first|net.sf.openfx.AppendClip|general|float|mean=17.665,0.1,0.1,1||-m 1 -i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 23"
    "AppendClip 1 dissolve 4 last|net.sf.openfx.AppendClip|general|float|mean=5.390,0.4,0.4,1||-m 1 -i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 26"
    # ContactSheet, 2x2 cells of 32x32 pixels (#305). The 720x576 inputs fit the width of a cell,
    # at its bottom left: the 8x8 windows are inside the image of a cell. Two inputs, top to
    # bottom: they fill the top row, and the bottom row is empty; with Center Rows, the row of
    # images is in the middle (y 16 to 48)
    "ContactSheet top row|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 --frames 0 --window 36,36,44,44"
    "ContactSheet bottom row empty|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 --frames 0 --window 4,4,12,12"
    "ContactSheet Center Rows|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 centerRows=1 --frames 0 --window 4,20,12,28"
    "ContactSheet Center Rows right|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 centerRows=1 --frames 0 --window 36,20,44,28"
    # Snake, bottom to top: inputs 0 and 1 in the bottom row from left to right, input 2 at the
    # right of the second row
    "ContactSheet Snake|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.25,0.25,0.25,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1 -i 2=solid:0.25,0.25,0.25,1${cs_none3} resolution=64,64 rowsColumns=2,2 colOrder=2 --frames 0 --window 36,36,44,44"
    # the first row goes from left to right (RightLeft would put input 1, 0.5, at the bottom left)
    "ContactSheet Snake first row|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1 -i 2=solid:0.25,0.25,0.25,1${cs_none3} resolution=64,64 rowsColumns=2,2 colOrder=2 --frames 0 --window 4,4,12,12"
    "ContactSheet Snake empty|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1 -i 2=solid:0.25,0.25,0.25,1${cs_none3} resolution=64,64 rowsColumns=2,2 colOrder=2 --frames 0 --window 4,36,12,44"
    # Gap (#305): in ContactSheet 2, the 2x2 cells are 28x28 pixels ((64 - 8) / 2), with the gap on their
    # left and bottom sides: the image of Source starts at x = 8 (it fits 20 pixels, scaled by the
    # cubic filter). ContactSheet 1 put half the gap on each side of 32x32 cells: it starts at x = 4.
    "ContactSheet gap|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1${cs_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --window 2,12,6,16"
    "ContactSheet gap image|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --window 10,12,14,16"
    # the same at render scale 0.5 (the image is x 4 to 14, y 4 to 12 there), which checks the RoI
    "ContactSheet gap image scale 0.5|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --scale 0.5 --window 6,6,12,10"
    # magnified by 2.4 (the 720x576 checker:1 fits 1728 pixels): the filter phase is rounded to 1/64 of an
    # input pixel (#305), which gives 0.1911 at (42, 42) (0.1991 without the rounding)
    "ContactSheet magnified 2.4|net.sf.openfx.ContactSheetOFX|filter|float|tol=0.002+mean=0.1911,0.1911,0.1911,0.1911||-i Source=checker:1${cs_none1} resolution=1728,1383 rowsColumns=1,1 --frames 0 --window 42,42,43,43"
    "ContactSheet 1 gap|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-m 1 -i Source=solid:1,1,1,1${cs1_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --window 4,12,8,16"
    # input 10 (#401): 4x4 cells of 32x32 pixels, top to bottom: input 10 is in the third row from the
    # top (y 32 to 64) and the third column (x 64 to 96). Its clip is "10" in ContactSheet 2, "01" in 1.
    "ContactSheet input 10|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-i Source=solid:1,1,1,1 -i 10=solid:0.5,0.5,0.5,1${cs_only10} resolution=128,128 rowsColumns=4,4 rowOrder=0 --frames 0 --window 68,36,76,44"
    "ContactSheet 1 input 10|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-m 1 -i Source=solid:1,1,1,1 -i 01=solid:0.5,0.5,0.5,1${cs1_only10} resolution=128,128 rowsColumns=4,4 rowOrder=0 --frames 0 --window 68,36,76,44"
    # LayerContactSheet 2 (#547), on a multiplane hostDemo: the colour layer (1), then the forward (0.4)
    # and backward (0.3) motion vectors, whatever the order of the host (backward first), their two
    # channels in red and green. 2x2 cells of 32x32 from the top, the 720x576 input across the bottom
    # of each cell: forward at the top right; backward at the bottom left, or bottom right with
    # Snake. The defaults: Automatic makes 2 columns of 1536x2048 cells in the 3072x2048 sheet, and
    # the input fills the width of the first one (version 1: one cell, the input 2560 pixels wide).
    "LayerContactSheet order|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0.4,0.4,0,0||--multiplane -i Source=solid:1,1,1,1 -i Source@BackMotionVector=solid:0.3,0.3,0,0 -i Source@ForwardMotionVector=solid:0.4,0.4,0,0 resolution=64,64 rowsColumns=2,2 autoDims=0 --frames 0 --window 36,36,44,44"
    "LayerContactSheet Snake|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0.3,0.3,0,0||--multiplane -i Source=solid:1,1,1,1 -i Source@BackMotionVector=solid:0.3,0.3,0,0 -i Source@ForwardMotionVector=solid:0.4,0.4,0,0 resolution=64,64 rowsColumns=2,2 autoDims=0 colOrder=2 --frames 0 --window 36,4,44,12"
    "LayerContactSheet defaults|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0 --window 100,100,108,108"
    "LayerContactSheet defaults second column|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 --frames 0 --window 1600,100,1608,108"
    # Columns that the cells don't divide (#562), at render scales 1 and 0.5: 16 cells of 33 pixels
    # ((520 - 0) / 16 rounded) in columns of 32.5, right to left. The only image is in the rightmost
    # cell (x 495 to 528, clipped at 520), whose column starts at x = 487 (520 - 32.5, rounded down)
    # and shows the end of the cell there: the right part of the image, which fills the cell width.
    "ContactSheet wrapped column|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=520,32 rowsColumns=1,16 colOrder=1 --frames 0 --window 488,8,492,16"
    "ContactSheet wrapped column scale 0.5|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=520,32 rowsColumns=1,16 colOrder=1 --frames 0 --scale 0.5 --window 244,4,246,8"
    "LayerContactSheet wrapped column|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 resolution=520,32 rowsColumns=1,16 autoDims=0 colOrder=1 --frames 0 --window 488,8,492,16"
    "LayerContactSheet wrapped column scale 0.5|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 resolution=520,32 rowsColumns=1,16 autoDims=0 colOrder=1 --frames 0 --scale 0.5 --window 244,4,246,8"
    # Rows that the cells don't divide (#562): 16 rows of 33 pixels in rows of 32.5 from the bottom,
    # from the top. The image, which fills the cell height, is in the top cell (y 495 to 528, clipped
    # at 520), whose row starts at y = 488 (15 * 32.5, rounded up) and shows the top of the image there.
    "ContactSheet wrapped row|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=64,520 rowsColumns=16,1 rowOrder=0 --frames 0 --window 4,488,12,492"
    "ContactSheet wrapped row scale 0.5|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=64,520 rowsColumns=16,1 rowOrder=0 --frames 0 --scale 0.5 --window 2,244,6,246"
    "LayerContactSheet wrapped row scale 0.5|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 resolution=64,520 rowsColumns=16,1 autoDims=0 --frames 0 --scale 0.5 --window 2,244,6,246"
    # Center Rows in 4 rows of 33.5 pixels (cells of 34): the 2 images from the top are shifted down by
    # one row, in rows 1 and 2 from the bottom; row 3 (from y = 101) shows the empty top cell.
    "ContactSheet Center Rows, rows that don't divide|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,134 rowsColumns=4,1 rowOrder=0 centerRows=1 --frames 0 --window 4,99,12,100"
    "ContactSheet Center Rows, rows that don't divide, empty row|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,134 rowsColumns=4,1 rowOrder=0 centerRows=1 --frames 0 --window 4,101,12,102"
    "AppendClip dissolve 4 after|net.sf.openfx.AppendClip|general|*|identity+mean=0.5,0.5,0.5,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 27"
    # OpenGL renders (hostDemo --gpu=opengl; skipped if hostDemo has no OpenGL context here): every
    # render must be done with OpenGL. Shadertoy's default shader mixes iChannel0 with a sine
    # pattern whose blue follows iTime; TestOpenGL draws its red rectangle over the scaled Source.
    "Shadertoy OpenGL|net.sf.openfx.Shadertoy|general|*|mean=0.511,0.505,0.5,1+framesdiffer||--gpu=opengl -i iChannel0=ramp"
    "TestOpenGL OpenGL|net.sf.openfx.TestOpenGL|filter|*|mean=0.489,0.443,0.443,0.537+changed:Source||--gpu=opengl -i Source=ramp"
    # Functional (openfx #387): the same with an RGB input, which hostDemo --gpu=opengl gives as an
    # RGB texture: the same RGB, and an opaque alpha
    # https://github.com/NatronGitHub/openfx/pull/387
    "Shadertoy OpenGL RGB input|net.sf.openfx.Shadertoy|general|*|mean=0.511,0.505,0.5,1||--gpu=opengl -i iChannel0=ramp#rgb"
    "TestOpenGL OpenGL RGB input|net.sf.openfx.TestOpenGL|filter|*|mean=0.489,0.443,0.443,1||--gpu=opengl -i Source=ramp#rgb"
    # #271: Fringe applies the effect only at the edge of the mask, with the weight 4 m (1 - m) for a mask m
    # (1 at 0.5: the whole effect; 0.75 at 0.25), and with Invert Mask 1 - 4 m (1 - m) (0.25 at 0.25)
    "Grade fringe mask 0.5|net.sf.openfx.GradePlugin|filter|*|mean=0.5,1,0.25,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.5,0.5,0.5,0.5 multiply=2,2,2,2 maskFringe=1"
    "Grade fringe mask 0.25|net.sf.openfx.GradePlugin|filter|*|mean=0.4375,0.875,0.21875,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.25,0.25,0.25,0.25 multiply=2,2,2,2 maskFringe=1"
    "Grade fringe inverted mask 0.25|net.sf.openfx.GradePlugin|filter|*|mean=0.3125,0.625,0.15625,1||-i Source=solid:0.25,0.5,0.125,1 -i Mask=solid:0.25,0.25,0.25,0.25 multiply=2,2,2,2 maskFringe=1 maskInvert=1"
    # Fringe through the shared blenders and transforms: Dissolve (the whole dissolve at mask 0.5, 0.25 without
    # Fringe) and TransformMasked (the whole transform: 0.74 of the project is covered, see "mix 0.5" above)
    "Dissolve fringe mask 0.5|net.sf.openfx.DissolvePlugin|general|*|mean=0.5,0.5,0.5,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 which=0.5 maskFringe=1 --frames 0"
    "TransformMasked fringe mask 0.5|net.sf.openfx.TransformMaskedPlugin|general|*|mean=0.740,0.740,0.740,0.740+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 translate=200,0 maskFringe=1 --frames 0"
    # #271: the (un)premult Invert divides by 1 - alpha (0.4 here) and re-multiplies by it: the square root
    # (gamma 2) of 0.4, 0.1, 0.9, times 0.4
    "Grade invert (un)premult gamma 2|net.sf.openfx.GradePlugin|filter|float|mean=0.252982,0.126491,0.379473,0.6+tol=0.0001||-i Source=solid:0.16,0.04,0.36,0.6 -i Mask=none gamma=2,2,2,2 premult=1 premultInvert=1"
    # #271: the channel selectors of TransformMasked, GodRays and Dissolve leave the other channels as in the
    # source (input 0 for Dissolve): alpha stays 1 (TransformMasked: 0.74 of the project is covered), 0.5 (GodRays,
    # 0.365 with A), and 1 (Dissolve 0.5 and 1 of an opaque input 0 and a transparent input 1). ColorLookup and
    # HueCorrect need parametric parameters, which hostDemo has only with --parametric, which smoketest and
    # rendertest do not pass yet (#569; smoketest.sh SKIP): tests/nuke only
    "TransformMasked channels RGB|net.sf.openfx.TransformMaskedPlugin|general|*|mean=0.740,0.740,0.740,1+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=none translate=200,0 NatronOfxParamProcessA=0 --frames 0"
    "GodRays v1 channels RGB|net.sf.openfx.GodRays|filter|float|mean=0.2548,0.2962,0.3321,0.5+tol=0.001||-m 1 -i Source=solid:0.5,0.5,0.5,0.5 scale=0.7,0.7 toColor=0.2,0.3,0.4,0.5 NatronOfxParamProcessA=0 --frames 0"
    "GodRays channels RGB|net.sf.openfx.GodRays|filter|float|mean=0.2548,0.2962,0.3321,0.5+tol=0.001||-i Source=solid:0.5,0.5,0.5,0.5 scale=0.7,0.7 toColor=0.2,0.3,0.4,0.5 NatronOfxParamProcessA=0 --frames 0 black_outside=0"
    "Dissolve 0.5 channels RGB|net.sf.openfx.DissolvePlugin|general|*|mean=0.5,0.5,0.5,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,0 -i Mask=none which=0.5 NatronOfxParamProcessA=0 --frames 0"
    "Dissolve 1 channels RGB|net.sf.openfx.DissolvePlugin|general|*|mean=1,1,1,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,0 -i Mask=none which=1 NatronOfxParamProcessA=0 --frames 0"

    # #539: hostDemo --transform-edges=N folds the edge handling of an upstream transform into the Source
    # clip (1 Black Outside, 2 Extend Edges, 0 none). GodRays, STMap, IDistort and LensDistortion follow it,
    # over their own Black Outside: 1 renders as Black Outside on, 2 as off, 0 keeps their setting. Full
    # frames, where the edges show. On such a host, LensDistortion's RoD always has the 1-pixel margin of
    # Black Outside (the fold is only known from the fetched image, after the RoD), which the folded value
    # fills: with 2, the edge pixels repeat there (0.4343, where Black Outside off on another host gives 0.4365).
    # GodRays 2 renders tiles: these means are over the project.
    "GodRays folded Black Outside, own Black Outside off|net.sf.openfx.GodRays|general|float|tol=0.001+mean=0.2764,0.2764,0.2764,0.2764||-i Source=checker:32 -i Mask=none scale=0.5,0.5 black_outside=0 --transform-edges=1 --frames 0"
    "GodRays folded Extend Edges, own Black Outside on|net.sf.openfx.GodRays|general|float|tol=0.001+mean=0.5,0.5,0.5,0.5||-i Source=checker:32 -i Mask=none scale=0.5,0.5 black_outside=1 --transform-edges=2 --frames 0"
    "GodRays folded none, own Black Outside on|net.sf.openfx.GodRays|general|float|tol=0.001+mean=0.2764,0.2764,0.2764,0.2764||-i Source=checker:32 -i Mask=none scale=0.5,0.5 black_outside=1 --transform-edges=0 --frames 0"
    "STMap folded Black Outside, own Black Outside off|net.sf.openfx.STMap|general|float|tol=0.001+mean=0.26663,0.26663,0.26663,0.26663||-i Source=checker:32 -i UV=ramp -i Mask=none uvOffset=0.5,0 black_outside=0 --transform-edges=1 --frames 0"
    "STMap folded Extend Edges, own Black Outside on|net.sf.openfx.STMap|general|float|tol=0.001+mean=0.48889,0.48889,0.48889,0.48889||-i Source=checker:32 -i UV=ramp -i Mask=none uvOffset=0.5,0 black_outside=1 --transform-edges=2 --frames 0"
    "STMap folded none, own Black Outside on|net.sf.openfx.STMap|general|float|tol=0.001+mean=0.26663,0.26663,0.26663,0.26663||-i Source=checker:32 -i UV=ramp -i Mask=none uvOffset=0.5,0 black_outside=1 --transform-edges=0 --frames 0"
    "IDistort folded Black Outside, own Black Outside off|net.sf.openfx.IDistort|general|float|tol=0.001+mean=0.36979,0.36979,0.36979,0.36979||-i Source=checker:32 -i UV=solid:200,0,0,1 -i Mask=none black_outside=0 --transform-edges=1 --frames 0"
    "IDistort folded Extend Edges, own Black Outside on|net.sf.openfx.IDistort|general|float|tol=0.001+mean=0.5,0.5,0.5,0.5||-i Source=checker:32 -i UV=solid:200,0,0,1 -i Mask=none black_outside=1 --transform-edges=2 --frames 0"
    "IDistort folded none, own Black Outside on|net.sf.openfx.IDistort|general|float|tol=0.001+mean=0.36979,0.36979,0.36979,0.36979||-i Source=checker:32 -i UV=solid:200,0,0,1 -i Mask=none black_outside=1 --transform-edges=0 --frames 0"
    "LensDistortion folded Black Outside, own Black Outside off|net.sf.openfx.LensDistortion|general|float|tol=0.001+mean=0.40792,0.40792,0.40792,0.40792||-i Source=checker:32 -i Mask=none k1=0.5 black_outside=0 --transform-edges=1 --frames 0"
    "LensDistortion folded Extend Edges, own Black Outside on|net.sf.openfx.LensDistortion|general|float|tol=0.001+mean=0.43432,0.43432,0.43432,0.43432||-i Source=checker:32 -i Mask=none k1=0.5 black_outside=1 --transform-edges=2 --frames 0"
    "LensDistortion folded none, own Black Outside on|net.sf.openfx.LensDistortion|general|float|tol=0.001+mean=0.40792,0.40792,0.40792,0.40792||-i Source=checker:32 -i Mask=none k1=0.5 black_outside=1 --transform-edges=0 --frames 0"
)
# Tiles against the full render (https://github.com/NatronGitHub/openfx-supportext/issues/281), next
# to the Lanczos6 prefilter tiles above: Transform (rotated, RoD 234,174,486,402 with Black Outside
# off, one pixel larger with it on: 233,173,487,403) and a perspective CornerPin (the bottom half of
# the source pinned to a trapezoid, RoD 0,0,675,353 with Black Outside off, 0,0,676,354 with it on),
# with Black Outside off and on, a tile across each side of the RoD (left, right, bottom and top
# edge) and across each of its corners (#477), plain, and for one edge and one corner masked at
# Mix 0.5 too (the RoD is then the whole frame, so the other tiles add little to these two, and the
# source under the tile is read too). The CornerPin RoD's left and bottom sides are at 0, the image
# edge: its left edge, bottom edge and bottom corner tiles start on that side instead of crossing
# it (a window below 0 would be clipped to the same tile). The plain tiles are outside the image,
# except the CornerPin bottom edge and bottom corners (the bottom of the RoD is the bottom of the
# image).
# Black Outside on: the plain tiles outside the image are (nearly) black. Black Outside off: they
# repeat the image edge; before https://github.com/NatronGitHub/openfx-supportext/pull/286 (#273),
# the plain tiles whose source RoI missed the source were black and failed: the corner tiles outside
# the image (the Transform corners and the CornerPin top corners), and the CornerPin left, right and
# top edge tiles (the Transform edge tiles passed: the Lanczos6 kernel reaches the source there).
# The plain Transform top left corner tile, Black Outside off, is "Transform prefilter Lanczos6 edge
# RoD corner tile" in the table extended across the RoD corner (that one stays inside the RoD, and
# keeps the regression's name); the CornerPin one replaces the table's former far tile.
for _p in "Transform|TransformPlugin|TransformMaskedPlugin|scale=0.3,0.3 rotate=15|left_edge=214,280,239,330 right_edge=481,246,506,296 bottom_edge=320,163,370,188 top_edge=350,388,400,413 bottom_left_corner=224,164,254,201 bottom_right_corner=466,164,496,201 top_left_corner=224,375,254,412 top_right_corner=466,375,496,412|left_edge top_left_corner" \
          "CornerPin perspective|CornerPinPlugin|CornerPinMaskedPlugin|from3=720,288 from4=0,288 to1=0,0 to2=720,0 to3=460,300 to4=260,300|left_edge=0,150,60,210 right_edge=645,150,705,210 bottom_edge=300,0,360,40 top_edge=150,330,210,380 bottom_left_corner=0,0,60,40 bottom_right_corner=616,0,706,40 top_left_corner=0,330,60,380 top_right_corner=616,330,706,380|right_edge top_left_corner"; do
    IFS='|' read -r _name _plain _masked _params _tiles _masked_tiles <<< "$_p"
    for _bo in 0 1; do
        for _tile in $_tiles; do
            _where=${_tile%%=*}
            _where=${_where//_/ }
            _args="-i Source=checker:3 $_params filter=Lanczos6 downscaleFiltering=Exact black_outside=$_bo --frames 0 --window ${_tile#*=}"
            _expect=nonconst+tile
            [ $_bo = 0 ] || _expect=tile
            tests+=("$_name black outside $_bo $_where tile|net.sf.openfx.$_plain|filter|float|$_expect||$_args")
            case " $_masked_tiles " in
                *" ${_tile%%=*} "*)
                    tests+=("$_name masked mix 0.5 black outside $_bo $_where tile|net.sf.openfx.$_masked|general|float|nonconst+tile||-i Mask=ramp mix=0.5 $_args") ;;
            esac
        done
    done
done
unset _p _name _plain _masked _params _tiles _masked_tiles _bo _tile _where _args _expect
# Merge operators (0 to 38, in the order of the Operation choice), for .github/tools/crc-compare.sh, which checks
# that two builds render the same (#522: the operator is chosen at run time). A and B have colours from -1 to 3
# and alphas from -0.5 to 1.5 (clamped on byte and short), A at (16,8) over B at (0,0), so that some pixels have
# only A, only B or neither, masked (from 0 to 1) at Mix 0.7. The checks are only nonconst. By default: over and
# multiply in Merge 3 at all depths, one operator of each other group in float, over in Merge 2, and over with
# Alpha masking, some channel checkboxes off and Invert Mask, with Alpha inputs, with RGB inputs, and with A
# disconnected (B alone, Merge 3 and Merge 1). RENDERTEST_MERGE_ALL=1 renders every operator in each of these
# (all depths in Merge 3 and Merge 2, float for the others except multiply and over).
_merge_a=file:mergea.pfm+mergea.alpha.pfm@16,8
_merge_b=file:mergeb.pfm+mergeb.alpha.pfm
_merge_m=file:mergea.pfm+mergem.alpha.pfm
for _op in $(seq 0 38); do
    _in="-i Mask=$_merge_m mix=0.7 operation=$_op --frames 0"
    # the depths of the Merge 3 and Merge 2 cases ($_d3, $_d2) and of the other cases ($_dv), none if empty
    _d3= _d2= _dv=
    if [ "${RENDERTEST_MERGE_ALL:-0}" = 1 ]; then
        _d3='*' _d2='*' _dv=float
        case $_op in 26|28) _dv='*' ;; esac
    else
        case $_op in
            28) _d3='*' _d2='*' _dv=float ;;
            26) _d3='*' ;;
            4|9|13|17|35|38) _d3=float ;; # color-dodge, divide, geometric, hue, soft-light, xor
        esac
    fi
    [ -z "$_d3" ] || tests+=("Merge operator $_op|net.sf.openfx.MergePlugin|filter|$_d3|nonconst||-i A=$_merge_a -i Source=$_merge_b $_in")
    [ -z "$_d2" ] || tests+=("Merge 2 operator $_op|net.sf.openfx.MergePlugin|filter|$_d2|nonconst||-m 2 -i A=$_merge_a -i Source=$_merge_b $_in")
    if [ -n "$_dv" ]; then
        tests+=("Merge operator $_op alpha masking, channels|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||-i A=$_merge_a -i Source=$_merge_b $_in screenAlpha=1 AChannelsG=0 BChannelsB=0 OutputChannelsR=0 maskInvert=1")
        tests+=("Merge operator $_op Alpha|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||-i A=$_merge_a#alpha -i Source=$_merge_b#alpha $_in")
        tests+=("Merge operator $_op RGB|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||--components rgba,rgb,alpha -i A=$_merge_a#rgb -i Source=$_merge_b#rgb $_in")
        tests+=("Merge operator $_op B alone|net.sf.openfx.MergePlugin|filter|$_dv|nonconst||-i A=none -i Source=$_merge_b $_in")
    fi
done
# Merge 1 with A disconnected takes B alone whatever the operator
tests+=("Merge 1 operator 28 B alone|net.sf.openfx.MergePlugin|filter|float|nonconst||-m 1 -i A=none -i Source=$_merge_b -i Mask=$_merge_m mix=0.7 operation=28 --frames 0 BChannelsG=0")
unset _merge_a _merge_b _merge_m _op _in _d3 _d2 _dv
# DenoiseSharpen, one case per stage of the algorithm, for .github/tools/crc-compare.sh (a refactoring
# must render the same): the color models, the B3 spline and linear wavelets, the global and adaptive
# thresholds, the gains and amounts, sharpening, the Noise and Sharpen outputs, alpha, RGB and Alpha
# inputs, mask and mix, render scale 0.5, a tile, an image too small for the five levels, and the noise
# analysis (Analyze Noise Levels, which locks the analysis, then the render; with the AnalysisMask,
# the noise levels of its non-zero pixels whatever the Mask's Invert, and those of its zero pixels
# with Invert AnalysisMask: issue #638). On dsnoise.pfm (a noisy ramp with a square); most checks are
# only nonconst and notidentity (and tile, comps), a few float cases also check their mean, so that
# the ordinary runs catch a gross regression. The byte and short Noise and Sharpen outputs check their
# mean and range: offset by half the range, 0.5 is no difference, also in the unprocessed alpha, and a
# wrapped negative difference would give values near 1 (issue #635). With a mask, the narrower ranges
# show the weight of the Mask, its Invert, Fringe and Mix: Mask Invert and Mix 0.7 scale the difference
# down (the unweighted Noise output reaches 0.36..0.59), and with Fringe the right edge of the ramp mask
# (x >= 120, where 4 m (1 - m) <= 0.21) keeps it within 0.47..0.53 (without Fringe, 0.447..0.537).
# Color Model and B3 Spline come before the noise levels ($_ds_lock): changing them resets the noise
# levels to 0 (the analysis no longer applies), which would make the render an identity.
# _stage_inputs "CLIP=SPEC..." ARGS: the -i of each CLIP=SPEC whose clip ARGS do not give (hostDemo
# refuses a clip given twice), then ARGS
_stage_inputs() {
    local _i _out=
    for _i in $1; do
        case " $2 " in *" -i ${_i%%=*}="*) ;; *) _out="$_out -i $_i" ;; esac
    done
    echo "${_out# } $2"
}
_ds_in="Source=file:dsnoise.pfm+dsnoise.alpha.pfm Mask=none AnalysisSource=none AnalysisMask=none"
_ds_lock="analysisLock=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.01 cbagNoiseLevelHigh=0.02 crbbNoiseLevelHigh=0.02 cbagNoiseLevelLow=0.005 crbbNoiseLevelVeryLow=0.002"
_ds_rect="bottomLeft=0,0 size=128,96"
while IFS='|' read -r _name _d _check _args; do
    tests+=("DenoiseSharpen stages $_name|net.sf.openfx.DenoiseSharpen|filter|$_d|$_check||$(_stage_inputs "$_ds_in" "--frames 0 $_args")")
done << EOF
YCbCr adaptive|*|nonconst+notidentity|$_ds_lock
YCbCr global threshold|float|nonconst+notidentity+mean=0.441,0.427,0.413,0.6+tol=0.002|$_ds_lock adaptiveRadius=0
linear wavelet|float|nonconst+notidentity|useB3Spline=0 $_ds_lock
linear wavelet global threshold|float|nonconst+notidentity|useB3Spline=0 adaptiveRadius=0 $_ds_lock
Lab|*|nonconst+notidentity|colorModel=1 $_ds_lock
gamma RGB R unchecked|*|nonconst+notidentity|colorModel=2 $_ds_lock NatronOfxParamProcessR=0
linear RGB|float|nonconst+notidentity+mean=0.442,0.428,0.414,0.6+tol=0.002|colorModel=3 adaptiveRadius=2 $_ds_lock
sharpen Y only|short float|nonconst+notidentity|$_ds_lock sharpenAmount=2 sharpenSize=5
sharpen all channels|float|nonconst+notidentity|colorModel=2 $_ds_lock sharpenAmount=2 sharpenLuminance=0
sharpen size 0|float|nonconst+notidentity|$_ds_lock sharpenAmount=1 sharpenSize=0
output noise|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.1,0.9|$_ds_lock outputMode=1
output sharpen|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.1,0.9|$_ds_lock outputMode=2 sharpenAmount=3
output noise mask mix|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.38,0.58|$_ds_lock outputMode=1 -i Mask=file:dsnoise.pfm+dsmask.alpha.pfm mix=0.7 maskInvert=1
output noise mask fringe|byte short|nonconst+notidentity+mean=0.5,0.5,0.5,0.5+tol=0.005+range=0.47,0.53|$_ds_lock outputMode=1 -i Mask=file:dsnoise.pfm+dsmask.alpha.pfm maskFringe=1 --window 120,0,128,96
output noise|float|nonconst+notidentity+mean=-0.000745,-0.000637,-0.000657,0+tol=0.0001|$_ds_lock outputMode=1
output sharpen|float|nonconst+notidentity|$_ds_lock outputMode=2 sharpenAmount=3
output sharpen no denoise|float|nonconst+notidentity+max=0.201,0.185,0.168,0+tol=0.005|analysisLock=1 outputMode=2 sharpenAmount=1
output sharpen no denoise scale 0.5|float|nonconst+notidentity+max=0.133,0.123,0.111,0+tol=0.005|analysisLock=1 outputMode=2 sharpenAmount=1 --scale 0.5
alpha|float|nonconst+notidentity|$_ds_lock NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03 alphaNoiseLevelMedium=0.01
amounts and gains|float|nonconst+notidentity|$_ds_lock denoiseAmount=0.6 ylrAmount=0.5 cbagGain=2 noiseLevelGain=1.2 enableFreqMedium=0 gainFreqHigh=1.5
mask mix premult|float|nonconst+notidentity|$_ds_lock -i Mask=file:dsnoise.pfm+dsmask.alpha.pfm mix=0.7 maskInvert=1 premult=1
scale 0.5|float|nonconst+notidentity|$_ds_lock --scale 0.5
tile|float|nonconst+notidentity+tile|$_ds_lock --window 20,10,90,70
tile adaptive radius 1|float|nonconst+notidentity+tile|colorModel=3 adaptiveRadius=1 ylrNoiseLevelHigh=0.03 ylrNoiseLevelMedium=0.03 ylrNoiseLevelLow=0.03 ylrNoiseLevelVeryLow=0.03 analysisLock=1 -i Source=file:dstile.pfm --window 100,60,200,140
RGB|float|comps=RGB+nonconst+notidentity|--components rgba,rgb,alpha $_ds_lock -i Source=file:dsnoise.pfm#rgb
Alpha|float|comps=Alpha+nonconst+notidentity|$_ds_lock -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm#alpha NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03
Alpha output noise R unchecked|float|comps=Alpha+nonconst+notidentity|$_ds_lock -i Source=file:dsnoise.pfm+dsnoise.alpha.pfm#alpha NatronOfxParamProcessR=0 NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.03 outputMode=1
small image|float|nonconst+notidentity|colorModel=3 $_ds_lock -i Source=file:mergea.pfm+mergea.alpha.pfm NatronOfxParamProcessA=1 alphaNoiseLevelHigh=0.1
analysis|float|nonconst|$_ds_rect -s analyzeNoiseLevels
analysis linear wavelet Lab|float|nonconst|$_ds_rect useB3Spline=0 colorModel=1 -s analyzeNoiseLevels
analysis mask alpha|float|nonconst|$_ds_rect NatronOfxParamProcessA=1 -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
analysis mask|float|nonconst+value:ylrNoiseLevelHigh=0.0183787+value:ylrNoiseLevelMedium=0.0204826|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
analysis mask, Mask Invert|float|nonconst+value:ylrNoiseLevelHigh=0.0183787+value:ylrNoiseLevelMedium=0.0204826|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm maskInvert=1 -s analyzeNoiseLevels
analysis mask inverted|float|nonconst+value:ylrNoiseLevelHigh=0.0309121+value:ylrNoiseLevelMedium=0.0305711|$_ds_rect -i AnalysisMask=file:dsnoise.pfm+dsmask.alpha.pfm analysisMaskInvert=1 -s analyzeNoiseLevels
analysis source|float|nonconst|$_ds_rect -i AnalysisSource=file:dsnoise.pfm+dsmask.alpha.pfm -s analyzeNoiseLevels
EOF
# PIK, one case per stage, for .github/tools/crc-compare.sh, as DenoiseSharpen above: the output modes,
# the screen types, the key options (weights, biases, Autolevels, Luminance Match), the screen matte clip
# and its replace methods, the inside and outside masks, the inside replace methods, Source Alpha,
# Screen Subtraction, Clamp, No Key, Use Bg Luminance and Chroma, version 1, an RGB Fg, and the filter
# context. On pikfg.pfm (a reddish disc on a blue screen), pikc.pfm (its clean plate) and pikbg.pfm;
# the checks are comps=RGBA, and the mean of a few cases (CHECK, the fourth field).
_pik_in="Fg=file:pikfg.pfm+pikfg.alpha.pfm PFg=none C=file:pikc.pfm Bg=file:pikbg.pfm InM=none OutM=none"
_pik_masks="-i InM=file:pikc.pfm+pikfg.alpha.pfm -i OutM=file:mergea.pfm+mergem.alpha.pfm"
_pik_clip="screenClipMin=0.2 screenClipMax=0.8"
while IFS='|' read -r _name _ctx _d _check _args; do
    _in=$_pik_in
    [ "$_ctx" = general ] || _in=${_in/Fg=/Source=}
    tests+=("PIK stages $_name|net.sf.openfx.PIK|$_ctx|$_d|comps=RGBA${_check:++$_check}||$(_stage_inputs "$_in" "--frames 0 $_args")")
done << EOF
premultiplied|general|short float|mean=0.122,0.0565,0.0505,0.166+tol=0.002|
source|general|short float||show=0
source alpha|general|short float|mean=0.5,0.5,0.5,1+tol=0.002|show=1
source alpha RGB Fg|general|float|mean=1,1,1,1|--components rgba,rgb,alpha -i Fg=file:pikfg.pfm#rgb show=1
clean plate pick|general|short float|mean=0.1,0.25,0.75,1+tol=0.002|show=2 screenType=2 color=0.1,0.25,0.75
clean plate C disconnected|general|float|mean=0,0,0,0|-i C=none show=2
screen matte|general|float|mean=0.166,0.166,0.166,1+tol=0.002|show=3 $_pik_clip
inside mask|general|short float|mean=0.5,0.5,0.5,1+tol=0.002|show=4 $_pik_masks
outside mask|general|short float|mean=0.25,0.25,0.25,0.5+tol=0.002|show=5 $_pik_masks
inside mask disconnected|general|float|mean=0,0,0,0|show=4
outside mask disconnected|general|float|mean=0,0,0,0|show=5
combined matte|general|float||show=6 $_pik_masks $_pik_clip
status|general|float||show=7 $_pik_masks $_pik_clip
intermediate|general|float||show=8 $_pik_masks
unpremultiplied|general|float||show=10 $_pik_masks $_pik_clip
composite|general|float|mean=0.298,0.219,0.174,1+tol=0.002|show=11 $_pik_masks
composite Bg alpha|general|float|mean=0.371,0.223,0.134,0.582+tol=0.002|show=11 -i Bg=file:pikbg.pfm+pikfg.alpha.pfm
composite Bg luminance|general|float|mean=0.372,0.223,0.134,1+tol=0.002|show=11 ubl=1
composite Bg smaller than Fg|general|float|mean=0.206,0.113,0.0787,0.587+tol=0.002|show=11 -i Bg=file:pikbghalf.pfm
composite Bg larger than Fg|general|float|bounds=0,0,128,48+mean=0.51,0.328,0.175,1+tol=0.002|show=11 -i Bg=file:pikbgwide.pfm
green screen|general|float||screenType=0 redWeight=0.8 blueGreenWeight=0.2
pick|general|float||screenType=2 color=0.1,0.25,0.75
biases|general|float||alphaBias=0.4,0.5,0.6 despillBiasIsAlphaBias=0 despillBias=0.6,0.5,0.4
autolevels|general|float||autolevels=1
autolevels overrides|general|float||autolevels=1 cyan=1 magenta=1
luminance match|general|float||lmEnable=1 level=0.8 llEnable=1 luma=0.3
screen replace source|general|float||$_pik_clip screenReplace=1
screen replace hard color|general|float||$_pik_clip screenReplace=2 screenReplaceColor=0.9,0.5,0.1
screen replace soft color|general|short float||$_pik_clip screenReplace=3 screenReplaceColor=0.9,0.5,0.1
inside replace source|general|float||$_pik_masks insideReplace=1
inside replace hard color|general|float||$_pik_masks insideReplace=2 insideReplaceColor=0.2,0.9,0.3
inside replace soft color|general|float||$_pik_masks insideReplace=3 insideReplaceColor=0.2,0.9,0.3
source alpha add to inside mask|general|float||sourceAlphaHandling=1
no screen subtraction|general|float|mean=0.169,0.135,0.134,0.48+tol=0.002|ss=0 $_pik_masks $_pik_clip
no clamp|general|float||clampAlpha=0 rgbal=0
no key|general|float||noKey=1 $_pik_masks
Bg luminance and chroma|general|float||ubl=1 ubc=1
Bg chroma Rec.2020|general|float||ubc=1 colorspace=1
PFg|general|float||-i PFg=file:pikbg.pfm
C smaller than Fg|general|float|mean=0.183,0.16,0.36,0.579+tol=0.002|-i C=file:pikchalf.pfm
C smaller than Fg tile|general|float|tile|-i C=file:pikchalf.pfm --window 36,8,60,40
version 1|general|float||-m 1 $_pik_masks $_pik_clip ubl=1
RGB Fg|general|short float|mean=0.246,0.265,0.675,1+tol=0.002|--components rgba,rgb,alpha -i Fg=file:pikfg.pfm#rgb show=0
filter context|filter|float||show=9
EOF
unset -f _stage_inputs
unset _ds_in _ds_lock _ds_rect _pik_in _pik_masks _pik_clip _name _ctx _d _check _args _in
# Every Shadertoy preset (the "Load from Preset" choice, lib.sh's shadertoy_presets) compiles and
# renders, with OpenGL, without NaN (hostDemo fails a float output with NaN): MergeOut and Color
# Grid did not compile, Glitch A and B rendered NaN. A quarter-scale float frame 0 each, with a ramp
# and a checkerboard as the first two inputs. (.github/tools/render-shadertoy-osmesa.sh does the
# same on the CPU, for the OSMesa Shadertoy.)
if [ -n "$shadertoy_bundle" ]; then
    while IFS='|' read -r _i _name; do
        tests+=("Shadertoy OpenGL preset $_name|net.sf.openfx.Shadertoy|general|float|maxsec=120||--gpu=opengl -i iChannel0=ramp -i iChannel1=checker:8 imageShaderPreset=$_i --frames 0 --scale 0.25")
    done < <(shadertoy_presets "$shadertoy_bundle")
fi
unset _i _name

# RENDERTEST_KEEP: keep the status ($1) of render $n, and its report and images if it rendered
keep_render() {
    [ -n "$RENDERTEST_KEEP" ] || return 0
    local dir
    dir=$RENDERTEST_KEEP/$(printf %04d "$n")_$(printf %s "$name" | tr -c 'A-Za-z0-9._-' _)
    mkdir -p "$dir"
    case "$1" in
        ok=*)
            cp report.json full.json ref-*.json "$dir/" 2> /dev/null || true
            [ -z "$RENDERTEST_KEEP_IMAGES" ] || cp out.* "$dir/" 2> /dev/null || true
            ;;
    esac
    echo "$name|$1" > "$dir/status"
}

# render_case T N: the renders of the test case T (a line of the test list) at each of its depths,
# numbered from N + 1, in the current directory ($work, or with -j N the case's own directory, with
# links to the input files). Prints their results, and writes the failed, known-bug (XFAIL) and
# skipped renders to the file "results", one per line ("failed|NAME", "xfailed|NAME",
# "skipped|NAME"), and the number of the skipped OpenGL renders ("gl_skipped|N").
render_case() {
    local t=$1 n=$2
    local failed=() xfailed=() skipped=() gl_skipped=0
    IFS='|' read -r label id ctx depths expect bug args <<< "$t"
    [ "$depths" != '*' ] || depths="byte short float"
    case "$bug" in debug:*) [ $debug = 1 ] && bug=${bug#debug:} || bug= ;; esac
    # debug builds (-O0) render up to 9 times slower: no time limit (maxsec=), only the
    # RENDERTEST_TIMEOUT kill of the hostDemo run
    if [ "$debug" = 1 ]; then
        IFS=+ read -r -a parts <<< "$expect"
        kept=()
        for x in "${parts[@]}"; do
            case "$x" in maxsec=*) ;; *) kept+=("$x") ;; esac
        done
        expect=$(IFS=+; echo "${kept[*]}")
    fi
    expected_error=0
    case "$bug" in error:*) expected_error=1 bug=${bug#error:} ;; esac
    bugmsg=
    if [ -n "$bug" ]; then
        bugmsg=${bug##*~}
        bug=${bug%~*}
    fi
    # multipar=, clipprefs=, min= and display=: the plug-in's flags and parameters in the context of the render, with
    # its -m (once per test)
    multipar= clipprefs= mins= displays=
    case "+$expect+" in
        *+multipar=*|*+clipprefs=*|*+min=*|*+display=*)
            major=()
            # shellcheck disable=SC2086
            set -- $args
            while [ $# -gt 0 ]; do
                [ "$1" != -m ] || major=(-m "$2")
                shift
            done
            rm -f desc.json
            # the contexts are named as in ofxImageEffect.h, e.g. OfxImageEffectContextFilter
            if hostdemo desc.log -p "$id" "${major[@]}" --describe desc.json &&
                   flags=$(python3 -I -c 'import json, sys
c = "OfxImageEffectContext" + sys.argv[2].capitalize()
d = json.load(open(sys.argv[1]))["contexts"][c]
f = d["flags"]
m = [p["name"] + ":" + repr(p["min"][0] if isinstance(p["min"], list) else p["min"]) for p in d["params"]
     if isinstance(p.get("min"), (int, float)) or (isinstance(p.get("min"), list) and len(p["min"]) == 1)]
def one(v):
    return v[0] if isinstance(v, list) and len(v) == 1 else v
r = [p["name"] + ":" + repr(one(p["displayMin"])) + "," + repr(one(p["displayMax"])) for p in d["params"]
     if isinstance(one(p.get("displayMin")), (int, float)) and isinstance(one(p.get("displayMax")), (int, float))]
print(str(f["supportsMultipleClipPARs"]).lower(), ",".join(f.get("clipPreferencesSlaveParams") or []) or "-",
      ",".join(m) or "-", ";".join(r) or "-")' desc.json "$ctx" 2>> desc.log |
                                  tr -d '\r'); then
                read -r multipar clipprefs mins displays <<< "$flags"
            else
                multipar= clipprefs= mins= displays=
                printf 'FAIL  %-26s the describe action failed\n' "$label"
                sed 's/^/  | /' desc.log
            fi
            ;;
    esac
    for depth in $depths; do
        n=$((n + 1))
        name="$label ($depth)"
        # the hostDemo options: the number of frames, the render scale (for the
        # copies of the inputs), and the arguments without the render window
        # (for the full render that a tile is compared to)
        # shellcheck disable=SC2086
        set -- $args
        frames=2 views=2 scale=() nowindow=() gpu=0
        while [ $# -gt 0 ]; do
            case "$1" in
                --frames) f=${2//[^,]/}; frames=$(( ${#f} + 1 )) ;;
                # an OpenGL render (with Test and Shadertoy in the plugin path)
                --gpu=opengl) gpu=1 ;;
                # hostDemo --ofx14 and --ofx11 render one view
                --ofx14|--ofx11) views=1 ;;
                # hostDemo --views=name[:WxH],... renders those views
                --views=*) v=${1#--views=}; v=${v//[^,]/}; views=$(( ${#v} + 1 )) ;;
                --scale) scale=(--scale "$2") ;;
            esac
            if [ "$1" = --window ]; then shift; else nowindow+=("$1"); fi
            shift
        done
        if [ $gpu = 1 ] && [ $gpu_ok = 0 ]; then
            # (one line for all of them, after the renders)
            skipped+=("$name") gl_skipped=$((gl_skipped + 1))
            keep_render skipped
            continue
        fi
        if [ $te_ok = 0 ] && [[ " $args " == *" --transform-edges="* ]]; then
            printf 'SKIP  %-26s hostDemo has no --transform-edges\n' "$name"
            skipped+=("$name")
            keep_render skipped
            continue
        fi
        if [ "$ctx" = generator ] && [ $gen_ok = 0 ]; then
            printf 'SKIP  %-26s hostDemo has no generator context (-c generator)\n' "$name"
            skipped+=("$name")
            keep_render skipped
            continue
        fi
        # the reference reports of this render only (RENDERTEST_KEEP keeps them)
        rm -f full.json ref-*.json
        refs=("frames=$frames" "views=$views" "gpu=$gpu") refok=1
        [ -z "$multipar" ] || refs+=("multipar=$multipar")
        [ -z "$clipprefs" ] || refs+=("clipprefs=$clipprefs")
        [ -z "$mins" ] || refs+=("mins=$mins")
        [ -z "$displays" ] || refs+=("displays=$displays")
        for e in ${expect//+/ }; do
            case "$e" in
                changed:*)
                    # the CRC32 of the input Clip, i.e. of a copy of it
                    clip=${e#changed:} spec=
                    # shellcheck disable=SC2086
                    set -- $args
                    while [ $# -gt 0 ]; do
                        [ "$1" = -i ] && case "$2" in "$clip="*) spec=${2#*=} ;; esac
                        shift
                    done
                    rm -f out.* "ref-$clip.json"
                    if [ -n "$spec" ] && hostdemo ref.log -p net.sf.openfx.Invert -c filter -d "$depth" \
                           --format pfm -o out --report "ref-$clip.json" -i "Source=$spec" -i Mask=none "${scale[@]}" \
                           NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=0; then
                        refs+=("$clip=$(crc32 "ref-$clip.json")")
                    else
                        refok=0
                        printf 'FAIL  %-26s could not copy the %s input (%s) with Invert\n' "$name" "$clip" "$spec"
                        sed 's/^/  | /' ref.log 2> /dev/null || true
                    fi
                    ;;
                tile)
                    # the full render, without --window
                    rm -f full.* full.json
                    if hostdemo ref.log -p "$id" -c "$ctx" -d "$depth" --format pfm -o full \
                           --report full.json "${nowindow[@]}"; then
                        refs+=("full=full.json")
                    else
                        refok=0
                        printf 'FAIL  %-26s the full render (without --window) failed\n' "$name"
                        sed 's/^/  | /' ref.log
                    fi
                    ;;
            esac
        done
        if [ $refok = 0 ]; then
            failed+=("$name")
            keep_render ref=failed
            continue
        fi
        rm -f out.* report.json
        # $args is split into words on purpose
        # shellcheck disable=SC2086
        t0=$(date +%s)
        if ( [ $gpu = 0 ] || export OFX_PLUGIN_PATH=$gl_path
             # shellcheck disable=SC2086
             hostdemo run.log -p "$id" -c "$ctx" -d "$depth" --format pfm -o out --report report.json $args ); then
            refs+=("elapsed=$(( $(date +%s) - t0 ))")
            result=$(check report.json "$depth" "$expect" "${refs[@]}") && ok=1 || ok=0
        else
            status=$?
            ok=0
            result="hostDemo exit status $status"
            [ ! -f report.json ] || result="$result: $(check report.json "$depth" "$expect" "${refs[@]}" || true)"
        fi
        keep_render "ok=$ok"
        if [ -n "$bug" ] && [ $expected_error = 1 ]; then
            if [ $ok = 1 ]; then
                result="$result (expected error \"$bug\" not raised)"
                ok=0
            elif { echo "$result"; cat run.log; } | grep -E -e "$bugmsg" > /dev/null; then
                printf 'ok    %-26s expected error: %s\n' "$name" "$bug"
                continue
            else
                result="$result (expected error \"$bug\", but not the expected message \"$bugmsg\")"
            fi
        elif [ -n "$bug" ]; then
            if [ $ok = 1 ]; then
                printf 'XPASS %-26s %s\n' "$name" "$result"
                echo "  known bug \"$bug\" fixed? Update the test list of $0."
                failed+=("$name (XPASS)")
                continue
            elif { echo "$result"; cat run.log; } | grep -E -e "$bugmsg" > /dev/null; then
                printf 'XFAIL %-26s %s\n' "$name" "$bug"
                xfailed+=("$name")
                continue
            fi
            result="$result (known bug \"$bug\", but not the expected message \"$bugmsg\")"
        fi
        if [ $ok = 1 ]; then
            printf 'ok    %-26s %s\n' "$name" "$result"
        else
            printf 'FAIL  %-26s %s\n' "$name" "$result"
            sed 's/^/  | /' run.log
            echo "  | hostDemo -p $id -c $ctx -d $depth $args"
            failed+=("$name")
        fi
    done
    {
        for x in ${failed[@]+"${failed[@]}"}; do echo "failed|$x"; done
        for x in ${xfailed[@]+"${xfailed[@]}"}; do echo "xfailed|$x"; done
        for x in ${skipped[@]+"${skipped[@]}"}; do echo "skipped|$x"; done
        echo "gl_skipped|$gl_skipped"
    } > results
}

# The test cases that RENDERTEST_ONLY selects (cases), the number of the render before the first one
# of each (firsts: the renders are numbered across the cases, as RENDERTEST_KEEP's NNNN), and whether
# it runs alone (alone: a tight time limit, maxsec= under 60 s, which other renders running at the same
# time could exceed; not in a debug build, which has no time limits; the 120 s limit of the Shadertoy
# presets is a guard against hangs, for renders of a few seconds)
cases=() firsts=() alone=() n=0
for t in "${tests[@]}"; do
    IFS='|' read -r label _ _ depths expect _ <<< "$t"
    if [ -n "$RENDERTEST_ONLY" ] && ! echo "$label" | grep -E -e "$RENDERTEST_ONLY" > /dev/null; then
        continue
    fi
    [ "$depths" != '*' ] || depths="byte short float"
    a=0
    if [ "$debug" != 1 ]; then
        for x in ${expect//+/ }; do
            case "$x" in maxsec=*) [ "${x#maxsec=}" -ge 60 ] 2> /dev/null || a=1 ;; esac
        done
    fi
    cases+=("$t") firsts+=("$n") alone+=("$a")
    # shellcheck disable=SC2086 # one word per depth
    set -- $depths
    n=$((n + $#))
done

# add_results FILE: add the results of a test case (the "results" file of render_case) to the totals
failed=() xfailed=() skipped=() gl_skipped=0
add_results() {
    local kind x
    while IFS='|' read -r kind x; do
        case "$kind" in
            failed) failed+=("$x") ;;
            xfailed) xfailed+=("$x") ;;
            skipped) skipped+=("$x") ;;
            gl_skipped) gl_skipped=$((gl_skipped + x)) ;;
        esac
    done < "$1"
}

ncases=${#cases[@]}
if [ "$njobs" = 1 ]; then
    # One at a time (the default): in this shell, in $work, as the cases always ran
    for ((i = 0; i < ncases; i++)); do
        render_case "${cases[$i]}" "${firsts[$i]}"
        add_results results
    done
else
    # -j N: N at a time, each in the background in its own directory ($work/case.I), with its output in
    # $work/case.I.out, and its exit status in $work/case.I.status, which a wrapper around the case
    # writes once the case has ended, whatever ended it (a set -e stop, a signal). The outputs are
    # printed in the order of the cases, each once it and every case before it are done; a case that
    # failed with an error stops the test there, as it would one at a time. Each case is a process
    # group of its own (set -m when it starts), so that the EXIT trap stops its renders too.
    started=0 printed=0 pids=()
    while [ $printed -lt "$ncases" ]; do
        # the cases that run now (started, without a status), and whether one of them runs alone
        active=0 alone_running=0
        for ((j = printed; j < started; j++)); do
            if [ ! -f "$work/case.$j.status" ]; then
                active=$((active + 1))
                [ "${alone[$j]}" = 0 ] || alone_running=1
            fi
        done
        # start the next cases, as long as there is a free slot (a case that runs alone takes them all)
        while [ $started -lt "$ncases" ] && [ $active -lt "$njobs" ] && [ $alone_running = 0 ]; do
            [ "${alone[$started]}" = 0 ] || [ $active = 0 ] || break
            d=$work/case.$started
            mkdir "$d"
            # the input files: hard links (cheap, also on NTFS), else copies
            ln "$work"/*.pfm "$d/" 2> /dev/null || cp "$work"/*.pfm "$d/"
            set -m
            {
                set +m
                # (the case in a subshell of its own, so that set -e still stops it on an error; the
                # status is written, then renamed: the status file is complete once it exists)
                ( cd "$d" && render_case "${cases[$started]}" "${firsts[$started]}" ) &
                wait $! && status=0 || status=$?
                echo "$status" > "$d.st"
                mv "$d.st" "$d.status"
            } > "$d.out" 2>&1 &
            pids[started]=$!
            set +m
            # shellcheck disable=SC2206 # process IDs: one word each
            running=(${pids[@]+"${pids[@]}"})
            active=$((active + 1))
            [ "${alone[$started]}" = 0 ] || alone_running=1
            started=$((started + 1))
        done
        # print the cases that are done, in order
        progress=0
        while [ $printed -lt $started ] && [ -f "$work/case.$printed.status" ]; do
            d=$work/case.$printed
            wait "${pids[$printed]}" 2> /dev/null || true
            read -r status < "$d.status"
            cat "$d.out"
            if [ "$status" != 0 ]; then
                echo "rendertest: stopped by an error (exit status $status) in the test case: ${cases[$printed]%%|*}"
                exit "$status"
            fi
            add_results "$d/results"
            rm -rf "$d" "$d.out" "$d.status"
            unset "pids[$printed]"
            # shellcheck disable=SC2206 # process IDs: one word each
            running=(${pids[@]+"${pids[@]}"})
            printed=$((printed + 1)) progress=1
        done
        # (bash 3.2, macOS's /bin/bash, has no wait -n: poll)
        [ $progress = 1 ] || sleep 0.1
    done
fi

if [ $n = 0 ]; then
    echo "no render matches RENDERTEST_ONLY=$RENDERTEST_ONLY"
    exit 1
fi
[ $gl_skipped = 0 ] || printf 'SKIP  %d OpenGL renders (--gpu=opengl): hostDemo does not render with OpenGL here\n' $gl_skipped
echo
echo "rendertest: $((n - ${#failed[@]} - ${#xfailed[@]} - ${#skipped[@]})) passed, ${#xfailed[@]} known bugs (XFAIL), ${#failed[@]} failed, ${#skipped[@]} skipped (no OpenGL, no generator context or no --transform-edges), $n renders in $(( $(date +%s) - start ))s"
if [ ${#failed[@]} -ne 0 ]; then
    printf 'failed: %s\n' "${failed[@]}"
    exit 1
fi
