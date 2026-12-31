# shellcheck shell=bash
# The renders of Reformat, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # a constant image stays constant (the weights sum to 1), also through CornerPin, Card3D and Reformat
    "Reformat Lanczos6 scale 0.5 solid|net.sf.openfx.Reformat|filter|float|multipar=true+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 reformatType=Scale reformatScale=0.5,0.5 filter=Lanczos6 --frames 0 --window 100,100,200,200"

    # Downscale Filtering is Exact by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling in DirBlur 1 and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493)
    "Reformat default prefilter scale 0.4 checker|net.sf.openfx.Reformat|filter|float|range=0.499,0.501+value:downscaleFiltering=Exact||-i Source=checker:1 reformatType=Scale reformatScale=0.4,0.4 --frames 0 --window 100,100,140,140"
    "Reformat 2 default no prefilter|net.sf.openfx.Reformat|filter|float|value:downscaleFiltering=Supersampling||-m 2 -i Source=checker:1 --frames 0 --window 100,100,140,140"
    "Reformat 1 default no prefilter|net.sf.openfx.Reformat|filter|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 --frames 0 --window 100,100,140,140"
    "Reformat prefilter scale 0.4 checker|net.sf.openfx.Reformat|filter|float|range=0.499,0.501||-i Source=checker:1 reformatType=Scale reformatScale=0.4,0.4 downscaleFiltering=Exact --frames 0 --window 100,100,140,140"

    # tiled renders are the same as the full render with the prefilter (the RoI covers the widened
    # kernel): anisotropic scale and rotation with the PAR of the PAL input, a perspective CornerPin,
    # DirBlur (always the blurred path), motion blur, Lanczos6 near the image edge, render scale 0.5
    # (the RoI divides by it), Reformat and Card3D (projective: the RoI takes the 16x cap)
    "Reformat prefilter tile|net.sf.openfx.Reformat|filter|float|nonconst+tile||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 40,40,160,140"

    # the two-pass (separable) prefilter of the axis-swapped transforms, in tiles: Reformat's Turn and a
    # Transform rotation by 90 degrees (https://github.com/NatronGitHub/openfx-supportext/pull/291)
    "Reformat prefilter turn tile|net.sf.openfx.Reformat|filter|float|nonconst+tile||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 turn=1 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 40,40,160,140"

    # Keep Origin (#617): the output format starts at the input format's lower-left corner instead of (0, 0).
    # The input's RoD (its format in hostDemo, Use Source RoD) is 160,50-320,250 in canonical coordinates; To Box
    # 100x100 of PAR 1, Distort: the output is 160,50-260,150 in canonical coordinates, and 0,0-100,100 without
    # Keep Origin. hostDemo keeps the output at the PAR of the PAL project (16/15), so the bounds, in its pixels, are
    # 150,50-244,150 and 0,0-94,100.
    "Reformat to box, keep origin|net.sf.openfx.Reformat|filter|float|bounds=150,50,244,150||-i Source=rod:160,50,320,250 reformatType=1 boxSize=100,100 resize=Distort keepOrigin=1 --frames 0"
    "Reformat to box, origin 0|net.sf.openfx.Reformat|filter|float|bounds=0,0,94,100||-i Source=rod:160,50,320,250 reformatType=1 boxSize=100,100 resize=Distort --frames 0"
    # Keep Origin with a box PAR of 2: the origin is the input's corner in output pixels, rounded (171 / 2 = 85.5
    # gives pixel 86, x 172 in canonical coordinates), and the 100x100 box is 200 wide: 172,50-372,150, which are
    # 161.25,50-348.75,150 in hostDemo's pixels
    "Reformat to box PAR 2, keep origin|net.sf.openfx.Reformat|filter|float|bounds=161,50,349,150||-i Source=rod:171,50,331,250 reformatType=1 boxSize=100,100 boxPar=2 resize=Distort keepOrigin=1 --frames 0"
    # Keep Origin with Resize None and Center: the input (160 by 200) is centred in the box, which starts at the
    # input's corner: -30,-50-130,150 moved by 160,50 is 130,0-290,200 (121.875,0-271.875,200 in hostDemo's pixels)
    "Reformat none, center, keep origin|net.sf.openfx.Reformat|filter|float|bounds=121,0,272,200||-i Source=rod:160,50,320,250 reformatType=1 boxSize=100,100 resize=None reformatCentered=1 keepOrigin=1 --frames 0"
    # Keep Origin with Resize None, Turn and no Center: the turned input (200 by 160) starts at the input's corner,
    # 160,50-360,210 (150,50-337.5,210 in hostDemo's pixels)
    "Reformat none, turn, keep origin|net.sf.openfx.Reformat|filter|float|bounds=150,50,338,210||-i Source=rod:160,50,320,250 reformatType=1 boxSize=100,100 resize=None reformatCentered=0 turn=1 keepOrigin=1 --frames 0"
    # Keep Origin moves the content with the format: autocrop.pfm at pixel 100,50 is white at 110-142, 58-74; scaled
    # by 2 from its corner, the white is at 120-184, 66-98, and black below and left of it (without Keep Origin, it
    # would be at 220-284, 116-148)
    "Reformat scale 2, keep origin, white|net.sf.openfx.Reformat|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:autocrop.pfm@100,50 reformatType=Scale reformatScale=2,2 filter=Impulse keepOrigin=1 --frames 0 --window 125,70,180,95"
    "Reformat scale 2, keep origin, black|net.sf.openfx.Reformat|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:autocrop.pfm@100,50 reformatType=Scale reformatScale=2,2 filter=Impulse keepOrigin=1 --frames 0 --window 100,50,115,62"
    # Clamp (Reformat 3, #571) sets the negative values to 0 and keeps Rifman's overshoot above 1; Deringing limits it
    # to the range of the source values read; Reformat 2's Clamp is the range clamp of Natron 2.5.0
    "Reformat clamp keeps the overshoot|net.sf.openfx.Reformat|filter|float|range=0,1.5+tol=1e-3+max=1.3398,1.3398,1.3398,1.3398||-i Source=checker:3 reformatType=Scale reformatScale=1.3,1.3 filter=Rifman clamp=1 --frames 0"
    "Reformat deringing|net.sf.openfx.Reformat|filter|float|range=0,1.0001||-i Source=checker:3 reformatType=Scale reformatScale=1.3,1.3 filter=Rifman clamp=0 deringing=1 --frames 0"
    "Reformat 2 clamp|net.sf.openfx.Reformat|filter|float|range=0,1.0001||-m 2 -i Source=checker:3 reformatType=Scale reformatScale=1.3,1.3 filter=Rifman clamp=1 --frames 0"
)
# The GPU render (see Transform.sh): Reformat has no motion blur, and offers Exact and Supersampling; a whole scale
# with Turn, Flip and Flop is a copy of a source pixel map (NaN copied as it is)
tests+=(
    "Reformat GPU scale 0.45 Exact|net.sf.openfx.Reformat|filter|float|nonconst||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 40,40,160,140"
    "Reformat GPU scale 0.45 Supersampling|net.sf.openfx.Reformat|filter|float|nonconst||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 filter=Lanczos6 downscaleFiltering=Supersampling --frames 0 --window 40,40,160,140"
    "Reformat GPU scale 1.3 Rifman|net.sf.openfx.Reformat|filter|float|nonconst||-i Source=file:mergea.pfm+mergea.alpha.pfm reformatType=Scale reformatScale=1.3,1.3 filter=Rifman --frames 0"
    "Reformat GPU pixel map turn flip flop|net.sf.openfx.Reformat|filter|float|notidentity||--nonfinite-inputs -i Source=file:unnan.pfm reformatType=Scale reformatScale=1,1 turn=1 flip=1 flop=1 filter=Cubic --frames 0"
)
