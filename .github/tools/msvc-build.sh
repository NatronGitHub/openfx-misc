#!/bin/bash
# Windows MSVC build of the downloadable bundles (release.yml, nightly.yml, ci.yml): Misc, CImg,
# Shadertoy (OpenGL only, USE_OSMESA=OFF) and the standalone
# net.sf.openfx.DenoiseSharpen.ofx.bundle and net.sf.openfx.NoOpPlugin.ofx.bundle, with CMake and
# Ninja, and optionally the OSMesa Shadertoy (--osmesa), then a check of each binary.
#   .github/tools/msvc-build.sh [--no-standalone] [--hostdemo EXPAT_PREFIX] [--osmesa OSMESA_DIR]
#       x64|arm64x [OUTDIR]
# Run from the top of the source tree, in Git for Windows' bash (its sh patches CImg.h), in an
# MSVC environment (cl, link and dumpbin in the PATH, e.g. SupportExt's .github/actions/msvc-dev):
# x64 for x64, the ARM64 tools (the x64-hosted cross tools, or the native ones) for arm64x.
# - x64: OUTDIR/install/OFX/Plugins, bundles with Contents/Win64;
# - arm64x: an ARM64 build, then an Arm64EC build linked with its objects into Arm64X binaries
#   (cmake/OFXMiscArm64X.cmake): bundles with Contents/Win-arm64ec (the Arm64X binary, for Arm64EC
#   hosts and for the x64 hosts emulated on Windows on Arm that look there) and Contents/Win-arm64
#   (the ARM64 binary, for native ARM64 hosts: a reserved folder of the OFX packaging spec).
# The standalone DenoiseSharpen goes into OUTDIR/install-denoisesharpen/OFX/Plugins, and NoOp into
# OUTDIR/install-noop/OFX/Plugins (a host must not load them with Misc.ofx.bundle, which has the
# same plug-ins); --no-standalone skips them (ci.yml).
# --hostdemo EXPAT_PREFIX (x64 only): also build openfx's hostDemo with the same options, for the
# smoke test of the bundles (nightly.yml), in a build directory of its own (the bundles' builds and
# their .pdb stay as they are), into OUTDIR/hostdemo/bin, with the expat DLL of EXPAT_PREFIX (an
# expat install, e.g. vcpkg's installed/x64-windows: include/expat.h, lib/libexpat.lib and
# bin/libexpat.dll; HostSupport needs expat) next to it, and the x64 MSVC runtime DLLs that they import
# (vcpkg's expat DLL is /MD), from VCToolsRedistDir.
# --osmesa OSMESA_DIR (x64 only): also build Shadertoy alone with OSMesa (CPU rendering when the
# host has no OpenGL render), into OUTDIR/install-shadertoy-osmesa/OFX/Plugins, its .pdb into
# OUTDIR/symbols/Shadertoy-OSMesa/Win64, with the osmesa-install windows-msvc-mt-x86_64 archive
# (/MT, as the bundles) unpacked in OSMESA_DIR by fetch-osmesa.sh (osmesa/: OSMesa and its CMake
# config, find_package(OSMesa CONFIG); licenses/: installed into the bundle). osmesa-install has
# no Arm64EC OSMesa, which Arm64X binaries need (its MSVC ARM64 archives are unused), so the
# arm64x bundles have no OSMesa Shadertoy.
# OUTDIR defaults to msvc-<arch>. Its build directories are removed first: every run is a clean
# build (an Arm64EC build must not reuse a CMake cache, or the linker inputs, of an older one).
# x64: built for x86-64-v2 (/arch:SSE4.2, openfx's OFX_X86_64_V2): the binaries need an x86-64
# processor with SSE4.2.
# x64: the plug-ins that render on the GPU also render with CUDA (OFXMISC_GPU_CUDA). clang, from
# $CUDA_CLANG (default: the LLVM installed in "C:/Program Files/LLVM", as on GitHub's Windows
# runners), compiles only their kernels, into PTX: it must be a clang 18 or later with the NVPTX
# target, else the configure fails. Not for arm64x: NVIDIA has no driver for Windows on Arm.
# Static CRT (CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded, /MT): no vcruntime/msvcp DLL to ship; the
# check below fails on an import of an MSVC runtime DLL.
# No OpenMP: if it is ever enabled for MSVC, vcomp140.dll must be shipped app-local in the bundle
# and pinned, as openfx-gmic does (NatronGitHub/openfx-gmic#108: it pins vcomp140 through the
# address of omp_get_max_threads, so that it is not unloaded with the plug-in by FreeLibrary,
# which crashes when the OpenMP worker threads are still alive).
set -eo pipefail

usage="Usage: $0 [--no-standalone] [--hostdemo EXPAT_PREFIX] [--osmesa OSMESA_DIR] x64|arm64x [OUTDIR]"
standalone=1 expat='' osmesa=''
while [ $# -gt 0 ]; do
    case "$1" in
        --no-standalone) standalone= ;;
        --hostdemo) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; expat=$2; shift ;;
        --osmesa) [ $# -ge 2 ] || { echo "$usage"; exit 2; }; osmesa=$2; shift ;;
        *) break ;;
    esac
    shift
done
arch=$1
out=${2:-msvc-$arch}
case "$arch" in
    x64|arm64x) ;;
    *) echo "$usage"; exit 2 ;;
esac
if [ -n "$expat" ] && [ "$arch" != x64 ]; then
    echo "--hostdemo: x64 only"
    exit 2
fi
if [ -n "$osmesa" ]; then
    [ "$arch" = x64 ] || { echo "--osmesa: x64 only (osmesa-install has no Arm64EC OSMesa for the Arm64X binaries)"; exit 2; }
    [ -f "$osmesa/osmesa/lib/cmake/OSMesa/OSMesaConfig.cmake" ] || { echo "--osmesa: $osmesa/osmesa/lib/cmake/OSMesa/OSMesaConfig.cmake not found (an osmesa-install windows-msvc-* archive, fetch-osmesa.sh)"; exit 2; }
    osmesa=$(cd "$osmesa" && pwd)
fi
command -v cl > /dev/null && command -v dumpbin > /dev/null || { echo "cl or dumpbin not found: run in an MSVC environment"; exit 1; }
mkdir -p "$out"
out=$(cd "$out" && pwd)
w() { cygpath -m "$1"; }

# Debug symbols: /Z7 (Embedded: in the objects, so that parallel compiles don't share a PDB) and
# /DEBUG:FULL, with /OPT:REF /OPT:ICF /INCREMENTAL:NO to keep the Release link, and /PDBALTPATH so
# that a binary records only its .pdb's name, not the build machine's path: each binary gets a
# .pdb, collected into OUTDIR/symbols/<architecture folder>/ (Win64, Win-arm64, Win-arm64ec), for
# crash dumps from hosts; not shipped in the bundles.
options=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DOFX_CXX_STANDARD=17
    -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
    -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded
    "-DCMAKE_MODULE_LINKER_FLAGS_RELEASE=/DEBUG:FULL /OPT:REF /OPT:ICF /INCREMENTAL:NO /PDBALTPATH:%_PDB%"
    -DOFX_USE_OPENMP=OFF -DBUILD_TESTING=OFF -DUSE_OSMESA=OFF)
[ -z "$standalone" ] || options+=("-DOFXMISC_STANDALONE_BUNDLES=DenoiseSharpen;NoOp")
# x64: the x86-64-v2 baseline of Natron's x86-64 packages (an x86-64 processor with SSE4.2):
# openfx's OFX_X86_64_V2 compiles the plug-ins and openfx::Support with /arch:SSE4.2, which
# check-x86-64-v2.sh (next to this script: the release tools of release.yml) checks after each
# configure. Not for arm64x (ARM64 and Arm64EC).
[ "$arch" != x64 ] || options+=(-DOFX_X86_64_V2=ON)
tools=$(cd "$(dirname "$0")" && pwd)
check_x86_64_v2() { [ "$arch" != x64 ] || "$tools/check-x86-64-v2.sh" "$1" /arch:SSE4.2; }

# build BUILDDIR PREFIX SYMBOLDIR [CMAKE_OPTION...]: configure, build and install the bundles into
# PREFIX, and copy the binaries' .pdb into OUTDIR/symbols/SYMBOLDIR
build() {
    local b=$1 p=$2 sym=$out/symbols/$3 c start=$SECONDS
    shift 3
    echo "::group::$b"
    cmake -S . -B "$b" "${options[@]}" "$@"
    check_x86_64_v2 "$b"
    cmake --build "$b" -j4
    for c in Misc CImg Shadertoy; do cmake --install "$b" --prefix "$(w "$p")" --component $c; done
    if [ -n "$standalone" ]; then
        cmake --install "$b" --prefix "$(w "$p-denoisesharpen")" --component DenoiseSharpen
        cmake --install "$b" --prefix "$(w "$p-noop")" --component NoOp
    fi
    mkdir -p "$sym"
    find "$b" -name '*.pdb' -not -path '*/CMakeFiles/*' -exec cp {} "$sym/" \;
    echo "::endgroup::"
    echo "$b: built in $(( (SECONDS - start) / 60 )) min $(( (SECONDS - start) % 60 )) s"
}

# pocketfft_hdronly.h, which supportext_pocketfft() downloads at configure time (CImg's FFT and
# MatchGrade): the later configures (Arm64EC, hostDemo) reuse the first build's copy with
# -DSUPPORTEXT_POCKETFFT, so that a job downloads it only once (one network fetch that can fail,
# not two or three). SupportExt's cmake/pocketfft.cmake keeps the checked, unpatched header as
# BUILDDIR/pocketfft/original/pocketfft_hdronly.h, a valid SUPPORTEXT_POCKETFFT (its SHA-256 is
# checked again against the pin when it is copied).
# reuse_pocketfft BUILDDIR: sets pocketfft to that option if BUILDDIR has the header, else to none
pocketfft=()
reuse_pocketfft() {
    local h=$1/pocketfft/original/pocketfft_hdronly.h
    pocketfft=()
    [ ! -f "$h" ] || pocketfft=(-DSUPPORTEXT_POCKETFFT="$(w "$h")")
}

rm -rf "$out/build" "$out/build-arm64" "$out/build-arm64x" "$out/install" "$out/install-denoisesharpen" "$out/install-noop" "$out/symbols" \
    "$out/build-hostdemo" "$out/hostdemo" "$out/build-shadertoy-osmesa" "$out/install-shadertoy-osmesa"
mkdir -p "$out/install-denoisesharpen" "$out/install-noop" # (empty with --no-standalone)
if [ "$arch" = x64 ]; then
    # (not the clang of the PATH, which may be Visual Studio's own)
    clang=${CUDA_CLANG:-$(cygpath -u "${PROGRAMFILES:-C:\\Program Files}")/LLVM/bin/clang++.exe}
    echo "CUDA kernels: $clang"
    "$clang" --version || { echo "ERROR: no clang++ for the CUDA kernels: install LLVM, or set CUDA_CLANG"; exit 1; }
    build "$out/build" "$out/install" Win64 -DOFXMISC_GPU_CUDA=ON -DSUPPORTEXT_CUDA_CLANG="$(w "$clang")"
    reuse_pocketfft "$out/build"
else
    rm -rf "$out/install-arm64" "$out/install-arm64-denoisesharpen" "$out/install-arm64-noop" "$out/arm64x"
    build "$out/build-arm64" "$out/install-arm64" Win-arm64 \
        -DOFXMISC_ARM64X=ARM64 -DOFXMISC_ARM64X_DIR="$(w "$out/arm64x")"
    reuse_pocketfft "$out/build-arm64"
    # CFLAGS/CXXFLAGS: added to CMake's default flags (a -DCMAKE_CXX_FLAGS would replace them)
    CFLAGS=-arm64EC CXXFLAGS=-arm64EC build "$out/build-arm64x" "$out/install" Win-arm64ec \
        -DOFXMISC_ARM64X=ARM64EC -DOFXMISC_ARM64X_DIR="$(w "$out/arm64x")" "${pocketfft[@]}"
    # one bundle with both: Win-arm64ec (Arm64X) and Win-arm64 (ARM64)
    for i in install install-denoisesharpen install-noop; do
        [ -d "$out/install-arm64${i#install}" ] || continue # (--no-standalone)
        for b in "$out/install-arm64${i#install}/OFX/Plugins"/*.ofx.bundle; do
            cp -R "$b/Contents/Win-arm64" "$out/$i/OFX/Plugins/$(basename "$b")/Contents/"
        done
    done
fi

if [ -n "$osmesa" ]; then
    # Shadertoy alone, with OSMesa: its CMake config (OSMESA_PATH) and the /MT CRT of the options,
    # which CMake checks against the archive's (OSMesa_MSVC_RUNTIME_LIBRARY)
    b=$out/build-shadertoy-osmesa start=$SECONDS
    echo "::group::$b"
    cmake -S . -B "$b" "${options[@]}" -DBUILD_MISC=OFF -DBUILD_CIMG_PLUGINS=OFF -DOFXMISC_STANDALONE_BUNDLES= \
        -DUSE_OSMESA=ON -DOSMESA_PATH="$(w "$osmesa/osmesa")" -DOSMESA_LICENSES_DIR="$(w "$osmesa/licenses")"
    tr -d '\r' < "$b/CMakeCache.txt" | grep -x 'USE_OSMESA:BOOL=ON' > /dev/null || { echo "ERROR: $b: USE_OSMESA is not ON"; exit 1; }
    check_x86_64_v2 "$b"
    cmake --build "$b" -j4
    cmake --install "$b" --prefix "$(w "$out/install-shadertoy-osmesa")" --component Shadertoy
    mkdir -p "$out/symbols/Shadertoy-OSMesa/Win64"
    find "$b" -name '*.pdb' -not -path '*/CMakeFiles/*' -exec cp {} "$out/symbols/Shadertoy-OSMesa/Win64/" \;
    echo "::endgroup::"
    echo "$b: built in $(( (SECONDS - start) / 60 )) min $(( (SECONDS - start) % 60 )) s"
fi

if [ -n "$expat" ]; then
    echo "::group::$out/build-hostdemo"
    cmake -S . -B "$out/build-hostdemo" "${options[@]}" -DOFX_BUILD_HOSTDEMO=ON -DCMAKE_PREFIX_PATH="$(w "$expat")" "${pocketfft[@]}"
    cmake --build "$out/build-hostdemo" --target hostDemo -j4
    cmake --install "$out/build-hostdemo" --prefix "$(w "$out/hostdemo")" --component hostDemo
    cp "$expat"/bin/*expat*.dll "$out/hostdemo/bin/"
    # hostDemo.exe has the static CRT (/MT), but vcpkg's expat DLL imports the MSVC runtime DLLs
    # (/MD): copy the ones that a binary of hostdemo/bin imports from this Visual Studio's x64
    # redist folder, so that hostdemo/bin also runs where the x64 runtime is not installed (the
    # emulated smoke test on windows-11-arm, nightly.yml)
    redist=$(cygpath -u "${VCToolsRedistDir:?VCToolsRedistDir is not set: not an MSVC environment}")
    for f in "$out/hostdemo/bin"/*.exe "$out/hostdemo/bin"/*.dll; do
        dumpbin -nologo -dependents "$(cygpath -w "$f")" | tr -d '\r' |
            awk 'tolower($1) ~ /^(vcruntime|msvcp|concrt)[0-9_]*\.dll$/ {print tolower($1)}'
    done | sort -u | while read -r dll; do
        src=$(find "$redist/x64" -path '*Microsoft.VC*.CRT/*' -iname "$dll" | head -n 1)
        [ -n "$src" ] || { echo "ERROR: $dll (imported by hostdemo/bin) not found in $redist/x64" >&2; exit 1; }
        echo "hostdemo/bin: $dll from ${src#"$redist"/}"
        cp "$src" "$out/hostdemo/bin/"
    done
    ls "$out/hostdemo/bin"
    echo "::endgroup::"
fi

# Check each binary: its folder, its machine type, and that it imports no MSVC runtime DLL.
status=0 n=0
while IFS= read -r f; do
    n=$((n + 1))
    dir=$(basename "$(dirname "$f")")
    headers=$(dumpbin -nologo -headers "$(cygpath -w "$f")" | tr -d '\r')
    # (a here-string, not printf |: grep -m1 stops reading at its first match, and under pipefail
    # a printf killed by SIGPIPE would fail the substitution and stop the script under set -e)
    machine=$(grep -m1 ' machine (' <<< "$headers" | sed 's/^ *//; s/ *$//')
    deps=$(dumpbin -nologo -dependents "$(cygpath -w "$f")" | tr -d '\r' |
           awk '/following (delay load )?dependencies/ {d = 1; next} /Summary/ {d = 0} d && tolower($1) ~ /\.dll$/ {print $1}' |
           sort -u)
    echo "${f#"$out"/}: $machine; imports $(printf '%s\n' "$deps" | tr '\n' ' ')"
    case "$dir:$machine" in
        "Win64:8664 machine (x64)") ;;
        "Win-arm64:AA64 machine (ARM64)") ;;
        "Win-arm64ec:AA64 machine (ARM64) (ARM64X)") ;;
        *) echo "ERROR: $f: unexpected machine for $dir: $machine"; status=1 ;;
    esac
    if printf '%s\n' "$deps" | grep -i -E '^(vcruntime|msvcp|vcomp|concrt|ucrtbase|api-ms-win-crt-)'; then
        echo "ERROR: $f imports the MSVC runtime DLLs above (it must be built with /MT)"
        status=1
    fi
done < <(find "$out/install" "$out/install-denoisesharpen" "$out/install-noop" ${osmesa:+"$out/install-shadertoy-osmesa"} \
             -path '*.ofx.bundle/Contents/Win*/*.ofx' | sort)
# x64: 5 (Misc, CImg, Shadertoy, DenoiseSharpen, NoOp; 3 with --no-standalone), plus the OSMesa
# Shadertoy with --osmesa; arm64x: twice as many (Win-arm64ec and Win-arm64 of each)
expected=5
[ -n "$standalone" ] || expected=3
[ "$arch" = x64 ] || expected=$((expected * 2))
[ -z "$osmesa" ] || expected=$((expected + 1))
if [ "$n" != "$expected" ]; then
    echo "ERROR: $n binaries, expected $expected"
    status=1
fi
# one .pdb per binary, for the crash dumps
npdb=$(find "$out/symbols" -name '*.pdb' | wc -l)
echo "symbols: $npdb .pdb files: $(cd "$out/symbols" && find . -name '*.pdb' | sort | tr '\n' ' ')"
if [ "$npdb" != "$n" ]; then
    echo "ERROR: $npdb .pdb files for $n binaries"
    status=1
fi
find "$out/install" "$out/install-denoisesharpen" "$out/install-noop" ${osmesa:+"$out/install-shadertoy-osmesa"} \
    -maxdepth 5 -path '*.ofx.bundle/Contents/*' -type d -name 'Win*' | sed "s|^$out/||" | sort
exit $status
