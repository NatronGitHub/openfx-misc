# shellcheck shell=bash
# The renders of Invert, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Invert also inverts alpha by default.
    "Invert solid|net.sf.openfx.Invert|filter|*|mean=0.75,0.5,0,0||-i Source=solid:0.25,0.5,1,1 -i Mask=none"
    "Invert checker|net.sf.openfx.Invert|filter|*|nonconst+changed:Source||-i Source=checker:16 -i Mask=none"

    # Clamp (issue #294, off by default) clamps the inverted channels to [0,1]: superwhite and
    # superblack give 0 and 1 (also on byte and short inputs, where the solid is clamped)
    "Invert out of range|net.sf.openfx.Invert|filter|float|mean=-0.5,1.5,0.75,0||-i Source=solid:1.5,-0.5,0.25,1 -i Mask=none"
    "Invert clamp|net.sf.openfx.Invert|filter|*|mean=0,1,0.75,0||-i Source=solid:1.5,-0.5,0.25,1 -i Mask=none clamp=1"

    # (that case also passes without Clamp on byte and short, where the solid is clamped.) With
    # Premultiplied, a colour above alpha unpremultiplies above 1, also on byte and short: R 0.75
    # at alpha 0.5 is 1.5, inverted -0.5, clamped 0, premultiplied 0, mixed 0.5 with the source:
    # 0.375 (0.25 without Clamp). G (1, inverted 0) and B (0.5, inverted 0.5): 0.25
    "Invert clamp premult|net.sf.openfx.Invert|filter|*|mean=0.375,0.25,0.25,0.5||-i Source=solid:0.75,0.5,0.25,0.5 -i Mask=none premult=1 NatronOfxParamProcessA=0 mix=0.5 clamp=1"

    # Invert 3 (SupportExt #414): with (Un)premult, alpha is left out even with A checked (the default), and the
    # colour is multiplied back by the input alpha: (0.5, 0.4, 0.2) inverted, times 0.8. Invert 2 inverted the alpha
    # too (0.2), and multiplied by it.
    "Invert unpremult keeps alpha|net.sf.openfx.Invert|filter|float|mean=0.4,0.48,0.64,0.8||-i Source=solid:0.4,0.32,0.16,0.8 -i Mask=none premult=1"
    "Invert 2 unpremult alpha processed|net.sf.openfx.Invert|filter|float|mean=0.1,0.12,0.16,0.2||-m 2 -i Source=solid:0.4,0.32,0.16,0.8 -i Mask=none premult=1"
    # an alpha of 1 or more: the colour is inverted as it is (Invert 2 divided by 2 and multiplied by 2)
    "Invert unpremult alpha above 1|net.sf.openfx.Invert|filter|float|mean=0.75,0.5,0,2||-i Source=solid:0.25,0.5,1,2 -i Mask=none premult=1 NatronOfxParamProcessA=0"
    "Invert 2 unpremult alpha above 1|net.sf.openfx.Invert|filter|float|mean=1.75,1.5,1,2||-m 2 -i Source=solid:0.25,0.5,1,2 -i Mask=none premult=1 NatronOfxParamProcessA=0"

    # a connected mask outside the render window: the host has no image for it, and the output is the background
    # (debug builds crashed)
    "Invert mask without an image|net.sf.openfx.Invert|filter|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=rod:10000,10000,10010,10010"
    # inverted, a mask without an image is 1 everywhere: the effect applies fully
    "Invert mask without an image, inverted|net.sf.openfx.Invert|filter|*|mean=0.75,0.5,0.25,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=rod:10000,10000,10010,10010 maskInvert=1"
)
