# shellcheck shell=bash
# The renders of Transform, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    "Transform|net.sf.openfx.TransformPlugin|filter|*|nonconst+changed:Source||-i Source=checker:32 rotate=30 scale=0.8,0.8"
    "Transform scale 0.5|net.sf.openfx.TransformPlugin|filter|float|mean=0.31,0.31,0.31,0.31||-i Source=checker:32 rotate=30 scale=0.8,0.8 --scale 0.5"

    # Hosts without normalised defaults (OFX 1.1 hosts such as VEGAS, and DaVinci Resolve; hostDemo
    # --no-normalised-defaults): the default center (0.5, 0.5) is moved to the middle of the 768x576
    # (canonical) project, not left at the bottom left corner, and Center Changed stays off (issue #66,
    # SupportExt ofxsTransformDenormaliseDefaults). hostDemo sends no instanceChanged from
    # createInstance, so the Center Changed restore is not exercised here. A host with normalised
    # defaults gives the same center. A center set by the user stays (hostDemo sets it after
    # createInstance, as a user edit, so Center Changed is on).
    "Transform center, no normalised defaults|net.sf.openfx.TransformPlugin|filter|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 --frames 0 --no-normalised-defaults"
    "Transform center, normalised defaults|net.sf.openfx.TransformPlugin|filter|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 --frames 0"
    "Transform center set, no normalised defaults|net.sf.openfx.TransformPlugin|filter|float|value:center=100,50+value:transformCenterChanged=1||-i Source=checker:32 center=100,50 --frames 0 --no-normalised-defaults"

    # an infinite source pixel gives the filter's limit, not NaN (SupportExt's ofxsFilter.h): scinf.pfm, (inf, -inf, 0.25)
    # on the columns x < 32 and (0.25, 0.5, 0.75) elsewhere, translated by 0.5 with Cubic (0.46875 pixels, hostDemo's
    # PAR being 16/15). Each output pixel weighs two columns, and its own row by 1 and the next one by 0, which made
    # inf * 0 = NaN: columns 30 and 31 are (inf, -inf, 0.25), column 32 (inf, -inf, 0.5234) (the Cubic weight
    # 3 d^2 - 2 d^3 = 0.5469 of column 32 at d = 0.53125), column 33 (0.25, 0.5, 0.75). A NaN would leave the means
    # of R and G finite.
    "Transform infinite source, Cubic|net.sf.openfx.TransformPlugin|filter|float|tol=1e-5+mean=inf,-inf,0.443352,1||--nonfinite-inputs -i Source=file:scinf.pfm translate=0.5,0 filter=Cubic --frames 0 --window 30,0,34,48"

    # Lanczos4, Lanczos6, Sinc4 (#270): the impulse translated by 0.25 in y (the x weights are 1 and 0),
    # so each output pixel is one weight of the kernel at d = 0.75, divided by the sum of the
    # truncated kernel: Lanczos4 -0.08388 0.86861 0.233 -0.01773 (rows 31-34),
    # Lanczos6 0.03011 -0.13327 0.89277 0.27101 -0.068 0.00738 (rows 30-35), Sinc4 -0.20192 1.00962
    # 0.33654 -0.14423 (rows 31-34); with Clamp in version 1, each 1D pass is clamped to its two nearest pixels;
    # in version 2, Clamp sets the negative values to 0 and keeps the overshoot above 1, with Deringing each 1D
    # pass is clamped to the range of the values it read (#571)
    "Transform Lanczos4 impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.86861,0.86861,0.86861,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos4 --frames 0 --window 32,32,33,33"
    "Transform Lanczos4 impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=-0.08388,-0.08388,-0.08388,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos4 --frames 0 --window 32,31,33,32"
    "Transform Lanczos6 impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.89277,0.89277,0.89277,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos6 --frames 0 --window 32,32,33,33"
    "Transform Lanczos6 impulse row 30|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.03011,0.03011,0.03011,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Lanczos6 --frames 0 --window 32,30,33,31"
    "Transform Sinc4 impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1.00962,1.00962,1.00962,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 --frames 0 --window 32,32,33,33"
    "Transform Sinc4 impulse row 34|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=-0.14423,-0.14423,-0.14423,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 --frames 0 --window 32,34,33,35"
    "Transform 1 Sinc4 clamp impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1,1,1,1||-m 1 -i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,32,33,33"
    "Transform 1 Sinc4 clamp impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-m 1 -i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,31,33,32"
    "Transform Sinc4 clamp impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1.00962,1.00962,1.00962,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,32,33,33"
    "Transform Sinc4 clamp impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 clamp=1 --frames 0 --window 32,31,33,32"
    "Transform Sinc4 deringing impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 deringing=1 --frames 0 --window 32,32,33,33"
    "Transform Sinc4 deringing impulse row 31|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Sinc4 deringing=1 --frames 0 --window 32,31,33,32"

    # the 2- and 4-tap filters, the same impulse: row 32 is the weight of the next pixel at d = 0.75, row 33
    # that of the current one, times the x weight of the current pixel at d = 0 (1, but 8/9 for Mitchell,
    # 2/3 for Parzen and 1/2 for Notch, which do not interpolate): the formulas of ofxsFilter.h. Transform
    # renders this translation in two separable passes; IDistort, with a constant UV of (0, -0.25) (uvOffset
    # subtracts 0.25), samples each pixel with ofxsFilterInterpolate2D (four channels at once, float RGBA)
    "Transform Bilinear impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.75,0.75,0.75,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Bilinear --frames 0 --window 32,32,33,33"
    "Transform Bilinear impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.25,0.25,0.25,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Bilinear --frames 0 --window 32,33,33,34"
    "Transform Keys impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.86719,0.86719,0.86719,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Keys --frames 0 --window 32,32,33,33"
    "Transform Keys impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.22656,0.22656,0.22656,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Keys --frames 0 --window 32,33,33,34"
    "Transform Simon impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.87891,0.87891,0.87891,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Simon --frames 0 --window 32,32,33,33"
    "Transform Simon impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.26172,0.26172,0.26172,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Simon --frames 0 --window 32,33,33,34"
    "Transform Rifman impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.89062,0.89062,0.89062,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Rifman --frames 0 --window 32,32,33,33"
    "Transform Rifman impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.29688,0.29688,0.29688,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Rifman --frames 0 --window 32,33,33,34"
    "Transform Mitchell impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.69522,0.69522,0.69522,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Mitchell --frames 0 --window 32,32,33,33"
    "Transform Mitchell impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.22762,0.22762,0.22762,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Mitchell --frames 0 --window 32,33,33,34"
    "Transform Parzen impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.40799,0.40799,0.40799,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Parzen --frames 0 --window 32,32,33,33"
    "Transform Parzen impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.21007,0.21007,0.21007,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Parzen --frames 0 --window 32,33,33,34"
    "Transform Notch impulse|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.24219,0.24219,0.24219,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Notch --frames 0 --window 32,32,33,33"
    "Transform Notch impulse row 33|net.sf.openfx.TransformPlugin|filter|float|tol=1e-4+mean=0.17969,0.17969,0.17969,1||-i Source=file:kimpulse.pfm translate=0,0.25 filter=Notch --frames 0 --window 32,33,33,34"

    # a constant image stays constant (the weights sum to 1), also through CornerPin, Card3D and Reformat
    "Transform Lanczos6 rotate solid|net.sf.openfx.TransformPlugin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 rotate=30 filter=Lanczos6 --frames 0 --window 200,200,400,300"

    # Downscale Filtering (#270, #493): a 1-pixel checker scaled by 0.4 aliases with the supersampling
    # (Supersampling: 0.474 to 0.526); with Exact, the kernel widened by 2.5, it is uniform grey (0.4996 to 0.5004),
    # and with Feline, its Gaussian of exact variance (NatronGitHub/openfx-supportext#467), nearly so (max 0.50035)
    "Transform prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|range=0.499,0.501||-i Source=checker:1 scale=0.4,0.4 downscaleFiltering=Exact --frames 0 --window 300,250,340,290"
    "Transform no prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.005+max=0.5263,0.5263,0.5263,0.5263||-i Source=checker:1 scale=0.4,0.4 downscaleFiltering=Supersampling --frames 0 --window 300,250,340,290"

    # Downscale Filtering is Exact by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling in DirBlur 1 and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493); Transform 1 at Scale 0.4 aliases as "Transform no prefilter scale 0.4
    # checker"
    "Transform default prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|range=0.499,0.501+value:downscaleFiltering=Exact||-i Source=checker:1 scale=0.4,0.4 --frames 0 --window 300,250,340,290"
    "Transform 1 default no prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.005+max=0.5263,0.5263,0.5263,0.5263+value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 scale=0.4,0.4 --frames 0 --window 300,250,340,290"

    # Feline is nearly uniform too (0.499 to 0.501, max 0.50035): with Exact's max 0.5004 within the
    # tolerance, the value of the choice, not the maximum, tells it from Exact
    "Transform feline scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.0002+max=0.50035,0.50035,0.50035,0.50035+range=0.499,0.501+value:downscaleFiltering=Feline||-i Source=checker:1 scale=0.4,0.4 downscaleFiltering=Feline --frames 0 --window 300,250,340,290"
    "Transform prefilter tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Exact --frames 0 --window 250,200,450,330"

    # tiled renders are the same as the full render with the prefilter (the RoI covers the widened
    # kernel): anisotropic scale and rotation with the PAR of the PAL input, a perspective CornerPin,
    # DirBlur 1 (always the blurred path), motion blur, Lanczos6 near the image edge, render scale 0.5
    # (the RoI divides by it), Reformat and Card3D (projective: the RoI takes the 16x cap)
    "Transform prefilter scale 0.5 tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.4 rotate=30 filter=Lanczos4 downscaleFiltering=Exact --scale 0.5 --frames 0 --window 140,110,210,165"
    "Transform prefilter rotate scale tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.25,0.6 rotate=45 filter=Cubic downscaleFiltering=Exact --frames 0 --window 280,220,420,330"

    # the two-pass (separable) prefilter of the axis-swapped transforms, in tiles: Reformat's Turn and a
    # Transform rotation by 90 degrees (https://github.com/NatronGitHub/openfx-supportext/pull/291)
    "Transform prefilter rotate 90 tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=90 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 290,200,430,380"

    # Feline (https://github.com/NatronGitHub/openfx-supportext/pull/332), in tiles: a rotated
    # anisotropic scale (rendered lazily) and a perspective (per pixel); the source RoI grows by its reach
    "Transform feline tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Feline --frames 0 --window 250,200,450,330"
    "Transform feline skew tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 skewX=1 scale=0.5,0.5 filter=Cubic downscaleFiltering=Feline --frames 0 --window 280,220,420,330"

    # Rows (https://github.com/NatronGitHub/openfx-supportext/pull/349), in each plug-in of the family: its
    # kernels sum to 1, so a rotated solid stays solid inside the image, and tiles (rendered from their RoI)
    # match the full render
    "Transform rows rotate solid|net.sf.openfx.TransformPlugin|filter|float|value:downscaleFiltering=Rows+tol=1e-5+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 rotate=30 filter=Lanczos6 downscaleFiltering=Rows --frames 0 --window 300,250,420,330"
    "Transform rows tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Rows --frames 0 --window 250,200,450,330"

    # Regression (https://github.com/NatronGitHub/openfx-supportext/pull/291): the linear part of a
    # rotation by 180 or 270 degrees is exactly axis-aligned (cos and sin rounded to 6e-17, not 0, gave
    # a slightly rotated matrix). The translation carried the rounding of sin and cos until the exact
    # quarter turns of https://github.com/NatronGitHub/openfx-supportext/issues/296; each case says how
    # its ties depended on it:
    # - Impulse, rotation by 180 about the origin at scale 1/4: no translation (with the default centre,
    #   its rounding decided every tie before #296, see below), and every sample falls on a pixel corner of the 1-pixel checker
    #   with the same parity, 0 (SupportExt f0260a1 gave a mix of 0 and 1, mean 0.955);
    # - Box, rotation by 270 about 360.5,288, whole frame: the centre of the output column x=67 maps
    #   exactly onto the bottom edge of the source (fy = -0.5), where the inside test of
    #   ofxsFilterTransformPixel (bounds.y1 <= fy + 0.5) is a tie: inside, the column keeps its
    #   derivatives and Box integrates the source under it; outside, it is black. The exact transform
    #   is inside. SupportExt f0260a1's x-y term (-1.8e-16 (y+0.5)) put rows 343 and up outside (mean
    #   0.497226); the snapped matrix has none, and the rounding of the y translation
    #   (-72.49999999999994, +6e-14) kept the column inside. Since the exact quarter turns of
    #   https://github.com/NatronGitHub/openfx-supportext/issues/296, fy + 0.5 is exactly 0, the tie
    #   itself, and the column is inside, as for the exact transform (the same output, #473);
    # - Impulse, rotation by 180 about the default centre (the frame centre) at scale 1/4: every
    #   sample falls on a pixel corner (the source x is 1798 - 4 x), with the same parity, 0. Before the
    #   exact quarter turns, the rounding of the translation gave a mix of 0 and 1 (mean 0.975) (#473);
    # - Impulse, rotation by 90 about the frame centre: the bounds are the exact ones (the RoD x edges,
    #   94.9333 and 673.0667, are not ties) and the output is the rotated checker (no sample of this
    #   one falls on a source pixel edge: #492 doesn't change it);
    # - Impulse, rotation by 90 about the centre of a 32x32 image at PAR 16/15 (16 * 16/15, 16), as in
    #   tests/nuke: output columns 8 and 23 sample source rows 24 and 8 exactly on their bottom edge.
    #   The double rounding of the PAR put these positions just below the edge (23.999999999999996),
    #   and Impulse took rows 23 and 7 (0.734375 and 0.234375), unlike the tests/nuke reference; a
    #   position within 1e-9 pixel of an edge is now on it (SupportExt #334, #492).
    # Card3D builds its own rotations (Rotate, and the camera's Window Roll) with the same exact sine
    # and cosine (#473); with its defaults, it renders these as Transform does.
    "Transform rotate 180 scale 0.25 impulse checker|net.sf.openfx.TransformPlugin|filter|float|range=0,0||-i Source=checker:1 rotate=180 scale=0.25,0.25 center=0,0 filter=Impulse --frames 0 --window -100,-100,-60,-60"

    # Box, a quarter turn of checker:1: at the PAR of 16/15 it scales one axis down by 15/16, so with Black
    # Outside the RoD grows by Box's reach there and the edges fade
    # (https://github.com/NatronGitHub/openfx-supportext/pull/387): the mean over the RoD is 0.4945055 (it was
    # 0.4972376)
    "Transform rotate 270 box checker|net.sf.openfx.TransformPlugin|filter|float|tol=2e-6+mean=0.4945055,0.4945055,0.4945055,0.4945055||-i Source=checker:1 rotate=270 center=360.5,288 filter=Box --frames 0"
    "Transform rotate 180 scale 0.25 centred impulse checker|net.sf.openfx.TransformPlugin|filter|float|range=0,0+bounds=269,215,451,361||-i Source=checker:1 rotate=180 scale=0.25,0.25 filter=Impulse --frames 0"
    "Transform rotate 90 centred impulse checker|net.sf.openfx.TransformPlugin|filter|float|bounds=89,0,631,576+tol=1e-6+mean=0.4981550,0.4981550,0.4981550,0.4981550||-i Source=checker:1 rotate=90 filter=Impulse --frames 0"
    "Transform rotate 90 PAR tie impulse column 8|net.sf.openfx.TransformPlugin|filter|float|tol=1e-6+mean=0.765625,0.765625,0.765625,1||-i Source=file:vramp32.pfm rotate=90 center=17.066666666666666,16 filter=Impulse --frames 0 --window 8,4,9,28"
    "Transform rotate 90 PAR tie impulse column 23|net.sf.openfx.TransformPlugin|filter|float|tol=1e-6+mean=0.265625,0.265625,0.265625,1||-i Source=file:vramp32.pfm rotate=90 center=17.066666666666666,16 filter=Impulse --frames 0 --window 23,4,24,28"
    "Transform prefilter motion blur tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile+framesdiffer+gpuframes=0,1||-i Source=checker:3 -s scale@0=0.3,0.3 -s scale@2=0.1,0.1 -s rotate@0=0 -s rotate@2=20 motionBlur=1 downscaleFiltering=Exact --frames 1,0 --window 280,220,420,330"

    # Feline over many transforms (its RoI grows by its reach for each): DirBlur and motion blur, in
    # tiles. Motion Blur 0.25: 13 samples per pixel instead of up to 40 (the RoI is the same; 2 to 3
    # times faster, mostly in the full render that the tile is compared with)
    "Transform feline motion blur tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile+framesdiffer+gpuframes=0,1||-i Source=checker:3 -s scale@0=0.3,0.3 -s scale@2=0.1,0.1 -s rotate@0=0 -s rotate@2=20 motionBlur=0.25 downscaleFiltering=Feline --frames 1,0 --window 280,220,420,330"
    "Transform Lanczos6 edge tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:5 translate=3,2.5 rotate=10 filter=Lanczos6 --frames 0 --window 0,0,120,90"
    # Downscale Filtering Exact, Lanczos6, tiles against the full render
    # (https://github.com/NatronGitHub/openfx-supportext/issues/281): the source RoI of each tile comes
    # from the effect's own transform (https://github.com/NatronGitHub/openfx-supportext/pull/283).
    # Black Outside on: a tile from the corner of the RoD (black, outside the transformed image) across
    # the image corner (it is clipped to the RoD). Black Outside off: a tile over the image corner.
    # Regression (https://github.com/NatronGitHub/openfx-supportext/issues/273, fixed in
    # https://github.com/NatronGitHub/openfx-supportext/pull/286): with Black Outside off, a tile of
    # the RoD whose source RoI misses the source rendered black instead of repeating the source edge
    # (the RoI now reaches the nearest edge of the source). Transform: a corner of the RoD (the
    # bounding box of the rotated image) outside the image. The CornerPin case is one of the tiles of
    # CornerPin.sh ("CornerPin perspective black outside 0 top left corner tile").
    "Transform prefilter Lanczos6 black outside tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=15 filter=Lanczos6 downscaleFiltering=Exact black_outside=1 --frames 0 --window 0,0,300,250"
    "Transform prefilter Lanczos6 edge tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=15 filter=Lanczos6 downscaleFiltering=Exact black_outside=0 --frames 0 --window 230,180,330,260"
    "Transform prefilter Lanczos6 edge RoD corner tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=15 filter=Lanczos6 downscaleFiltering=Exact black_outside=0 --frames 0 --window 234,375,254,398"

    # Extend Edges (#534, https://github.com/NatronGitHub/openfx-supportext/pull/346), off by default: with Black
    # Outside off, the RoD is the transformed source RoD, here the 720x576 source scaled by 0.5 about its centre
    # (180,144,540,432). Checked, the RoD also covers the source RoD (0,0,720,576), where the filters repeat the
    # source's edge pixels, as with Black Outside off: a solid source gives a solid output, also in the corners
    # outside the transformed image, and a tile there matches the full render, a rotated checker included. With
    # Black Outside on, Extend Edges changes nothing. hostDemo's pixel aspect ratio is 16/15, so a translation of
    # 200 is 187.5 pixels (the RoD ends at 908). CornerPin, TransformMasked and CornerPinMasked have cases of it too.
    "Transform extend edges default off|net.sf.openfx.TransformPlugin|filter|float|value:extendEdges=0+bounds=180,144,540,432||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=0 --frames 0"
    "Transform extend edges scale 0.5|net.sf.openfx.TransformPlugin|filter|float|bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=0 extendEdges=1 --frames 0"
    "Transform extend edges corner|net.sf.openfx.TransformPlugin|filter|float|bounds=0,0,100,80+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=0 extendEdges=1 --frames 0 --window 0,0,100,80"
    "Transform extend edges translate|net.sf.openfx.TransformPlugin|filter|float|bounds=0,0,908,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 translate=200,0 black_outside=0 extendEdges=1 --frames 0 --window -100,-100,1100,700"
    "Transform extend edges tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile+bounds=0,0,200,150||-i Source=checker:3 scale=0.5,0.5 rotate=15 filter=Lanczos6 black_outside=0 extendEdges=1 --frames 0 --window 0,0,200,150"

    # (with Black Outside, the RoD of the image scaled down grows by the filter's reach, where its edges fade:
    # https://github.com/NatronGitHub/openfx-supportext/pull/387; it was 179,143,541,433)
    "Transform extend edges black outside|net.sf.openfx.TransformPlugin|filter|float|bounds=178,141,542,435||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=1 extendEdges=1 --frames 0"

    # SupportExt#205-#207 (part of #273): a huge shutter (hosts may not clamp to the 1000-frame range) gives an
    # infinite RoD; the RoD loop, which samples the shutter every quarter frame, did not end before #207
    "Transform shutter 1e30|net.sf.openfx.TransformPlugin|filter|float|nonconst||-i Source=ramp motionBlur=1 shutter=1e30"
)
# The tile renders of Transform (_tile_renders in rendertest.sh), next to the Lanczos6 prefilter tiles
# above: rotated, RoD 234,174,486,402 with Black Outside off, one pixel larger with it on
# (233,173,487,403), with Black Outside off and on, a tile across each side of the RoD (left, right,
# bottom and top edge) and across each of its corners (#477); TransformMasked.sh renders one edge and
# one corner masked at Mix 0.5 (the RoD is then the whole frame, so the other tiles add little to
# these two, and the source under the tile is read too). The plain tiles are outside the image.
# Black Outside on: they are (nearly) black. Black Outside off: they repeat the image edge; before
# https://github.com/NatronGitHub/openfx-supportext/pull/286 (#273), the corner tiles, whose source
# RoI missed the source, were black and failed (the edge tiles passed: the Lanczos6 kernel reaches
# the source there). The top left corner tile, Black Outside off, is "Transform prefilter Lanczos6
# edge RoD corner tile" above, extended across the RoD corner (that one stays inside the RoD, and
# keeps the regression's name).
_tile_renders "Transform" TransformPlugin "scale=0.3,0.3 rotate=15" \
    "left_edge=214,280,239,330 right_edge=481,246,506,296 bottom_edge=320,163,370,188 top_edge=350,388,400,413 bottom_left_corner=224,164,254,201 bottom_right_corner=466,164,496,201 top_left_corner=224,375,254,412 top_right_corner=466,375,496,412"

# The GPU render of the Transform3x3 plug-ins (Transform 2, TransformMasked 2, CornerPin 2, CornerPinMasked 2, Card3D
# 2 and Reformat 3: SupportExt's transform3x3ProcessGPU). With RENDERTEST_GPU=opencl, metal or cuda, rendertest.sh
# renders each float render of this list again on the GPU and compares it with the CPU render: each sample within a
# relative 1e-5 (absolute floor 1e-6), with the same NaN and infinity class. These cases cover what the GPU renders:
# motion blur at Motion Blur 1, 10 and 100 (a transform animated over the shutter, at two frames whose images must
# differ, framesdiffer, and that the GPU must both render, gpuframes=; at render scale 1 and 0.5, on mergea.pfm's
# colours from -1 to 3 and alphas from -0.5 to 1.5, and on NaN and infinite samples), the paths without blur (None,
# Supersampling, Exact and Feline) with each filter, Clamp, Deringing and Black Outside, the copy of a source pixel
# map (a translation by whole pixels, a quarter turn with square pixels, --par=1, and a flip, NaN copied as it is:
# unnan.pfm's red is NaN and +inf on its left columns, so their means are null), and RGB and Alpha images. Rows and
# Directional Blur render on the CPU (the instance's GPU decision): their GPU renders are CPU retries, which compare
# equal. The other plug-ins' files have their own cases of the same.
_a="-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 -s translate@0=0,0 -s translate@2=48,16 -s rotate@0=0 -s rotate@2=24"
tests+=(
    "Transform GPU motion blur 1|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1||$_a motionBlur=1 --frames 1,0"
    "Transform GPU motion blur 10|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1||$_a motionBlur=10 --frames 1,0"
    "Transform GPU motion blur 100|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1||$_a motionBlur=100 --frames 1,0"
    "Transform GPU motion blur scale 0.5|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1||$_a motionBlur=1 --scale 0.5 --frames 1,0"
    "Transform GPU motion blur shutter offset|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1||$_a motionBlur=1 shutter=2 shutterOffset=Centered --frames 1,0"
    # gputies=: sample-count ties (SupportExt's doc/gpu-filters.md, Section 8.2): the variance asks the CPU for 26.98
    # samples at the pixel (189, 158) of frame 1, and for 19.97 at (187, 157). It takes 26 and 19; Metal, an NVIDIA GPU
    # and PoCL take 27 at the first, and PoCL 20 at the second: 2.2e-5 and 2.2e-4 apart. At (158, 139) of frame 0, it
    # asks for 21.94; with 22, the next check asks for more, up to 40, and the mean moves by 2.2e-3. The numbers of
    # gputies=, here, in CornerPin.sh and in Card3D.sh, are those of the pixels of a file that tie when each sample of
    # the CPU changes by a random 1e-6 of its value; the other motion blur renders have none
    "Transform GPU motion blur Lanczos6 black outside 0|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1+gputies=2||$_a motionBlur=1 filter=Lanczos6 black_outside=0 --frames 1,0"
    "Transform GPU motion blur scaled down|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1||-i Source=checker:3 -s scale@0=0.3,0.3 -s scale@2=0.1,0.1 -s rotate@0=0 -s rotate@2=20 motionBlur=1 --frames 1,0 --window 280,220,420,330"
    "Transform GPU motion blur RGB|net.sf.openfx.TransformPlugin|filter|float|nonconst+comps=RGB+framesdiffer+gpuframes=0,1||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100#rgb center=125,116 -s translate@0=0,0 -s translate@2=48,16 -s rotate@0=0 -s rotate@2=24 motionBlur=1 --frames 1,0"
    "Transform GPU motion blur Alpha|net.sf.openfx.TransformPlugin|filter|float|nonconst+comps=Alpha+framesdiffer+gpuframes=0,1||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100#alpha center=125,116 -s translate@0=0,0 -s translate@2=48,16 -s rotate@0=0 -s rotate@2=24 motionBlur=1 --frames 1,0"
    "Transform GPU motion blur NaN and infinities|net.sf.openfx.TransformPlugin|filter|float|notidentity+framesdiffer+gpuframes=0,1||--nonfinite-inputs -i Source=file:unnan.pfm -s translate@0=0,0 -s translate@2=12,4 -s rotate@0=0 -s rotate@2=6 center=34,24 motionBlur=10 --frames 1,0"
    "Transform GPU NaN and infinities Cubic|net.sf.openfx.TransformPlugin|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm translate=0.5,0.25 rotate=5 center=34,24 filter=Cubic --frames 0"
    "Transform GPU pixel map translate|net.sf.openfx.TransformPlugin|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm translate=16,8 filter=Cubic --frames 0"
    "Transform GPU pixel map rotate 90|net.sf.openfx.TransformPlugin|filter|float|notidentity||--nonfinite-inputs --par=1 -i Source=file:unnan.pfm rotate=90 center=24,24 filter=Cubic --frames 0"
    "Transform GPU pixel map flip|net.sf.openfx.TransformPlugin|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm scale=-1,1 center=34.13333333333333,24 filter=Cubic --frames 0"
    "Transform GPU clamp|net.sf.openfx.TransformPlugin|filter|float|nonconst||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 rotate=20 scale=1.7,1.3 filter=Rifman clamp=1 --frames 0"
    "Transform GPU deringing|net.sf.openfx.TransformPlugin|filter|float|nonconst||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 rotate=20 scale=1.7,1.3 filter=Sinc4 deringing=1 --frames 0"
    # The (CPU) cases check only that the output equals the CPU render: rendertest can't tell a declined GPU render
    # from a matching one; SupportExt's GPU decision tests check that these settings turn the GPU off
    "Transform GPU rows (CPU)|net.sf.openfx.TransformPlugin|filter|float|nonconst||-i Source=checker:3 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Rows --frames 0 --window 250,200,450,330"
    "Transform GPU directional blur (CPU)|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer||$_a motionBlur=1 directionalBlur=1 --frames 1,0"
)
# each filter with each path without blur (Exact is the default), rotated and scaled down
for _f in Impulse Box Bilinear Cubic Keys Simon Rifman Mitchell Parzen Notch Lanczos4 Lanczos6 Sinc4; do
    for _d in None Supersampling Exact Feline; do
        tests+=("Transform GPU $_f $_d|net.sf.openfx.TransformPlugin|filter|float|nonconst||-i Source=checker:3 rotate=30 scale=0.6,0.45 filter=$_f downscaleFiltering=$_d --frames 0 --window 280,220,440,340")
    done
done
unset _a _f _d

# Keyed parameters, GPU against CPU at three frames of one instance, out of order: a GPU render with the values of another
# frame is another image (framesdiffer), and a frame that goes to the CPU fails (gpuframes=)
tests+=(
    "Transform GPU keyed|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 -s translate@0=0,0 -s translate@4=24,8 -s rotate@0=0 -s rotate@4=40 -s scale@0=1,1 -s scale@4=0.5,0.7 --window 118,112,132,122 --frames 3,0,1"
    "Transform GPU keyed motion blur|net.sf.openfx.TransformPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 -s translate@0=0,0 -s translate@4=16,6 -s rotate@0=0 -s rotate@4=40 -s scale@0=1,1 -s scale@4=0.5,0.7 motionBlur=1 downscaleFiltering=None --window 118,112,132,122 --frames 3,0,1"
)
