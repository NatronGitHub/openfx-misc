# shellcheck shell=bash
# The renders of HSVToRGB, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the inverse of RGBToHSV (#296): HSV of the values as given, hue in [0,1), gives (0.25,0.5,0.125)
    # back; with Transfer Function sRGB (= 1), the RGB values are sRGB-decoded, also below 0
    "HSVToRGB as given|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=0.25,0.5,0.125,1||-i Source=solid:0.2777778,0.75,0.5,1"

    # max + min < 0: R'G'B' (-0.5,-0.25,0.25) is converted negated, (0.5,0.25,-0.25): H 1/9, S 0.75/0.5,
    # V -0.5; HSVToRGB inverts it
    "HSVToRGB sRGB negative|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=-0.03869969,-0.01934985,0.05087609,1||-i Source=solid:0.1111111,1.5,-0.5,1 transferFunction=1"
)
