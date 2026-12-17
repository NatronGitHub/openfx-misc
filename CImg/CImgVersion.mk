# For CImg.h versions,
# see https://github.com/dtschump/CImg/commits/master/CImg.h
# This file is read by cmake/OFXMiscCImg.cmake and .github/tools/check-cimg-patches.sh, which
# compares its "NAME=value" lines with those of openfx-gmic's gmic_sources.txt (or its Makefile,
# before openfx-gmic #263). There is no make build any more; the .mk name is kept.
#
# commit a841cc3080ee7bc00c5781e94b7f06c2920453ac is CImg 2.2.3+
# commit 4d54d452896fdf9347af68d3854f98f4986eea4c is CImg 2.3.1
# commit 548744b47c9316f656c4bdd1206e78646226c6be is CImg 2.3.3
# commit 0c333883a9d16d007e2db6a1792c97aeb2021b51 is CImg 2.6.1
# commit f3d1a1a0684f14ec2d7ab2bbc7b59863b2d9b9e2 is CImg 2.6.2
# commit bd64cb5415f127e62f390ed57e22bc752a77a549 is CImg 2.6.5
# commit 54779282070f1e2e38b5b9c2c652822f9f74412b is CImg 2.6.6
# commit 17c15abb5b49208731e2dd5cd45958dc13603779 is CImg 2.6.7
# commit 81a66d06d29763641ae533451543fa60d07f3a66 is CImg 2.7.0
# commit a3b57fe7f0cfbf84635e3070fc3c896b25ff6c5f is CImg 2.7.2
# commit 3efdd8fb35e76873edcb01f9c30af762aeccb97a is CImg 2.7.4
# commit 39215451d0b839b4e72d32afb15ea69701a7f4eb is CImg 2.8.0
# commit 530715cfe254d325cf8cec345210d9935fe4cf50 is CImg 2.8.1
# commit b29d5cb0ed4ca3d94ceae31232668f646c9e45a9 is CImg 2.8.2
# commit 12f1fac5dc1221eca3c0ecdca7bd77da7392ddbb is CImg 2.8.3
# commit 9e01d8868613bf31e305044d8e2e9d9f0217f030 is CImg 2.8.4
# commit 89b9d062ec472df3d33989e6d5d2a8b50ba0775c is CImg 2.9.0
# commit c0becdf881b0f3e2445975cac01c2422170d1fd9 is CImg 2.9.7
# commit b33dcc8f9f1acf1f276ded92c04f8231f6c23fcd is CImg 2.9.9
# commit 81f0dd58ac6a178e8d2d20153827af76fe65357a is CImg 4.0.7 (tag v.4.0.7)
# commit 1a9fef439d17b73d9af8d8e59b65df9c989fde7a is CImg 4.0.8 (tag v.4.0.8)
# commit 5a359b5b840892c49e97880ce691317163347f95 is CImg 4.1.0 (tag v.4.1.0)
# commit 86d066da5377ce964e02b9edd589a1529266becb is CImg 4.1.1 (tag v.4.1.1; its CImg.h differs
#   from the one of gmic_4.1.1.tar.gz, CImg develop b57ce823, only in cimg_version: 410 at the tag)
CIMGVERSION=86d066da5377ce964e02b9edd589a1529266becb
# sha256 of the CImg.h of CIMGVERSION, as downloaded (before the patches): the CMake configure
# checks it, and fails before patching on a mismatch. Update it with CIMGVERSION.
CIMG_SHA256=e260a53cb85ff2dfd811e26665b48c939b0e52f21f03ef03dd9e5c16f076a7c3

# CImg.h is patched with the same scripts as NatronGitHub/openfx-gmic, which uses the same CImg
# version (the CImg.h of its GMICVER tarball), so that both get the same CImg code: the scripts in
# CImg/patches/ are verbatim copies of openfx-gmic's patches/cimg-*.sh (and, for pocketfft,
# patches/pocketfft-*.sh, see POCKETFFT_PATCHES below) at the openfx-gmic commit
# CIMG_PATCHES_FROM. openfx-gmic is the source of truth: fix or update the scripts there, then copy
# them again and update CIMG_PATCHES_FROM (.github/tools/check-cimg-patches.sh, run weekly, reports
# a drift). They are applied in the order of CIMG_PATCHES, as in openfx-gmic's gmic_sources.txt
# (or its Makefile, before openfx-gmic #263), whatever the FFT: CImg.h is the same for every FFT.
# Changing CIMGVERSION, CIMG_PATCHES_FROM or the patches downloads and patches CImg.h again
# (CImg.h.version records them).
# - cimg-omp-rand.sh: the random numbers of rand(), noise() and the math parser in OpenMP loops
#   do not depend on thread scheduling (NatronGitHub/openfx-gmic#44, local fix)
# - cimg-equalize-bins.sh: equalize() looks each value up in the histogram bin it was counted in
#   (it read one bin lower), and leaves the values outside [vmin, vmax] and NaN unchanged
#   (GreycLab/CImg#516, NatronGitHub/openfx-gmic#365)
# - cimg-patchmatch-grid.sh: matchpatch() (2D) can run in a fixed grid of tiles, so that its result
#   does not depend on the number of threads, when the hook cimg_matchpatch_grid() returns a grid
#   size; openfx-misc does not define the hook (0 by default: CImg's code, unchanged), and no
#   plug-in here calls matchpatch() (NatronGitHub/openfx-gmic#396)
# - cimg-merge-ordered.sh: a parallel fill() or eval() whose expression uses the math parser's
#   merge() (e.g. CImgExpression's "*...end(merge(S,+))") runs in at most 64 chunks (fewer for very
#   few pixels, or for more than 2^18 merged values), whatever the number of threads, and merges
#   their values in chunk order, so that its result is the same at each render and for any number
#   of threads. A build without OpenMP (MSVC; this repository's UCRT64 builds, and its macOS CI,
#   release and weekly release builds, configured with OFX_USE_OPENMP=OFF; a default CMake build
#   on macOS links libomp) runs the same chunks one after the other, so that it gives the same
#   result as a build with OpenMP (cimg_use_openmp: Natron's packages on every platform, and this
#   repository's Linux builds). The hook cimg_mp_chunks_on() is not defined here, so this is
#   always on. A merged variable's start value then counts once per chunk, and begin_t() and
#   end_t() run once per chunk. Expressions without merge() are unchanged
#   (NatronGitHub/openfx-gmic#405, NatronGitHub/openfx-gmic#409, NatronGitHub/openfx-gmic#425)
# CImg 4.1.1 has the fix of cimg-run-realloc.sh (_fill() no longer reads the image freed when run()
# re-allocates G'MIC's image list, GreycLab/CImg#514; removed in openfx-gmic#355), and CImg 4.1.0
# the fixes of the other scripts that 4.0.8 needed (removed in openfx-gmic#329):
# vvar() and vargkth() with two arguments (GreycLab/CImg#501), the log1p, absmaxabs/minabs and
# '+', '-', '*', '/' fusions that rewrote the code of a variable (GreycLab/CImg#502,
# GreycLab/CImg#508), the vector assignments 'V = expr' and '(V) = expr' (GreycLab/CImg#505,
# GreycLab/CImg#511), same() writing into a live temporary (GreycLab/CImg#512), FFTW's
# fftw_cleanup_threads() at unload (GreycLab/CImg#500), and cimg_snprintf() with MSVC
# (GreycLab/CImg#507).
# cmake/OFXMiscCImg.cmake reads these variables: keep each on one line, as a plain "NAME=value"
# assignment. A patch list (CIMG_PATCHES, POCKETFFT_PATCHES) may be empty ("CIMG_PATCHES=", e.g.
# after a bump that makes all its patches unnecessary), as in openfx-gmic, but its line must be
# there.
CIMG_PATCHES_FROM=dd6c593d3603e26a5be2271312fc3f6608acc724
CIMG_PATCHES=patches/cimg-omp-rand.sh patches/cimg-equalize-bins.sh patches/cimg-patchmatch-grid.sh patches/cimg-merge-ordered.sh

# pocketfft (FFT=pocketfft), C++ header-only version, at a pinned commit of its 'cpp' branch: the
# same commit and checksum as openfx-gmic's gmic_sources.txt (or its Makefile, before
# openfx-gmic #263)
POCKETFFTCOMMIT=2b80f5e8f323e5c5f5aa8f4f579265d9c364728d
POCKETFFT_SHA256=c24d4e4ad1bc3a4b58fe658b90f3675588d5cb73787fb728e439fa1135c1fe5d
# Local patches to pocketfft_hdronly.h, applied in order, the same as openfx-gmic's
# POCKETFFT_PATCHES (copies of its scripts at CIMG_PATCHES_FROM, as the CImg patches): none since
# 2b80f5e8, whose thread pool has no thread_local variables
# (https://github.com/mreineck/pocketfft/pull/3; macOS never unloads a binary that has one:
# https://github.com/NatronGitHub/openfx-misc/issues/449, why:
# https://github.com/NatronGitHub/openfx/issues/385). When it is empty, the configure uses the
# header unpatched and says so; it fails if the header it uses has thread_local (#449), patched or
# not. The configure applies the patches at each run to a copy of the downloaded header (kept
# unpatched as CImg/pocketfft_hdronly.h.orig, checked against POCKETFFT_SHA256), and writes
# CImg/pocketfft_hdronly.h when the result changed.
POCKETFFT_PATCHES=
