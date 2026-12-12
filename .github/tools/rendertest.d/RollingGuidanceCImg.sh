# shellcheck shell=bash
# The renders of RollingGuidanceCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # RollingGuidance removes the details smaller than sigma_s: with the default 10 it removes the
    # 4-pixel line too, so 2 here
    "CImgRollingGuidance edge|net.sf.cimg.CImgRollingGuidance|filter|float|tol=0.001+mean=0.297,0.297,0.297,1+max=1,1,1,1+range=0.24,1.001||-i Source=file:bilat.pfm -i Mask=none sigma_r=0.1 sigma_s=2"
)
