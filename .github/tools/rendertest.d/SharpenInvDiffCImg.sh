# shellcheck shell=bash
# The renders of SharpenInvDiffCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgSharpenInvDiff mask 1|net.sf.cimg.CImgSharpenInvDiff|filter|float|tol=1e-5+mean=0.3421689,0.3421689,0.3421689,1+max=1,1,1,1||-i Mask=solid:1,1,1,1 -i Source=file:bilat.pfm"
    "CImgSharpenInvDiff mask 1.5|net.sf.cimg.CImgSharpenInvDiff|filter|float|tol=1e-5+mean=0.3421689,0.3421689,0.3421689,1+max=1,1,1,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:bilat.pfm"
    "CImgSharpenInvDiff mask -0.5|net.sf.cimg.CImgSharpenInvDiff|filter|float|tol=1e-5+mean=0.296875,0.296875,0.296875,1+max=1,1,1,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=file:bilat.pfm"
    "CImgSharpenInvDiff 2 mask 1.5|net.sf.cimg.CImgSharpenInvDiff|filter|float|tol=1e-5+mean=0.3648159,0.3648159,0.3648159,1+max=1,1,1,1||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:bilat.pfm"
)
