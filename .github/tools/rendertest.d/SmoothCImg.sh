# shellcheck shell=bash
# The renders of SmoothCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # symmetric_eigen() on the rank-deficient structure tensors of flat images and ramps
    # (GreycLab/gmic#221: NaN eigenvectors when the compiler contracts to FMAs): no NaN
    # output pixels (the float outputs are checked for NaN)
    "CImgSmooth flat|net.sf.cimg.CImgSmooth|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgSmooth ramp|net.sf.cimg.CImgSmooth|filter|float|mean=0.5,0.5,0.5,0.5+nonconst||-i Source=ramp -i Mask=none"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgSmooth mask 1|net.sf.cimg.CImgSmooth|filter|float|tol=1e-5+mean=0.500002,0.500002,0.500002,0.5+max=0.9977565,0.9977565,0.9977565,0.9993055||-i Mask=solid:1,1,1,1 -i Source=ramp"
    "CImgSmooth mask 1.5|net.sf.cimg.CImgSmooth|filter|float|tol=1e-5+mean=0.500002,0.500002,0.500002,0.5+max=0.9977565,0.9977565,0.9977565,0.9993055||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=ramp"
    "CImgSmooth mask -0.5|net.sf.cimg.CImgSmooth|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=0.9993055,0.9993055,0.9993055,0.9993055||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=ramp"
    "CImgSmooth 2 mask 1.5|net.sf.cimg.CImgSmooth|filter|float|tol=1e-5+mean=0.500003,0.500003,0.500003,0.5+max=0.996982,0.996982,0.996982,0.9993055||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=ramp"
)
