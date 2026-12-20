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
)
