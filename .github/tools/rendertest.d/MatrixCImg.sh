# shellcheck shell=bash
# The renders of MatrixCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 1 extrapolates the effect
    "CImgMatrix3x3 mask 1|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-5+mean=0.5,1,1.5,2+max=0.5,1,1.5,2||-i Mask=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 matrix22=2"
    "CImgMatrix3x3 mask 1.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-5+mean=0.5,1,1.5,2+max=0.5,1,1.5,2||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,1 matrix22=2"
    "CImgMatrix3x3 mask -0.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-5+mean=0.25,0.5,0.75,1+max=0.25,0.5,0.75,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=solid:0.25,0.5,0.75,1 matrix22=2"
    "CImgMatrix3x3 1 mask 1.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-5+mean=0.625,1.25,1.875,2.5+max=0.625,1.25,1.875,2.5||-m 1 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=solid:0.25,0.5,0.75,1 matrix22=2"

    # The reference (un)premult rule (openfx-supportext#414), shared by the CImg filters (CImgFilter.h): with
    # (Un)premult, the alpha is left unchanged even with A checked, and the colour, (0.2, 0.4, 0.6) times 2 here, is
    # divided by the input alpha a only where it is in (0, 1), 1e-8 included, and multiplied back by it: black where
    # a <= 0 (-inf included), (0.4, 0.8, 1.2) everywhere else, where a >= 1, +inf and NaN too (pe.pfm with
    # pefin.alpha.pfm, one 8-column stripe per alpha, and peinf, peninf and penan.alpha.pfm on x < 32, 1 elsewhere: the
    # mean leaves NaN out). With Invert, by 1 - a. Version 1 multiplied the alpha by 2 too, the colour by that alpha,
    # and did not divide by 1e-8.
    "CImgMatrix3x3 unpremult, alpha -0.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0,0,0,-0.5||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 0,0,8,48"
    "CImgMatrix3x3 unpremult, alpha 0|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0,0,0,0||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 8,0,16,48"
    "CImgMatrix3x3 unpremult, alpha 1e-8|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.4,0.8,1.2,1e-8||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 16,0,24,48"
    "CImgMatrix3x3 unpremult, alpha 0.25|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.4,0.8,1.2,0.25||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 24,0,32,48"
    "CImgMatrix3x3 unpremult, alpha 1|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.4,0.8,1.2,1||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 40,0,48,48"
    "CImgMatrix3x3 unpremult, alpha 1.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.4,0.8,1.2,1.5||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 48,0,56,48"
    "CImgMatrix3x3 unpremult, alpha NaN|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.4,0.8,1.2,1||--nonfinite-inputs -i Source=file:pe.pfm+penan.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0"
    "CImgMatrix3x3 unpremult, alpha +inf|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.4,0.8,1.2,inf||--nonfinite-inputs -i Source=file:pe.pfm+peinf.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 0,0,32,48"
    "CImgMatrix3x3 unpremult, alpha -inf|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0,0,0,-inf||--nonfinite-inputs -i Source=file:pe.pfm+peninf.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 0,0,32,48"
    "CImgMatrix3x3 invert unpremult, alpha -0.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.4,0.8,1.2,-0.5||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 premultInvert=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 0,0,8,48"
    "CImgMatrix3x3 invert unpremult, alpha 1.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0,0,0,1.5||-i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 premultInvert=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 48,0,56,48"
    "CImgMatrix3x3 1 unpremult, alpha 0.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.8,1.6,2.4,1||-m 1 -i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 32,0,40,48"
    "CImgMatrix3x3 1 unpremult, alpha 1.5|eu.cimg.CImgMatrix3x3|filter|float|tol=1e-6+mean=0.8,1.6,2.4,3||-m 1 -i Source=file:pe.pfm+pefin.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 matrix22=2 --frames 0 --window 48,0,56,48"
)
