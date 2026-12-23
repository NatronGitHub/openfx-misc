# shellcheck shell=bash
# The renders of RollingGuidanceCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # RollingGuidance removes the details smaller than sigma_s: with the default 10 it removes the
    # 4-pixel line too, so 2 here
    "CImgRollingGuidance edge|net.sf.cimg.CImgRollingGuidance|filter|float|tol=0.001+mean=0.297,0.297,0.297,1+max=1,1,1,1+range=0.24,1.001||-i Source=file:bilat.pfm -i Mask=none sigma_r=0.1 sigma_s=2"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgRollingGuidance mask 1|net.sf.cimg.CImgRollingGuidance|filter|float|tol=1e-5+mean=0.2968714,0.2968714,0.2968714,1+max=0.727855,0.727855,0.727855,1||-i Mask=solid:1,1,1,1 -i Source=file:bilat.pfm sigma_r=1 sigma_s=2"
    "CImgRollingGuidance mask 1.5|net.sf.cimg.CImgRollingGuidance|filter|float|tol=1e-5+mean=0.2968714,0.2968714,0.2968714,1+max=0.727855,0.727855,0.727855,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:bilat.pfm sigma_r=1 sigma_s=2"
    "CImgRollingGuidance mask -0.5|net.sf.cimg.CImgRollingGuidance|filter|float|tol=1e-5+mean=0.296875,0.296875,0.296875,1+max=1,1,1,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=file:bilat.pfm sigma_r=1 sigma_s=2"
    "CImgRollingGuidance 2 mask 1.5|net.sf.cimg.CImgRollingGuidance|filter|float|tol=1e-5+mean=0.2968696,0.2968696,0.2968696,1+max=0.7816327,0.7816327,0.7816327,1||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:bilat.pfm sigma_r=1 sigma_s=2"
)
