# shellcheck shell=bash
# The renders of BilateralCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # The bilateral filters on bilat.pfm (a white line on a textured grey, mean 0.296875): they
    # smooth the texture (0.2 to 0.3) and keep the line. The values (and tol=0.001) hold for CImg
    # 4.0.8 and for CImg 4.1.0's new bilateral grid (GreycLab/CImg ab3f97ce), whose pixels differ by
    # up to 2.2e-3 here (BilateralGuided). range= fails on an identity (the input's 0.2), max= on a
    # plain blur (a Gaussian of the same size gives 0.37 with sigma_s=10, 0.75 with 2), mean= on a
    # broken output.
    "CImgBilateral edge|net.sf.cimg.CImgBilateral|filter|float|tol=0.001+mean=0.297,0.297,0.297,1+max=1,1,1,1+range=0.245,1.001||-i Source=file:bilat.pfm -i Mask=none sigma_r=0.1"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 2 extrapolates the effect
    "CImgBilateral mask 1|net.sf.cimg.CImgBilateral|filter|float|tol=1e-5+mean=0.4976599,0.4976578,0.4976623,1+max=0.5425249,0.5414324,0.5487884,1||-i Mask=solid:1,1,1,1 -i Source=file:convsrc.pfm sigma_s=2 sigma_r=0.5 --frames 0"
    "CImgBilateral mask 1.5|net.sf.cimg.CImgBilateral|filter|float|tol=1e-5+mean=0.4976599,0.4976578,0.4976623,1+max=0.5425249,0.5414324,0.5487884,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:convsrc.pfm sigma_s=2 sigma_r=0.5 --frames 0"
    "CImgBilateral mask -0.5|net.sf.cimg.CImgBilateral|filter|float|tol=1e-5+mean=0.499512,0.4995031,0.4995063,1+max=0.9990089,0.9990089,0.9990089,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=file:convsrc.pfm sigma_s=2 sigma_r=0.5 --frames 0"
    "CImgBilateral 2 mask 1.5|net.sf.cimg.CImgBilateral|filter|float|tol=1e-5+mean=0.4967338,0.4967351,0.4967404,1+max=0.7446973,0.742156,0.745339,1||-m 2 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:convsrc.pfm sigma_s=2 sigma_r=0.5 --frames 0"
)
