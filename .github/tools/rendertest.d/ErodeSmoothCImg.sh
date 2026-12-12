# shellcheck shell=bash
# The renders of ErodeSmoothCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ErodeSmoothCImg (obsolete, hidden from the menus) still loads and renders
    "CImgErodeSmooth obsolete|net.sf.cimg.CImgErodeSmooth|filter|float|notidentity+changed:Source||-i Source=checker:8 -i Mask=none size=5,5"

    # ErodeSmoothCImg leaves the impulse at (32, 24) unchanged with box widths of 1 or less (Quadratic, the
    # default; x: 1/PAR) and with Gaussian sizes below 0.24 (Quasi-Gaussian; x: 0.23/PAR); with sizes of
    # different signs, y is not processed: size 5,-5 does not dilate the impulse in y, so (32, 23) stays black
    "CImgErodeSmooth size 1 quadratic|net.sf.cimg.CImgErodeSmooth|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=1,1 --frames 0 --window 32,24,33,25"
    "CImgErodeSmooth size 0.23 quasi-gaussian|net.sf.cimg.CImgErodeSmooth|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=0.23,0.23 filter=0 --frames 0 --window 32,24,33,25"
    "CImgErodeSmooth signs differ|net.sf.cimg.CImgErodeSmooth|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=5,-5 filter=2 --frames 0 --window 32,23,33,24"
)
