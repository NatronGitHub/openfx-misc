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

    # The reference (un)premult rule (openfx-supportext#414) through the two-input CImg path (CImgOperator.h): with
    # (Un)premult, Image's colour is divided by its alpha only where it is in (0, 1), filtered (with a constant Guide,
    # a smoothing across pefin's stripes) and multiplied back by that alpha, and the output alpha is Image's alpha,
    # unchanged: 0.59375 on the 64x48 input, 0 elsewhere in the 720x576 frame, which BilateralGuided renders whole (no
    # tiles), a mean of 0.0043981. The 1e-8 stripe divides its colour by 1e-8, which the smoothing spreads to the
    # other stripes. Version 2 (and released projects) keep the legacy rule: the alpha is filtered with the colour (a
    # mean of 0.0046934 instead of 0.0043981), and the colour stays small.
    "CImgBilateralGuided unpremult|net.sf.cimg.CImgBilateralGuided|general|float|tol=1e-9+rtol=2e-3+mean=3741.03,7482.06,11223.1,0.0043981481||-i Source=file:pe.pfm+pefin.alpha.pfm -i Guide=solid:0.5,0.5,0.5,1 premult=1 --frames 0"
    "CImgBilateralGuided 2 unpremult|net.sf.cimg.CImgBilateralGuided|general|float|tol=1e-9+rtol=2e-3+mean=0.00069682,0.0013936,0.0020905,0.0046934||-m 2 -i Source=file:pe.pfm+pefin.alpha.pfm -i Guide=solid:0.5,0.5,0.5,1 premult=1 --frames 0"
)
