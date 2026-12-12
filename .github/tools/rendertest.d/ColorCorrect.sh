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
    "ColorCorrect gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,0.25,0.5625,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterGamma=0.5,0.5,0.5,0.5"
    "ColorCorrect 2 gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,0.25,0.5625,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterGamma=0.5,0.5,0.5,0.5 clampBlack=0"
    "ColorCorrect contrast gamma negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-3+mean=-7.716049,1.929012,9.765625,1||-i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0.5,0.5,0.5,0.5"
    "ColorCorrect contrast 2 gamma 0 negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=-2,-2,-2,1||-i Source=solid:-2,-2,-2,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0,0,0,0"
    "ColorCorrect contrast 2 gamma 0.01 negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+rtol=1e-6+mean=-3.402823e38,-3.402823e38,-3.402823e38,1||-i Source=solid:-2,-2,-2,1 -i Mask=none MasterContrast=2,2,2,2 MasterGamma=0.01,0.01,0.01,0.01 --frames 0 --window 0,0,1,1"
    "ColorCorrect gamma 0 positives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=0,1,1,1||-i Source=solid:0,0.5,2,1 -i Mask=none MasterGamma=0,0,0,0"
    "ColorCorrect 2 gamma 0 positives|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=0,0,1,1||-m 2 -i Source=solid:0,0.5,1,1 -i Mask=none MasterGamma=0,0,0,0 clampBlack=0"
    "ColorCorrect 2 gamma 0 above 1|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+rtol=1e-6+mean=3.402823e38,3.402823e38,3.402823e38,1||-m 2 -i Source=solid:2,2,2,1 -i Mask=none MasterGamma=0,0,0,0 clampBlack=0 --frames 0 --window 0,0,1,1"
    "ColorCorrect gamma 1e-6|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=2e-3+mean=0.367695,1,2.716924,1||-i Source=solid:0.999,1,1.001,1 -i Mask=none MasterGamma=1e-6,1e-6,1e-6,1e-6"
    "ColorCorrect gamma 0.001 above 1|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-6+rtol=1e-6+mean=3.402823e38,3.402823e38,3.402823e38,1||-i Source=solid:2,2,2,1 -i Mask=none MasterGamma=0.001,0.001,0.001,0.001 --frames 0 --window 0,0,1,1"
    "ColorCorrect 2 contrast negatives|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=-0.25,1.388889,3.125,1||-m 2 -i Source=solid:-0.25,0.5,0.75,1 -i Mask=none MasterContrast=2,2,2,2 clampBlack=0"

    # ColorCorrect: gamma 0 in the shadows (was pow(2, 1/0) = inf), whose weight is 0 at luminance 2 (was 0 * inf = NaN)
    "ColorCorrect gamma 0|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=2,2,2,1||-i Source=solid:2,2,2,1 -i Mask=none ShadowsGamma=0,0,0,0"
    "ColorCorrect gamma 0.001|net.sf.openfx.ColorCorrectPlugin|filter|float|mean=10,10,10,1||-i Source=solid:10,10,10,1 -i Mask=none ShadowsGamma=0.001,0.001,0.001,0.001"

    # ColorCorrect Mix Luminance 1 (issue #289): gain 2 doubles the color, and the same value is added to the
    # sRGB-encoded R, G and B so that the Rec. 709 luminance of the encoded values is the input one (0.70369);
    # the decoded values are (0.197154,0.516249,0.869185) (the tests/nuke reference)
    "ColorCorrect mix luminance|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0.197154,0.516249,0.869185,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterGain=2,2,2,2 mixLuminance=1"

    # Mix Luminance 0.5: half of that shift of the encoded values
    "ColorCorrect mix luminance 0.5|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0.328364,0.734999,1.159637,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none MasterGain=2,2,2,2 mixLuminance=0.5"
    "ColorCorrect test midtones|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=0.25,0.25,0.25,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none test=1"
    "ColorCorrect test shadows/midtones|net.sf.openfx.ColorCorrectPlugin|filter|float|tol=1e-4+mean=0,0.064815,0,1||-i Source=solid:0.03,0.03,0.03,1 -i Mask=none test=1"
    "ColorCorrect test midtones/highlights|net.sf.openfx.ColorCorrectPlugin|filter|*|mean=1,0.736,1,1||-i Source=solid:0.8,0.8,0.8,1 -i Mask=none test=1"
)
