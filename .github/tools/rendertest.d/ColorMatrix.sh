# shellcheck shell=bash
# The renders of ColorMatrix, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Clamp Black (issue #272) is off by default from ColorCorrect 3, ColorMatrix 3, Saturation 3 and
    # HSVTool 2: the default node is an identity that keeps negative values; the obsolete versions
    # (-m) clamp them by default
    "ColorMatrix default negatives|net.sf.openfx.ColorMatrixPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "ColorMatrix 2 default clamp black|net.sf.openfx.ColorMatrixPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"

    # ColorMatrix Invert (issue #291, off by default) applies the inverse matrix: with R' = R + G and
    # B' = 2 B, the inverse gives R = R' - G' = 0.75 - 0.5 and B = B' / 2 = 0.25 / 2 (without
    # Invert: 1.25 and 0.5). The inverse of the identity is an identity.
    "ColorMatrix invert|net.sf.openfx.ColorMatrixPlugin|filter|*|notidentity+mean=0.25,0.5,0.125,1||-i Source=solid:0.75,0.5,0.25,1 -i Mask=none outputRed=1,1,0,0 outputBlue=0,0,2,0 invert=1"
    "ColorMatrix invert identity|net.sf.openfx.ColorMatrixPlugin|filter|*|identity+mean=0.75,0.5,0.25,1||-i Source=solid:0.75,0.5,0.25,1 -i Mask=none clampBlack=0 invert=1"

    # B unchecked: the render keeps B, so the conversion is R' = R + B, B' = B, and its inverse
    # R = R' - B' = 0.75 - 0.25 (the inverse of the matrix with its B row 2 B would give R' - B' / 2)
    "ColorMatrix invert unprocessed|net.sf.openfx.ColorMatrixPlugin|filter|*|notidentity+mean=0.5,0.5,0.25,1||-i Source=solid:0.75,0.5,0.25,1 -i Mask=none outputRed=1,0,1,0 outputBlue=0,0,2,0 NatronOfxParamProcessB=0 invert=1"

    # a matrix so close to singular (determinant about 1e-17 in double) that its inverse is
    # meaningless: the render fails with an error (an expected error, not a bug)
    "ColorMatrix invert near-singular|net.sf.openfx.ColorMatrixPlugin|filter|float|mean=0,0,0,1|error:near-singular matrix~not invertible|-i Source=solid:0.75,0.5,0.25,1 -i Mask=none outputRed=0.1,0.2,0.3,0 outputGreen=0.4,0.5,0.6,0 outputBlue=0.7,0.8,0.9,0 invert=1"

    # The colour plug-ins keep the infinity, and give no NaN where their formula meets it: a zero matrix
    # coefficient (ColorMatrix, WhiteBalance with XYZ Scaling in XYZ), Multiply by 0, Saturation 2 ((1 - s) l + s v
    # is -inf + inf in red: the limit is +inf, and -inf in green and blue), a suppression of the infinite channel
    # (ColorSuppress Red 1: inf - inf, whose limit is the largest other channel, 0.5; Red 0.5 stays infinite), the
    # Preserve Luminance shift (the limit of the difference of the luminances, +inf where the infinite red is
    # suppressed, so that every channel is +inf), Saturation 1 (0 inf: the input) and Saturation 0 with the Maximum
    # luminance (the luminance, +inf). The sign of an expected infinity is checked on the output image.
    "ColorMatrix infinity|net.sf.openfx.ColorMatrixPlugin|filter|float|tol=1e-6+max=inf,0.0005,0.0005,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 outputBlue=0,0,2,0 --frames 0 --window 0,0,1,1"
    # The (un)premult rule of ColorMatrix 3 (SupportExt #414): A is on by default, but with (Un)premult alpha is left
    # out (an alpha row that doubles it changes nothing), and the colour is multiplied back by the input alpha 0.5.
    # ColorMatrix 2 doubles alpha and premultiplies by the new alpha 1.
    "ColorMatrix unpremult keeps alpha|net.sf.openfx.ColorMatrixPlugin|filter|float|mean=0.2,0.4,0.6,0.5+tol=1e-6||-i Source=solid:0.2,0.4,0.6,0.5 -i Mask=none premult=1 outputAlpha=0,0,0,2"
    "ColorMatrix 2 unpremult, alpha processed|net.sf.openfx.ColorMatrixPlugin|filter|float|mean=0.4,0.8,1.2,1+tol=1e-6||-m 2 -i Source=solid:0.2,0.4,0.6,0.5 -i Mask=none premult=1 outputAlpha=0,0,0,2"
)
