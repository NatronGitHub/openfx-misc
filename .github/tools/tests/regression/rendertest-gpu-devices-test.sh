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
#   RENDERTEST_GPU_MIN=0.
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
# report whose renders have, with --gpu=, the members $GPU_RENDER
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
for frame in 0l 0r 1l 1r; do # the test case's two frames, of two views
    printf 'Pf\n1 1\n-1.0\n\0\0\0\077' > "$out.$frame.pfm" # 0.5
    view=0
    [[ $frame != ?r ]] || view=1
    renders+=${renders:+, }'{"time": '${frame%[lr]}', "view": '$view', "isIdentity": {"identity": false},
 "render": {"ok": true'$gpu'}, "output": {"depth": "float", "comps": "RGBA", "nan": 0,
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
exit $fail
