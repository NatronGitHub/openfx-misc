# shellcheck shell=bash
# The renders of ZDefocusCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ZDefocus (NatronGitHub/openfx-misc#266). A sharp sky (disparity 0) with -Direct
    # and a Focus Point (the image center) on the sky: the output is the input (without
    # Blur Inside).
    "CImgZDefocus sky focus|net.sf.cimg.CImgZDefocus|general|float|conv=convsrc.pfm,delta.pfm||--frames 0 -i Source=file:convsrc.pfm -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none depthType=4 useFocusPoint=1 blurInside=0"

    # The Focus Point default (0.5, 0.5 normalised) is the middle of the 768x576 (canonical)
    # project, also on a host without normalised defaults (OFX 1.1 hosts such as VEGAS; hostDemo
    # --no-normalised-defaults, and --ofx11, which implies it): SupportExt's
    # ofxsParamHelpers.h (#66, #416)
    "CImgZDefocus focus point, no normalised defaults|net.sf.cimg.CImgZDefocus|general|float|value:focusPoint=384,288||--frames 0 -i Source=checker:32 -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none --no-normalised-defaults"
    "CImgZDefocus focus point, normalised defaults|net.sf.cimg.CImgZDefocus|general|float|value:focusPoint=384,288||--frames 0 -i Source=checker:32 -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none"
    "CImgZDefocus focus point, OFX 1.1 host|net.sf.cimg.CImgZDefocus|general|float|value:focusPoint=384,288||--frames 0 -i Source=checker:32 -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none --ofx11"

    # A depth map with a focus of 0: the radius is Size*|1 - 0/z| = Size everywhere. Size 2 is
    # kernel level 12 of 40 at Maximum Size 20 (floor(40.5*(sqrt((2 - r0)/M) + r0/M)), with
    # r0 = 10/23 and M = 20 - r0), whose kernel radius is the mean of the radii at its step
    # boundaries, (R(12/40.5) + R(13/40.5))/2 = 2.0428 (R(u) = r0 + M*(u - r0/M)^2): the Disc
    # filter, the ellipse of y radius 2.0428 - 0.5 = 1.5428 and x radius 1.5428*720/768 (the PAL
    # pixel aspect ratio), each pixel weighing the fraction of its area inside it, normalized:
    # its center weight is 0.142642
    "CImgZDefocus depth focus 0|net.sf.cimg.CImgZDefocus|general|float|max=0.142642,0.142642,0.142642,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:3,3,3,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=0 size=2 maxSize=20 blurInside=0"

    # -Direct: blur radius = Size*|d - d_f| = 10*0.2 = 2 pixels, the disc of level 12
    # (as above), whose center weight is 0.142642 (Disparity would give a radius of
    # 10*(0.3/0.1 - 1) = 20 pixels, the last level: 0.0010)
    "CImgZDefocus disparity offset|net.sf.cimg.CImgZDefocus|general|float|max=0.142642,0.142642,0.142642,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.3,0.3,0.3,1 -i Filter=none -i Mask=none depthType=4 useFocusPoint=0 focus=0.1 size=10 maxSize=20"

    # Blur Inside (on by default): an in-focus impulse gets the 3x3 kernel
    # [1/8, 3/4, 1/8]^2, whose center weight is 0.5625
    "CImgZDefocus blur inside|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=2"

    # Blur Inside blurs every pixel that the defocus does not blur: a pixel just out of focus
    # (radius 0.05, kernel level 0, which is not blurred) gets it too, as one in focus
    "CImgZDefocus blur inside, slightly out of focus|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2.01,2.01,2.01,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=2 size=10 maxSize=20"

    # Blur Inside blurs the unblurred pixels among themselves: at the edge of a dark in-focus region
    # (0.07, x >= 20) next to a bright background (4.0, x < 20, blurred by 4 pixels), neither takes
    # in the other (blurring the layer as it is gave 0.283 on the edge column and 3.24 next to it)
    "CImgZDefocus blur inside, in-focus edge|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=0.07,0.07,0.07,1||--frames 0 -i Source=file:hdredge64.pfm -i Depth=file:depthsplit64.pfm -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 20,0,21,48"
    "CImgZDefocus blur inside, background next to the edge|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=4,4,4,1||--frames 0 -i Source=file:hdredge64.pfm -i Depth=file:depthsplit64.pfm -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 19,0,20,48"
    # An infinite pixel on that edge (+inf at (20,24)) stays within the region: the background
    # pixels next to it keep their 4.0 (0 times its infinite blur would be NaN)
    "CImgZDefocus blur inside, infinite edge pixel|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=4,4,4,1||--frames 0 -i Source=file:hdredgehot64.pfm+hdredgehot64.alpha.pfm -i Depth=file:depthsplit64.pfm -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 19,23,20,26"

    # Bloom Gain: a highlight is multiplied by 1 + (gain - 1)*R/(Maximum Size), R the radius of its
    # level. One of the last level (a blur of 20*(1 - 1/4) = 15, beyond Maximum Size 10), of radius
    # r0 + (M - r0)^2/M = 9.1502 (r0 = 10/23, M = 10 - r0), gets 1 + 3*9.1502/10 = 3.74506; one of
    # an unblurred level 0 (a blur of 20*(1 - 1/1.01) = 0.198) none. The constant Source stays
    # constant through the normalized blur.
    "CImgZDefocus bloom, last level|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=3.745059,3.745059,3.745059,1||--frames 0 -i Source=solid:1,1,1,1 -i Depth=solid:4,4,4,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=10 bloom=1 bloomThreshold=0.5 bloomGain=4"
    "CImgZDefocus bloom, level 0|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=1,1,1,1||--frames 0 -i Source=solid:1,1,1,1 -i Depth=solid:1.01,1.01,1.01,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=10 bloom=1 bloomThreshold=0.5 bloomGain=4"

    # A disparity map with a focus of 0: the ratio disparity/focus is infinite, so every pixel with
    # a disparity above 0 is blurred by Maximum Size, the last level (4 of 4 at Maximum Size 2),
    # of radius r0 + (M - r0)^2/M = 1.2512 pixels: center weight 0.601671 (2 pixels: 0.1426)
    "CImgZDefocus disparity focus 0|net.sf.cimg.CImgZDefocus|general|float|max=0.601671,0.601671,0.601671,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.5,0.5,0.5,1 -i Filter=none -i Mask=none depthType=2 useFocusPoint=0 focus=0 size=1 maxSize=2 blurInside=0"

    # At Maximum Size 10/23 (0.4348) or less, every blur is at kernel level 0 (no blur): without
    # Blur Inside, the effect is an identity (the defaults blur a disparity above 0 by Maximum Size).
    # The hard range starts at 1 (#712); hostDemo does not clamp to it, as some hosts don't.
    "CImgZDefocus Maximum Size 0.43|net.sf.cimg.CImgZDefocus|general|float|identity+max=1,1,1,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none maxSize=0.43 blurInside=0"

    # Level 0 of radius at most 1 is not blurred, and gets Blur Inside: with 5 layers and curve 0 at
    # Maximum Size 10, level 0 spans the blur radii up to (10 - 10/23)/5.5 = 1.74 and has the radius
    # 0.87, and a blur of 10*(1 - 1/1.0526316) = 0.5 is in it: the impulse gets the 3x3 kernel
    # [1/8, 3/4, 1/8]^2 (a Disc of that radius would leave it at 1)
    "CImgZDefocus level 0 of radius 0.87|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:1.0526316,1.0526316,1.0526316,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=10 maxSize=10 autoLayerSpacing=0 layers=5 layerCurve=0"
    # Layer Curve beyond 1 (#578: no hard range) is 1, below -1 is -1 (a blur radius of 4, between
    # the levels), and a Mix above 1 is 1
    "CImgZDefocus layer curve 1|net.sf.cimg.CImgZDefocus|general|float|max=0.030187,0.030187,0.030187,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:1.6667,1.6667,1.6667,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=10 maxSize=10 autoLayerSpacing=0 layers=5 layerCurve=1"
    "CImgZDefocus layer curve 3|net.sf.cimg.CImgZDefocus|general|float|max=0.030187,0.030187,0.030187,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:1.6667,1.6667,1.6667,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=10 maxSize=10 autoLayerSpacing=0 layers=5 layerCurve=3"
    "CImgZDefocus layer curve -1|net.sf.cimg.CImgZDefocus|general|float|max=0.017549,0.017549,0.017549,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:1.6667,1.6667,1.6667,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=10 maxSize=10 autoLayerSpacing=0 layers=5 layerCurve=-1"
    "CImgZDefocus layer curve -3|net.sf.cimg.CImgZDefocus|general|float|max=0.017549,0.017549,0.017549,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:1.6667,1.6667,1.6667,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=10 maxSize=10 autoLayerSpacing=0 layers=5 layerCurve=-3"
    "CImgZDefocus disc edge, mix 2|net.sf.cimg.CImgZDefocus|general|float|max=0.029305,0.029305,0.029305,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 mix=2"
    # a negative Size (#578: no hard range) is 0, no blur; Aspect Ratio is clamped to 0.01..100, so 0
    # or less is the vertical line of 0.01 and 1000 the horizontal line of 100
    "CImgZDefocus size -8|net.sf.cimg.CImgZDefocus|general|float|identity+max=1,1,1,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=-8 maxSize=40 blurInside=0"
    # with Blur Inside (the default), the render of a negative Size is that of 0 (Blur Inside's
    # smallest blur everywhere), not a blur with the front and back swapped
    "CImgZDefocus size -8, blur inside|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=-8 maxSize=40"
    "CImgZDefocus size 0, blur inside|net.sf.cimg.CImgZDefocus|general|float|max=0.5625,0.5625,0.5625,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=0 maxSize=40"
    "CImgZDefocus disc edge, aspect 0.01|net.sf.cimg.CImgZDefocus|general|float|max=0.186355,0.186355,0.186355,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 aspectRatio=0.01"
    "CImgZDefocus disc edge, aspect -1|net.sf.cimg.CImgZDefocus|general|float|max=0.186355,0.186355,0.186355,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 aspectRatio=-1"
    "CImgZDefocus disc edge, aspect 100|net.sf.cimg.CImgZDefocus|general|float|max=0.200628,0.200628,0.200628,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 aspectRatio=100"
    "CImgZDefocus disc edge, aspect 1000|net.sf.cimg.CImgZDefocus|general|float|max=0.200628,0.200628,0.200628,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 aspectRatio=1000"

    # The Depth of Field is a dead zone, subtracted from the normalized defocus:
    # radius = Size*(|1 - d/d_f| - dof/2) = 10*(1.667 - 0.305) = 13.6 pixels, level 34 of 40, of
    # radius 13.904: center weight 0.00190 (without the depth of focus, 16.7 pixels, level 37:
    # 0.00136)
    "CImgZDefocus depth of focus|net.sf.cimg.CImgZDefocus|general|float|max=0.00190,0.00190,0.00190,1+tol=0.00002||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.8,0.8,0.8,1 -i Filter=none -i Mask=none depthType=2 useFocusPoint=0 focus=0.3 depthOfFocus=0.61 size=10 maxSize=20"

    # The Disc filter on an impulse, at the blur radius 4 (Size*|1 - focus/depth| = 8*|1 - 1/2|):
    # kernel level 15 of 50 at Maximum Size 40, of radius 3.90384 (see "depth focus 0"). Its edge
    # is the ellipse of y radius 3.40384 and x radius 3.40384*720/768, and each pixel weighs the
    # fraction of its area inside it (the area of its intersection with the ellipse), normalized:
    # the peak is 0.029305, and the pixel (2, 3) from the center, on the edge, is 0.005366
    "CImgZDefocus disc edge|net.sf.cimg.CImgZDefocus|general|float|max=0.029305,0.029305,0.029305,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40"
    "CImgZDefocus disc edge, edge pixel|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.005366,0.005366,0.005366,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 34,27,35,28"

    # The Disc at the blur radius 120 (Size*|1 - focus/depth| = 240*|1 - 1/2|; level 48 of 50 at
    # Maximum Size 130, of radius 119.11966) takes the FFT path: the same kernel as above (x radius
    # 119.11966*720/768), normalized: the peak is 0.0000241305, and the pixel 119 above the center,
    # on the edge, is 0.0000028778 (one pixel off: 0 or 0.0000241305); the tiles are the same as
    # the full render
    "CImgZDefocus disc, FFT|net.sf.cimg.CImgZDefocus|general|float|tile+tol=1e-8+max=0.0000241305,0.0000241305,0.0000241305,0.0000241305||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=240 maxSize=130 blurInside=0"
    "CImgZDefocus disc, FFT, edge pixel|net.sf.cimg.CImgZDefocus|general|float|tol=1e-8+mean=0.0000028778,0.0000028778,0.0000028778,0.0000028778||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm#premult -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=240 maxSize=130 blurInside=0 --window 128,247,129,248"

    # The same, unpremultiplied: the colour is 1 where the alpha is above 1e-6, and 0 elsewhere
    # (the FFT's round-off there, divided by the alpha, gave colours up to 5880). The mean colour
    # is the fraction of the pixels whose alpha is above 1e-6: 41805 of the 65536 kernel weights
    # above, normalized, exceed 1e-6, 0.637894 (a pixel is 1.5e-5), which pins the threshold: a
    # lower one counts more pixels, and 2.5e-5 (above the peak alpha) gives 0
    # (rtol=1e-3: the RGB is divided by an alpha of 2.4e-5, which multiplies the rounding of the FFT by
    # about 4e4; FFT=pow2, CImg's own FFT, gives a max of 1.00044 where pocketfft and FFTW give 1. The
    # alpha stays within tol=1e-8, as in "disc, FFT")
    "CImgZDefocus disc, FFT, unpremultiplied|net.sf.cimg.CImgZDefocus|general|float|tol=1e-8+rtol=1e-3+max=1,1,1,0.0000241305+mean=0.637894,0.637894,0.637894,0.0000152588||--frames 0 -i Source=file:impulse256.pfm+impulse256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=240 maxSize=130 blurInside=0"

    # An infinite pixel of the premultiplied Source (+inf and -inf: hot64.pfm) only reaches the
    # pixels whose kernel covers it, as with a direct convolution, where it gives +-inf (kept
    # infinite by the output; the alpha 2 of the hot pixel adds its kernel weight to the alpha
    # 1 there), and the constant 0.5 around stays 0.5 beyond it. The Disc of
    # radius 4 (as for "disc edge", |dx| <= 3 and |dy| <= 3 at the pixel aspect ratio of PAL), on
    # the direct path: its prefix sums spread them over the rest of the row (inf - inf is NaN).
    # Along the row, the last pixel of the +inf disc, (13,24), the first of the -inf one, (15,24),
    # the pixel between them, and the rest of the row to the right; along the column, the last
    # pixel in, (10,27), and the first out
    "CImgZDefocus non-finite pixels, disc, last in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.019915||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 13,24,14,25"
    "CImgZDefocus non-finite pixels, disc, -inf|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=-inf,-inf,-inf,1.019915||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 15,24,16,25"
    "CImgZDefocus non-finite pixels, disc, between|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 14,24,15,25"
    "CImgZDefocus non-finite pixels, disc, right|net.sf.cimg.CImgZDefocus|general|float|range=0.4999,1.0001||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 22,24,64,25"
    "CImgZDefocus non-finite pixels, disc, column in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.026077||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 10,27,11,28"
    "CImgZDefocus non-finite pixels, disc, column out|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 --window 10,28,11,29"

    # The Disc of radius 40 (Size 80 at Maximum Size 130), on the FFT path (the FFT routine of
    # ConvolveCImg), which leaves the non-finite pixels out of the FFT and adds them back over
    # their kernel: the +inf at (90,90) covers x 52 to 128 and y 49 to 131, and the -inf at (200,90)
    # starts at x 162 (without the add-back, the pixels inside would be about 0.5; an inf in the
    # FFT spread NaN over the whole image). The last pixel in along the row, every pixel between
    # the two discs, the first pixel of the -inf one, and the last pixel in and the first out along
    # the column. The alpha 2 of a hot pixel adds its kernel weight to the alpha 1 of the pixels
    # it reaches: 1.000139 along the row, 1.000046 at the end of the column
    "CImgZDefocus non-finite pixels, disc, FFT, last in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.000139||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 128,90,129,91"
    "CImgZDefocus non-finite pixels, disc, FFT, between|net.sf.cimg.CImgZDefocus|general|float|range=0.4999,1.0001||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 129,90,162,91"
    "CImgZDefocus non-finite pixels, disc, FFT, -inf|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=-inf,-inf,-inf,1.000139||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 162,90,163,91"
    "CImgZDefocus non-finite pixels, disc, FFT, column in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=inf,inf,inf,1.000046||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 90,131,91,132"
    "CImgZDefocus non-finite pixels, disc, FFT, column out|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot256.pfm+hot256.alpha.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=80 maxSize=130 blurInside=0 --window 90,132,91,133"

    # An opaque in-focus pixel hides the blurred farther slice behind it, even where that is
    # infinite (0 * inf is NaN): the -inf at (18,24), at depth 2 (x < 20, blurred by the Disc of
    # radius 4), reaches (21,24), in focus at depth 1, which keeps its 0.5
    "CImgZDefocus non-finite pixels, hidden|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:hot64.pfm+hot64.alpha.pfm -i Depth=file:depthsplit64.pfm -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 blurInside=0 --window 21,24,22,25"

    # A colour that the Bloom boosts beyond the float range is infinite, and stays within its
    # kernel: FLT_MAX (big64.pfm, opaque, at x = 10 and 12) times the gain 4 of the last level is
    # +inf, blurred by the Disc of the last level (radius 3.13 at Maximum Size 4, |dx| <= 3), up
    # to (15,24); the rest of the row stays 0.5 (a clamp to FLT_MAX gave finite sums too large
    # for the prefix sums, 0.382 to the right of the discs)
    "CImgZDefocus bloom beyond the float range, last in|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=inf,inf,inf,1||--frames 0 -i Source=file:big64.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=4 bloom=1 bloomThreshold=0.8 bloomGain=4 --window 15,24,16,25"
    "CImgZDefocus bloom beyond the float range, right|net.sf.cimg.CImgZDefocus|general|float|range=0.4999,1.0001||--frames 0 -i Source=file:big64.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=4 bloom=1 bloomThreshold=0.8 bloomGain=4 --window 16,24,64,25"

    # Edge-repeat boundary conditions: outside of the Source, its edge pixels are repeated. The
    # vertical ramp (y + 0.5)/32, blurred by the Gaussian (Filter Shape 0) at the blur radius 4 (the
    # kernel of level 15, of radius 3.90384, as for "disc edge": a standard deviation of
    # 3.90384/sqrt(8), |dy| <= 3): row 0 is (0.5 + sum_{s>0} K(s)*s)/32 = 0.031600 (a normalized
    # convolution, which ignores the pixels outside, gives about 0.0403); the tile is the same as the
    # full render
    "CImgZDefocus edge repeat|net.sf.cimg.CImgZDefocus|general|float|tile+tol=1e-5+mean=0.031600,0.031600,0.031600,1||--frames 0 -i Source=file:vramp32.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=8 maxSize=40 filterShape=0 --window 0,0,32,1"

    # Size is canonical: on the PAL pixels (aspect ratio 768/720), the blur is an ellipse whose x
    # radius is the y radius divided by the aspect ratio. The Gaussian (Filter Shape 0) at the blur radius
    # 6 (Size 12), level 19 of 50 at Maximum Size 40, of radius 6.00696, on an impulse: |dx| <= 5
    # with a standard deviation of 5.63153/sqrt(8), |dy| <= 6 with 6.00696/sqrt(8), so the peak is
    # 0.037913 (a circle in pixels: about 0.0355), the pixel 6 to the right is 0 (circle: about
    # 0.00065), and the pixel 6 above is 0.000701
    "CImgZDefocus PAR ellipse|net.sf.cimg.CImgZDefocus|general|float|max=0.037913,0.037913,0.037913,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=12 maxSize=40 filterShape=0"
    "CImgZDefocus PAR ellipse, x radius|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0,0,0,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=12 maxSize=40 filterShape=0 --window 38,24,39,25"
    "CImgZDefocus PAR ellipse, y radius|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.000701,0.000701,0.000701,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=12 maxSize=40 filterShape=0 --window 32,30,33,31"

    # The defaults (Far = 0, focus 0, Size 5, Maximum Size 10, Disc): a disparity above 0 is
    # blurred by Maximum Size, the last level (20 of 20), the Disc of radius r0 + (M - r0)^2/M =
    # 9.1502 on the PAL pixels (as for "disc edge"): peak 0.004538 (Depth would blur it by Size,
    # a Gaussian would have another peak)
    "CImgZDefocus defaults|net.sf.cimg.CImgZDefocus|general|float|max=0.004538,0.004538,0.004538,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none"

    # The defaults at a disparity of 0 (the sky): blurred by Size, the blur radius 5, level 15 of
    # 20, the Disc of radius 5.2710: peak 0.014916
    "CImgZDefocus defaults, sky|net.sf.cimg.CImgZDefocus|general|float|max=0.014916,0.014916,0.014916,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0,0,0,1 -i Filter=none -i Mask=none"

    # The Filter Shape Setup output: the Disc filter at the center of its 255x255 image, of peak 1
    "CImgZDefocus filter shape setup|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=1,1,1,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 --window 127,127,128,128"

    # The Bladed filter's setup: Inner Brightness (0.8) at the center, and its catadioptric hole.
    "CImgZDefocus bladed filter shape setup|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.8,0.8,0.8,0.8||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 filterType=1 --window 127,127,128,128"
    "CImgZDefocus bladed catadioptric hole|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0,0,0,0||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 filterType=1 catadioptric=1 --window 127,127,128,128"
    # Beyond the sliders, its values are divided by the larger of 1 and |Inner Brightness|, so that
    # the largest magnitude is 1: Inner Brightness -10 shows -1 at the center (its edge 0.1), and
    # 1e300 shows 1 (without the scale, the float kernel would overflow)
    "CImgZDefocus bladed filter shape setup, Inner Brightness -10|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=-1,-1,-1,-1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 filterType=1 innerBrightness=-10 --window 127,127,128,128"
    "CImgZDefocus bladed filter shape setup, Inner Brightness 1e300|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=1,1,1,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=none output=3 filterType=1 innerBrightness=1e300 --window 127,127,128,128"

    # Image filter, Impulse, on a constant 16 x 8 Filter, at a blur radius of 10 (the level radius
    # 10.09): the Filter's larger dimension spans 2*10.09 = 20.18 pixels (1.261 pixels per Filter
    # pixel), the other one 10.09, and each kernel pixel samples the nearest Filter pixel, so the
    # impulse gives a box of 21 x 11 pixels of 1/231, centered (x 22 to 42, y 19 to 29)
    # (rtol=3e-6: FFT=pow2, CImg's own FFT, gives an alpha max of 1.000002; RGB stays within tol=1e-6)
    "CImgZDefocus image, impulse, constant Filter|net.sf.cimg.CImgZDefocus|general|float|max=0.004329,0.004329,0.004329,1+tol=1e-6+rtol=3e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=0"
    "CImgZDefocus image, impulse, constant Filter, box corner|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0.004329,0.004329,0.004329,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=0 --window 42,29,43,30"
    "CImgZDefocus image, impulse, constant Filter, beyond the box|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0,0,0,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=0 --window 43,24,44,25"

    # Lanczos6 rings below 0 beyond the edges of the resampled Filter (-0.000525 at 43,28), and
    # Clamp Image Filter clamps the kernel to 0
    "CImgZDefocus image, Lanczos6, ringing|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=-0.000525,-0.000525,-0.000525,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=10 --window 43,28,44,29"
    "CImgZDefocus image, Lanczos6, Clamp Image Filter|net.sf.cimg.CImgZDefocus|general|float|range=-1e-6,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=file:white16x8.pfm@8,12 -i Mask=none depthType=1 useFocusPoint=0 focus=1 size=20 maxSize=40 filterType=2 imageFilter=10 clampImageFilter=1"

    # A Mask of 0: the Source is unchanged (the impulse keeps its peak of 1)
    "CImgZDefocus mask 0|net.sf.cimg.CImgZDefocus|general|float|max=1,1,1,1+tol=1e-6||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:2,2,2,1 -i Filter=none -i Mask=solid:0,0,0,0"

    # A sub-pixel anamorphic Disc (#594): the kernel of "disparity focus 0" (radius 1.2512) at Aspect Ratio 2, on
    # the PAL pixels, has the radii 1.1730 along x and 0.6256 along y, and its edge is the ellipse of radii 0.6730
    # and 0.3589 (0.5 inside along x). Each kernel pixel weighs the exact fraction of its area inside it (computed
    # apart, by integrating the ellipse's rows): the centre 0.849721, (+-1, 0) 0.075139 each, and nothing above it
    "CImgZDefocus sub-pixel anamorphic disc|net.sf.cimg.CImgZDefocus|general|float|max=0.849721,0.849721,0.849721,1+tol=1e-5||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.5,0.5,0.5,1 -i Filter=none -i Mask=none depthType=2 useFocusPoint=0 focus=0 size=1 maxSize=2 blurInside=0 aspectRatio=2"
    "CImgZDefocus sub-pixel anamorphic disc, x neighbour|net.sf.cimg.CImgZDefocus|general|float|tol=1e-5+mean=0.075139,0.075139,0.075139,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.5,0.5,0.5,1 -i Filter=none -i Mask=none depthType=2 useFocusPoint=0 focus=0 size=1 maxSize=2 blurInside=0 aspectRatio=2 --window 33,24,34,25"
    "CImgZDefocus sub-pixel anamorphic disc, y neighbour|net.sf.cimg.CImgZDefocus|general|float|tol=1e-6+mean=0,0,0,1||--frames 0 -i Source=file:impulse.pfm -i Depth=solid:0.5,0.5,0.5,1 -i Filter=none -i Mask=none depthType=2 useFocusPoint=0 focus=0 size=1 maxSize=2 blurInside=0 aspectRatio=2 --window 32,25,33,26"
)
