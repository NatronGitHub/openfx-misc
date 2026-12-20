# shellcheck shell=bash
# The renders of FilterErodeCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # FilterErodeCImg: the alpha channel only by default; size 0 (box) is an identity; DilateCImg-like spread of
    # the impulse at (32, 24) with size -1 (box): the x weight of the next pixel is 2/PAR/2 + 0.5 - 1 = 0.9375
    "CImgFilterErode defaults|net.sf.cimg.CImgFilterErode|filter|float|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgFilterErode size 0|net.sf.cimg.CImgFilterErode|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none size=0,0"
    "CImgFilterErode dilate impulse x|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-4+mean=0.9375,0.9375,0.9375,1||-i Source=file:impulse.pfm -i Mask=none size=-1,-1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 31,24,32,25"

    # fractional sizes are not rounded: size -0.5 (box) is D = 2 in y, so the next pixel has the weight 0.5
    "CImgFilterErode dilate impulse 0.5 y|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-4+mean=0.5,0.5,0.5,1||-i Source=file:impulse.pfm -i Mask=none size=-0.5,-0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0 --window 32,23,33,24"
    "CImgFilterErode tile|net.sf.cimg.CImgFilterErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 filter=3 NatronOfxParamProcessR=1 --frames 0 --window 100,100,300,250"
    "CImgFilterErode scale 0.5 tile|net.sf.cimg.CImgFilterErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=3,1 filter=2 NatronOfxParamProcessR=1 --scale 0.5 --frames 0 --window 50,50,150,125"

    # FilterErodeCImg on values near the largest float (+-3.4e38; hostDemo rejects infinite inputs): the
    # weighted terms 1 - w*(1-v) and w*v stay finite and the centre weight 1 gives v itself, so the output is
    # the input (a NaN output pixel would fail hostDemo)
    "CImgFilterErode erode huge|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-6+rtol=1e-6+mean=-3.4e38,0.5,0.5,1||-i Source=solid:-3.4e38,0.5,0.5,1 -i Mask=none size=0.5,0.5 NatronOfxParamProcessR=1"
    "CImgFilterErode dilate huge|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-6+rtol=1e-6+mean=3.4e38,0.5,0.5,1||-i Source=solid:3.4e38,0.5,0.5,1 -i Mask=none size=-0.5,-0.5 NatronOfxParamProcessR=1"

    # the Gaussian weights, 2^(-(2d/D)^2) at the distance d, D = 2*|size|+1: the y neighbours of the impulse
    # at (32, 24), at sizes -2 and -4 (PIKColor's FilterErode2 at Size 10, FilterErode1 at Patch Black 1)
    "CImgFilterErode Gaussian dilate impulse size -2 d=1|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-4+mean=0.895,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=-2,-2 filter=3 NatronOfxParamProcessR=1 NatronOfxParamProcessA=0 --frames 0 --window 32,23,33,24"
    "CImgFilterErode Gaussian dilate impulse size -2 d=2|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-4+mean=0.6417,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=-2,-2 filter=3 NatronOfxParamProcessR=1 NatronOfxParamProcessA=0 --frames 0 --window 32,22,33,23"
    "CImgFilterErode Gaussian dilate impulse size -4 d=4|net.sf.cimg.CImgFilterErode|filter|float|tol=1e-4+mean=0.5783,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=-4,-4 filter=3 NatronOfxParamProcessR=1 NatronOfxParamProcessA=0 --frames 0 --window 32,20,33,21"
)
