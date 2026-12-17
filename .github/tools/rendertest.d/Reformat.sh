# shellcheck shell=bash
# The renders of Reformat, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # a constant image stays constant (the weights sum to 1), also through CornerPin, Card3D and Reformat
    "Reformat Lanczos6 scale 0.5 solid|net.sf.openfx.Reformat|filter|float|multipar=true+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 reformatType=Scale reformatScale=0.5,0.5 filter=Lanczos6 --frames 0 --window 100,100,200,200"
    "Reformat default prefilter scale 0.4 checker|net.sf.openfx.Reformat|filter|float|range=0.499,0.501+value:downscaleFiltering=Exact||-i Source=checker:1 reformatType=Scale reformatScale=0.4,0.4 --frames 0 --window 100,100,140,140"
    "Reformat 2 default no prefilter|net.sf.openfx.Reformat|filter|float|value:downscaleFiltering=Supersampling||-m 2 -i Source=checker:1 --frames 0 --window 100,100,140,140"
    "Reformat 1 default no prefilter|net.sf.openfx.Reformat|filter|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 --frames 0 --window 100,100,140,140"

    # CornerPin with two pins (#270): version 2 maps them with a similarity of the pixel grid, version 1
    # with a similarity of canonical coordinates. (0,0) and (768,0) to (0,0) and (0,768) on the PAL input
    # (PAR 768/720): a rotation by 90 degrees, with a scale of 768/720 in pixels (the output RoD is
    # x -614.4..0, y 0..768 pixels) or of 1 in canonical coordinates (x -540..0 pixels, y 0..768),
    # one more pixel on each side for the filter (except y1, clipped by the window at 0); in pixels, version 1
    # scales the image down along one axis, so with Black Outside its RoD grows by one more pixel on each side,
    # where the edges fade (https://github.com/NatronGitHub/openfx-supportext/pull/387; it was -541,0,1,769)
    "Reformat prefilter scale 0.4 checker|net.sf.openfx.Reformat|filter|float|range=0.499,0.501||-i Source=checker:1 reformatType=Scale reformatScale=0.4,0.4 downscaleFiltering=Exact --frames 0 --window 100,100,140,140"
    "Reformat prefilter tile|net.sf.openfx.Reformat|filter|float|nonconst+tile||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 40,40,160,140"
    "Reformat prefilter turn tile|net.sf.openfx.Reformat|filter|float|nonconst+tile||-i Source=checker:3 reformatType=Scale reformatScale=0.3,0.45 turn=1 filter=Lanczos6 downscaleFiltering=Exact --frames 0 --window 40,40,160,140"
)
