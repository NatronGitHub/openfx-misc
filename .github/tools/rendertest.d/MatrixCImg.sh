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
)
