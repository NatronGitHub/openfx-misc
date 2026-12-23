# shellcheck shell=bash
# The renders of GuidedCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgGuided mask 1|net.sf.cimg.CImgGuided|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=0.9813619,0.9813619,0.9813619,1||-i Mask=solid:1,1,1,1 -i Source=checker:8"
    "CImgGuided mask 1.5|net.sf.cimg.CImgGuided|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=0.9813619,0.9813619,0.9813619,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=checker:8"
    "CImgGuided mask -0.5|net.sf.cimg.CImgGuided|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=1,1,1,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=checker:8"
    "CImgGuided 2 mask 1.5|net.sf.cimg.CImgGuided|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=0.9720428,0.9720428,0.9720428,1||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=checker:8"
)
