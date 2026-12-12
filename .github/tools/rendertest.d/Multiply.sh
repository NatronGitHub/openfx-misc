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
)
