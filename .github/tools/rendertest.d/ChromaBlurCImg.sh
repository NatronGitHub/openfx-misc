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
    # An infinite colour (pixel (0,0) of infsrc.pfm unpremultiplies to (inf, 0.5, 0.25), of infopp.pfm to (-inf, inf,
    # 0.25)) has the chromaticity of the finite colours along its ray, the limit of x = X/(X+Y+Z) (it was NaN, which
    # the blur spread to its neighbours). Its neighbours render as they do when pixel (0,0) is the finite colour
    # (3e38, 5e-4, 2.5e-4), or (-3e38, 3e38, 2.5e-4), without Unpremult (within 4e-7: the means are those renders'),
    # and the pixel itself, of infinite luminance, gets the signs of the limit of its blurred chromaticity.
    "CImgChromaBlur infinite colour, box, neighbours|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=0.3829839,0.2140784,0.2140784,1||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 size=5,5 filter=2 --frames 0 --window 1,0,3,2"
    "CImgChromaBlur infinite colour, box, the pixel|net.sf.cimg.CImgChromaBlur|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 size=5,5 filter=2 --frames 0 --window 0,0,1,1"
    "CImgChromaBlur opposite infinities, box, neighbours|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=0.0190624,0.3264711,0.1727667,1||-i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 size=5,5 filter=2 --frames 0 --window 1,0,3,2"
    "CImgChromaBlur opposite infinities, box, the pixel|net.sf.cimg.CImgChromaBlur|filter|float|max=-inf,inf,inf,0.001||-i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 size=5,5 filter=2 --frames 0 --window 0,0,1,1"
    # the default Gaussian (IIR: every pixel gets a weight of pixel (0,0)): every column but the first (pixel (0,0) is
    # in it)
    "CImgChromaBlur infinite colour, Gaussian|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=0.5043351,0.5038692,0.5038691,1||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 size=5,5 --frames 0 --window 1,0,64,48"
    # A finite colour whose X + Y + Z overflows the float range, a uniform (3e38, 3e38, 3e38): its chromaticity is its
    # true ratio (it was 0, so that the image became -inf, +inf and a finite blue), and Y / y overflows too, so the
    # inverse computes in double: the image is unchanged, within the rounding of the conversions
    "CImgChromaBlur finite colour beyond the float range|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-6+rtol=1e-5+mean=3e38,3e38,3e38,1||-i Source=solid:3e38,3e38,3e38,1 -i Mask=none size=5,5 --frames 0"
    # Opposite infinities whose weights in X + Y + Z nearly cancel: (0.5, -inf, inf) from infcan.pfm, where green and
    # blue weigh 1.1919 and 1.2029 in the sum, so that its leading term is 0.011 M and the chromaticity is the large
    # but finite limit (-16.1, -58.5), the chromaticity of the finite colours along that ray. Its neighbours render as
    # when pixel (0,0) is the finite (5e-4, -3e38, 3e38) without Unpremult (within 6e-8), and the pixel gets the
    # signs of the limit of its blurred colour
    "CImgChromaBlur nearly cancelling infinities, box, neighbours|net.sf.cimg.CImgChromaBlur|filter|float|tol=1e-5+mean=-0.0110354,0.3949439,-0.4170146,1||-i Source=file:infcan.pfm+infsrc.alpha.pfm -i Mask=none premult=1 size=5,5 filter=2 --frames 0 --window 1,0,3,2"
    "CImgChromaBlur nearly cancelling infinities, box, the pixel|net.sf.cimg.CImgChromaBlur|filter|float|max=inf,-inf,inf,0.001||-i Source=file:infcan.pfm+infsrc.alpha.pfm -i Mask=none premult=1 size=5,5 filter=2 --frames 0 --window 0,0,1,1"
)
