# shellcheck shell=bash
# The renders of DenoiseCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgDenoise mask 1|net.sf.cimg.CImgDenoise|filter|float|tol=1e-5+mean=0.2968791,0.2968791,0.2968791,1+max=0.7555556,0.7555556,0.7555556,1||-i Mask=solid:1,1,1,1 -i Source=file:bilat.pfm sigma_r=1"
    "CImgDenoise mask 1.5|net.sf.cimg.CImgDenoise|filter|float|tol=1e-5+mean=0.2968791,0.2968791,0.2968791,1+max=0.7555556,0.7555556,0.7555556,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:bilat.pfm sigma_r=1"
    "CImgDenoise mask -0.5|net.sf.cimg.CImgDenoise|filter|float|tol=1e-5+mean=0.296875,0.296875,0.296875,1+max=1,1,1,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=file:bilat.pfm sigma_r=1"
    "CImgDenoise 2 mask 1.5|net.sf.cimg.CImgDenoise|filter|float|tol=1e-5+mean=0.2968811,0.2968811,0.2968811,1+max=0.8375,0.8375,0.8375,1||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:bilat.pfm sigma_r=1"
)
