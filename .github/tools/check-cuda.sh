#!/bin/bash
# Check that installed bundles render with CUDA, or don't, as they were built (OFXMISC_GPU_CUDA).
# No NVIDIA GPU or driver is needed: this reads the binaries, and describes the plug-ins.
#   .github/tools/check-cuda.sh ON|OFF PREFIX HOSTDEMO
# PREFIX: the install prefix (PREFIX/OFX/Plugins). HOSTDEMO: openfx's hostDemo.
# ON:  each binary that has GPU kernels (Misc.ofx and CImg.ofx, which must be there) has SupportExt's CUDA
#      renderer, which names the driver's functions (the build fails if it can't compile the kernels for it,
#      which are compressed in the binary), and the plug-ins below declare CUDA, with streams;
# OFF: no binary has it, and the plug-ins below don't declare CUDA: a host would otherwise choose CUDA
#      for a plug-in that can't render with it.
set -eo pipefail
usage="Usage: $0 ON|OFF PREFIX HOSTDEMO"
[ $# = 3 ] || { echo "$usage"; exit 2; }
mode=$1 plugins=$2/OFX/Plugins hostdemo=$3
case "$mode" in
    ON) want=true ;;
    OFF) want=false ;;
    *) echo "$usage"; exit 2 ;;
esac
# one plug-in of each kind of GPU render: SupportExt's Transform3x3, GodRays, and the CImg filters
ids="net.sf.openfx.TransformPlugin net.sf.openfx.GodRays net.sf.cimg.CImgBlur net.sf.cimg.CImgErode"
work=$(mktemp -d "${TMPDIR:-/tmp}/check-cuda.XXXXXX")
trap 'rm -rf "$work"' EXIT
fail=0

for b in Misc CImg; do
    f=$(find "$plugins/$b.ofx.bundle/Contents" -name "$b.ofx" -type f 2> /dev/null | head -n 1)
    [ -n "$f" ] || { echo "ERROR: $plugins: no $b.ofx"; fail=1; continue; }
    # the renderer looks the driver's functions up by name at the first CUDA render
    cuda=$(LC_ALL=C grep -a -o -m 1 'cuModuleLoadData' "$f" | head -n 1 || true)
    echo "$b.ofx: $(wc -c < "$f" | tr -d ' ') bytes, CUDA renderer: $([ -n "$cuda" ] && echo yes || echo no)"
    if [ "$mode" = ON ] && [ -z "$cuda" ]; then
        echo "ERROR: $f has no CUDA renderer (built without -DOFXMISC_GPU_CUDA=ON?)"; fail=1
    elif [ "$mode" = OFF ] && [ -n "$cuda" ]; then
        echo "ERROR: $f has a CUDA renderer (built with -DOFXMISC_GPU_CUDA=ON?)"; fail=1
    fi
done

for id in $ids; do
    if ! OFX_PLUGIN_PATH=$plugins "$hostdemo" --no-std-paths --no-cache --quiet -p "$id" --describe "$work/$id.json" \
            > "$work/log" 2>&1 < /dev/null; then
        echo "ERROR: $id: hostDemo --describe failed"; sed 's/^/  | /' "$work/log"; fail=1
        continue
    fi
    for p in cudaRenderSupported cudaStreamSupported; do
        # (no value: a plug-in that doesn't set the property)
        got=$(tr -d '\r' < "$work/$id.json" | sed -n "s/.*\"$p\": *\"*\([a-z]*\).*/\1/p" | sort -u | tr '\n' ' ')
        got=${got% }
        echo "$id: $p=${got:-(none)}"
        [ "$got" = "$want" ] || { echo "ERROR: $id: $p is ${got:-(none)}, expected $want"; fail=1; }
    done
done
exit $fail
