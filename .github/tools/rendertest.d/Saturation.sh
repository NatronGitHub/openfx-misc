# shellcheck shell=bash
# The renders of Saturation, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Clamp Black (issue #272) is off by default from ColorCorrect 3, ColorMatrix 3, Saturation 3 and
    # HSVTool 2: the default node is an identity that keeps negative values; the obsolete versions
    # (-m) clamp them by default
    "Saturation default negatives|net.sf.openfx.SaturationPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "Saturation 2 default clamp black|net.sf.openfx.SaturationPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"

    # Saturation -1 (issue #292): a check of the formula, 2 * luma - colour, luma (Rec. 709) 0.4649.
    # It does not test the new minimum: hostDemo does not clamp parameters to their range
    "Saturation negative formula|net.sf.openfx.SaturationPlugin|filter|*|notidentity+mean=0.6798,0.4298,0.1798,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none saturation=-1"
    "Saturation 0 Rec. 709 weights|net.sf.openfx.SaturationPlugin|filter|float|tol=1e-6+mean=0.2125,0.2125,0.2125,1||-i Source=solid:1,0,0,1 -i Mask=none saturation=0"

    # The colour plug-ins keep the infinity, and give no NaN where their formula meets it: a zero matrix
    # coefficient (ColorMatrix, WhiteBalance with XYZ Scaling in XYZ), Multiply by 0, Saturation 2 ((1 - s) l + s v
    # is -inf + inf in red: the limit is +inf, and -inf in green and blue), a suppression of the infinite channel
    # (ColorSuppress Red 1: inf - inf, whose limit is the largest other channel, 0.5; Red 0.5 stays infinite), the
    # Preserve Luminance shift (the limit of the difference of the luminances, +inf where the infinite red is
    # suppressed, so that every channel is +inf), Saturation 1 (0 inf: the input) and Saturation 0 with the Maximum
    # luminance (the luminance, +inf). The sign of an expected infinity is checked on the output image.
    "Saturation 2 infinity|net.sf.openfx.SaturationPlugin|filter|float|max=inf,-inf,-inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=2 --frames 0 --window 0,0,1,1"
    "Saturation 1 infinity|net.sf.openfx.SaturationPlugin|filter|float|tol=1e-6+max=inf,0.0005,0.00025,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=1 --frames 0 --window 0,0,1,1"
    "Saturation 0 Maximum infinity|net.sf.openfx.SaturationPlugin|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=0 luminanceMath=6 --frames 0 --window 0,0,1,1"
    # Saturation 0.5 adds positive weights only: (inf, 0.5, 0.25) gives +inf in every channel, and the opposite
    # infinities of infopp.pfm, (-inf, inf, 0.25), whose luminance is the limit +inf (green weighs more than red), give
    # -inf in red (0.5 luma - 0.5 red: 0.2515 - 0.5 of the infinite value) and +inf in green and blue
    "Saturation 0.5 infinity|net.sf.openfx.SaturationPlugin|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=0.5 --frames 0 --window 0,0,1,1"
    "Saturation 0.5 opposite infinities|net.sf.openfx.SaturationPlugin|filter|float|max=-inf,inf,inf,0.001||-i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 saturation=0.5 --frames 0 --window 0,0,1,1"

    # a connected mask outside the render window: the host has no image for it, and the output is the background
    # (debug builds crashed)
    "Saturation mask without an image|net.sf.openfx.SaturationPlugin|filter|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=rod:10000,10000,10010,10010 saturation=0"
)
