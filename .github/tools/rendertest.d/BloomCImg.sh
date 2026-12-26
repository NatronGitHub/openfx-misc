# shellcheck shell=bash
# The renders of BloomCImg, sourced by rendertest.sh (see the format of its test
# list there). Bloom shares the blur of BlurCImg (blurStage in CImg/Blur/CImgBlur.cpp): it averages Count
# blurs of the image, of sizes Size, Size * Ratio, Size * Ratio^2...
tests+=(
    # Size 0 (the default) is an identity; another size changes the image (Count 5, Ratio 2, Quasi-Gaussian,
    # Nearest boundary: the defaults)
    "CImgBloom defaults|net.sf.cimg.CImgBloom|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=checker:8 -i Mask=none"
    "CImgBloom size 5|net.sf.cimg.CImgBloom|filter|float|nonconst+changed:Source||-i Source=checker:8 -i Mask=none size=5,5"
    # a constant image stays constant (each blur sums to 1, and the Nearest boundary repeats the edges)
    "CImgBloom size 5 solid|net.sf.cimg.CImgBloom|filter|float|notidentity+tol=1e-5+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=5,5"
    # On the impulse, blurred in y only (x size 0), with Box (filter 2): a box of N pixels has the centre
    # 1/N, and Bloom averages those of its blurs. Count 1 is the blur alone: 1/5; Count 2: (1/5 + 1/10)/2;
    # Count 3: (1/5 + 1/10 + 1/20)/3; Ratio 3, Count 2: (1/5 + 1/15)/2. Count 1 with the default
    # Quasi-Gaussian, Deriche's order-0 recursive filter: sigma = 5/2.4 (the Size hint), alpha = 1.695/sigma,
    # and the centre k = (1 - e^-alpha)^2 / (1 + 2 alpha e^-alpha - e^-2alpha) = 0.2032801.
    "CImgBloom box impulse count 1|net.sf.cimg.CImgBloom|filter|float|tol=1e-6+mean=0.2,0.2,0.2,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,5 filter=2 bloomCount=1 --frames 0 --window 32,24,33,25"
    "CImgBloom box impulse count 2|net.sf.cimg.CImgBloom|filter|float|tol=1e-6+mean=0.15,0.15,0.15,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,5 filter=2 bloomCount=2 --frames 0 --window 32,24,33,25"
    "CImgBloom box impulse count 3|net.sf.cimg.CImgBloom|filter|float|tol=1e-6+mean=0.1166667,0.1166667,0.1166667,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,5 filter=2 bloomCount=3 --frames 0 --window 32,24,33,25"
    "CImgBloom box impulse ratio 3|net.sf.cimg.CImgBloom|filter|float|tol=1e-6+mean=0.1333333,0.1333333,0.1333333,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,5 filter=2 bloomCount=2 bloomRatio=3 --frames 0 --window 32,24,33,25"
    "CImgBloom impulse count 1|net.sf.cimg.CImgBloom|filter|float|tol=1e-6+mean=0.2032801,0.2032801,0.2032801,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,5 bloomCount=1 --frames 0 --window 32,24,33,25"
    # a tile is the same region of the full render, with Box (the Quasi-Gaussian has an infinite support,
    # see BlurCImg's tile)
    "CImgBloom box tile|net.sf.cimg.CImgBloom|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=5,5 filter=2 bloomCount=3 --frames 0 --window 100,100,300,250"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 4 extrapolates the effect
    "CImgBloom mask 1|net.sf.cimg.CImgBloom|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=0.7950082,0.7950082,0.7950082,0.7950082||-i Mask=solid:1,1,1,1 -i Source=checker:8 size=5,5"
    "CImgBloom mask 1.5|net.sf.cimg.CImgBloom|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=0.7950082,0.7950082,0.7950082,0.7950082||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=checker:8 size=5,5"
    "CImgBloom mask -0.5|net.sf.cimg.CImgBloom|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=1,1,1,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=checker:8 size=5,5"
    "CImgBloom 4 mask 1.5|net.sf.cimg.CImgBloom|filter|float|tol=1e-5+mean=0.5,0.5,0.5,0.5+max=0.8194887,0.8194887,0.8194887,0.8194887||-m 4 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=checker:8 size=5,5"

    # the masked-out margin of an expanded RoD is black outside the source, with the Nearest boundary (the
    # default), as in the full render (CImgFilter.h; see BlurCImg.sh)
    "CImgBloom masked-out margin tile|net.sf.cimg.CImgBloom|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=5,5 expandRoD=1 --frames 0 --window 99,104,101,120"
    "CImgBloom 4 masked-out margin tile|net.sf.cimg.CImgBloom|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-m 4 -i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=5,5 expandRoD=1 --frames 0 --window 99,104,101,120"
    "CImgBloom 3 masked-out margin tile|net.sf.cimg.CImgBloom|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-m 3 -i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=5,5 expandRoD=1 --frames 0 --window 99,104,101,120"
)
