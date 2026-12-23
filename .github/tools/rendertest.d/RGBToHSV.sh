# shellcheck shell=bash
# The renders of RGBToHSV, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the conventions in the ColorTransform descriptions (#296): HSV of the values as given (no
    # transfer function), hue in [0,1): (0.25,0.5,0.125) -> H = (2 - 1/3)/6, S = 0.375/0.5, V = 0.5
    "RGBToHSV as given|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.2777778,0.75,0.5,1||-i Source=solid:0.25,0.5,0.125,1"

    # Transfer Function sRGB (= 1): the conventions of the tests/nuke reference's Colorspace (#296). Linear
    # RGB is sRGB-encoded first: (0.25,0.5,0.125) -> R'G'B' (0.5370987,0.7353570,0.3896757)
    "RGBToHSV sRGB|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.2619509,0.4715861,0.7353570,1||-i Source=solid:0.25,0.5,0.125,1 transferFunction=1"

    # max + min < 0: R'G'B' (-0.5,-0.25,0.25) is converted negated, (0.5,0.25,-0.25): H 1/9, S 0.75/0.5,
    # V -0.5; HSVToRGB inverts it
    "RGBToHSV sRGB negative|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.1111111,1.5,-0.5,1||-i Source=solid:-0.03869969,-0.01934985,0.05087609,1 transferFunction=1"

    # an infinite R' (12.92 * -3e38 overflows): S is 1 and H 0, not inf / inf (NaN); V and L are infinite,
    # so there is no mean, but a NaN pixel fails the render
    "RGBToHSV sRGB infinite|net.sf.openfx.RGBToHSV|filter|float|comps=RGBA||-i Source=solid:-3e38,0.5,0,1 transferFunction=1"

    # Unpremult (version 2, SupportExt #414): the colour is divided by an alpha in (0, 1) only; at alpha 2 it is
    # converted as it is, (0.5,1,0.25) -> V 1, and the alpha is kept. Version 1 divided by 2: V 0.5
    "RGBToHSV unpremult alpha 0.5|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.2777778,0.75,0.5,0.5||-i Source=solid:0.125,0.25,0.0625,0.5 premult=1"
    "RGBToHSV unpremult alpha 2|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.2777778,0.75,1,2||-i Source=solid:0.5,1,0.25,2 premult=1"
    "RGBToHSV 1 unpremult alpha 2|net.sf.openfx.RGBToHSV|filter|float|tol=1e-5+mean=0.2777778,0.75,0.5,2||-m 1 -i Source=solid:0.5,1,0.25,2 premult=1"

    # an infinite colour gives the limits of the formulas (openfx-supportext#496), not NaN: pixel (0,0) of infopp.pfm
    # unpremultiplies to (-inf, inf, 0.25), whose H is 5/12, S 2 and V inf, premultiplied again by its alpha 1e-3; the
    # other pixels are grey (H = S = 0). A NaN fails the render.
    "RGBToHSV infinite colour|net.sf.openfx.RGBToHSV|filter|float|tol=1e-3+mean=0,0,inf,1||-i Source=file:infopp.pfm+infsrc.alpha.pfm premult=1 --frames 0"
)
