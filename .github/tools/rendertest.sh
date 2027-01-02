#!/bin/bash
# Headless render test used by the CI: build hostDemo (the OFX test host of the
# openfx submodule) and render the cases of every plugin (rendertest.d) at the
# byte, short and float depths, checking their output values.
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
# list, rendertest.d/*.sh) matches the extended regular expression ERE, e.g. ^CImgConvolve.
# RENDERTEST_TIMEOUT=N: kill a hostDemo run after N seconds (default 300).
# OMP_NUM_THREADS=N (a positive integer): each render runs on N threads. hostDemo, which reports one
# CPU by default, gets --threads N (the CPU count of its multi-thread suite), so that the plug-ins'
# multi-threaded code runs: OFX::MultiThread::Processor, and the CImg filters (CImgFilter.h) and
# DenoiseSharpen, which give OpenMP the host's CPU count; the other OpenMP code keeps N from the
# environment. Any other value is left to OpenMP, and hostDemo reports one CPU.
# RENDERTEST_MERGE_ALL=1: render every Merge operator in each of the Merge operator cases (about 400 renders
# instead of 20, for .github/tools/crc-compare.sh, which sets it).
# RENDERTEST_GPU=require: fail if hostDemo can't render with OpenGL (by default, the renders with
# --gpu=opengl in their arguments are skipped then, see below).
# RENDERTEST_GPU=opencl, metal or cuda: also render each float render that passed (and has no --gpu=,
# --ofx14 or --ofx11 in its arguments: the GPU renders are OFX 1.5) with hostDemo --gpu=opencl,
# --gpu=metal or --gpu=cuda (openfx's OFX_HOSTSUPPORT_OPENCL, _METAL and _CUDA), and compare its output
# images with the CPU render's: each sample within a relative 1e-5 with an absolute floor of 1e-6 (or
# gputol=, below), with the same class (finite, NaN, +inf or -inf). The plug-ins that don't
# render with that API render on the CPU there, and must give the same images too; the summary counts
# the renders done on the GPU without a CPU retry. Fails if hostDemo has no device of that API, or if
# fewer renders than RENDERTEST_GPU_MIN (1 by default, and at least) were done on the GPU: a GPU path
# that declines every render falls back to the CPU, whose images compare equal. So RENDERTEST_ONLY must
# select a float render that the GPU does.
# RENDERTEST_KEEP=DIR (an empty or new DIR, else an error: the renders of an earlier run would
# stay mixed in): keep each render's hostDemo --report JSON (with the CRC32 of each output frame
# and view), the reports of its reference renders (full.json: the full render of a tile case;
# ref-CLIP.json: the copy of the CLIP input of a changed:CLIP case) and its status in
# DIR/NNNN_label_depth_/ (report.json, full.json, ref-CLIP.json, status), instead of deleting them;
# RENDERTEST_KEEP_IMAGES=1 also keeps its output images (out.*). The status is "label (depth)|"
# followed by ok=1 or ok=0 (whether the render passed its checks, before the known bugs and the
# expected errors are applied), ref=failed (a reference render failed: not rendered, no report) or
# skipped (no OpenGL, no CPU Shadertoy, no generator context, no --transform-edges, no Invert for a changed:CLIP
# copy, or no Templates bundle: not rendered, no report).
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
#   output images with NaN; with --nonfinite-inputs in the arguments, with the NaN
#   0x7fc0cdcd, so that a NaN copied from an input file is a value; then a NaN in the
#   output is checked only by the mean=, max= and range= expectations, which leave NaN
#   out: choose inputs where such a NaN shifts them, or expect nonan, which fails on any NaN of the
#   output at the first time), or the plugin crashed;
# - the --report JSON file shows a failed render, an output depth other than
#   the requested one, or an error or fatal message from the plugin;
# - the output at the first time does not have the expected mean value (mean=r,g,b,a,
#   normalized to [0,1], within 0.01 or within the tolerance given by tol=, plus rtol= times the
#   magnitude of the expected value if given (for mean= and max=), e.g. tol=1e-6+rtol=1e-6 for a
#   channel near FLT_MAX next to channels near 1; inf or -inf for an infinite mean, whose sign is
#   checked on the output image; nan, with --nonfinite-inputs, for a channel whose samples are all
#   NaN),
#   the effect is not an identity at all times though it should be (identity:
#   the isIdentity action), is an identity at some time though its render changes
#   the input (notidentity: a host would pass the input through), does not have
#   the expected components (comps=RGBA, RGB or Alpha), output premultiplication
#   (premult=Opaque, PreMultiplied or UnPreMultiplied: the clip preferences) or
#   output fielding (fielding=None, Lower or Upper: the clip preferences; hostDemo
#   lets a plug-in set it only with --setable-fielding), is constant though it
#   should not be (nonconst), or
#   is not the same region of the full render (tile: for a --window render),
#   renders the same image at different times (framesdiffer: --frames), or different
#   images (framessame: --frames), has a time
#   domain (the getTimeDomain action, general context) other than the expected one
#   (timedomain=min,max, or timedomain=default if the plugin lets the host use its default),
#   has values outside [lo, hi] at the first time (range=lo,hi, normalized like mean=),
#   does not have the expected output bounds at the first time (bounds=x1,y1,x2,y2: the rendered
#   pixels, the render window clipped to the RoD), or the expected output format
#   (format=x1,y1,x2,y2, in pixels: the clip preferences, a host extension),
#   takes more than N seconds (maxsec=N: the whole hostDemo run; not checked in a debug build,
#   which only has the RENDERTEST_TIMEOUT kill),
#   does not have the expected maximum value (max=r,g,b,a, as mean=), e.g. the peak
#   of a blurred impulse, which gives the blur size, has values outside [lo, hi]
#   (range=lo,hi), or
#   declares another kOfxImageEffectPropSupportsMultipleClipPARs than expected in its
#   context (multipar=true or false: hostDemo --describe, with the -m of the render),
#   does not return kOfxStatOK from the GetClipComponents action at every time, with exactly the listed
#   planes on each listed clip (planes=CLIP:PLANE,PLANE;CLIP:PLANE, with --multiplane; in any order; a
#   PLANE without a dot is short for uk.co.thefoundry.OfxImagePlanePLANE, e.g. Colour: the host reads
#   the planes only on kOfxStatOK), or another pass-through clip than CLIP (passthrough=CLIP, or
#   passthrough=none for none; also checks kOfxStatOK), or
#   does not list parameter NAME in its kOfxImageEffectPropClipPreferencesSlaveParam in its context
#   (clipprefs=NAME, --describe as multipar=), does not have the minimum v for parameter NAME in its
#   context (min=NAME:v, --describe as multipar=), does not have the display range lo..hi for
#   parameter NAME in its context (display=NAME:lo,hi, --describe as multipar=), or
#   is the same image as an input (changed:Clip: the CRC32 of the output
#   must differ from the one of the input Clip, copied at the same depth by
#   Invert with no channel to process; NoOp would be simpler, but its debug
#   builds fail when rendered, since it is always an identity). Without Invert in the plug-in path
#   (e.g. a prefix with one bundle), these renders are skipped.
# - with RENDERTEST_GPU, a GPU sample differs from the CPU's by more than N, and by more than 1e-5 times its
#   magnitude (gputol=N instead of 1e-6, for a known difference: say why in the test), except in at most N pixels of
#   each output file, whose finite samples may differ by up to 3e-3 (gputies=N, for motion blur: where the variance
#   asks for almost a whole number of samples, rounding decides whether the GPU takes the same number as the CPU, see
#   Transform.sh; the class, NaN or infinite, stays strict), or a render fails on the GPU and is done again on the CPU
#   (noretry: where the plug-in knows before the render that it needs the CPU), or the times whose renders were done
#   on the GPU, without a CPU retry, are not exactly those listed (gpuframes=T,T...);
# - the parameters after the run (the results of an analysis: -s button presses
#   a push button) do not have the expected value at t=0 (value:NAME=v,...),
#   number of keys (keys:NAME=N) or first and last key times
#   (keyrange:NAME=first,last). The value of a Choice parameter is its option
#   index, or its option label (value:NAME=Label: a value that has a character
#   other than 0-9 . , e E + -, taken whole, commas and spaces included, with %2B
#   for a "+" and %25 for a "%"; the index of that label in the options that the
#   plug-in describes in the context of the render, with its -m), so that a
#   reordered option list needs no edit. The labels are those of the descriptor:
#   a menu that an instance rebuilds (the multi-plane channel menus) and a
#   StrChoice parameter can't be checked by label.
# - the LUT file FILE that the run wrote (GenerateLUT, in the render's directory) is not a .csp or .cube
#   3D LUT of size N whose entry (r, g, b) / (N - 1), red varying fastest, holds GAIN v + OFFSET in each
#   channel v, within 1e-6 (lut=FILE:N:GAIN,OFFSET; ":" and "," as written).
# A render with --gpu=cpu in its arguments is a CPU render of Shadertoy: it needs the OSMesa Shadertoy
# (-DUSE_OSMESA=ON), and is skipped with the usual one, which only renders with OpenGL.
# The output images are not compared to reference images.
# Known plugin bugs are expected failures (XFAIL), with the message that their
# failure must show; a crash of an XFAIL render (e.g. a segmentation fault)
# is expected, and its message is in the log of that render only.
set -eo pipefail
# the directory of this script (rendertest.d, lib.sh), before the cd to the work
# directory
tools=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
. "$tools/lib.sh"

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
# Windows: a native list (C:\...;D:\...), for the native hostDemo (cygpath refuses an empty one: a prefix
# with only Shadertoy)
[ $windows = 0 ] || [ -z "$OFX_PLUGIN_PATH" ] || OFX_PLUGIN_PATH=$(cygpath -w -p "$OFX_PLUGIN_PATH")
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
# inpregion.pfm, inpregion15.pfm and their alphas: 64x48 masks, 1 (inpregion) or 1.5 (inpregion15) on the square
# 24 <= x < 40, 16 <= y < 32, else 0 (an Inpaint region whose value is beyond 1, #557)
for _v, _n in ((1., "inpregion"), (1.5, "inpregion15")):
    for _nc, _ext in ((3, ".pfm"), (1, ".alpha.pfm")):
        pfm(_n + _ext, 64, 48, lambda x, y, c, v=_v: v if 24 <= x < 40 and 16 <= y < 32 else 0., nc=_nc)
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
# skhstep.pfm, skvstep.pfm: 64x48 PF, a warm foreground (0.8, 0.6, 0.3) on the columns x < 32
# (skhstep) or the rows y < 24 (skvstep), else a blue screen (0.2, 0.3, 0.9): a binary ScreenKeyer
# matte with an edge along y or x
pfm("skhstep.pfm", 64, 48, lambda x, y, c: (.8, .6, .3)[c] if x < 32 else (.2, .3, .9)[c])
pfm("skvstep.pfm", 64, 48, lambda x, y, c: (.8, .6, .3)[c] if y < 24 else (.2, .3, .9)[c])
# white16x8.pfm: a 16x8 PF of 1 (a constant ZDefocus Image filter)
pfm("white16x8.pfm", 16, 8, lambda x, y, c: 1.)
# cms3.pfm: the 42x35 CMSTestPattern of cube size 3 (7x7 patches, 6 per row, (r, g, b) / 2 for entry
# r + 3 g + 9 b, black after the 27th), graded to 0.5 v + 0.1 (for GenerateLUT)
def _cms3(x, y, c):
    i = (y // 7) * 6 + x // 7
    return 0. if i >= 27 else 0.5 * (i // 3 ** c % 3) / 2. + 0.1
pfm("cms3.pfm", 42, 35, _cms3)
# infgrad.pfm: a 64x48 PF, R = x / 63 except +inf at pixel (32,24), G = 0.5, B = 0.75 (a channel that is not
# constant, with an infinite pixel: ColorTransfer)
pfm("infgrad.pfm", 64, 48, lambda x, y, c: (float("inf") if (x, y) == (32, 24) else x / 63., 0.5, 0.75)[c])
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
# hdredge64.pfm: a 64x48 PF of 4.0 at x < 20 and 0.07 elsewhere (with depthsplit64.pfm: a dark in-focus
# region next to a bright blurred background); hdredgehot64.pfm, hdredgehot64.alpha.pfm: the same, opaque,
# with the colour FLT_MAX at (20,24) at alpha 2, which premultiplies to +inf, on the edge of the region
pfm("hdredge64.pfm", 64, 48, lambda x, y, c: 4. if x < 20 else .07)
pfm("hdredgehot64.pfm", 64, 48, lambda x, y, c: fmax if (x, y) == (20, 24) else (4. if x < 20 else .07))
pfm("hdredgehot64.alpha.pfm", 64, 48, lambda x, y, c: 2. if (x, y) == (20, 24) else 1., nc=1)
# hotimp64.pfm, hotimp64.alpha.pfm: a 64x48 PF of transparent black, with an impulse of 1e6 at
# (32,24) at alpha 1 and the colours FLT_MAX at (10,24) at alpha 2, which premultiply to +inf
# (DefocusCImg's Full Precision: beyond both kernels the image is exactly 0, where an FFT's
# round-off on the bright impulse would leave values far above 1e-6, negative ones included)
pfm("hotimp64.pfm", 64, 48, lambda x, y, c: {(10, 24): fmax, (32, 24): 1e6}.get((x, y), 0.))
pfm("hotimp64.alpha.pfm", 64, 48, lambda x, y, c: {(10, 24): 2., (32, 24): 1.}.get((x, y), 0.), nc=1)
# big64.pfm: a 64x48 PF of 0.5, with FLT_MAX at (10,24) and (12,24), opaque (two pixels whose sum
# overflows); ends17.pfm: a 17x1 PF kernel of 0 except 1 at both ends (taps at dx = -8 and +8)
pfm("big64.pfm", 64, 48, lambda x, y, c: fmax if (x, y) in ((10, 24), (12, 24)) else 0.5)
pfm("ends17.pfm", 17, 1, lambda x, y, c: 1. if x in (0, 16) else 0.)
# impulse3.pfm: impulse.pfm times 3 (a difference above 1 for Sharpen and Soften, #313)
pfm("impulse3.pfm", 64, 48, lambda x, y, c: 3. if (x, y) == (32, 24) else 0.)
pfm("delta.pfm", 1, 1, lambda x, y, c: 1.)
# MatchGrade: mgsrc.pfm, a 64x48 PF of pseudo-random colours in [0.05, 0.95); mggain.pfm, its grade by the
# gain (1.5, 1, 0.7) (Match Graded Source: the table is the gain, exactly); mgpow.pfm, its grade
# 1.1 x^1.2 (a CDL of slope 1.1, offset 0, power 1.2 in each channel); mgother.pfm, other colours
# (0.9 u^1.5 + 0.02, Match Different Clip's Target); mghalf.pfm, alpha 1 on the columns x < 32, else 0;
# mgtex.pfm, a 128x96 PF texture without a repeated pattern (Gaussian blobs on two slow waves), and
# mgshift.pfm, mgtex moved by (3, 2) (Target pixel (x, y) shows the Source at (x - 3, y - 2)), for Align
def mgs(x, y, c):
    return 0.05 + 0.9 * (((x * 7919 + y * 104729 + c * 4099) * 2654435761) % 1000003) / 1000003.
pfm("mgsrc.pfm", 64, 48, mgs)
pfm("mggain.pfm", 64, 48, lambda x, y, c: mgs(x, y, c) * (1.5, 1., .7)[c])
pfm("mgpow.pfm", 64, 48, lambda x, y, c: 1.1 * mgs(x, y, c) ** 1.2)
pfm("mgother.pfm", 64, 48, lambda x, y, c: 0.9 * mgs(x + 101, y + 57, c) ** 1.5 + 0.02)
pfm("mghalf.pfm", 64, 48, lambda x, y, c: 1. if x < 32 else 0., nc=1)
import math
_blobs = [((37 * i) % 128, (53 * i + 11) % 96, 3 + (i * 7) % 9, 0.1 + 0.05 * (i % 5)) for i in range(40)]
def mgtex(x, y, c):
    v = 0.4 + 0.1 * math.sin(0.11 * x + 0.07 * y + c) + 0.08 * math.sin(0.05 * x - 0.13 * y + 2 * c)
    for bx, by, r, a in _blobs:
        v += a * math.exp(-((x - bx) ** 2 + (y - by) ** 2) / (2. * r * r)) * (1. + 0.3 * c)
    return v
pfm("mgtex.pfm", 128, 96, mgtex)
pfm("mgshift.pfm", 128, 96, lambda x, y, c: mgtex(x - 3, y - 2, c))
# prnan.pfm, prnan1.pfm: 64x48 PF, R = NaN on the columns x < 32 and 0 (prnan) or 1 (prnan1) elsewhere, G = 0.5,
# B = 0.75 (Premult by R with Clamp Alpha: a NaN premult channel keeps the colour; read with --nonfinite-inputs)
pfm("prnan.pfm", 64, 48, lambda x, y, c: (float("nan") if x < 32 else 0., 0.5, 0.75)[c])
pfm("prnan1.pfm", 64, 48, lambda x, y, c: (float("nan") if x < 32 else 1., 0.5, 0.75)[c])
# unnan.pfm, unnaninv.pfm: 64x48 PF, R = NaN on the columns x < 16, +inf (unnan) or -inf (unnaninv) on 16 <= x < 32,
# and 0.5 elsewhere; G = 0.5 on x < 32, 0.25 elsewhere; B = 0.75 (Unpremult by R: a NaN or infinite premult channel
# keeps the colour; read with --nonfinite-inputs)
pfm("unnan.pfm", 64, 48, lambda x, y, c: (float("nan") if x < 16 else float("inf") if x < 32 else 0.5,
                                          0.5 if x < 32 else 0.25, 0.75)[c])
pfm("unnaninv.pfm", 64, 48, lambda x, y, c: (float("nan") if x < 16 else -float("inf") if x < 32 else 0.5,
                                             0.5 if x < 32 else 0.25, 0.75)[c])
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
# infmid.pfm and infmid.alpha.pfm: a 64x48 PF of 0.5 at alpha 1, except pixel (32,24), whose premultiplied colour
# 3e38 at alpha 1e-3 unpremultiplies to +inf, away from the image edges (the reduced blurs of #690)
pfm("infmid.pfm", 64, 48, lambda x, y, c: 3e38 if (x, y) == (32, 24) else 0.5)
pfm("infmid.alpha.pfm", 64, 48, lambda x, y, c: 1e-3 if (x, y) == (32, 24) else 1., 1)
# infopp.pfm: infsrc.pfm, except that pixel (0,0) is (-3e38, 3e38, 2.5e-4), which unpremultiplies to (-inf, inf, 0.25)
# with infsrc.alpha.pfm: opposite infinities in one pixel
# nfblur.pfm: a 64x48 PF of 0.5, except R = NaN at pixel (16,8), and G = +inf at (36,40) and -inf at (42,40), within
# one blur's support (read with --nonfinite-inputs): the NaN, +inf, -inf and opposite-infinity sums of BlurCImg
pfm("nfblur.pfm", 64, 48, lambda x, y, c: float("nan") if (x, y, c) == (16, 8, 0) else float("inf") if (x, y, c) == (36, 40, 1)
    else -float("inf") if (x, y, c) == (42, 40, 1) else 0.5)
# erodenan.pfm: a 64x48 PF, R = 1 - x/64 (decreasing), G = x/64 (increasing), B = 0.75, except G = NaN at (10,20), and
# B = +inf at (25,10) and -inf at (50,10) (read with --nonfinite-inputs): the NaN rule of ErodeCImg and DilateCImg,
# whatever the tile, and their infinities (#862)
pfm("erodenan.pfm", 64, 48, lambda x, y, c: float("nan") if (x, y, c) == (10, 20, 1) else float("inf") if (x, y, c) == (25, 10, 2)
    else -float("inf") if (x, y, c) == (50, 10, 2) else (1. - x / 64., x / 64., 0.75)[c])
# oppbig.pfm: a 64x48 PF whose R is 3e38 in the column x = 32 and -3e38 elsewhere, G the opposite, B 0.5: a blurred value
# of the column is about -2.5e38 in R, so that the difference of Laplacian and Sharpen overflows the float range there
pfm("oppbig.pfm", 64, 48, lambda x, y, c: ((3e38 if x == 32 else -3e38), (-3e38 if x == 32 else 3e38), 0.5)[c])
pfm("infopp.pfm", 64, 48, lambda x, y, c: (-3e38, 3e38, 2.5e-4)[c] if (x, y) == (0, 0) else 0.25 if x < 32 else 0.75)
# infgrey.pfm: infsrc.pfm, except that pixel (0,0) is (3e38, 3e38, 3e38), which unpremultiplies to an infinite grey
# with infsrc.alpha.pfm
pfm("infgrey.pfm", 64, 48, lambda x, y, c: 3e38 if (x, y) == (0, 0) else 0.25 if x < 32 else 0.75)
# infneg.pfm: infsrc.pfm, except that pixel (0,0) is (5e-4, -3e38, 2.5e-4), which unpremultiplies to (0.5, -inf, 0.25)
# with infsrc.alpha.pfm: an infinite saturation
pfm("infneg.pfm", 64, 48, lambda x, y, c: (5e-4, -3e38, 2.5e-4)[c] if (x, y) == (0, 0) else 0.25 if x < 32 else 0.75)
# infmir.pfm: infsrc.pfm, except that pixel (0,0) is (3e38, -3e38, 2.5e-4), which unpremultiplies to (inf, -inf, 0.25)
# with infsrc.alpha.pfm: infopp.pfm's opposite infinities, mirrored
pfm("infmir.pfm", 64, 48, lambda x, y, c: (3e38, -3e38, 2.5e-4)[c] if (x, y) == (0, 0) else 0.25 if x < 32 else 0.75)
# infcan.pfm: infsrc.pfm, except that pixel (0,0) is (5e-4, -3e38, 3e38), which unpremultiplies to (0.5, -inf, inf)
# with infsrc.alpha.pfm: opposite infinities whose weights in a sum of the channels nearly cancel (ChromaBlurCImg)
pfm("infcan.pfm", 64, 48, lambda x, y, c: (5e-4, -3e38, 3e38)[c] if (x, y) == (0, 0) else 0.25 if x < 32 else 0.75)
# scinf.pfm: a 64x48 PF, (inf, -inf, 0.25) on the columns x < 32 and (0.25, 0.5, 0.75) elsewhere (read with
# --nonfinite-inputs)
pfm("scinf.pfm", 64, 48, lambda x, y, c: (float("inf"), -float("inf"), 0.25)[c] if x < 32 else (0.25, 0.5, 0.75)[c])
# pe.pfm and the pe*.alpha.pfm: the edges of the reference (un)premult rule (SupportExt #414), a 64x48 PF of the
# colour (0.2, 0.4, 0.6) and its alphas: pefin.alpha.pfm, the finite edges by columns of 8 (-0.5, 0, 1e-8, 0.25, 0.5,
# 1, 1.5, 2); penan.alpha.pfm, peinf.alpha.pfm and peninf.alpha.pfm, NaN, +inf or -inf on the columns x < 32 and 1
# elsewhere (read with --nonfinite-inputs)
pfm("pe.pfm", 64, 48, lambda x, y, c: (0.2, 0.4, 0.6)[c])
# cmmask.pfm and cmmask.alpha.pfm: a 96x80 mask, read 16 pixels left of and below pe.pfm (pe.pfm@100,100 and
# cmmask.pfm+cmmask.alpha.pfm@84,84) so that it covers the margins that Expand RoD adds around it: 0 on the block
# x < 32, y < 24 (in the pixels of pe.pfm), 1 elsewhere (the masked-out margins of the CImg filters, CImgFilter.h)
for _nc, _ext in ((3, ".pfm"), (1, ".alpha.pfm")):
    pfm("cmmask" + _ext, 96, 80, lambda x, y, c: 0. if x < 48 and y < 40 else 1., nc=_nc)
pfm("pefin.alpha.pfm", 64, 48, lambda x, y, c: (-0.5, 0., 1e-8, 0.25, 0.5, 1., 1.5, 2.)[x // 8], nc=1)
for _v, _n in ((float("nan"), "penan"), (float("inf"), "peinf"), (-float("inf"), "peninf")):
    pfm(_n + ".alpha.pfm", 64, 48, lambda x, y, c, v=_v: v if x < 32 else 1., nc=1)
# infblur.pfm: a 720x576 PF of 0.5, except R = +inf at pixel (600,400) (read with --nonfinite-inputs): IDistort's
# strided blur takes the table's counts, not the corner grid, on an image with a non-finite pixel
pfm("infblur.pfm", 720, 576, lambda x, y, c: float("inf") if (x, y, c) == (600, 400, 0) else 0.5)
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
# mergewa.pfm, mergewb.pfm (and their alphas), mergewm.alpha.pfm: 200x24 versions of the above (rows of more than
# one block of SupportExt's row merge, 64 pixels), where some values at x >= 100 are huge (+-3e38, which overflow
# in a sum, or 1e19 to 1e30, beyond the plain formulas' range of 1e18), for the exact path of the Merge operators
_huge = (3e38, -3e38, 1e20, -1e30, 2e18)
pfm("mergewa.pfm", 200, 24, lambda x, y, c: _huge[(x + y + c) % 5] if x >= 100 and (x * 7 + y * 13 + c * 5) % 89 == 0
    else -1. + 4. * ((x * 7919 + y * 104729 + c * 4099) % 101) / 100.)
pfm("mergewa.alpha.pfm", 200, 24, lambda x, y, c: (3e38, -1e20, 1e19)[(x + y) % 3] if x >= 100 and (x * 3 + y * 5) % 71 == 0
    else -0.5 + 2. * ((x * 3571 + y * 7) % 41) / 40., 1)
pfm("mergewb.pfm", 200, 24, lambda x, y, c: _huge[(x + 2 * y + c) % 5] if x >= 100 and (x * 11 + y * 3 + c * 7) % 83 == 0
    else -1. + 4. * ((x * 104729 + y * 7919 + c * 6007) % 103) / 102.)
pfm("mergewb.alpha.pfm", 200, 24, lambda x, y, c: (-3e38, 1e20, 1e30)[(x + y) % 3] if x >= 100 and (x * 5 + y * 3) % 67 == 0
    else -0.5 + 2. * ((x * 13 + y * 3571) % 43) / 42., 1)
pfm("mergewm.alpha.pfm", 200, 24, lambda x, y, c: ((x * 31 + y * 17) % 37) / 36., 1)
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
# grainclean.pfm, grainsample.pfm: 128x128 PF for Grain's Analyze Sample, a horizontal ramp from 0.15 to 0.6, and
# that ramp plus grain: in each channel, uniform pseudo-random values (random.Random, the same on every platform)
# summed over 3x3 pixels and scaled to a variance of 1, times 0.1 L + 0.02 at the ramp's level L
def _grain_inputs():
    import random
    w = 128
    rng = random.Random(706)
    n = [[rng.random() - 0.5 for _ in range((w + 2) * (w + 2))] for _ in range(3)]
    def ramp(x, y, c):
        return 0.15 + 0.45 * x / (w - 1.)
    def grain(x, y, c):
        # 9 values of variance 1/12
        return sum(n[c][(y + j) * (w + 2) + x + i] for j in range(3) for i in range(3)) / 0.75 ** 0.5
    pfm("grainclean.pfm", w, w, ramp)
    pfm("grainsample.pfm", w, w, lambda x, y, c: ramp(x, y, c) + (0.1 * ramp(x, y, c) + 0.02) * grain(x, y, c))
_grain_inputs()
# dstile.pfm: a 400x200 PF black picture with two 4x4 white squares, at x 186 (inside the tile of the
# DenoiseSharpen tile case below, near its right edge) and x 300 (101 pixels to the right of the tile:
# the coefficients of the coarsest level near the tile edge depend on it with the B3 spline and an
# Adaptive Radius of 1), at y 96. Black elsewhere, so that the summed-area table of the squares of
# the coefficients is exact on the left of the tile, and the tile can match the full render bit for bit.
pfm("dstile.pfm", 400, 200, lambda x, y, c: 1. if 96 <= y < 100 and (186 <= x < 190 or 300 <= x < 304) else 0.)
# dstilenoise.pfm: a 720x576 PF noisy picture (dsnoise's ramp and noise, without its square), the size
# of the project, so that the full render covers it, for the DenoiseSharpen tile case with the default
# Adaptive Radius, far from the corner of the source window: a float summed-area table of the squares
# of the coefficients lost the low bits of its window sums there, and the tile differed from the full
# render (issue #636)
pfm("dstilenoise.pfm", 720, 576,
    lambda x, y, c: 0.2 + 0.4 * x / 719. + 0.08 * (((x * 7919 + y * 104729 + c * 4099) % 1009) / 1009. - 0.5))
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
# dirblurho.pfm: a 128x96 PF, pseudo-random colours whose red is 0 on every other 4x4 square (a holdout
# for DirBlur)
pfm("dirblurho.pfm", 128, 96,
    lambda x, y, c: 0. if c == 0 and (x // 4 + y // 4) % 2 else ((x * 7919 + y * 104729 + c * 4099) % 1009) / 1009.)
# dirblura.pfm, dirblura.alpha.pfm: 64x48 PF, a grey of 0.5 and an alpha ramp in x, (x + 0.5) / 64 (for
# DirBlur's channels that are not blurred)
pfm("dirblura.pfm", 64, 48, lambda x, y, c: 0.5)
pfm("dirblura.alpha.pfm", 64, 48, lambda x, y, c: (x + 0.5) / 64., 1)
# dirblurhw.pfm: 48x48 PF, red 1 for 5 <= x < 25 (held by a Holdout on R), green 0.5 for x >= 25, blue 0 (for
# DirBlur's Holdout walk along a horizontal ray)
pfm("dirblurhw.pfm", 48, 48, lambda x, y, c: (1. if 5 <= x < 25 else 0., 0.5 if x >= 25 else 0., 0.)[c])
# dirblurq.pfm: 64x48 PF, red a one-pixel checker, green (x + 0.5) / 64, blue (y + 0.5) / 48 (for DirBlur's Quality)
pfm("dirblurq.pfm", 64, 48, lambda x, y, c: (float((x + y) % 2), (x + 0.5) / 64., (y + 0.5) / 48.)[c])
# chromastep.pfm: 64x48 PF, a red (0.8, 0.2, 0.2) on the columns x < 32, else a blue (0.2, 0.2, 0.8) (for
# ChromaBlurCImg: the chromaticity of each colour is blurred across the edge, its luminance kept)
pfm("chromastep.pfm", 64, 48, lambda x, y, c: (.8, .2, .2)[c] if x < 32 else (.2, .2, .8)[c])
EOF2

# check REPORT DEPTH EXPECT [CLIP=CRC32...]: check the --report JSON file of a
# hostDemo run (format: openfx/HostSupport/examples/python/README.md). EXPECT
# is one or more expectations separated by "+"; changed:Clip needs the CRC32
# of the input Clip. Prints a short description of the output at t=0, then the
# reasons of the failure, if any (exit status 1).
check() {
    python3 -I - "$@" << 'EOF'
import array, json, re, sys, urllib.parse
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
    # the channels whose expected max or mean (kind) is +-inf or nan and whose report value is null: errors if its
    # output pixels don't give that infinity (max: the largest value; mean: an infinity of that sign, and none of
    # the other), or for nan, if any of its samples is not NaN
    inf = float("inf")
    chans = None
    errs = []
    for c, w in enumerate(want):
        if abs(w) != inf and w == w:
            continue
        if chans is None:
            chans = outchannels(o)
        if c >= len(chans):
            errs.append("channel %d: no output values to check the sign of its %s" % (c, kind))
            continue
        vals = chans[c]
        if w != w:
            ok = all(v != v for v in vals)
            got = "%d of %d samples NaN" % (sum(1 for v in vals if v != v), len(vals))
        elif kind == "max":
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
    # with --nonfinite-inputs, the report counts every NaN, those copied from an input too: hostDemo's exit
    # status alone tells the unwritten pixels (the NaN 0x7fc0cdcd)
    if o["nan"] and refs.get("nonfinite") != "1":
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
    # the tolerance of mean= and max=: tol (0.01 by default: byte and short inputs and outputs
    # are quantized), plus rtol times the magnitude of the expected value
    tol = 0.01
    rtol = 0.
    for expect in expects.split("+"):
        if expect.startswith("tol="):
            tol = float(expect[4:])
        elif expect.startswith("rtol="):
            rtol = float(expect[5:])
    far = lambda v, w: abs(v - w) > tol + rtol * abs(w)
    tols = "tolerance %g%s" % (tol, " + %g |expected|" % rtol if rtol else "")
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
        elif expect == "nonan":
            if out0["nan"]:
                errors.append("t=0: %d NaN pixels, expected none" % out0["nan"])
        elif expect == "nonconst":
            if out0["min"] == out0["max"]:
                errors.append("t=0: constant output, expected an image")
        elif expect.startswith("tol=") or expect.startswith("rtol=") or expect.startswith("gputol=") or expect.startswith("gputies=") or expect.startswith("gpuframes=") or expect == "noretry":
            pass
        elif expect.startswith("max="):
            want = [float(v) for v in expect[4:].split(",")]
            got = [None if v is None else v / scale for v in out0["max"]]
            # inf, -inf: an infinite maximum, which the report writes as null (a NaN pixel fails the render, except
            # with --nonfinite-inputs, where the maximum leaves it out), and
            # whose sign is checked on the output image
            inf = float("inf")
            if len(want) != len(got) or any((a is None) != (abs(b) == inf) or (a is not None and far(a, b))
                                            for a, b in zip(got, want)):
                errors.append("t=0: max %s, expected %s (%s)" % (",".join("%.7g" % v if v is not None else "null" for v in got), expect[4:], tols))
            else:
                # the sign of an infinite maximum, from the output image
                errors += ["t=0: " + e for e in infsigns(out0, want, "max")]
            desc += " max=%s" % ",".join("null" if v is None else "%.3g" % v for v in got)
        elif expect.startswith("mean="):
            want = [float(v) for v in expect[5:].split(",")]
            # inf, -inf: an infinite mean, which the report writes as null (a NaN pixel fails the render, except
            # with --nonfinite-inputs, where the mean leaves it out), and
            # whose sign is checked on the output image
            # nan: a channel with no finite value (null), whose samples are all NaN (with --nonfinite-inputs)
            inf = float("inf")
            odd = [c for c, (v, w) in enumerate(zip(mean, want)) if (v is None) != (abs(w) == inf or w != w)]
            if odd:
                errors.append("t=0: mean %s, expected %s (null: no finite value, or an infinite mean; channel(s) %s)"
                              % (",".join(fmt("%.7g", v) for v in mean), expect[5:], ",".join(str(c) for c in odd)))
            elif len(want) != len(mean) or any(v is not None and far(v, w) for v, w in zip(mean, want)):
                errors.append("t=0: mean %s, expected %s (%s)" % (",".join(fmt("%.7g", v) for v in mean), expect[5:], tols))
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
                    "UnPreMultiplied": "OfxImageAlphaUnPremultiplied"}.get(expect[8:])
            got = (r.get("clipPreferences") or {}).get("outputPremultiplication")
            if want is None:
                errors.append("%s: unknown value (Opaque, PreMultiplied or UnPreMultiplied)" % expect)
            elif got != want:
                errors.append("output premultiplication %s, expected %s" % (got, want))
        elif expect.startswith("fielding="):
            # the kOfxImageClipPropFieldOrder values (ofxImageEffect.h)
            want = {"None": "OfxFieldNone", "Lower": "OfxFieldLower", "Upper": "OfxFieldUpper"}.get(expect[9:])
            got = (r.get("clipPreferences") or {}).get("outputFielding")
            if want is None:
                errors.append("%s: unknown value (None, Lower or Upper)" % expect)
            elif got != want:
                errors.append("output fielding %s, expected %s" % (got, want))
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
        elif expect.startswith("format="):
            # the format (pixels) that the clip preferences give the output (kOfxImageClipPropFormat, an extension)
            want = [int(v) for v in expect[7:].split(",")]
            clips = (r.get("clipPreferences") or {}).get("clips") or {}
            got = (clips.get("Output") or {}).get("format")
            if got != want:
                errors.append("output format %s, expected %s" % (got, want))
            desc += " format=%s" % (",".join(str(v) for v in got) if got else "none")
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
        elif expect == "framessame":
            crcs = [(k.get("output") or {}).get("crc32") for k in renders]
            if len(set(crcs)) != 1:
                errors.append("different images at different times: %s" % crcs)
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
            # a tile outside the full render (e.g. an input larger than the project) would be compared
            # with the wrong pixels of the full render
            inside = fb[0] <= tb[0] and fb[1] <= tb[1] and tb[2] <= fb[2] and tb[3] <= fb[3]
            if not inside:
                errors.append("the tile %s is not inside the full render %s" % (tb, fb))
            for tfile, ffile in zip(out0["files"] if inside else [], full["files"]):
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
                if not want:
                    errors.append("%s: empty expected value" % pname)
                    continue
                if re.fullmatch(r"[-+0-9.eE,]+", want):
                    # numbers (the same character set as the describe test in render_case)
                    try:
                        want = [float(v) for v in want.split(",")]
                    except ValueError:
                        errors.append("%s: %r is not a list of numbers" % (pname, want))
                        continue
                else:
                    # an option label (a Choice parameter): its index in the options of the describe
                    label = urllib.parse.unquote(want)
                    options = None
                    if refs.get("choices"):
                        with open(refs["choices"]) as f:
                            options = json.load(f).get(pname)
                    if options is None:
                        errors.append("%s: no option labels (not a Choice parameter, or the describe action failed)"
                                      " for the value %r" % (pname, label))
                        continue
                    if label not in options:
                        errors.append("%s: %r is not one of its options %s" % (pname, label, options))
                        continue
                    want = [float(options.index(label))]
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
        elif expect.startswith(("planes=", "passthrough=")):
            # the GetClipComponents action (--multiplane) at every time: kOfxStatOK (HostSupport reads its out
            # arguments only then), and the listed planes on each listed clip (planes=), or the pass-through
            # clip (passthrough=, none for none)
            kind, rest = expect.split("=", 1)
            want = {}
            bad = None
            if kind == "planes":
                for item in rest.split(";"):
                    if not item:
                        continue
                    clip, sep, planes = item.partition(":")
                    if not sep or not clip:
                        bad = "%s: %r is not CLIP:PLANE,PLANE" % (expect, item)
                        break
                    want[clip] = sorted(p if "." in p else "uk.co.thefoundry.OfxImagePlane" + p
                                        for p in planes.split(",") if p)
                if not bad and not want:
                    bad = "%s: no CLIP:PLANE,PLANE" % expect
            elif not rest:
                bad = "%s: no clip (CLIP, or none)" % expect
            if bad:
                errors.append(bad)
                continue
            passthrough = None if rest == "none" else rest
            for k in renders:
                cc = k.get("clipComponents") or {}
                if cc.get("status") != "kOfxStatOK":
                    e = "t=%s: GetClipComponents returned %s, expected kOfxStatOK" % (k.get("time"), cc.get("status"))
                    if e not in errors:  # (once for planes= and passthrough=)
                        errors.append(e)
                    continue
                if kind == "passthrough":
                    if cc.get("passThroughClip") != passthrough:
                        errors.append("t=%s: pass-through clip %s, expected %s" % (k.get("time"), cc.get("passThroughClip"), rest))
                    continue
                for clip, planes in want.items():
                    got = sorted((cc.get("clips") or {}).get(clip) or [])
                    if got != planes:
                        errors.append("t=%s: planes of %s %s, expected %s" % (k.get("time"), clip, got, planes))
            desc += " %s=%s" % (kind, rest)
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
        elif expect.startswith("lut="):
            name, size, coefs = expect[4:].split(":")
            size = int(size)
            gain, offset = (float(v) for v in coefs.split(","))
            try:
                with open(name) as f:
                    lines = [line.split() for line in f.read().split("\n")]
            except (OSError, UnicodeDecodeError) as e:
                lines = None
                errors.append("%s: %s" % (name, e))
            if lines is not None:
                if name.endswith(".csp"):
                    # CSPLUTV100, 3D, then three 2-point pre-LUTs (3 lines each), then "N N N"
                    head = [line for line in lines if line]
                    ok = (len(head) >= 12 and head[:2] == [["CSPLUTV100"], ["3D"]]
                          and head[11] == [str(size)] * 3)
                    data = head[12:]
                else:
                    ok = ["LUT_3D_SIZE", str(size)] in lines
                    data = [line for line in lines if len(line) == 3 and not line[0].startswith("DOMAIN_")]
                if not ok:
                    errors.append("%s: not the header of a 3D LUT of size %d" % (name, size))
                elif len(data) != size ** 3:
                    errors.append("%s: %d entries, expected %d" % (name, len(data), size ** 3))
                else:
                    for i, line in enumerate(data):
                        want = [gain * (i // size ** c % size) / (size - 1.) + offset for c in range(3)]
                        try:
                            wrong = len(line) != 3 or any(not abs(float(v) - w) <= 1e-6 for v, w in zip(line, want))
                        except ValueError:
                            wrong = True  # not a number
                        if wrong:
                            errors.append("%s: entry %d is %s, expected %s" % (name, i, " ".join(line), want))
                            break
            desc += " lut=%s" % name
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
    ''|require|opencl|metal|cuda) ;;
    *) echo "rendertest: RENDERTEST_GPU=$RENDERTEST_GPU: the values are require, opencl, metal and cuda"; exit 1 ;;
esac
case "${RENDERTEST_GPU_MIN:-0}" in
    ''|*[!0-9]*) echo "rendertest: RENDERTEST_GPU_MIN=$RENDERTEST_GPU_MIN: a count of renders"; exit 1 ;;
esac
# (with a GPU API, no render on the GPU is always a failure)
gpu_min=${RENDERTEST_GPU_MIN:-1}
[ "$gpu_min" -ge 1 ] || gpu_min=1
# the API of the GPU-vs-CPU comparisons (RENDERTEST_GPU=opencl, metal or cuda), and its key in the --report renders
gpu_api='' gpu_key=''
case "${RENDERTEST_GPU:-}" in
    opencl) gpu_api=opencl gpu_key=openCL ;;
    metal) gpu_api=metal gpu_key=metal ;;
    cuda) gpu_api=cuda gpu_key=cuda ;;
esac
hostdemo() {
    local log=$1 status=0
    shift
    ( [ $windows = 0 ] || export MSYS2_ARG_CONV_EXCL='*'
      run_with_timeout "$RENDERTEST_TIMEOUT" "$HOSTDEMO" --no-std-paths --no-cache --quiet ${threads_args[@]+"${threads_args[@]}"} "$@" ) \
        > "$log" 2>&1 || status=$?
    [ "$status" != 142 ] || echo "timeout: killed after ${RENDERTEST_TIMEOUT}s" >> "$log"
    return "$status"
}

# Does hostDemo have the generator context (-c generator, openfx#484)? Its usage says so. Without
# it, the renders in the generator context are skipped. (The hostDemo of the openfx submodule has it,
# and --transform-edges below: these two probes are for an older hostDemo given as $HOSTDEMO.)
gen_ok=0
# (to a file, not to a pipe: a hostDemo that survives its kill would keep a pipe open, see lib.sh's
# run_with_watchdog)
( run_with_timeout "$RENDERTEST_TIMEOUT" "$HOSTDEMO" -h ) > usage.log 2>&1 || true
if grep -q 'filter|general|generator' usage.log; then
    gen_ok=1
else
    echo "note: hostDemo has no -c generator: the renders in the generator context are skipped"
fi

# OMP_NUM_THREADS=N: hostDemo --threads N (openfx#602; an older hostDemo given as $HOSTDEMO, without
# it, reports one CPU)
threads_args=()
if [[ "${OMP_NUM_THREADS:-}" =~ ^[1-9][0-9]{0,8}$ ]]; then
    if grep -q -- '--threads' usage.log; then
        threads_args=(--threads "$OMP_NUM_THREADS")
    else
        echo "note: hostDemo has no --threads: it reports one CPU, whatever OMP_NUM_THREADS"
    fi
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

# RENDERTEST_GPU=opencl, metal or cuda: hostDemo --gpu-devices lists a device of the API under its heading (a line that
# starts with its number; without a device, "  (none)" and a warning)
if [ -n "$gpu_api" ]; then
    ( run_with_timeout "$RENDERTEST_TIMEOUT" "$HOSTDEMO" --gpu-devices ) > gpudevices.log 2>&1 || true
    heading=OpenCL
    [ "$gpu_api" != metal ] || heading=Metal
    [ "$gpu_api" != cuda ] || heading=CUDA
    if ! tr -d '\r' < gpudevices.log | awk -v h="$heading devices:" '$0 == h { f = 1; next } /devices:$/ { f = 0 }
              f && /^[0-9]/ { found = 1 } END { exit !found }'; then
        echo "rendertest: RENDERTEST_GPU=$gpu_api, but hostDemo has no $heading device here"
        sed 's/^/  | /' gpudevices.log
        exit 1
    fi
    echo "GPU-vs-CPU comparisons with hostDemo --gpu=$gpu_api, on:"
    tr -d '\r' < gpudevices.log | awk -v h="$heading devices:" '$0 == h { f = 1; next } /devices:$/ { f = 0 } f && /^[0-9]/ { print "  " $0 }'
fi

# Does Shadertoy render on the CPU (--gpu=cpu: -DUSE_OSMESA=ON)? The one that only renders with OpenGL
# refuses to be described by a host without OpenGL: hostDemo --describe then lists no context (its exit
# status is 0 all the same).
stoy_cpu_ok=0
if [ -n "$shadertoy_bundle" ]; then
    ( OFX_PLUGIN_PATH=$gl_path; export OFX_PLUGIN_PATH
      hostdemo stoyprobe.log -p net.sf.openfx.Shadertoy --describe stoyprobe.json ) &&
        grep '"OfxImageEffectContextGeneral"' stoyprobe.json > /dev/null && stoy_cpu_ok=1
    rm -f stoyprobe.log stoyprobe.json
fi

# Is Invert installed (the copy of a changed:CLIP input)? Without it, the renders with a changed:CLIP
# check are skipped, not failed: the plug-in under test is not rendered. hostDemo's "plug-in ... not
# found" says so; any other failure of the probe leaves inv_ok=1, so that those renders fail and show it.
inv_ok=1
if ! hostdemo invprobe.log -p net.sf.openfx.Invert --describe invprobe.json &&
       grep -q -E -e '^Error: plug-in .* not found' invprobe.log; then
    inv_ok=0
    echo "note: net.sf.openfx.Invert is not installed: the renders with a changed:CLIP check are skipped"
fi
rm -f invprobe.log invprobe.json

# Is the Templates bundle installed (-DBUILD_TEMPLATES=ON, off by default)? Without it, the renders of
# its model plug-ins (rendertest.d/Templates.sh) are skipped, not failed, as for Invert above: hostDemo's
# "plug-in ... not found" says so; any other failure of the probe leaves tpl_ok=1.
templates_ids="net.sf.openfx.SimpleFilter net.sf.openfx.MixableFilter net.sf.openfx.MaskableFilter"
tpl_ok=1
if ! hostdemo tplprobe.log -p net.sf.openfx.SimpleFilter --describe tplprobe.json &&
       grep -q -E -e '^Error: plug-in .* not found' tplprobe.log; then
    tpl_ok=0
    echo "note: the Templates bundle is not installed (-DBUILD_TEMPLATES=ON): its renders are skipped"
fi
rm -f tplprobe.log tplprobe.json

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
# checked in the same way, and its render passes ("ok", an expected error), unless hostDemo crashed.

# The functions that the files of rendertest.d use.
# _tile_renders NAME ID PARAMS TILES [masked]: the tile renders, against the full render
# (https://github.com/NatronGitHub/openfx-supportext/issues/281), of the transform plug-in ID (NAME in
# their labels) with PARAMS, Black Outside off and on, on checker:3 with Lanczos6, one for each
# TILE (WHERE=x1,y1,x2,y2); with "masked", those of its masked version (general context, Mask ramp,
# Mix 0.5). Transform.sh and CornerPin.sh describe their tiles.
# shellcheck disable=SC2329  # called in rendertest.d
_tile_renders() {
    local _name=$1 _id=$2 _params=$3 _tiles=$4 _masked=${5:-} _bo _tile _where _args _expect
    for _bo in 0 1; do
        for _tile in $_tiles; do
            _where=${_tile%%=*}
            _where=${_where//_/ }
            _args="-i Source=checker:3 $_params filter=Lanczos6 downscaleFiltering=Exact black_outside=$_bo --frames 0 --window ${_tile#*=}"
            if [ -z "$_masked" ]; then
                _expect=nonconst+tile
                [ "$_bo" = 0 ] || _expect=tile
                tests+=("$_name black outside $_bo $_where tile|net.sf.openfx.$_id|filter|float|$_expect||$_args")
            else
                tests+=("$_name masked mix 0.5 black outside $_bo $_where tile|net.sf.openfx.$_id|general|float|nonconst+tile||-i Mask=ramp mix=0.5 $_args")
            fi
        done
    done
}
# _stage_inputs "CLIP=SPEC..." ARGS: the -i of each CLIP=SPEC whose clip ARGS do not give (hostDemo
# refuses a clip given twice), then ARGS
# shellcheck disable=SC2329  # called in rendertest.d
_stage_inputs() {
    local _i _out=
    for _i in $1; do
        case " $2 " in *" -i ${_i%%=*}="*) ;; *) _out="$_out -i $_i" ;; esac
    done
    echo "${_out# } $2"
}

# The test list is in rendertest.d, one file per plug-in, sourced in the C
# locale order of their names: each adds its renders to tests (tests+=(...)),
# in the format above. The file of a plug-in is <Plugin>.sh: the last part of
# its identifier, without a final "Plugin", with a "CImg" prefix moved to the
# end, and with a capital first letter (net.sf.openfx.MergePlugin: Merge.sh,
# net.sf.cimg.CImgBlur: BlurCImg.sh; the names of the tests/nuke modules).
tests=()
while IFS= read -r _f; do
    [ -f "$_f" ] || continue  # (no file: the pattern itself)
    # shellcheck source=/dev/null
    . "$_f"
done < <(printf '%s\n' "$tools"/rendertest.d/*.sh | LC_ALL=C sort)
unset _f
[ ${#tests[@]} -gt 0 ] ||
    { echo "rendertest: no test in $tools/rendertest.d"; exit 1; }
unset -f _stage_inputs
unset -f _tile_renders

# gpu_compare FLOOR TIES NORETRY FRAMES ARGS...: render the float render again with hostDemo --gpu=$gpu_api (ARGS: its
# hostDemo arguments), and compare its output images (gpu.*) with the CPU render's (out.*), as RENDERTEST_GPU says.
# Prints "N/M renders on the GPU" (the renders of the run done on the GPU without a CPU retry), or why it
# failed, and returns 1 on a failure. FLOOR: the absolute difference allowed (gputol=, else 1e-6);
# TIES: the number of pixels of each file that may differ by up to 3e-3 (gputies=, else 0);
# NORETRY: 1 if a CPU retry is a failure (noretry); FRAMES: the times to render on the GPU (gpuframes=), or empty.
gpu_compare() {
    local floor=$1 ties=$2 noretry=$3 frames=$4
    shift 4
    rm -f gpu.* gpureport.json
    # (the options before the render's arguments, which may end with parameter values)
    if ! hostdemo gpurun.log --gpu="$gpu_api" --format pfm -o gpu --report gpureport.json "$@"; then
        echo "the --gpu=$gpu_api render failed"
        sed 's/^/  | /' gpurun.log
        return 1
    fi
    python3 -I -c '
import glob, json, struct, sys

def read(path):
    # a little-endian PFM (hostDemo writes them), as its samples
    with open(path, "rb") as f:
        kind = f.readline().strip()
        w, h = map(int, f.readline().split())
        f.readline()
        comps = 3 if kind == b"PF" else 1
        n = w * h * comps
        return comps, struct.unpack("<%df" % n, f.read(4 * n))

def cls(v):
    # 0 finite, 1 NaN, 2 +inf, 3 -inf
    return 1 if v != v else (0 if abs(v) != float("inf") else (2 if v > 0 else 3))

bad = []
tied = 0
cpu = sorted(glob.glob("out.*.pfm"))
for c in cpu:
    g = "gpu" + c[3:]
    try:
        (comps, a), (_, b) = read(c), read(g)
    except OSError:
        bad.append("%s: no GPU image" % g)
        continue
    if len(a) != len(b):
        bad.append("%s: another size" % g)
        continue
    diff = [(i, u, v) for i, (u, v) in enumerate(zip(a, b))
            if cls(u) != cls(v) or (cls(u) == 0 and abs(u - v) > max(1e-5 * abs(u), float(sys.argv[2])))]
    pixels = {i // comps for i, u, v in diff}
    if len(pixels) <= int(sys.argv[5]) and all(cls(u) == cls(v) and abs(u - v) <= 3e-3 for i, u, v in diff):
        tied = max(tied, len(pixels))
    else:
        bad.append("%s: %d samples differ (sample %d: CPU %r, GPU %r)" % ((g, len(diff)) + diff[0]))
if not cpu:
    bad.append("no output image")
renders = json.load(open("gpureport.json")).get("renders", [])
on_gpu = sum(1 for k in renders if k.get("render", {}).get(sys.argv[1]) and not k["render"].get("cpuRetry"))
retries = sum(1 for k in renders if k.get("render", {}).get("cpuRetry"))
if sys.argv[3] == "1" and retries:
    bad.append("%d of %d renders failed on the GPU, and were done again on the CPU" % (retries, len(renders)))
if sys.argv[4]:
    cpu_times = {k.get("time") for k in renders if not k.get("render", {}).get(sys.argv[1]) or k["render"].get("cpuRetry")}
    gpu_times = sorted({k.get("time") for k in renders} - cpu_times)
    if gpu_times != sorted(float(t) for t in sys.argv[4].split(",")):
        bad.append("the GPU rendered the times %s, expected %s" % (gpu_times, sys.argv[4]))
print("; ".join(bad) if bad else "%d/%d renders on the GPU" % (on_gpu, len(renders)) +
      (", up to %d pixels of a file differ (gputies=)" % tied if tied else ""))
sys.exit(1 if bad else 0)
' "$gpu_key" "$floor" "$noretry" "$frames" "$ties" | tr -d '\r'
}

# RENDERTEST_KEEP: keep the status ($1) of render $n, and its report and images if it rendered
keep_render() {
    [ -n "$RENDERTEST_KEEP" ] || return 0
    local dir
    dir=$RENDERTEST_KEEP/$(printf %04d "$n")_$(printf %s "$name" | tr -c 'A-Za-z0-9._-' _)
    mkdir -p "$dir"
    case "$1" in
        ok=*)
            cp report.json full.json ref-*.json choices.json "$dir/" 2> /dev/null || true
            [ -z "$RENDERTEST_KEEP_IMAGES" ] || cp out.* "$dir/" 2> /dev/null || true
            ;;
    esac
    echo "$name|$1" > "$dir/status"
}

# render_case T N: the renders of the test case T (a line of the test list) at each of its depths,
# numbered from N + 1, in the current directory ($work, or with -j N the case's own directory, with
# links to the input files). Prints their results, and writes the failed, known-bug (XFAIL) and
# skipped renders to the file "results", one per line ("failed|NAME", "xfailed|NAME",
# "skipped|NAME"), and the number of the renders skipped for each reason: no OpenGL ("gl_skipped|N"),
# no CPU Shadertoy ("stoy_skipped|N"),
# no --transform-edges ("te_skipped|N"), no generator context ("gen_skipped|N"), no Invert for a
# changed:CLIP copy ("inv_skipped|N") and no Templates bundle ("tpl_skipped|N").
render_case() {
    local t=$1 n=$2
    local failed=() xfailed=() skipped=() gl_skipped=0 stoy_skipped=0 te_skipped=0 gen_skipped=0 inv_skipped=0 tpl_skipped=0
    local gpu_rendered=0 # RENDERTEST_GPU=opencl, metal or cuda: the renders that the GPU did (gpu_compare)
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
        # maxsec= alone: nothing is left to check; tol= at its default, since an empty expectation is an error
        [ ${#kept[@]} -gt 0 ] || [ -z "$expect" ] || kept=(tol=0.01)
        expect=$(IFS=+; echo "${kept[*]}")
    fi
    expected_error=0
    case "$bug" in error:*) expected_error=1 bug=${bug#error:} ;; esac
    bugmsg=
    if [ -n "$bug" ]; then
        bugmsg=${bug##*~}
        bug=${bug%~*}
    fi
    # multipar=, clipprefs=, min=, display= and value:NAME=Label: the plug-in's flags and parameters in the context of
    # the render, with its -m (once per test); choices.json maps each Choice parameter to its option labels
    multipar= clipprefs= mins= displays= describe=
    rm -f choices.json
    IFS=+ read -r -a parts <<< "$expect"
    for x in "${parts[@]}"; do
        case "$x" in
            multipar=*|clipprefs=*|min=*|display=*) describe=1 ;;
            # a value with a character other than 0-9 . , e E + -: an option label (the same test as in check)
            value:*=*) case "${x#*=}" in *[!0-9.,eE+-]*) describe=1 ;; esac ;;
        esac
    done
    case "$describe" in
        1)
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
with open("choices.json", "w") as out:
    json.dump({p["name"]: p["choiceOptions"] for p in d["params"] if isinstance(p.get("choiceOptions"), list)}, out)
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
        frames=2 views=2 scale=() nowindow=() gpu=0 stoy_cpu=0 nonfinite=0
        while [ $# -gt 0 ]; do
            case "$1" in
                --frames) f=${2//[^,]/}; frames=$(( ${#f} + 1 )) ;;
                # an OpenGL render (with Test and Shadertoy in the plugin path)
                --gpu=opengl) gpu=1 ;;
                # a CPU render of Shadertoy
                --gpu=cpu) stoy_cpu=1 ;;
                # hostDemo --ofx14 and --ofx11 render one view
                --ofx14|--ofx11) views=1 ;;
                # hostDemo --views=name[:WxH],... renders those views
                --views=*) v=${1#--views=}; v=${v//[^,]/}; views=$(( ${#v} + 1 )) ;;
                --scale) scale=(--scale "$2") ;;
                # hostDemo --nonfinite-inputs: an output NaN copied from an input is a value
                --nonfinite-inputs) nonfinite=1 ;;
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
        if [ $stoy_cpu = 1 ] && [ $stoy_cpu_ok = 0 ]; then
            # (one line for all of them, after the renders)
            skipped+=("$name") stoy_skipped=$((stoy_skipped + 1))
            keep_render skipped
            continue
        fi
        if [ $te_ok = 0 ] && [[ " $args " == *" --transform-edges="* ]]; then
            printf 'SKIP  %-26s hostDemo has no --transform-edges\n' "$name"
            skipped+=("$name") te_skipped=$((te_skipped + 1))
            keep_render skipped
            continue
        fi
        if [ "$ctx" = generator ] && [ $gen_ok = 0 ]; then
            printf 'SKIP  %-26s hostDemo has no generator context (-c generator)\n' "$name"
            skipped+=("$name") gen_skipped=$((gen_skipped + 1))
            keep_render skipped
            continue
        fi
        if [ $inv_ok = 0 ] && [[ "+$expect+" == *"+changed:"* ]]; then
            printf 'SKIP  %-26s Invert is not installed (the copy of a changed: input)\n' "$name"
            skipped+=("$name") inv_skipped=$((inv_skipped + 1))
            keep_render skipped
            continue
        fi
        if [ $tpl_ok = 0 ] && [[ " $templates_ids " == *" $id "* ]]; then
            printf 'SKIP  %-26s the Templates bundle is not installed (-DBUILD_TEMPLATES=ON)\n' "$name"
            skipped+=("$name") tpl_skipped=$((tpl_skipped + 1))
            keep_render skipped
            continue
        fi
        # the reference reports of this render only (RENDERTEST_KEEP keeps them)
        rm -f full.json ref-*.json
        refs=("frames=$frames" "views=$views" "gpu=$gpu" "nonfinite=$nonfinite") refok=1
        [ -z "$multipar" ] || refs+=("multipar=$multipar")
        [ -z "$clipprefs" ] || refs+=("clipprefs=$clipprefs")
        [ -z "$mins" ] || refs+=("mins=$mins")
        [ -z "$displays" ] || refs+=("displays=$displays")
        [ ! -f choices.json ] || refs+=("choices=choices.json")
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
                    if ( [ "$gpu$stoy_cpu" = 00 ] || export OFX_PLUGIN_PATH=$gl_path
                         hostdemo ref.log -p "$id" -c "$ctx" -d "$depth" --format pfm -o full \
                             --report full.json "${nowindow[@]}" ); then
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
        status=0
        # $args is split into words on purpose
        # shellcheck disable=SC2086
        t0=$(date +%s)
        if ( [ "$gpu$stoy_cpu" = 00 ] || export OFX_PLUGIN_PATH=$gl_path
             # shellcheck disable=SC2086
             hostdemo run.log -p "$id" -c "$ctx" -d "$depth" --format pfm -o out --report report.json $args ); then
            refs+=("elapsed=$(( $(date +%s) - t0 ))")
            result=$(check report.json "$depth" "$expect" "${refs[@]}") && ok=1 || ok=0
            if [ $ok = 1 ] && [ -n "$gpu_api" ] && [ "$depth" = float ] && [[ " $args " != *" --gpu="* ]] &&
               [[ " $args " != *" --ofx14 "* ]] && [[ " $args " != *" --ofx11 "* ]]; then
                gputol=1e-6
                [[ "+$expect+" != *+gputol=* ]] || { gputol=${expect#*gputol=}; gputol=${gputol%%+*}; }
                gputies=0
                [[ "+$expect+" != *+gputies=* ]] || { gputies=${expect#*gputies=}; gputies=${gputies%%+*}; }
                noretry=0
                [[ "+$expect+" != *+noretry+* ]] || noretry=1
                gpuframes=
                [[ "+$expect+" != *+gpuframes=* ]] || { gpuframes=${expect#*gpuframes=}; gpuframes=${gpuframes%%+*}; }
                # shellcheck disable=SC2086
                gpu_compare "$gputol" "$gputies" "$noretry" "$gpuframes" -p "$id" -c "$ctx" -d "$depth" $args > gpucompare.txt && ok=1 || ok=0
                result="$result; --gpu=$gpu_api: $(head -n 1 gpucompare.txt)"
                [ $ok = 1 ] || tail -n +2 gpucompare.txt >> run.log
                case "$(head -n 1 gpucompare.txt)" in 0/*) ;; [0-9]*) gpu_rendered=$((gpu_rendered + 1)) ;; esac
            fi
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
            elif [ "$status" -gt 1 ]; then
                # (hostDemo's status for an error is 1: this is a crash or a timeout, maybe after the message)
                result="$result (expected error \"$bug\", but hostDemo crashed or was killed)"
            elif { echo "$result"; cat run.log; } | grep -E -e "$bugmsg" > /dev/null; then
                printf 'ok    %-26s expected error: %s\n' "$name" "$bug"
                continue
            else
                result="$result (expected error \"$bug\", but not the expected message \"$bugmsg\")"
            fi
        elif [ -n "$bug" ]; then
            if [ $ok = 1 ]; then
                printf 'XPASS %-26s %s\n' "$name" "$result"
                echo "  known bug \"$bug\" fixed? Update its entry in $tools/rendertest.d."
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
        echo "stoy_skipped|$stoy_skipped"
        echo "te_skipped|$te_skipped"
        echo "gen_skipped|$gen_skipped"
        echo "inv_skipped|$inv_skipped"
        echo "tpl_skipped|$tpl_skipped"
        echo "gpu_rendered|$gpu_rendered"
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
failed=() xfailed=() skipped=() gl_skipped=0 stoy_skipped=0 te_skipped=0 gen_skipped=0 inv_skipped=0 tpl_skipped=0 gpu_rendered=0
add_results() {
    local kind x
    while IFS='|' read -r kind x; do
        case "$kind" in
            failed) failed+=("$x") ;;
            xfailed) xfailed+=("$x") ;;
            skipped) skipped+=("$x") ;;
            gl_skipped) gl_skipped=$((gl_skipped + x)) ;;
            stoy_skipped) stoy_skipped=$((stoy_skipped + x)) ;;
            gpu_rendered) gpu_rendered=$((gpu_rendered + x)) ;;
            te_skipped) te_skipped=$((te_skipped + x)) ;;
            gen_skipped) gen_skipped=$((gen_skipped + x)) ;;
            inv_skipped) inv_skipped=$((inv_skipped + x)) ;;
            tpl_skipped) tpl_skipped=$((tpl_skipped + x)) ;;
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
[ $stoy_skipped = 0 ] || printf 'SKIP  %d CPU renders of Shadertoy (--gpu=cpu): it is not the OSMesa Shadertoy\n' $stoy_skipped
# the reasons of the skipped renders, with their counts (only the reasons that happened)
why=
[ $gl_skipped = 0 ] || why="$why, $gl_skipped no OpenGL"
[ $stoy_skipped = 0 ] || why="$why, $stoy_skipped no CPU Shadertoy"
[ $gen_skipped = 0 ] || why="$why, $gen_skipped no generator context"
[ $te_skipped = 0 ] || why="$why, $te_skipped no --transform-edges"
[ $inv_skipped = 0 ] || why="$why, $inv_skipped no Invert"
[ $tpl_skipped = 0 ] || why="$why, $tpl_skipped no Templates bundle"
why=${why#, }
[ -z "$gpu_api" ] || echo "--gpu=$gpu_api: $gpu_rendered of the compared float renders were done on the GPU"
echo
echo "rendertest: $((n - ${#failed[@]} - ${#xfailed[@]} - ${#skipped[@]})) passed, ${#xfailed[@]} known bugs (XFAIL), ${#failed[@]} failed, ${#skipped[@]} skipped${why:+ ($why)}, $n renders in $(( $(date +%s) - start ))s"
if [ ${#failed[@]} -ne 0 ]; then
    printf 'failed: %s\n' "${failed[@]}"
    exit 1
fi
if [ -n "$gpu_api" ] && [ "$gpu_rendered" -lt "$gpu_min" ]; then
    echo "failed: --gpu=$gpu_api: $gpu_rendered renders on the GPU, fewer than $gpu_min (RENDERTEST_GPU_MIN)"
    exit 1
fi
