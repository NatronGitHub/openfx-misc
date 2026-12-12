# shellcheck shell=bash
# The renders of RGBToHSI, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ColorTransform on the degenerate inputs that gave NaN or inf before openfx-supportext#55
    # (hue in [0,1]): HSL with l=0 and s!=0 (0/0 in hsl_to_rgb); RGB->HSI with a subnormal
    # sum (3/sum overflows, inf*0); RGB->HSL near white (2-(max+min) rounds to 0: s=inf)
    "RGBToHSI subnormal|net.sf.openfx.RGBToHSI|filter|float|mean=0,1,0,1||-i Source=solid:1e-40,0,0,1"
)
