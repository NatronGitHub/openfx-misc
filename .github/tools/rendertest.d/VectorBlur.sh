# shellcheck shell=bash
# The renders of VectorBlur, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # VectorBlur (uniform, Motion Amount 1): a vertical vector of 4 pixels (UV Offset, no UV input) spreads the impulse over rows 30-34 with the
    # weights 1/8, 1/4, 1/4, 1/4, 1/8; the vector read from a UV input at the Source's depth (0.5 times 8); the mask
    # and the mix; the region of definition grown by UV Offset (half of 4) and Grow RoD (3); tiles, with vectors that
    # change across the picture
    "VectorBlur impulse|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur impulse row 34|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.125,0.125,0.125,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,34,33,35"
    "VectorBlur UV at the Source depth|net.sf.openfx.VectorBlur|general|*|mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=solid:0,0.5,0,1 -i Mask=none motionAmount=8,8 blurType=Uniform --frames 0 --window 32,32,33,33"

    # without a UV input, the U and V Channel choices are ignored, even the constant 1: the move is UV Offset only
    "VectorBlur no UV, V Channel 1|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 channelV=5 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur mask 0.5|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.625,0.625,0.625,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=solid:0.5,0.5,0.5,0.5 uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    # Fringe: a mask of 0.25 weighs the blur by 4 x 0.25 x 0.75 = 0.75, and by 0.25 with Invert Mask
    "VectorBlur fringe mask 0.25|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.4375,0.4375,0.4375,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=solid:0.25,0.25,0.25,0.25 maskFringe=1 uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur fringe inverted mask 0.25|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.8125,0.8125,0.8125,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=solid:0.25,0.25,0.25,0.25 maskFringe=1 maskInvert=1 uvOffset=0,4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    # the same for the UVs output: U is 4 x 0.75, plus the 1 of the Source x 0.25 (V, B and A: 1 x 0.25)
    "VectorBlur UVs, fringe mask 0.25|net.sf.openfx.VectorBlur|general|float|tol=1e-5+mean=3.25,0.25,0.25,0.25||-i Source=solid:1,1,1,1 -i UV=none -i Mask=solid:0.25,0.25,0.25,0.25 maskFringe=1 uvOffset=4,0 output=1 motionAmount=1,1 --frames 0 --window 100,100,110,110"
    "VectorBlur mix 0.5|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0.625,0.625,0.625,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,4 mix=0.5 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur Grow RoD|net.sf.openfx.VectorBlur|general|float|bounds=93,95,375,305||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none uvOffset=0,4 growBbox=0,3 motionAmount=1,1 blurType=Uniform --frames 0"

    # a half-pixel growth: Shutter Offset -0.25 moves the segments of (0, 2) by half a pixel up, and the sides are
    # rounded outwards (y 100 - 1 + 0.5 = 99.5 down to 99, 300 + 1 + 0.5 = 301.5 up to 302)
    "VectorBlur RoD rounded outwards|net.sf.openfx.VectorBlur|general|float|bounds=93,99,375,302||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none uvOffset=0,2 shutterOffset=-0.25 motionAmount=1,1 blurType=Uniform --frames 0"

    # Soft Lines spreads every pixel over 3 by 3 pixels: the region of definition grows by one pixel
    "VectorBlur Soft Lines RoD|net.sf.openfx.VectorBlur|general|float|bounds=92,99,376,301||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none softLines=1 --frames 0"

    # a Source beyond the format on every side: the output stays within the format, unless the mix lets the Source
    # through (UV Offset 3,1 and Grow RoD 2.4 do not grow it beyond the Source)
    "VectorBlur beyond the format|net.sf.openfx.VectorBlur|general|float|bounds=0,0,720,576||-i Source=rod:-21.333333333333332,-10,789.3333333333334,590 -i UV=none -i Mask=none uvOffset=3,1 growBbox=2.4,2.4 motionAmount=1,1 blurType=Uniform --frames 0 --window -30,-20,760,610"
    "VectorBlur mix 0.5 beyond the format|net.sf.openfx.VectorBlur|general|float|bounds=-20,-10,740,590||-i Source=rod:-21.333333333333332,-10,789.3333333333334,590 -i UV=none -i Mask=none uvOffset=3,1 growBbox=2.4,2.4 mix=0.5 motionAmount=1,1 blurType=Uniform --frames 0 --window -30,-20,760,610"

    # a Source entirely beyond the right and the top of the format draws nothing: with the mix, the output is the
    # Source where it shows through (without the mix, the region of definition is empty)
    "VectorBlur mix 0.5 outside the format|net.sf.openfx.VectorBlur|general|float|bounds=800,600,900,700||-i Source=rod:853.3333333333334,600,960,700 -i UV=none -i Mask=none uvOffset=3,1 mix=0.5 motionAmount=1,1 blurType=Uniform --frames 0 --window 700,560,1000,720"

    # the constant 0 as Alpha: every pixel has alpha 0, so no pixel moves, and the colours are not weighed by it:
    # the impulse stays whole
    "VectorBlur Alpha constant 0|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=solid:12,0,0,1 -i Mask=none alpha=4 motionAmount=1,1 blurType=Uniform --frames 0 --window 32,32,33,33"
    "VectorBlur tile|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 blurType=Uniform --frames 0 --window 100,100,300,250"

    # an Alpha image (the ramp's alpha, UV.a): a window renders the same pixels as the full frame, at
    # every depth and at render scale 0.5
    "VectorBlur Alpha tile|net.sf.openfx.VectorBlur|general|*|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 alpha=3 blurType=Uniform --frames 0 --window 100,100,300,250"
    "VectorBlur Alpha tile scale 0.5|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 alpha=3 --scale 0.5 blurType=Uniform --frames 0 --window 50,50,150,125"

    # the default gaussian weights, Blur UV and Soft Lines: a window renders the same pixels as the full frame; Blur UV
    # reads the vectors of the whole Source (its UVs output: vectors of 6 to 7 pixels that change every 8 pixels,
    # blurred across the window's left edge, one pixel past a change)
    "VectorBlur gaussian Blur UV Soft Lines tile|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=ramp -i Mask=none motionAmount=40,20 alpha=3 blurUV=Linear softLines=1 --frames 0 --window 100,100,300,250"
    "VectorBlur Blur UV UVs tile|net.sf.openfx.VectorBlur|general|float|nonconst+tile||-i Source=checker:8 -i UV=checker:8 -i Mask=none uvOffset=6,0 motionAmount=2,2 blurUV=Uniform output=1 --frames 0 --window 105,101,305,251"

    # VectorBlur, Blur UV Uniform with Invert UV at Shutter Offset 0 (UVs output): U is 5 at x = 88 to 95 and 4 at
    # x = 96 to 103 (checker:8 plus UV Offset 4, V the constant 0), 4.6875 and 3.75 pixels at the PAR of 16/15. Each
    # pixel spreads its vector backwards over [-u, 0] from its centre, so x = 93 receives (from x = 93 to 97) a mean
    # of 60/13 = 4.615385; without Invert UV it would receive only the 5s of x = 88 to 93 (5)
    "VectorBlur Invert UV, Shutter Offset 0|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=4.615385,0,0,0||-i Source=checker:8 -i UV=checker:8 -i Mask=none channelV=4 uvOffset=4,0 motionAmount=1,1 blurUV=Uniform invertUV=1 shutterOffset=0 output=1 --frames 0 --window 93,100,94,101"

    # VectorBlur, a Source of 360x288 pixels (the view's size) in the 720x576 format, vectors (12, 0): the pixels
    # of the format right of the Source are still black pixels of weight 1, so the segments that reach them fade; and
    # the segments are cut at the format's edges, not at the Source's, so a checker just inside the Source's right edge
    # keeps the taps beyond it (the means of a 1-D model of the rows)
    "VectorBlur still pixels outside the Source|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.088286,0.088286,0.088286,0.088286||--views=main:384x288 -i Source=solid:1,1,1,1 -i UV=solid:12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform growBbox=16,0 --frames 0 --window 360,100,372,101"
    "VectorBlur cut at the format's edges|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.262945,0.262945,0.262945,0.262945||--views=main:384x288 -i Source=checker:8 -i UV=solid:12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform growBbox=16,0 --frames 0 --window 350,100,360,101"

    # VectorBlur, the cut at the four edges of the format: vectors of 12 (square) pixels, Normalize off (each
    # pixel is the sum of the weights it receives, so the cut's factor shows), 8 pixels at each edge. The four edges
    # are cut alike, so the left and right edges give the same mean, and so do the bottom and top edges. The PAL pixel
    # aspect (768/720) makes the vectors along x 11.25 pixels long, hence the two means (a 1-D model of the cut:
    # 0.993541 along x, 0.988438 along y)
    "VectorBlur cut at the left edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.993541,0.993541,0.993541,0.993541||-i Source=solid:1,1,1,1 -i UV=solid:-12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 0,100,8,101"
    "VectorBlur cut at the right edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.993541,0.993541,0.993541,0.993541||-i Source=solid:1,1,1,1 -i UV=solid:12,0,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 712,100,720,101"
    "VectorBlur cut at the bottom edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.988438,0.988438,0.988438,0.988438||-i Source=solid:1,1,1,1 -i UV=solid:0,-12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 100,0,101,8"
    "VectorBlur cut at the top edge|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=0.988438,0.988438,0.988438,0.988438||-i Source=solid:1,1,1,1 -i UV=solid:0,12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform normalize=0 --frames 0 --window 100,568,101,576"

    # The same along the other axis: diagonal vectors (12, 8) with Shutter Offset 0 (the segments start at their
    # pixel), whose other axis goes beyond the bottom, top, left or right edge, are cut there too, alike. A model of
    # the cut gives a mean of 1.435415 for the bottom and top rows and 1.402928 for the left and right columns
    "VectorBlur cut at the bottom edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.435415,1.435415,1.435415,1.435415||-i Source=solid:1,1,1,1 -i UV=solid:12,-8,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 100,0,101,8"
    "VectorBlur cut at the top edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.435415,1.435415,1.435415,1.435415||-i Source=solid:1,1,1,1 -i UV=solid:12,8,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 100,568,101,576"
    "VectorBlur cut at the left edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.402928,1.402928,1.402928,1.402928||-i Source=solid:1,1,1,1 -i UV=solid:-8,12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 0,100,8,101"
    "VectorBlur cut at the right edge, other axis|net.sf.openfx.VectorBlur|general|float|tol=1e-4+mean=1.402928,1.402928,1.402928,1.402928||-i Source=solid:1,1,1,1 -i UV=solid:8,12,0,1 -i Mask=none motionAmount=1,1 blurType=Uniform shutterOffset=0 normalize=0 --frames 0 --window 712,100,720,101"

    # Soft Lines at Motion Amount 0 (the default): every pixel is spread over 3 by 3, so it is no identity
    "VectorBlur Soft Lines at Motion Amount 0|net.sf.openfx.VectorBlur|general|float|notidentity+tol=1e-6+mean=0.111111,0.111111,0.111111,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none softLines=1 --frames 0 --window 32,32,33,33"

    # without Blur Inside, Soft Lines does not spread the still pixels: an identity at Motion Amount 0
    "VectorBlur Soft Lines without Blur Inside at Motion Amount 0|net.sf.openfx.VectorBlur|general|float|identity+tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none softLines=1 blurInside=0 --frames 0 --window 32,32,33,33"

    # nor when no pixel can move (no UV input, UV Offset 0), whatever Motion Amount is
    "VectorBlur Soft Lines without Blur Inside, nothing moves|net.sf.openfx.VectorBlur|general|float|identity+bounds=93,100,375,300||-i Source=rod:100,100,400,300 -i UV=none -i Mask=none softLines=1 blurInside=0 motionAmount=1,1 --frames 0"

    # a short gaussian segment far from its pixel (0.70 to 0.71 pixel above it, a deviation of 1.6e-3 pixel):
    # the impulse moves to the pixel above, and its own pixel gets nothing (the weights do not underflow)
    "VectorBlur gaussian of a short far segment|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,0.01 shutterOffset=70 motionFalloff=0.08 motionAmount=1,1 --frames 0 --window 32,33,33,34"
    "VectorBlur gaussian of a short far segment, its pixel|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0,0,0,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=0,0.01 shutterOffset=70 motionFalloff=0.08 motionAmount=1,1 --frames 0 --window 32,32,33,33"

    # a gaussian of no width: a segment of 1e-8 pixel (deviation 4e-10 pixel) puts all its weight, 1, on the pixel
    # at its middle, 2 pixels along x and 1 along y (the slope 0.5), here without Normalize
    "VectorBlur gaussian of no width|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=1,1,1,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=1e-8,0.5e-8 shutterOffset=2e8 motionFalloff=0.08 motionAmount=1,1 normalize=0 --frames 0 --window 34,33,35,34"
    "VectorBlur gaussian of no width, its pixel|net.sf.openfx.VectorBlur|general|float|tol=1e-6+mean=0,0,0,1||-i Source=file:kimpulse.pfm -i UV=none -i Mask=none uvOffset=1e-8,0.5e-8 shutterOffset=2e8 motionFalloff=0.08 motionAmount=1,1 normalize=0 --frames 0 --window 32,32,33,33"
)
