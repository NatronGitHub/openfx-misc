# shellcheck shell=bash
# The renders of Transform, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Source and Output are RGBA only (issue #474): the host converts RGB and Alpha inputs to RGBA,
    # and Premult and Unpremult set Output to RGBA only in the general context. hostDemo, as Natron,
    # gives an RGB input an alpha of 1 (Opaque: passed through) and puts an Alpha input in all four
    # channels, so R, G and B are multiplied (Premult: alpha squared) or divided (Unpremult: 1) by it.
    "Transform|net.sf.openfx.TransformPlugin|filter|*|nonconst+changed:Source||-i Source=checker:32 rotate=30 scale=0.8,0.8"

    # R is not drawn: the red of Color 0 does not count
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
    "Transform default prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|range=0.499,0.501+value:downscaleFiltering=Exact||-i Source=checker:1 scale=0.4,0.4 --frames 0 --window 300,250,340,290"
    "Transform 1 default no prefilter scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.005+max=0.5263,0.5263,0.5263,0.5263+value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 scale=0.4,0.4 --frames 0 --window 300,250,340,290"
    "Transform feline scale 0.4 checker|net.sf.openfx.TransformPlugin|filter|float|tol=0.0002+max=0.50035,0.50035,0.50035,0.50035+range=0.499,0.501+value:downscaleFiltering=Feline||-i Source=checker:1 scale=0.4,0.4 downscaleFiltering=Feline --frames 0 --window 300,250,340,290"
    "Transform prefilter tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Exact --frames 0 --window 250,200,450,330"

    # tiled renders are the same as the full render with the prefilter (the RoI covers the widened
    # kernel): anisotropic scale and rotation with the PAR of the PAL input, a perspective CornerPin,
    # DirBlur 1 (always the blurred path), motion blur, Lanczos6 near the image edge, render scale 0.5
    # (the RoI divides by it), Reformat and Card3D (projective: the RoI takes the 16x cap)
    "Transform prefilter scale 0.5 tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.4 rotate=30 filter=Lanczos4 downscaleFiltering=Exact --scale 0.5 --frames 0 --window 140,110,210,165"
    "Transform prefilter rotate scale tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.25,0.6 rotate=45 filter=Cubic downscaleFiltering=Exact --frames 0 --window 280,220,420,330"
    "Transform prefilter rotate 90 tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=90 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 290,200,430,380"
    "Transform feline tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Feline --frames 0 --window 250,200,450,330"
    "Transform feline skew tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 skewX=1 scale=0.5,0.5 filter=Cubic downscaleFiltering=Feline --frames 0 --window 280,220,420,330"
    "Transform rows rotate solid|net.sf.openfx.TransformPlugin|filter|float|value:downscaleFiltering=Rows+tol=1e-5+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 rotate=30 filter=Lanczos6 downscaleFiltering=Rows --frames 0 --window 300,250,420,330"
    "Transform rows tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:4 scale=0.3,0.4 rotate=20 filter=Lanczos4 downscaleFiltering=Rows --frames 0 --window 250,200,450,330"
    "Transform rotate 180 scale 0.25 impulse checker|net.sf.openfx.TransformPlugin|filter|float|range=0,0||-i Source=checker:1 rotate=180 scale=0.25,0.25 center=0,0 filter=Impulse --frames 0 --window -100,-100,-60,-60"
    "Transform rotate 270 box checker|net.sf.openfx.TransformPlugin|filter|float|tol=2e-6+mean=0.4945055,0.4945055,0.4945055,0.4945055||-i Source=checker:1 rotate=270 center=360.5,288 filter=Box --frames 0"
    "Transform rotate 180 scale 0.25 centred impulse checker|net.sf.openfx.TransformPlugin|filter|float|range=0,0+bounds=269,215,451,361||-i Source=checker:1 rotate=180 scale=0.25,0.25 filter=Impulse --frames 0"
    "Transform rotate 90 centred impulse checker|net.sf.openfx.TransformPlugin|filter|float|bounds=89,0,631,576+tol=1e-6+mean=0.4981550,0.4981550,0.4981550,0.4981550||-i Source=checker:1 rotate=90 filter=Impulse --frames 0"
    "Transform rotate 90 PAR tie impulse column 8|net.sf.openfx.TransformPlugin|filter|float|tol=1e-6+mean=0.765625,0.765625,0.765625,1||-i Source=file:vramp32.pfm rotate=90 center=17.066666666666666,16 filter=Impulse --frames 0 --window 8,4,9,28"
    "Transform rotate 90 PAR tie impulse column 23|net.sf.openfx.TransformPlugin|filter|float|tol=1e-6+mean=0.265625,0.265625,0.265625,1||-i Source=file:vramp32.pfm rotate=90 center=17.066666666666666,16 filter=Impulse --frames 0 --window 23,4,24,28"
    "Transform prefilter motion blur tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 -s scale@0=0.3,0.3 -s scale@1=0.2,0.2 -s rotate@0=0 -s rotate@1=10 motionBlur=1 downscaleFiltering=Exact --frames 0 --window 280,220,420,330"
    "Transform feline motion blur tile|net.sf.openfx.TransformPlugin|filter|float|nonconst+tile||-i Source=checker:3 -s scale@0=0.3,0.3 -s scale@1=0.2,0.2 -s rotate@0=0 -s rotate@1=10 motionBlur=0.25 downscaleFiltering=Feline --frames 0 --window 280,220,420,330"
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
    "Transform extend edges black outside|net.sf.openfx.TransformPlugin|filter|float|bounds=178,141,542,435||-i Source=solid:0.25,0.5,0.75,1 scale=0.5,0.5 black_outside=1 extendEdges=1 --frames 0"

    # SupportExt#205-#207 (part of #273): a huge shutter (hosts may not clamp to the 1000-frame range) gives an
    # infinite RoD; the RoD loop, which samples the shutter every quarter frame, did not end before #207
    "Transform shutter 1e30|net.sf.openfx.TransformPlugin|filter|float|nonconst||-i Source=ramp motionBlur=1 shutter=1e30"
)
# The tile renders of Transform (see _tile_renders in rendertest.sh).
_tile_renders "Transform" TransformPlugin "scale=0.3,0.3 rotate=15" \
    "left_edge=214,280,239,330 right_edge=481,246,506,296 bottom_edge=320,163,370,188 top_edge=350,388,400,413 bottom_left_corner=224,164,254,201 bottom_right_corner=466,164,496,201 top_left_corner=224,375,254,412 top_right_corner=466,375,496,412"
