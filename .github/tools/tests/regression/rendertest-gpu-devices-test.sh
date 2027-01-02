#!/bin/bash
# Regression test of .github/tools/rendertest.sh, offline: RENDERTEST_GPU=opencl, metal or cuda must fail
# before any render when hostDemo lists no device of that API. The indented "(none)" of hostDemo
# --gpu-devices was taken for a device: every render then ran on the CPU only. It must also fail when no
# render was done on the GPU: the CPU retries of a GPU path that fails each time compare equal.
# What it checks, with a stub hostDemo that only answers --gpu-devices and the renders of one test case
# (its other runs fail) and an empty bundle, so that no plug-in is needed:
# - no device of the API: exit status 1, and "hostDemo has no ... device here";
# - a device of the other API only: the same;
# - a device of the API: it is listed, and that error isn't printed (no render is selected: exit status 1);
# - a render that the GPU did: exit status 0, but not if RENDERTEST_GPU_MIN asks for more;
# - the same render, done on the CPU after the GPU failed, or without trying it: exit status 1, also with
#   RENDERTEST_GPU_MIN=0;
# - noretry and gpuframes=0,1 (in a copy of the script with a test case for each): a render that the GPU did
#   passes; a CPU retry fails both, and a render on the CPU fails gpuframes=;
# - gputol=1e-3 (the same): a GPU image that differs by 1e-4 passes, but not without it; and where the GPU
#   renders one frame of two, gpuframes=0 passes and gpuframes=0,1 fails;
# - gputies=1 (the same): one pixel that differs by 1e-4 passes, but not by 5e-3, nor a NaN for a number;
# - maxsec=60 alone (the same, on the CPU): passes in a debug build too, which has no time limit, and where nothing is
#   left to check; an empty expectation fails in both builds.
# Usage: .github/tools/tests/regression/rendertest-gpu-devices-test.sh (from anywhere; needs bash,
# python3 and grep)
set -eo pipefail

rendertest=$(cd "$(dirname "$0")/../.." && pwd)/rendertest.sh
top=$(cd "$(dirname "$0")/../../../.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/rendertest-gpu-devices-test.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/prefix/OFX/Plugins/Misc.ofx.bundle/Contents"
cat > "$work/hostDemo" <<'E2'
#!/bin/bash
# stub: --gpu-devices prints $DEVICES; a render (-o OUT --report REPORT) writes images of one pixel, and a
# report whose renders have, with --gpu=, the members $GPU_RENDER (only those of the frame $GPU_FRAME, if set).
# The image is 0.5, but on the GPU the float $GPU_DIFFERS (its bytes for printf), if set
if [ "$1" = --gpu-devices ]; then
    cat "$DEVICES"
    echo "  Warning: --gpu-devices: a warning" >&2
    exit 0
fi
gpu='' out='' report=''
while [ $# -gt 0 ]; do
    case "$1" in
        --gpu=*) gpu=$GPU_RENDER ;;
        -o) out=$2; shift ;;
        --report) report=$2; shift ;;
    esac
    shift
done
[ -n "$out" ] && [ -n "$report" ] || exit 1
renders=
pixel='\0\0\0\077' # 0.5
[ -z "$gpu" ] || [ -z "$GPU_DIFFERS" ] || pixel=$GPU_DIFFERS
for frame in 0l 0r 1l 1r; do # the test case's two frames, of two views
    printf "Pf\\n1 1\\n-1.0\\n$pixel" > "$out.$frame.pfm"
    view=0
    [[ $frame != ?r ]] || view=1
    members=$gpu
    [ -z "$GPU_FRAME" ] || [ "${frame%[lr]}" = "$GPU_FRAME" ] || members=
    renders+=${renders:+, }'{"time": '${frame%[lr]}', "view": '$view', "isIdentity": {"identity": false},
 "render": {"ok": true'$members'}, "output": {"depth": "float", "comps": "RGBA", "nan": 0,
 "files": ["'$out.$frame.pfm'"], "mean": [-0.5, 1.5, 0.75, 0]}}'
done
echo '{"ok": true, "exitStatus": 0, "renders": ['"$renders"']}' > "$report"
E2
chmod +x "$work/hostDemo"
unset RENDERTEST_KEEP RENDERTEST_JOBS RENDERTEST_GPU_MIN
export HOSTDEMO=$work/hostDemo RENDERTEST_ONLY='^no render$'

printf 'OpenCL devices:\n  (none)\nMetal devices:\n  (none)\nCUDA devices:\n  (none)\n' > "$work/none"
printf 'OpenCL devices:\n0:0\tA device (a vendor)\nMetal devices:\n  (none)\n' > "$work/opencl"
printf 'OpenCL devices:\n  (none)\nCUDA devices:\n0\tA CUDA device\n' > "$work/cuda"

fail=0
# check NAME DEVICES API found|missing PATTERN: runs rendertest.sh with RENDERTEST_GPU=API on the
# device list DEVICES; it must fail, print a line that matches PATTERN, and the "no device" error
# only if missing
check() {
    local status=0 got=found
    (cd "$top" && DEVICES=$work/$2 RENDERTEST_GPU=$3 "$rendertest" "$work/prefix") > "$work/log" 2>&1 || status=$?
    ! grep -q 'device here$' "$work/log" || got=missing
    if [ $status != 0 ] && [ $got = "$4" ] && grep -q -e "$5" "$work/log"; then
        echo "ok    $1 (exit status $status)"
    else
        echo "FAIL  $1: exit status $status, device $got, expected $4 and a line /$5/"
        tail -n 20 "$work/log" | sed 's/^/  | /'
        fail=1
    fi
}
check "no OpenCL device" none opencl missing 'hostDemo has no OpenCL device here$'
check "no Metal device" none metal missing 'hostDemo has no Metal device here$'
check "an OpenCL device only, Metal" opencl metal missing 'hostDemo has no Metal device here$'
check "no CUDA device" none cuda missing 'hostDemo has no CUDA device here$'
check "a hostDemo without CUDA" opencl cuda missing 'hostDemo has no CUDA device here$'
check "a CUDA device" cuda cuda found '^  0.*A CUDA device$'
check "an OpenCL device" opencl opencl found '^  0:0.*A device (a vendor)$'

# check_count NAME passes|fails MIN GPU_RENDER: runs one float render with RENDERTEST_GPU=cuda; when it
# must fail, it is for the count of renders on the GPU
check_count() {
    local status=0 got=fails
    (cd "$top" && DEVICES=$work/cuda GPU_RENDER=$4 RENDERTEST_GPU=cuda RENDERTEST_GPU_MIN=$3 \
        RENDERTEST_ONLY='^Invert out of range$' "$rendertest" "$work/prefix") > "$work/log" 2>&1 || status=$?
    if [ $status = 0 ]; then
        got=passes
    elif ! grep -q '^failed: --gpu=cuda: [01] renders on the GPU, fewer than ' "$work/log"; then
        got="fails for another reason"
    fi
    if [ "$got" = "$2" ] && grep -q '^rendertest: 1 passed' "$work/log"; then
        echo "ok    $1 (exit status $status)"
    else
        echo "FAIL  $1: $got, expected: $2"
        tail -n 20 "$work/log" | sed 's/^/  | /'
        fail=1
    fi
}
check_count "a render on the GPU" passes '' ', "cuda": true'
check_count "a render on the GPU, two expected" fails 2 ', "cuda": true'
check_count "a CPU retry" fails '' ', "cuda": true, "cpuRetry": true'
check_count "a render on the CPU, RENDERTEST_GPU_MIN=0" fails 0 ''

# check_expect GPU_RENDER PATTERN...: runs the float renders "Stub EXPECTATION" below with RENDERTEST_GPU=cuda (or $API),
# or those that $ONLY matches; each PATTERN is a line of the output
mkdir -p "$work/tools/rendertest.d"
cp "$(dirname "$rendertest")"/*.sh "$work/tools/"
cat > "$work/tools/rendertest.d/Stub.sh" <<'E2'
tests+=(
    "Limit maxsec|net.sf.openfx.Invert|filter|float|maxsec=60||-i Source=ramp"
    "Limit none|net.sf.openfx.Invert|filter|float|||-i Source=ramp"
)
for _e in noretry gpuframes=0,1 gputol=1e-3+gpuframes=0 gputies=1 comps=RGBA; do
    tests+=("Stub $_e|net.sf.openfx.Invert|filter|float|$_e||-i Source=ramp")
done
unset _e
E2
check_expect() {
    (cd "$top" && DEVICES=$work/cuda GPU_RENDER=$1 RENDERTEST_GPU=${API-cuda} RENDERTEST_ONLY=${ONLY-^Stub } \
        "$work/tools/rendertest.sh" "$work/prefix") > "$work/log" 2>&1 || true
    shift
    for pattern in "$@"; do
        if grep -q -e "^$pattern" "$work/log"; then
            echo "ok    a line /^$pattern/"
        else
            echo "FAIL  expected a line /^$pattern/"
            tail -n 20 "$work/log" | sed 's/^/  | /'
            fail=1
        fi
    done
}
check_expect ', "cuda": true' 'ok  *Stub noretry .*4/4 renders on the GPU' \
    'ok  *Stub gpuframes=0,1 .*4/4 renders on the GPU'
check_expect ', "cuda": true, "cpuRetry": true' 'FAIL  *Stub noretry .*4 of 4 renders failed on the GPU' \
    'FAIL  *Stub gpuframes=0,1 .*the GPU rendered the times \[\], expected 0,1'
check_expect '' 'ok  *Stub noretry .*0/4 renders on the GPU' \
    'FAIL  *Stub gpuframes=0,1 .*the GPU rendered the times \[\], expected 0,1'
export GPU_DIFFERS='\216\006\0\077' GPU_FRAME=0 # 0.5001
check_expect ', "cuda": true' 'ok  *Stub gputol=1e-3+gpuframes=0 .*2/4 renders on the GPU' \
    'ok  *Stub gputies=1 .*2/4 renders on the GPU, up to 1 pixels of a file differ' \
    'FAIL  *Stub comps=RGBA .*1 samples differ' \
    'FAIL  *Stub gpuframes=0,1 .*the GPU rendered the times \[0\], expected 0,1'
for GPU_DIFFERS in '\256\107\001\077' '\0\0\300\177'; do # 0.505, NaN
    check_expect ', "cuda": true' 'FAIL  *Stub gputies=1 .*1 samples differ'
done
unset GPU_DIFFERS GPU_FRAME
for debug in 0 1; do
    RENDERTEST_DEBUG=$debug API='' ONLY='^Limit ' check_expect '' 'ok  *Limit maxsec ' 'FAIL  *Limit none '
done
exit $fail
