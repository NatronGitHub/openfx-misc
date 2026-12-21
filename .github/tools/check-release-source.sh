#!/bin/bash
# Check that a source tree (the built tag or branch) can be built and packaged by release.yml.
# release.yml takes its release tools (this script, rocky9-setup.sh, fetch-osmesa.sh,
# build-osmesa.sh, bundle-linux-libs.sh, unloadtest.sh, msvc-build.sh, check-x86-64-v2.sh,
# package-release.sh, .github/parameters/)
# from the workflow's own commit, and builds the source tree with its own CMakeLists.txt and test
# scripts (loadtest.sh, smoketest.sh, whose lists belong to its plug-ins): the source must have the
# CMake options, the test scripts and openfx's plugin-unload-test that release.yml uses, else the
# run fails here, before any build.
#
# Usage (from the top of the source tree): <tools>/check-release-source.sh
set -eo pipefail

status=0
for o in BUILD_MISC OFXMISC_STANDALONE_BUNDLES OSMESA_PKGCONFIG_STATIC OSMESA_LICENSES_DIR OFX_BUILD_HOSTDEMO; do
    if ! grep -q "$o" CMakeLists.txt; then
        echo "ERROR: $PWD/CMakeLists.txt has no $o option"
        status=1
    fi
done
for f in .github/tools/lib.sh .github/tools/loadtest.sh .github/tools/loadtest-arm64x.sh \
         .github/tools/smoketest.sh .github/tools/smoketest_lists.py .github/tools/ofxload.cpp; do
    if [ ! -f "$f" ]; then
        echo "ERROR: $PWD/$f not found"
        status=1
    fi
done
# release.yml's unload test (the release tools' unloadtest.sh) needs build/plugin-unload-test,
# which the source's CMakeLists.txt puts there (its "if(TARGET plugin-unload-test)" block, with
# openfx's target)
if ! grep -qF 'if(TARGET plugin-unload-test)' CMakeLists.txt; then
    echo "ERROR: $PWD/CMakeLists.txt does not build plugin-unload-test (no if(TARGET plugin-unload-test) block)"
    status=1
fi
# release.yml runs smoketest.sh with SMOKETEST_NO_TEST=1, and package-release.sh copies the
# pocketfft licence that CMake puts in CImg.ofx.bundle
if [ -f .github/tools/smoketest.sh ] && ! grep -q SMOKETEST_NO_TEST .github/tools/smoketest.sh; then
    echo "ERROR: $PWD/.github/tools/smoketest.sh has no SMOKETEST_NO_TEST"
    status=1
fi
if ! grep -qs Licence_pocketfft.txt CMakeLists.txt cmake/*.cmake; then
    echo "ERROR: the CMake files of $PWD do not put Licence_pocketfft.txt in CImg.ofx.bundle"
    status=1
fi
# the Windows MSVC builds: msvc-build.sh's Arm64X build (cmake/OFXMiscArm64X.cmake), and the load
# tests with an ofxload built by cl (loadtest.sh's OFXLOAD and LOADTEST_ARCHDIR)
if ! grep -qs OFXMISC_ARM64X CMakeLists.txt cmake/*.cmake; then
    echo "ERROR: the CMake files of $PWD have no OFXMISC_ARM64X (msvc-build.sh arm64x)"
    status=1
fi
# the MSVC OSMesa Shadertoy (msvc-build.sh --osmesa): the CMake config of osmesa-install's MSVC
# archive, with its CRT
if ! grep -q OSMesa_MSVC_RUNTIME_LIBRARY CMakeLists.txt; then
    echo "ERROR: $PWD/CMakeLists.txt has no MSVC OSMesa (find_package(OSMesa CONFIG), OSMesa_MSVC_RUNTIME_LIBRARY)"
    status=1
fi
# the x86-64-v2 build of the MSVC x64 bundles (msvc-build.sh: openfx's OFX_X86_64_V2)
if ! grep -qs OFX_X86_64_V2 openfx/cmake/OpenFX.cmake; then
    echo "ERROR: $PWD/openfx/cmake/OpenFX.cmake has no OFX_X86_64_V2 (msvc-build.sh x64)"
    status=1
fi
# the MSVC developer environment of release.yml's MSVC jobs: SupportExt's composite action, which
# they use from the source's SupportExt (./SupportExt/.github/actions/msvc-dev), not from the
# release tools
if [ ! -f SupportExt/.github/actions/msvc-dev/action.yml ]; then
    echo "ERROR: $PWD/SupportExt/.github/actions/msvc-dev/action.yml not found (the MSVC jobs' environment)"
    status=1
fi
for v in OFXLOAD LOADTEST_ARCHDIR; do
    if [ -f .github/tools/loadtest.sh ] && ! grep -q "$v" .github/tools/loadtest.sh; then
        echo "ERROR: $PWD/.github/tools/loadtest.sh has no $v"
        status=1
    fi
done
if [ $status != 0 ]; then
    echo "ERROR: this source predates the release tooling of this workflow (openfx-misc#173): build a"
    echo "newer tag, or run the release.yml of a ref that matches it"
fi
exit $status
