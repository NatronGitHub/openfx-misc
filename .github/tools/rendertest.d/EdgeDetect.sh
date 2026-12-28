# shellcheck shell=bash
# The renders of EdgeDetect, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # EdgeDetectCImg on a white pixel at (32,24), Separate channels into the processed channels
    # (output=0): Sobel (1-2-1 kernels, not normalized from version 5, issue #314) gives 2 next to
    # it and sqrt(2) on the diagonal; Prewitt (1-1-1 kernels, appended as filter 8) gives 1 and
    # sqrt(2). Threshold sets the edges below it to 0. Version 4 normalizes the kernels: Sobel / 8
    # gives 2/8, Prewitt / 6 gives 1/6.
    "EdgeDetectCImg Sobel impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=2,2,2,1||-i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 output=0 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt impulse diagonal|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=1.414214,1.414214,1.414214,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 --frames 0 --window 33,25,34,26"
    "EdgeDetectCImg Sobel threshold|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 output=0 threshold=2.5 --frames 0 --window 33,24,34,25"

    # threshold 1.2 on the two pixels (33,24) and (33,25): 1 is removed, sqrt(2) is kept, so the
    # mean is sqrt(2)/2 (without the threshold, (1 + sqrt(2)) / 2 = 1.2071)
    "EdgeDetectCImg Prewitt threshold|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.707107,0.707107,0.707107,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 threshold=1.2 --frames 0 --window 33,24,34,26"
    # a negative Threshold (#578: no hard range) is no threshold, as 0
    "EdgeDetectCImg Prewitt threshold -1|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=1.207107,1.207107,1.207107,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 threshold=-1 --frames 0 --window 33,24,34,26"
    "EdgeDetectCImg 4 Sobel impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.25,0.25,0.25,1||-m 4 -i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg 4 Prewitt impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.166667,0.166667,0.166667,1||-m 4 -i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 --frames 0 --window 33,24,34,25"

    # version 5 with Normalize: the version 4 values (Sobel 2/8, Prewitt 1/6 and sqrt(2)/6)
    "EdgeDetectCImg Sobel normalize impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.25,0.25,0.25,1||-i Source=file:impulse.pfm -i Mask=none filter=1 multiChannel=0 output=0 normalize=1 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt normalize impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.166667,0.166667,0.166667,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 normalize=1 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg Prewitt normalize impulse diagonal|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.235702,0.235702,0.235702,1||-i Source=file:impulse.pfm -i Mask=none filter=8 multiChannel=0 output=0 normalize=1 --frames 0 --window 33,25,34,26"

    # Normalize with the defaults (Sum into alpha): 3 * 2/8 next to the pixel
    "EdgeDetectCImg alpha normalize|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,0.75||-i Source=file:impulse.pfm -i Mask=none normalize=1 --frames 0 --window 33,24,34,25"

    # version 4 defaults (Gaussian, Tensor, the edges in the processed channels): with blur size 0,
    # centred differences, 1/2 in each of R, G and B next to the pixel, so sqrt(3 * (1/2)^2)
    "EdgeDetectCImg 4 defaults impulse|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0.866025,0.866025,0.866025,1||-m 4 -i Source=file:impulse.pfm -i Mask=none --frames 0 --window 33,24,34,25"

    # Sum on a single channel (R only, the edges in R): |gx| + |gy| = 2 on the diagonal (Separate: sqrt(2))
    "EdgeDetectCImg Sum one channel|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=2,0,0,1||-i Source=file:impulse.pfm -i Mask=none output=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 --frames 0 --window 33,25,34,26"

    # Version 5 defaults (Sobel, Sum, Alpha output, R, G and B processed): one matte in alpha, the
    # sum over R, G and B of |gx| + |gy|, 3 * 2 = 6 next to the pixel and on the diagonal; R, G and
    # B are kept. Separate with the Alpha output: the sum of the per-channel magnitudes, 3 * 2 next
    # to the pixel and 3 * sqrt(2) on the diagonal. An RGB input gets an alpha channel (general
    # context), and the output is unpremultiplied.
    "EdgeDetectCImg alpha impulse|eu.cimg.EdgeDetect|general|float|tol=1e-4+comps=RGBA+premult=UnPreMultiplied+mean=0,0,0,6||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha impulse diagonal|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,6||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 33,25,34,26"
    "EdgeDetectCImg alpha impulse centre|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=1,1,1,0||-i Source=file:impulse.pfm -i Mask=none --frames 0 --window 32,24,33,25"
    "EdgeDetectCImg alpha Separate diagonal|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,4.242641||-i Source=file:impulse.pfm -i Mask=none multiChannel=0 --frames 0 --window 33,25,34,26"
    "EdgeDetectCImg alpha threshold|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,0||-i Source=file:impulse.pfm -i Mask=none threshold=6.5 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha RGB solid|eu.cimg.EdgeDetect|general|float|tol=1e-4+comps=RGBA+mean=0.25,0.5,0.75,0||-i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=none"

    # in the filter context, an RGB input cannot get an alpha channel: an identity
    "EdgeDetectCImg alpha filter RGB|eu.cimg.EdgeDetect|filter|float|identity+tol=1e-4+comps=RGB+mean=0.25,0.5,0.75||-i Source=solid:0.25,0.5,0.75,1#rgb -i Mask=none"

    # an Alpha input: the edges of alpha with Process A (0 on a solid), else an identity
    "EdgeDetectCImg alpha Alpha input|eu.cimg.EdgeDetect|general|float|notidentity+tol=1e-4+comps=Alpha+mean=0||-i Source=solid:0.4,0.4,0.4,0.4#alpha -i Mask=none NatronOfxParamProcessA=1"
    "EdgeDetectCImg alpha Alpha input, A off|eu.cimg.EdgeDetect|general|float|identity+tol=1e-4+comps=Alpha+mean=0.4||-i Source=solid:0.4,0.4,0.4,0.4#alpha -i Mask=none"

    # the other multi-channel operations with the Alpha output, next to the pixel: Max 2, RMS 2,
    # Tensor sqrt(3 * 2^2)
    "EdgeDetectCImg alpha Max|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,2||-i Source=file:impulse.pfm -i Mask=none multiChannel=2 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha RMS|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,2||-i Source=file:impulse.pfm -i Mask=none multiChannel=1 --frames 0 --window 33,24,34,25"
    "EdgeDetectCImg alpha Tensor|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,3.464102||-i Source=file:impulse.pfm -i Mask=none multiChannel=3 --frames 0 --window 33,24,34,25"

    # big64's two FLT_MAX pixels at (10,24) and (12,24): between them, at (11,24), the gradient is 0, but in
    # float Sobel's 2 x FLT_MAX overflowed to infinities of opposite signs (NaN without a fused multiply-add,
    # -inf with one), and the Rotation Invariant's weighted FLT_MAX cancelled only up to a rounding error (0.22
    # without a fused multiply-add, of the size of FLT_MAX with one) (#690): the 3x3 gradients are computed in
    # double. At (9,24), the normalized Sobel x gradient is 2 (FLT_MAX - 0.5) / 8, about FLT_MAX / 4, where the
    # float sum overflowed to inf before the division
    "EdgeDetectCImg Sobel between two FLT_MAX pixels|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:big64.pfm -i Mask=none filter=1 multiChannel=0 output=0 --frames 0 --window 11,24,12,25"
    "EdgeDetectCImg Rotation Invariant between two FLT_MAX pixels|eu.cimg.EdgeDetect|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:big64.pfm -i Mask=none filter=2 multiChannel=0 output=0 --frames 0 --window 11,24,12,25"
    "EdgeDetectCImg normalized Sobel next to an FLT_MAX pixel|eu.cimg.EdgeDetect|filter|float|rtol=1e-6+mean=8.507059e37,8.507059e37,8.507059e37,1||-i Source=file:big64.pfm -i Mask=none filter=1 normalize=1 multiChannel=0 output=0 --frames 0 --window 9,24,10,25"
    # Tensor next to an infinite pixel (#753): infmid's (32,24) unpremultiplies to +inf; at (33,24), Sobel's gx is
    # -inf and gy 0, so Jx = inf and Jxy = gx gy = inf times 0, which made the edge NaN: it is +inf
    "EdgeDetectCImg Tensor next to an infinite pixel|eu.cimg.EdgeDetect|filter|float|mean=inf,inf,inf,1||-i Source=file:infmid.pfm+infmid.alpha.pfm -i Mask=none premult=1 filter=1 multiChannel=3 output=0 --frames 0 --window 33,24,34,25"

    # Mix 0.5 with the Alpha output: half the matte (6) and half the source alpha (1)
    "EdgeDetectCImg alpha mix|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0,0,0,3.5||-i Source=file:impulse.pfm -i Mask=none mix=0.5 --frames 0 --window 33,24,34,25"

    # a premultiplied RGBA input with Unpremult on: the colours are kept, not premultiplied by the
    # new alpha (0 on a solid)
    "EdgeDetectCImg alpha premultiplied|eu.cimg.EdgeDetect|general|float|tol=1e-4+mean=0.2,0.4,0.6,0||-i Source=solid:0.2,0.4,0.6,0.5 -i Mask=none premult=1"

    # a 64x48 input at (100,50) of the PAL format: with the Alpha output, the RoD is the input's
    # (the colours outside it are not extended); version 4 (the edges in R, G, B) expands it by 4
    "EdgeDetectCImg alpha sub-format RoD|eu.cimg.EdgeDetect|general|float|bounds=100,50,164,98||-i Source=file:impulse.pfm@100,50 -i Mask=none --frames 0"
    "EdgeDetectCImg 4 sub-format RoD|eu.cimg.EdgeDetect|general|float|bounds=96,46,168,102||-m 4 -i Source=file:impulse.pfm@100,50 -i Mask=none --frames 0"

    # the edges in R, G, B (output=0) expand the RoD; its masked-out margin is black outside the source (the
    # nearest pixel is repeated outside the image), as in the full render (CImgFilter.h; see BlurCImg.sh)
    "EdgeDetectCImg masked-out margin tile|eu.cimg.EdgeDetect|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 output=0 --frames 0 --window 99,104,101,120"
    "EdgeDetectCImg 4 masked-out margin tile|eu.cimg.EdgeDetect|filter|float|tile+bounds=99,104,101,120+tol=1e-6+mean=0.1,0.2,0.3,0.5||-m 4 -i Source=file:pe.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 --frames 0 --window 99,104,101,120"
)
# #862, the Erode size gives NaN where its structuring element has a NaN, whatever the render window (erodenan.pfm,
# see ErodeCImg.sh: G = NaN at (10,20), whose gradient is NaN from x 9 to 11): Erode Size 2 (radii 1 in x, after the
# PAR, and 2 in y) and -2 (a dilation), Separate channels into the processed channels; the tiles across the NaN must
# be the same region of the full render (CImg's erode() and dilate() kept or dropped the NaN depending on its
# position in the line)
for _x in 8 9 10 11 12; do
    for _e in 2 -2; do
        tests+=("EdgeDetectCImg Erode $_e NaN tile from x $_x|eu.cimg.EdgeDetect|filter|float|tile||--nonfinite-inputs -i Source=file:erodenan.pfm -i Mask=none output=0 multiChannel=0 erodeSize=$_e --frames 0 --window $_x,14,$((_x + 8)),26")
    done
done
# the same with the NaN at the right end of the tile or of its buffer (tiles ending at x 9 to 13)
for _x in 1 2 3 4 5; do
    for _e in 2 -2; do
        tests+=("EdgeDetectCImg Erode $_e NaN tile to x $((_x + 8))|eu.cimg.EdgeDetect|filter|float|tile||--nonfinite-inputs -i Source=file:erodenan.pfm -i Mask=none output=0 multiChannel=0 erodeSize=$_e --frames 0 --window $_x,14,$((_x + 8)),26")
    done
done
unset _x _e
