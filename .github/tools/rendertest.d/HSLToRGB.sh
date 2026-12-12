# shellcheck shell=bash
# The renders of HSLToRGB, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ColorTransform on the degenerate inputs that gave NaN or inf before openfx-supportext#55
    # (hue in [0,1]): HSL with l=0 and s!=0 (0/0 in hsl_to_rgb); RGB->HSI with a subnormal
    # sum (3/sum overflows, inf*0); RGB->HSL near white (2-(max+min) rounds to 0: s=inf)
    "HSLToRGB l=0|net.sf.openfx.HSLToRGB|filter|*|mean=0,0,0,1||-i Source=solid:0.3,0.5,0,1"

    # the saturation is not clamped: R'G'B' (1.5,1.2,0.8): L 1.15, S 0.7 / (2 - 2.3)
    "HSLToRGB sRGB above 1|net.sf.openfx.HSLToRGB|filter|float|tol=1e-5+mean=2.537155,1.516837,0.6038273,1||-i Source=solid:0.0952381,-2.3333333,1.15,1 transferFunction=1"

    # a negated colour whose L is below -0.5: R'G'B' (-2,-1,0.5) is converted as (2,1,-0.5), H 0.1, L -0.75,
    # and S is chosen by the signed L: 2.5 / (2 + -0.5), not 2.5 / (2 - 1.5); HSLToRGB inverts it
    "HSLToRGB sRGB negated L < -0.5|net.sf.openfx.HSLToRGB|filter|float|tol=1e-5+mean=-0.1547988,-0.07739938,0.2140411,1||-i Source=solid:0.1,1.6666667,-0.75,1 transferFunction=1"
)
