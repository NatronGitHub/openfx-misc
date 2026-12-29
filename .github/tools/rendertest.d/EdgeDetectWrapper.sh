# shellcheck shell=bash
# The renders of EdgeDetectWrapper, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # EdgeDetectWrapperCImg (#598): Blur, then EdgeDetect, then Erode. At the defaults (no blur,
    # no erosion), the edges of EdgeDetectCImg 5: on a white pixel at (32,24), one edge matte in
    # alpha, the sum over R, G and B of |gx| + |gy| with Sobel (not normalized), 6 next to it and 0
    # on it, R, G and B kept.
    "EdgeDetectWrapperCImg defaults impulse|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-4+comps=RGBA+premult=UnPreMultiplied+clipprefs=output+mean=0,0,0,6||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 33,24,34,25"
    "EdgeDetectWrapperCImg defaults impulse centre|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-4+mean=1,1,1,0||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 32,24,33,25"
    # The pre-blur is BlurCImg's FIR Gaussian (size 4 along y, 4/PAR = 3.75 pixels along x, below
    # the Quality: no reduction), then Sobel: 3 (|gx| + |gy|) of the blurred impulse, 0.354725 next
    # to it and 0.579989 on the diagonal (the kernels 2^-(2i/size)^2, normalized).
    "EdgeDetectWrapperCImg blur 4 impulse|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-5+mean=0,0,0,0.354725||-i Source=file:impulse.pfm -i Mask=none blurSize=4,4 --frames 0 --window 33,24,34,25"
    "EdgeDetectWrapperCImg blur 4 impulse diagonal|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-5+mean=0,0,0,0.579989||-i Source=file:impulse.pfm -i Mask=none blurSize=4,4 --frames 0 --window 33,25,34,26"
    # a negative Blur Size is its magnitude (#578), as BlurCImg's Size: the pixels of "blur 4 impulse"
    "EdgeDetectWrapperCImg blur -4 impulse|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-5+mean=0,0,0,0.354725||-i Source=file:impulse.pfm -i Mask=none blurSize=-4,-4 --frames 0 --window 33,24,34,25"
    # The post-erosion is ErodeBlurCImg's, clamped to [0,1]: a dilation of 2 fills the centre of
    # the ring of edges (0 without it, above), in the alpha matte and in the processed channels.
    "EdgeDetectWrapperCImg dilate 2 impulse centre|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none erodeSize=-2 --frames 0 --window 32,24,33,25"
    "EdgeDetectWrapperCImg dilate 2 processed|eu.cimg.EdgeDetectWrapper|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none output=0 erodeSize=-2 --frames 0 --window 32,24,33,25"
    # The threshold comes before the erosion: the edges (6) below 6.5 are removed, and the
    # dilation of nothing is nothing.
    "EdgeDetectWrapperCImg threshold before the erosion|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-4+mean=0,0,0,0||-i Source=file:impulse.pfm -i Mask=none threshold=6.5 erodeSize=-2 --frames 0 --window 33,24,34,25"
    "EdgeDetectWrapperCImg alpha RGB solid|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-4+comps=RGBA+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=none erodeSize=1 blurSize=3,3 --frames 0 --window 100,100,101,101"
    "EdgeDetectWrapperCImg alpha filter RGB|eu.cimg.EdgeDetectWrapper|filter|float|identity+tol=1e-4+comps=RGB+mean=0.25,0.5,0.75||-i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=none"
    "EdgeDetectWrapperCImg alpha sub-format RoD|eu.cimg.EdgeDetectWrapper|general|float|bounds=100,50,164,98||-i Source=file:impulse.pfm@100,50 -i Mask=none erodeSize=-2 blurSize=3,3 --frames 0"
    # With the detectors that have a derivative filter (here Gaussian), Blur Size is the 2D size of
    # that filter, and there is no pre-blur: the y size makes the gradient across a horizontal edge
    # (vstep: 1 from row 288), the x size the one across a vertical edge (hstep: 1 left of column
    # 200), and each one gives the value of EdgeDetectCImg with that size (2.328019 at size 2,
    # 2.830953 at size 4: the same renders of eu.cimg.EdgeDetect filter=4).
    "EdgeDetectWrapperCImg Gaussian 4,2 across a horizontal edge|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-5+mean=1,1,1,2.328019||-i Source=file:vstep.pfm -i Mask=none filter=4 blurSize=4,2 --frames 0 --window 360,288,361,289"
    "EdgeDetectWrapperCImg Gaussian 4,2 across a vertical edge|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-5+mean=0,0,0,2.830953||-i Source=file:hstep.pfm -i Mask=none filter=4 blurSize=4,2 --frames 0 --window 200,288,201,289"
    # and the erosion runs after it: 4 rows above the edge, the edges are 0, and a dilation of 2
    # brings 0.348 there
    "EdgeDetectWrapperCImg Gaussian 4,2 dilate 2|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-4+mean=1,1,1,0.348114||-i Source=file:vstep.pfm -i Mask=none filter=4 blurSize=4,2 erodeSize=-2 --frames 0 --window 360,292,361,293"
    # Expand RoD with the processed channels: the source RoD (100,50,164,98) padded by the margins
    # of EdgeDetect (4: Sobel's 3, plus 1), of the pre-blur (gaussianMargin(), max(3, ceil(1.5 s)):
    # 5 at s = 3 and 3/PAR = 2.81, PAR 16/15) and of the erosion (erodeBlurMargin(), max(3,
    # ceil(1.5 s)) plus 2f + 1 if reduced by f, with s = r + max(r, 1)): r = 2 (1.875 along x) gives
    # s = 4 (3.75) and 6, 15 in all; r = 9 (8.4375) gives s = 18 (16.9), f = 2 and 27 + 5 (26 + 5),
    # 41 (40) in all.
    "EdgeDetectWrapperCImg Expand RoD|eu.cimg.EdgeDetectWrapper|filter|float|bounds=85,35,179,113||-i Source=file:impulse.pfm@100,50 -i Mask=none output=0 blurSize=3,3 erodeSize=-2 --frames 0"
    "EdgeDetectWrapperCImg Expand RoD, reduced erosion|eu.cimg.EdgeDetectWrapper|filter|float|bounds=60,9,204,139||-i Source=file:impulse.pfm@100,50 -i Mask=none output=0 blurSize=3,3 erodeSize=-9 --frames 0"
    # Tiles: a window gives the same pixels as the full render (the RoI adds the margins of the
    # three stages), with a reduced pre-blur (by 3: size 40, Quality 15; size 10, Quality 4), the
    # non-maxima suppression, and an erosion, reduced at Erode Size -9 (by 2), also at render scale
    # 0.5 and with the processed channels across the source RoD edge
    "EdgeDetectWrapperCImg tile reduced blur NMS|eu.cimg.EdgeDetectWrapper|general|float|nonconst+tile||-i Source=checker:64 -i Mask=none blurSize=40,40 nms=1 erodeSize=-3 --frames 0 --window 101,99,301,251"
    "EdgeDetectWrapperCImg tile reduced blur and erosion|eu.cimg.EdgeDetectWrapper|general|float|nonconst+tile||-i Source=checker:16 -i Mask=none blurSize=10,10 blurQuality=4 nms=1 erodeSize=-9 --frames 0 --window 101,99,301,251"
    "EdgeDetectWrapperCImg tile reduced blur and erosion scale 0.5|eu.cimg.EdgeDetectWrapper|general|float|nonconst+tile||-i Source=checker:16 -i Mask=none blurSize=10,10 blurQuality=4 nms=1 erodeSize=-9 --scale 0.5 --frames 0 --window 51,49,151,125"
    "EdgeDetectWrapperCImg tile processed across the RoD edge|eu.cimg.EdgeDetectWrapper|filter|float|nonconst+tile||-i Source=file:autocrop.pfm@100,50 -i Mask=none output=0 blurSize=10,10 blurQuality=4 erodeSize=-9 --frames 0 --window 80,40,130,90"
    # With a reduced erosion, the processed channels outside the source RoD (100..164 along x): the
    # erosion repeats the last pixels of the edge matte (0 at the output RoD edge, x = 43), so 20
    # pixels left of the source, past the reach of the dilated edges, the output is 0; repeating the
    # matte at the source RoD edge instead gives 1 there. The alpha, not processed, is the source's
    # there, 0 (CImgFilter.h)
    "EdgeDetectWrapperCImg reduced erosion outside the source RoD|eu.cimg.EdgeDetectWrapper|filter|float|tol=1e-5+mean=0,0,0,0||-i Source=file:autocrop.pfm@100,50 -i Mask=none output=0 blurSize=10,10 blurQuality=4 erodeSize=-9 --frames 0 --window 80,66,81,67"
    # An infinite edge through the reduced erosion gives no NaN (#690): big64's two FLT_MAX pixels make gradients
    # that overflow to +inf, and the dilation of Erode Size -16 (a blur of 32 above Quality 15: reduced by 3, an odd
    # factor) keeps the pixels next to where the dilated +inf ends finite (0 times +inf was NaN there)
    "EdgeDetectWrapperCImg reduced erosion infinity|eu.cimg.EdgeDetectWrapper|general|float|nonconst||-i Source=file:big64.pfm -i Mask=none erodeSize=-16 --frames 0"
    # An infinite pixel through the pre-blur gives no NaN (#753): infmid's (32,24) unpremultiplies to +inf, the blur
    # makes a square plateau of +inf around it, and Sobel's differences inside it (inf - inf) were NaN; they are now
    # 0 there (flat), and +inf across the plateau's edges (the processed channels; alpha is kept, 0.001 at the
    # centre). Without a reduction (Blur Quality 100) and with one (size 20 above the default Quality 15: by 2).
    "EdgeDetectWrapperCImg infinity through the pre-blur|eu.cimg.EdgeDetectWrapper|general|float|max=inf,inf,inf,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 output=0 blurSize=10,10 blurQuality=100 --frames 0"
    "EdgeDetectWrapperCImg infinity through the pre-blur, centre|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-6+mean=0,0,0,0.001||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 output=0 blurSize=10,10 blurQuality=100 --frames 0 --window 32,24,33,25"
    # the same with the Rotation Invariant detector, whose weights are not integers: they cancel exactly too
    "EdgeDetectWrapperCImg infinity through the pre-blur, Rotation Invariant centre|eu.cimg.EdgeDetectWrapper|general|float|tol=1e-6+mean=0,0,0,0.001||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 output=0 filter=2 blurSize=10,10 blurQuality=100 --frames 0 --window 32,24,33,25"
    "EdgeDetectWrapperCImg infinity through the reduced pre-blur|eu.cimg.EdgeDetectWrapper|general|float|max=inf,inf,inf,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 output=0 blurSize=20,20 --frames 0"

    # the edges in R, G, B (output=0) expand the RoD; its masked-out margin is black outside the source, as in
    # the full render (CImgFilter.h; see BlurCImg.sh)
    "EdgeDetectWrapperCImg masked-out margin tile|eu.cimg.EdgeDetectWrapper|general|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 output=0 blurSize=4,4 --frames 0 --window 99,104,101,120"
)
