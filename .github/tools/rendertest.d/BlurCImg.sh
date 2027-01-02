# shellcheck shell=bash
# The renders of BlurCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    "CImgBlur|net.sf.cimg.CImgBlur|filter|float|nonconst+changed:Source||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0"
    "CImgBlur expandRoD|net.sf.cimg.CImgBlur|filter|float|nonconst+changed:Source||-i Source=checker:8 -i Mask=none size=5,5"
    "CImgBlur scale 0.5|net.sf.cimg.CImgBlur|filter|float|mean=0.497,0.497,0.497,0.497||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0 --scale 0.5"

    # filter=2: Box (FIR). The default IIR filters have an infinite support, so
    # their tiles differ slightly (up to 0.003) from the full render.
    "CImgBlur tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0 filter=2 --frames 0 --window 100,100,300,250"
    "CImgBlur alpha threshold|net.sf.cimg.CImgBlur|filter|float|notidentity+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none alphaThreshold=0.6 filter=2"
    "CImgBlur size 0|net.sf.cimg.CImgBlur|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none alphaThreshold=0.6"

    # Blur, Laplacian, Sharpen and Soften 5 (#312, #313): the default FIR Gaussian, w(i) = 2^(-(2i/size)^2) for
    # |i| <= 1.5*size, normalized; on the impulse, blurred in y only (x size 0): the centre is w(0), 1/1.125 for
    # size 1, 0.093968 for size 10. Below size 2/3 the FIR Gaussian does nothing (an identity); the IIR Gaussian
    # of version 4 blurs from size 0.24. Sharpen and Soften 5 add Amount times the difference d = 1 - w(0),
    # with its magnitude reduced by the Minimum and clamped to the Maximum; version 4 adds Amount times d.
    "CImgBlur FIR impulse|net.sf.cimg.CImgBlur|filter|float|tol=1e-4+mean=0.093968,0.093968,0.093968,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,10 --frames 0 --window 32,24,33,25"
    # a negative Size (#578: -1000..1000) is its magnitude
    "CImgBlur FIR impulse, size -10|net.sf.cimg.CImgBlur|filter|float|tol=1e-4+mean=0.093968,0.093968,0.093968,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,-10 --frames 0 --window 32,24,33,25"
    "CImgBlur FIR small|net.sf.cimg.CImgBlur|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=0.5,0.5"
    "CImgBlur 4 small|net.sf.cimg.CImgBlur|filter|float|notidentity+mean=0.25,0.5,0.75,0.5||-m 4 -i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none size=0.5,0.5"
    "CImgBlur FIR tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=5,5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur FIR tile derivatives|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=4,4 orderX=1 orderY=2 expandRoD=0 --frames 0 --window 100,100,300,250"

    # Quality: with a Quality, Box, Triangle and Quadratic (filter=2, 3, 4) are blurred on the image reduced by
    # an integer factor (8 at size 40, Quality 5; 6 at size 24, Quality 4), which reads two reduced pixels
    # more than the kernel: a tile must match the full render, also near the edges of an expanded RoD, with the
    # Nearest boundary, and at render scale 1/2
    "CImgBlur Box Quality tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 expandRoD=0 --frames 0 --window 100,100,300,250"
    # a negative Quality (#578: no hard range) is 0
    "CImgBlur Box Quality 0|net.sf.cimg.CImgBlur|filter|float|max=0.515125,0.515125,0.515125,0.515125+tol=1e-5||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=0 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Box Quality -5|net.sf.cimg.CImgBlur|filter|float|max=0.515125,0.515125,0.515125,0.515125+tol=1e-5||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=-5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Triangle Quality tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=3 quality=5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Quadratic Quality tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=4 quality=5 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Box Quality even tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=24,24 filter=2 quality=4 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Box Quality expandRoD tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 --frames 0 --window 0,0,200,150"
    "CImgBlur Quadratic Quality Nearest tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,20 filter=4 quality=5 boundary=1 --frames 0 --window 0,0,200,150"
    # Blur 5.1: the sampled Quadratic, the quadratic B-spline of knot spacing the size, reaches 1.5 times the size,
    # so it blurs from a size of 2/3, continuously across 1: on the impulse, blurred in y only, the centre is
    # 0.75 / (0.75 + (1.5 - 1/size)^2), 0.832192 at size 0.9 and 0.749925 at size 1.0001 (in 5.0, the identity
    # up to size 1, and 0.75 just above it); below 2/3, the identity.
    "CImgBlur Quadratic 0.9 impulse|net.sf.cimg.CImgBlur|filter|float|notidentity+tol=1e-4+mean=0.832192,0.832192,0.832192,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 filter=4 size=0,0.9 --frames 0 --window 32,24,33,25"
    "CImgBlur Quadratic 1.0001 impulse|net.sf.cimg.CImgBlur|filter|float|notidentity+tol=1e-4+mean=0.749925,0.749925,0.749925,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 filter=4 size=0,1.0001 --frames 0 --window 32,24,33,25"
    "CImgBlur Quadratic 0.6|net.sf.cimg.CImgBlur|filter|float|identity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=none filter=4 size=0.6,0.6"
    "CImgBlur Triangle Quality scale 0.5 tile|net.sf.cimg.CImgBlur|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=3 quality=5 --scale 0.5 --frames 0 --window 0,0,150,120"
    # An infinite value through the reduced blur (Size 15 above Quality 5: reduced by 3, an odd factor, whose block
    # centres fall on their reduced pixels) gives no NaN (#690): infmid's (32,24) unpremultiplies to +inf, and the
    # pixels next to where the blurred +inf ends keep their finite value (0 times +inf was NaN there)
    "CImgBlur Box Quality infinity|net.sf.cimg.CImgBlur|filter|float|max=inf,inf,inf,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 size=15,15 filter=2 quality=5 expandRoD=0 --frames 0"
    # (the first finite pixel left of the blurred +inf, which was NaN, keeps its value)
    "CImgBlur Box Quality infinity, finite edge|net.sf.cimg.CImgBlur|filter|float|tol=1e-5+mean=0.5,0.5,0.5,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 size=15,15 filter=2 quality=5 expandRoD=0 --frames 0 --window 22,24,23,25"
    "CImgBlur FIR Quality infinity|net.sf.cimg.CImgBlur|filter|float|max=inf,inf,inf,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 size=15,15 quality=5 expandRoD=0 --frames 0"
    # (with (Un)premult, the alpha is left unchanged, openfx-supportext#414: the blurred colour times the input alpha, 1)
    "CImgBlur FIR Quality infinity, finite edge|net.sf.cimg.CImgBlur|filter|float|tol=1e-5+mean=0.448950,0.448950,0.448950,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 size=15,15 quality=5 expandRoD=0 --frames 0 --window 7,24,8,25"
    # RGB and Alpha images (the GPU's sums hold 4 channels, whatever the image has: CImgBlurKernels.h), at full
    # resolution and reduced: each channel is blurred as in an RGBA image (the peaks of "mask 1.5" and "Box Quality 0")
    "CImgBlur RGB|net.sf.cimg.CImgBlur|filter|float|comps=RGB+max=0.893,0.893,0.893+tol=1e-3||--components rgba,rgb,alpha -i Source=checker:8#rgb -i Mask=solid:1,1,1,1 size=5,5 expandRoD=0"
    "CImgBlur RGB, Box Quality 0|net.sf.cimg.CImgBlur|filter|float|comps=RGB+max=0.515125,0.515125,0.515125+tol=1e-5||--components rgba,rgb,alpha -i Source=checker:8#rgb -i Mask=none size=40,40 filter=2 quality=0 expandRoD=0 --frames 0 --window 100,100,300,250"
    "CImgBlur Alpha|net.sf.cimg.CImgBlur|filter|float|comps=Alpha+max=0.893+tol=1e-3||--components rgba,rgb,alpha -i Source=checker:8#alpha -i Mask=solid:1,1,1,1 size=5,5 expandRoD=0"
    "CImgBlur Alpha, Box Quality 0|net.sf.cimg.CImgBlur|filter|float|comps=Alpha+max=0.515125+tol=1e-5||--components rgba,rgb,alpha -i Source=checker:8#alpha -i Mask=none size=40,40 filter=2 quality=0 expandRoD=0 --frames 0 --window 100,100,300,250"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 gives the blur (its
    # peak, 0.893), a mask of -0.5 the checker (in [0, 1]); unclamped, the peak is 0.84 and -0.5 leaves [0, 1]
    "CImgBlur mask 1.5|net.sf.cimg.CImgBlur|filter|float|range=0,1+max=0.893,0.893,0.893,0.893+tol=1e-3||-i Source=checker:8 -i Mask=solid:1.5,1.5,1.5,1.5 size=5,5 expandRoD=0"
    "CImgBlur mask -0.5|net.sf.cimg.CImgBlur|filter|float|range=0,1||-i Source=checker:8 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 size=5,5 expandRoD=0"
    # Fringe is computed on the unclamped mask, then Invert Mask, Mix and the clamp apply (on the GPU too: CI also
    # renders this case with OpenCL). The mask of -0.1 weighs (1 - 4 x -0.1 x 1.1) x 0.5 = 0.72: the peak is
    # 1 - 0.72 x (1 - 0.893) = 0.923 (0.946 with a mask clamped first, which weighs 0.5)
    "CImgBlur fringe inverted mask -0.1, mix 0.5|net.sf.cimg.CImgBlur|filter|float|range=0,1+max=0.923,0.923,0.923,0.923+tol=1e-3||-i Source=checker:8 -i Mask=solid:-0.1,-0.1,-0.1,-0.1 maskInvert=1 maskFringe=1 mix=0.5 size=5,5 expandRoD=0"
    "CImgBlur 4 mask 1.5|net.sf.cimg.CImgBlur|filter|float|range=0,1+max=0.779,0.779,0.779,0.779+tol=1e-3||-m 4 -i Source=checker:8 -i Mask=solid:1.5,1.5,1.5,1.5 size=5,5 expandRoD=0"

    # The reference (un)premult rule (openfx-supportext#414): with (Un)premult, Blur 5 blurs the unpremultiplied colour
    # and multiplies it back by the input alpha, and leaves the alpha unchanged, even with A checked. An opaque white
    # pixel on transparent black, blurred in y by the FIR Gaussian of size 10 (0.093968 at the centre): the blurred
    # colour stays only where the alpha is not 0, on the pixel itself, whose alpha stays 1; the pixel above it stays
    # transparent black. Blur 4 blurred the alpha too, and multiplied the blurred colour by it.
    "CImgBlur unpremult, impulse centre|net.sf.cimg.CImgBlur|filter|float|tol=1e-6+mean=0.093968,0.093968,0.093968,1||-i Source=file:impulse256.pfm+impulse256.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 uniform=0 size=0,10 expandRoD=0 --frames 0 --window 128,128,129,129"
    "CImgBlur unpremult, next to the impulse|net.sf.cimg.CImgBlur|filter|float|tol=1e-9+mean=0,0,0,0||-i Source=file:impulse256.pfm+impulse256.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 uniform=0 size=0,10 expandRoD=0 --frames 0 --window 128,129,129,130"
    "CImgBlur 4 unpremult, next to the impulse|net.sf.cimg.CImgBlur|filter|float|tol=1e-6+mean=0.0086895,0.0086895,0.0086895,0.0932177||-m 4 -i Source=file:impulse256.pfm+impulse256.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessA=1 uniform=0 size=0,10 expandRoD=0 --frames 0 --window 128,129,129,130"

    # Where the mask is 0 over whole rows or columns of the render window, the CImg filters (CImgFilter.h) copy
    # the source there instead of filtering it: that copy is the source as it is, black outside its bounds, as
    # wherever else the mask is 0; it repeated the edge pixels with the Nearest boundary, so that the margin that
    # Expand RoD adds around the source depended on the tiling. pe.pfm (0.2, 0.4, 0.6, opaque) at (100,100) under
    # cmmask, 0 on its lower-left block and 1 elsewhere, also over the margins (see rendertest.sh): the tile x 99
    # to 101, y 104 to 120 is all masked out (black at x 99, left of the source, and the source at x 100), as in
    # the full render, where the mask is not 0 over whole rows or columns
    "CImgBlur Nearest, masked-out margin tile|net.sf.cimg.CImgBlur|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=5,5 boundary=1 --frames 0 --window 99,104,101,120"
    "CImgBlur 4 Nearest, masked-out margin tile|net.sf.cimg.CImgBlur|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-m 4 -i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=5,5 boundary=1 --frames 0 --window 99,104,101,120"
    "CImgBlur 3 Nearest, masked-out margin tile|net.sf.cimg.CImgBlur|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-m 3 -i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=5,5 boundary=1 --frames 0 --window 99,104,101,120"
    # a window across the edge of the masked-out block, in the margin below the source: only its columns x 120 to
    # 132 are masked out in the tile (black), x 132 to 140 is filtered (the source repeated by Nearest), as in the
    # full render
    "CImgBlur Nearest, margin across the mask edge tile|net.sf.cimg.CImgBlur|filter|float|tile+bounds=120,93,140,100+tol=1e-6+mean=0.08,0.16,0.24,0.4||-i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=5,5 boundary=1 --frames 0 --window 120,93,140,100"
    # the usual case, a mask the size of the source (pe.pfm itself, opaque): in the full render, the margin of 7
    # pixels that Expand RoD adds (93 to 171, 93 to 155) is beyond the mask, so it is black, and the source is the
    # filtered constant: the mean is the source times 64 x 48 / (78 x 62); the margin repeated the edge pixels
    "CImgBlur Nearest, mask the size of the source|net.sf.cimg.CImgBlur|filter|float|bounds=93,93,171,155+tol=1e-5+mean=0.1270471,0.2540943,0.3811414,0.6352357||-i Source=file:pe.pfm@100,100 -i Mask=file:pe.pfm@100,100 size=5,5 boundary=1 --frames 0"
    # Mix 0 leaves the source as it is, black outside its bounds, with the Nearest boundary too: the window 96 to
    # 104 across pe.pfm's corner at (100,100) has 16 of its 64 pixels in the source (0.2, 0.4, 0.6, opaque)
    "CImgBlur Nearest, mix 0 beyond the source|net.sf.cimg.CImgBlur|filter|float|tol=1e-6+mean=0.05,0.1,0.15,0.25||-i Source=file:pe.pfm@100,100 -i Mask=none mix=0 size=5,5 boundary=1 --frames 0 --window 96,96,104,104"
)
# Non-finite samples (nfblur.pfm: R = NaN at (16,8); G = +inf at (36,40) and -inf at (42,40)), blurred by the FIR
# Gaussian of size 10 with the Nearest boundary: at full resolution (Quality 15) and reduced by 2, 3 and 4 (Quality
# 5, 4, 3: even and odd factors). As a double sum, a NaN sample makes the sum NaN, infinities of both signs make it
# NaN, and one infinity gives its sign: (18,8) has the NaN in its support, (39,40) both infinities, (24,40) only
# +inf and (55,40) only -inf, at every factor. (No sampled kernel has a zero weight, so a zero weight never meets
# an infinity: the Box's end pixels are partly covered, the Triangle and Quadratic kernels stop at their last
# positive tap, and the enlargement takes a reduced pixel as it is where its interpolation weight would be 0.)
for _q in 15 5 4 3; do
    _a="--nonfinite-inputs -i Source=file:nfblur.pfm -i Mask=none size=10,10 boundary=1 quality=$_q expandRoD=0 --frames 0"
    tests+=(
        "CImgBlur non-finite, Quality $_q|net.sf.cimg.CImgBlur|filter|float|max=0.5,inf,0.5,1+tol=1e-6||$_a"
        "CImgBlur non-finite, Quality $_q, NaN|net.sf.cimg.CImgBlur|filter|float|mean=nan,0.5,0.5,1+tol=1e-6||$_a --window 18,8,19,9"
        "CImgBlur non-finite, Quality $_q, opposite infinities|net.sf.cimg.CImgBlur|filter|float|mean=0.5,nan,0.5,1+tol=1e-6||$_a --window 39,40,40,41"
        "CImgBlur non-finite, Quality $_q, +inf|net.sf.cimg.CImgBlur|filter|float|mean=0.5,inf,0.5,1+tol=1e-6||$_a --window 24,40,25,41"
        "CImgBlur non-finite, Quality $_q, -inf|net.sf.cimg.CImgBlur|filter|float|mean=0.5,-inf,0.5,1+tol=1e-6||$_a --window 55,40,56,41"
    )
done
unset _q _a
tests+=(
    # Nearest and Expand RoD: outside the source, the unprocessed channels are black, as the source is there, and
    # the processed ones are blurred with the boundary (CImgFilter.h; see DilateCImg.sh)
    "CImgBlur Nearest, unprocessed RGB margin|net.sf.cimg.CImgBlur|filter|float|tol=1e-5+mean=0,0,0,1||-i Source=file:pe.pfm@100,100 -i Mask=none size=5,5 boundary=1 expandRoD=1 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=1 --frames 0 --window 98,110,99,111"
    # Blur 4 (the legacy (un)premult rule): with (Un)premult checked and A not processed, the colour is multiplied
    # by the output alpha, the source's 0 there, where it was multiplied by the edge alpha
    "CImgBlur 4 Nearest, premult, unprocessed A margin|net.sf.cimg.CImgBlur|filter|float|tol=1e-5+mean=0,0,0,0||-m 4 -i Source=file:pe.pfm@100,100 -i Mask=none size=5,5 boundary=1 expandRoD=1 premult=1 NatronOfxParamProcessA=0 --frames 0 --window 98,110,99,111"
)

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CImgBlur GPU keyed Size|net.sf.cimg.CImgBlur|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:8 -i Mask=none filter=5 uniform=0 -s size@0=4,12 -s size@4=32,4 --frames 3,0,1"
)
