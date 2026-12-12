# shellcheck shell=bash
# The renders of BilateralGuidedCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # The bilateral filters on bilat.pfm (a white line on a textured grey, mean 0.296875): they
    # smooth the texture (0.2 to 0.3) and keep the line. The values (and tol=0.001) hold for CImg
    # 4.0.8 and for CImg 4.1.0's new bilateral grid (GreycLab/CImg ab3f97ce), whose pixels differ by
    # up to 2.2e-3 here (BilateralGuided). range= fails on an identity (the input's 0.2), max= on a
    # plain blur (a Gaussian of the same size gives 0.37 with sigma_s=10, 0.75 with 2), mean= on a
    # broken output.
    "CImgBilateralGuided edge|net.sf.cimg.CImgBilateralGuided|general|float|tol=0.001+mean=0.297,0.297,0.297,1+max=1,1,1,1+range=0.245,1.001||-i Source=file:bilat.pfm -i Guide=file:bilat.pfm sigma_r=0.1"
)
