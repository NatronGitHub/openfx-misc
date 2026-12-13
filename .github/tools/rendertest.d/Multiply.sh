# shellcheck shell=bash
# The renders of Multiply, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # The colour plug-ins keep the infinity, and give no NaN where their formula meets it: a zero matrix
    # coefficient (ColorMatrix, WhiteBalance with XYZ Scaling in XYZ), Multiply by 0, Saturation 2 ((1 - s) l + s v
    # is -inf + inf in red: the limit is +inf, and -inf in green and blue), a suppression of the infinite channel
    # (ColorSuppress Red 1: inf - inf, whose limit is the largest other channel, 0.5; Red 0.5 stays infinite), the
    # Preserve Luminance shift (the limit of the difference of the luminances, +inf where the infinite red is
    # suppressed, so that every channel is +inf), Saturation 1 (0 inf: the input) and Saturation 0 with the Maximum
    # luminance (the luminance, +inf). The sign of an expected infinity is checked on the output image.
    "Multiply by 0 infinity|net.sf.openfx.MultiplyPlugin|filter|float|tol=1e-6+max=0,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 value=0,1,1,1 --frames 0 --window 0,0,1,1"
    # Multiply 3 processes alpha by default (#620): Value 2 scales all four channels, and a Value that changes only
    # alpha is not an identity. Multiply 2 (-m 2) leaves alpha unchanged by default, so that the same Value is an
    # identity there.
    "Multiply default alpha|net.sf.openfx.MultiplyPlugin|filter|float|mean=0.2,0.4,0.6,0.8||-i Source=solid:0.1,0.2,0.3,0.4 -i Mask=none value=2,2,2,2"
    "Multiply alpha only|net.sf.openfx.MultiplyPlugin|filter|float|notidentity+mean=0.1,0.2,0.3,0.8||-i Source=solid:0.1,0.2,0.3,0.4 -i Mask=none value=1,1,1,2"
    "Multiply 2 default alpha|net.sf.openfx.MultiplyPlugin|filter|float|mean=0.2,0.4,0.6,0.4||-m 2 -i Source=solid:0.1,0.2,0.3,0.4 -i Mask=none premult=0 value=2,2,2,2"
    "Multiply 2 alpha only|net.sf.openfx.MultiplyPlugin|filter|float|identity+mean=0.1,0.2,0.3,0.4||-m 2 -i Source=solid:0.1,0.2,0.3,0.4 -i Mask=none premult=0 value=1,1,1,2"
    # Colour where alpha is 0 (an additive pixel of a premultiplied image): (Un)premult is off by default in
    # Multiply 3, so that Value 0.5 fades it too.
    "Multiply transparent colour|net.sf.openfx.MultiplyPlugin|filter|*|mean=0.2,0.2,0.2,0||-i Source=solid:0.4,0.4,0.4,0 -i Mask=none value=0.5,0.5,0.5,0.5"
    # With (Un)premult, Multiply 3 leaves alpha (the premult channel) unprocessed, even with A checked: the
    # colours are multiplied by Value, and a Value that changes only alpha is an identity. Multiply 2 with A
    # re-multiplies by the multiplied alpha: R = 0.2 / 0.8 * 0.5 * 0.4 = 0.05.
    "Multiply unpremult keeps alpha|net.sf.openfx.MultiplyPlugin|filter|*|mean=0.1,0.2,0.3,0.8||-i Source=solid:0.2,0.4,0.6,0.8 -i Mask=none premult=1 value=0.5,0.5,0.5,0.5 NatronOfxParamProcessA=1"
    "Multiply unpremult alpha only|net.sf.openfx.MultiplyPlugin|filter|float|identity+mean=0.2,0.4,0.6,0.8||-i Source=solid:0.2,0.4,0.6,0.8 -i Mask=none premult=1 value=1,1,1,2 NatronOfxParamProcessA=1"
    "Multiply 2 unpremult alpha processed|net.sf.openfx.MultiplyPlugin|filter|float|mean=0.05,0.1,0.15,0.4||-m 2 -i Source=solid:0.2,0.4,0.6,0.8 -i Mask=none premult=1 value=0.5,0.5,0.5,0.5 NatronOfxParamProcessA=1"
    # Processing alpha on an opaque input gives premultiplied colours, as Multiply 3 says in its clip preferences
    # (hostDemo reports a premultiplied output by default, so that the flag tells nothing apart here); Multiply 2
    # (A off) keeps the input's alpha.
    "Multiply opaque input|net.sf.openfx.MultiplyPlugin|filter|float|premult=PreMultiplied+mean=0.125,0.25,0.375,0.5||-i Source=file:diffa.pfm#opaque -i Mask=none value=0.5,0.5,0.5,0.5"
    "Multiply 2 opaque input|net.sf.openfx.MultiplyPlugin|filter|float|mean=0.125,0.25,0.375,1||-m 2 -i Source=file:diffa.pfm#opaque -i Mask=none value=0.5,0.5,0.5,0.5"
)
