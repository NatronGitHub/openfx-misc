# shellcheck shell=bash
# The renders of ColorCorrect, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # saturation 0: the Rec.709 luminance
    "ColorCorrect|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=0.465,0.465,0.465,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterSaturation=0,0,0,0"

    # Clamp Black (issue #272) is off by default from ColorCorrect 3, ColorMatrix 3, Saturation 3 and
    # HSVTool 2: the default node is an identity that keeps negative values; the obsolete versions
    # (-m) clamp them by default
    "ColorCorrect default negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|identity+mean=-0.25,0.5,0.75,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"
    "ColorCorrect 2 default clamp black|net.sf.openfx.ColorCorrectPlugin|filter|float|notidentity+mean=0,0.5,0.75,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none"

    # ColorCorrect 3 Contrast (issue #289): a negative value is multiplied by 0.18^(1 - contrast),
    # -0.25 / 0.18 for contrast 2; the positive ones are (v / 0.18)^2 * 0.18. ColorCorrect 2 keeps -0.25
    "ColorCorrect contrast negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-1.388889,1.388889,3.125,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2"

    # Gamma alone keeps the negative values (versions 3 and 2; 0.5 squares the positive ones); with Contrast 2, Gamma 0.5 squares the
    # factor: -0.25 / 0.18^2; Gamma 0 keeps them (the tests/nuke reference, the exponent 1 / gamma is 0);
    # a small gamma gives -inf (see below)
    "ColorCorrect gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,0.25,0.5625,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterGamma=0.5,0.5,0.5,0.5"
    "ColorCorrect 2 gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,0.25,0.5625,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterGamma=0.5,0.5,0.5,0.5 clampBlack=0"
    "ColorCorrect contrast gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-3+mean=-7.716049,1.929012,9.765625,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0.5,0.5,0.5,0.5"
    "ColorCorrect mix luminance below 0|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+mean=0.5,1,1.5,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterGain=2,2,2,2 mixLuminance=-1"
    "ColorCorrect contrast 500|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0,0,0.18,1||-i Source=solid:0.1,0.15,0.18,1 -i Mask=none MasterContrast=500,500,500,500"
    "ColorCorrect saturation 0 Rec. 709 weights|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+mean=0.2125,0.2125,0.2125,1||-i Source=solid:1,0,0,1 -i Mask=none MasterSaturation=0,0,0,0"
    "ColorCorrect contrast 2 gamma 0 negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=-2,-2,-2,1||-i Source=solid:-2,-2,-2,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0,0,0,0"
    # a result beyond the float range is -inf or +inf (issue #661), as in the tests/nuke reference
    "ColorCorrect contrast 2 gamma 0.01 negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=-inf,-inf,-inf,1||-i Source=solid:-2,-2,-2,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0.01,0.01,0.01,0.01 --frames 0 --window 0,0,1,1"

    # ColorCorrect 3 Gamma on positive values (issue #289): Gamma 0 gives 1 (0 stays 0); a gamma below 0.001
    # is 0.001: 0.999^1000, 1, 1.001^1000; beyond the float range, +inf (issue #661). ColorCorrect 2: Gamma 0
    # gives 0 below 1, 1 at 1 and +inf above 1
    "ColorCorrect gamma 0 positives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=0,1,1,1||-i Source=solid:0,0.5,2,1 -i Mask=none MasterGamma=0,0,0,0"
    "ColorCorrect 2 gamma 0 positives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=0,0,1,1||-m 2 -i Source=solid:0,0.5,1,1 -i Mask=none MasterGamma=0,0,0,0 clampBlack=0"
    "ColorCorrect 2 gamma 0 above 1|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=inf,inf,inf,1||-m 2 -i Source=solid:2,2,2,1 -i Mask=none MasterGamma=0,0,0,0 clampBlack=0 --frames 0 --window 0,0,1,1"
    "ColorCorrect gamma 1e-6|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=2e-3+mean=0.367695,1,2.716924,1||-i Source=solid:0.999,1,1.001,1 -i Mask=none MasterGamma=1e-6,1e-6,1e-6,1e-6"
    "ColorCorrect gamma 0.001 above 1|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=inf,inf,inf,1||-i Source=solid:2,2,2,1 -i Mask=none MasterGamma=0.001,0.001,0.001,0.001 --frames 0 --window 0,0,1,1"
    "ColorCorrect 2 contrast negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,1.388889,3.125,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2 clampBlack=0"

    # ColorCorrect: gamma 0 in the shadows (was pow(2, 1/0) = inf), whose weight is 0 at luminance 2 (was 0 * inf = NaN);
    # gamma 0.001 in the shadows gives 10^1000, +inf, whose weight 0 ignores it (issue #661)
    "ColorCorrect gamma 0|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=2,2,2,1||-i Source=solid:2,2,2,1 -i Mask=none ShadowsGamma=0,0,0,0"
    "ColorCorrect gamma 0.001|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=10,10,10,1||-i Source=solid:10,10,10,1 -i Mask=none ShadowsGamma=0.001,0.001,0.001,0.001"

    # An infinite value gives no NaN (issue #661): pixel (0,0) of infsrc unpremultiplies to (inf, 0.5, 0.25), whose
    # shadows and midtones weights are 0 (0 inf: the highlights result, +inf), and Master Gain 0 gives 0 (0 inf).
    # Saturation: (1 - s) l + s v is 0 inf in red with s = 0 (the limit is the luminance, +inf), and -inf + inf
    # with s = 2 (+inf; -inf in green and blue). The sign of an expected infinity is checked on the output image.
    "ColorCorrect gain 2 infinity|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+max=inf,0.001,0.0005,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 MasterGain=2,2,2,1 --frames 0 --window 0,0,1,1"
    "ColorCorrect gain 0 infinity|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+max=0,0,0,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 MasterGain=0,0,0,1 --frames 0 --window 0,0,1,1"
    "ColorCorrect saturation 0 infinity|net.sf.openfx.ColorCorrectPlugin|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 MasterSaturation=0,0,0,0 --frames 0 --window 0,0,1,1"
    "ColorCorrect saturation 2 infinity|net.sf.openfx.ColorCorrectPlugin|filter|float|max=inf,-inf,-inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 MasterSaturation=2,2,2,2 --frames 0 --window 0,0,1,1"
    # Saturation 0.5, as Saturation 0.5: +inf in every channel, and -inf, +inf, +inf for (-inf, inf, 0.25)
    "ColorCorrect saturation 0.5 infinity|net.sf.openfx.ColorCorrectPlugin|filter|float|max=inf,inf,inf,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 MasterSaturation=0.5,0.5,0.5,0.5 --frames 0 --window 0,0,1,1"
    "ColorCorrect saturation 0.5 opposite infinities|net.sf.openfx.ColorCorrectPlugin|filter|float|max=-inf,inf,inf,0.001||-i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 MasterSaturation=0.5,0.5,0.5,0.5 --frames 0 --window 0,0,1,1"

    # Two tone ranges of nonzero weights with opposite infinities: at luminance 0.638 the midtones weigh 0.81
    # and the highlights 0.19, so +inf (midtones gamma 0.001: 3^1000) and -inf (highlights gamma 0.001, gain -1)
    # give the limit of the larger weight, +inf (was 2.1e38, the difference of the capped values)
    "ColorCorrect opposite infinities|net.sf.openfx.ColorCorrectPlugin|filter|float|max=inf,0,0,1||-i Source=solid:3,0,0,1 -i Mask=none MidtonesGamma=0.001,0.001,0.001,1 HighlightsGamma=0.001,0.001,0.001,1 HighlightsGain=-1,-1,-1,1 --frames 0 --window 0,0,1,1"

    # The luminance of (-inf, inf, 0.25) is the limit, +inf (inf - inf was NaN, the weights of luminance 0):
    # the highlights, whose gain 2 doubles the blue, 0.5 at alpha 0.001 (the shadows gain 3 is ignored)
    "ColorCorrect luminance of opposite infinities|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+max=-inf,inf,0.0005,0.001||-i Source=file:infopp.pfm+infsrc.alpha.pfm -i Mask=none premult=1 ShadowsGain=3,3,3,1 HighlightsGain=2,2,2,1 --frames 0 --window 0,0,1,1"

    # Mix Luminance of an overflowed result: Gamma 0.001 of red 3 is +inf (3^1000), and the shift of the encoded
    # values is its limit, -inf, so that green and blue are -inf (they were not shifted, about 0); red stays +inf
    "ColorCorrect mix luminance infinity|net.sf.openfx.ColorCorrectPlugin|filter|float|max=inf,-inf,-inf,1||-i Source=solid:3,0.5,0.25,1 -i Mask=none MasterGamma=0.001,0.001,0.001,1 mixLuminance=0.5 --frames 0 --window 0,0,1,1"

    # ColorCorrect Mix Luminance 1 (issue #289): gain 2 doubles the color, and the same value is added to the
    # sRGB-encoded R, G and B so that the Rec. 709 luminance of the encoded values is the input one (0.70369);
    # the decoded values are (0.197154,0.516249,0.869185) (the tests/nuke reference)
    "ColorCorrect mix luminance|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0.197154,0.516249,0.869185,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterGain=2,2,2,2 mixLuminance=1"

    # Mix Luminance 0.5: half of that shift of the encoded values
    "ColorCorrect mix luminance 0.5|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0.328364,0.734999,1.159637,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterGain=2,2,2,2 mixLuminance=0.5"

    # ColorCorrect Test: the value of the tone range of the input luminance with the largest weight in red and
    # blue (shadows 0, midtones 0.25, highlights 1), the sum of the values times the weights in green:
    # midtones (luminance 0.465), shadows 0.741 and midtones 0.259 (0.03), midtones 0.352 and highlights 0.648 (0.8)
    "ColorCorrect test midtones|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=0.25,0.25,0.25,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none test=1"
    "ColorCorrect test shadows/midtones|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0,0.064815,0,1||-i Source=solid:0.03,0.03,0.03,1 -i Mask=none test=1"
    "ColorCorrect test midtones/highlights|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=1,0.736,1,1||-i Source=solid:0.8,0.8,0.8,1 -i Mask=none test=1"
)
