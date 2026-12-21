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

    # Premult (version 2, SupportExt #414): the colour is multiplied by an alpha in (0, 1), black at alpha 0 or
    # less, and left as it is at alpha 1 or more; the alpha is kept. Version 1 multiplied by 2 at alpha 2
    "HSVToRGB premult alpha 0.5|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=0.125,0.25,0.0625,0.5||-i Source=solid:0.2777778,0.75,0.5,0.5 premult=1"
    "HSVToRGB premult alpha 2|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=0.25,0.5,0.125,2||-i Source=solid:0.2777778,0.75,0.5,2 premult=1"
    "HSVToRGB premult alpha -0.5|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=0,0,0,-0.5||-i Source=solid:0.2777778,0.75,0.5,-0.5 premult=1"
    "HSVToRGB 1 premult alpha 2|net.sf.openfx.HSVToRGB|filter|float|tol=1e-5+mean=0.5,1,0.25,2||-m 1 -i Source=solid:0.2777778,0.75,0.5,2 premult=1"
)
