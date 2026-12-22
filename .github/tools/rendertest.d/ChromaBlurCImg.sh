# shellcheck shell=bash
# The renders of ChromaBlurCImg, sourced by rendertest.sh (see the format of its test
# list there). ChromaBlur shares the blur of BlurCImg (blurStage in CImg/Blur/CImgBlur.cpp): it blurs the
# chromaticity (x, y) of CIE xyY (Rec. 709 primaries by default), and keeps the luminance Y.
tests+=(
    # Size 0 (the default) is an identity; another size changes a coloured image
    "CImgChromaBlur defaults|net.sf.cimg.CImgChromaBlur|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=checker:8 -i Mask=none"
    "CImgChromaBlur size 5|net.sf.cimg.CImgChromaBlur|filter|float|nonconst+changed:Source||-i Source=file:chromastep.pfm -i Mask=none size=5,5"
    # a grey ramp has the white point's chromaticity everywhere: it stays the same (its luminance is kept)
    "CImgChromaBlur grey ramp|net.sf.cimg.CImgChromaBlur|filter|float|notidentity+tol=1e-5+mean=0.5,0.5,0.5,1||-i Source=file:vramp32.pfm -i Mask=none size=5,5"
    # The red (0.8, 0.2, 0.2) and blue (0.2, 0.2, 0.8) halves of chromastep.pfm, with Box (filter 2) of size 5:
    # 4.6875 pixels along x (the size divided by hostDemo's PAR 16/15), the weights 0.84375, 1, 1, 1, 0.84375.
    # Column 31 (red) takes the chromaticity 2.84375/4.6875 of the red and 1.84375/4.6875 of the blue with the
    # red's luminance, column 32 (blue) the other way round; converted back to RGB with the Rec. 709 matrices
    # of SupportExt's ofxsLut.h (Lindbloom's 7-digit coefficients; matrices computed from the Rec. 709
    # primaries and D65 would move these values by up to 4e-5): (0.659470, 0.218349, 0.432276) and (0.412269,
    # 0.172284, 0.449150). Away from the edge, each half stays as it is.
    "CImgChromaBlur box edge red|net.sf.cimg.CImgChromaBlur|filter|float|tol=2e-6+mean=0.659470,0.218349,0.432276,1||-i Source=file:chromastep.pfm -i Mask=none size=5,5 filter=2 --frames 0 --window 31,24,32,25"
    "CImgChromaBlur box edge blue|net.sf.cimg.CImgChromaBlur|filter|float|tol=2e-6+mean=0.412269,0.172284,0.449150,1||-i Source=file:chromastep.pfm -i Mask=none size=5,5 filter=2 --frames 0 --window 32,24,33,25"
    "CImgChromaBlur box away from the edge|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-6+mean=0.8,0.2,0.2,1||-i Source=file:chromastep.pfm -i Mask=none size=5,5 filter=2 --frames 0 --window 0,0,28,48"
    # a tile is the same region of the full render, with Box (the default Gaussian is IIR: infinite support)
    "CImgChromaBlur box tile|net.sf.cimg.CImgChromaBlur|filter|float|nonconst+tile||-i Source=file:chromastep.pfm -i Mask=none size=5,5 filter=2 --frames 0 --window 20,10,44,30"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 renders as a
    # mask of 1, a mask of -0.5 as the source; the obsolete version 4 extrapolates the effect
    "CImgChromaBlur mask 1|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=0.5032113,0.1995808,0.4946923,1+max=0.8,0.2183596,0.8000001,1||-i Mask=solid:1,1,1,1 -i Source=file:chromastep.pfm size=5,5"
    "CImgChromaBlur mask 1.5|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=0.5032113,0.1995808,0.4946923,1+max=0.8,0.2183596,0.8000001,1||-i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:chromastep.pfm size=5,5"
    "CImgChromaBlur mask -0.5|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=0.5,0.2,0.5,1+max=0.8,0.2,0.8,1||-i Mask=solid:-0.5,-0.5,-0.5,-0.5 -i Source=file:chromastep.pfm size=5,5"
    "CImgChromaBlur 4 mask 1.5|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=0.5048169,0.1993711,0.4920384,1+max=0.8,0.2275394,0.8000002,1||-m 4 -i Mask=solid:1.5,1.5,1.5,1.5 -i Source=file:chromastep.pfm size=5,5"
)
