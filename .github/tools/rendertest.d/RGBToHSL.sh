# shellcheck shell=bash
# The renders of RGBToHSL, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ColorTransform on the degenerate inputs that gave NaN or inf before openfx-supportext#55
    # (hue in [0,1]): HSL with l=0 and s!=0 (0/0 in hsl_to_rgb); RGB->HSI with a subnormal
    # sum (3/sum overflows, inf*0); RGB->HSL near white (2-(max+min) rounds to 0: s=inf)
    "RGBToHSL near white|net.sf.openfx.RGBToHSL|filter|float|mean=0.1667,1,1,1||-i Source=solid:1,1,0.99999994,1"

    # RGBToHSL outside [0,1] (#399, openfx-supportext#215): the hue comes from the unclamped channels,
    # the saturation from the colour clamped to [0,1]. (2, 0.5, 0): H = (0.5 / 2) / 6 (it was 0.917),
    # S 1, L 1; the grey (2, 2, 2): H 0, S 0 (it was 1), L 2
    "RGBToHSL out of range|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.0416667,1,1,1||-i Source=solid:2,0.5,0,1"
    "RGBToHSL grey above 1|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0,0,2,1||-i Source=solid:2,2,2,1"

    # Transfer Function sRGB (= 1): the conventions of the tests/nuke reference's Colorspace (#296). Linear
    # RGB is sRGB-encoded first: (0.25,0.5,0.125) -> R'G'B' (0.5370987,0.7353570,0.3896757)
    "RGBToHSL sRGB|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.2619509,0.3958406,0.5619649,1||-i Source=solid:0.25,0.5,0.125,1 transferFunction=1"

    # the saturation is not clamped: R'G'B' (1.5,1.2,0.8): L 1.15, S 0.7 / (2 - 2.3)
    "RGBToHSL sRGB above 1|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.0952381,-2.3333333,1.15,1||-i Source=solid:2.537155,1.516837,0.6038273,1 transferFunction=1"

    # a negated colour whose L is below -0.5: R'G'B' (-2,-1,0.5) is converted as (2,1,-0.5), H 0.1, L -0.75,
    # and S is chosen by the signed L: 2.5 / (2 + -0.5), not 2.5 / (2 - 1.5); HSLToRGB inverts it
    "RGBToHSL sRGB negated L < -0.5|net.sf.openfx.RGBToHSL|filter|float|tol=1e-5+mean=0.1,1.6666667,-0.75,1||-i Source=solid:-0.1547988,-0.07739938,0.2140411,1 transferFunction=1"

    # an infinite R' (12.92 * -3e38 overflows): S is 1 and H 0, not inf / inf (NaN); V and L are infinite,
    # so there is no mean, but a NaN pixel fails the render
    "RGBToHSL sRGB infinite|net.sf.openfx.RGBToHSL|filter|float|comps=RGBA||-i Source=solid:-3e38,0.5,0,1 transferFunction=1"
)
