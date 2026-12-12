"""The compatibility cases of ColorCorrect (net.sf.openfx.ColorCorrectPlugin)."""

from cases.common import (HEIGHT, SATURATION_TOLERANCE, Script, WIDTH, case,
    ofx_id, rgba, twin)

CASES = []

CASES += [
    # Clamp Black is off by default (#272).
    case("ColorCorrect defaults (negatives)", ("ColorCorrect", {}),
         (ofx_id("ColorCorrectPlugin"), {}), input="ramp"),
    case("ColorCorrect contrast 2", ("ColorCorrect", {"contrast": 2.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(2.)}),
         input="ramp", tolerance=1e-4),
    case("ColorCorrect contrast 0.5, gamma 0.8 (negatives)",
         ("ColorCorrect", {"contrast": .5, "gamma": .8}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(.5),
                                         "MasterGamma": rgba(.8)}),
         input="ramp", tolerance=1e-4),
    # Gamma 0 gives 1 for positive values and keeps the negative ones; a
    # gamma below 0.001 is 0.001 (compared up to 1: beyond, the outputs
    # are infinite in Nuke, FLT_MAX in openfx-misc).
    case("ColorCorrect gamma 0, greys", ("ColorCorrect", {"gamma": 0.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(0.)}),
         input="grey_ramp", tolerance=1e-4),
    case("ColorCorrect gamma 1e-6, greys up to 1",
         ("ColorCorrect", {"gamma": 1e-6}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(1e-6)}),
         input="grey_ramp", region=(0, 0, WIDTH, 24), tolerance=1e-3),
    case("ColorCorrect gamma 0.01, greys up to 1",
         ("ColorCorrect", {"gamma": .01}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(.01)}),
         input="grey_ramp", region=(0, 0, WIDTH, 24), tolerance=1e-4),
    case("ColorCorrect contrast 2, gamma 0, negative red",
         ("ColorCorrect", {"contrast": 2., "gamma": 0.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(2.),
                                         "MasterGamma": rgba(0.)}),
         input="ramp", region=(0, 0, 8, HEIGHT), channels="r",
         tolerance=1e-4),
    # The tone ranges are weighted by the luminance of the input; with
    # colours, the weights differ by up to 0.012 (the Rec. 709 luminance
    # coefficients differ in the fourth decimal).
    case("ColorCorrect shadows gain 2, highlights gain 4",
         ("ColorCorrect", {"shadows.gain": 2., "highlights.gain": 4.}),
         (ofx_id("ColorCorrectPlugin"), {"ShadowsGain": rgba(2.),
                                         "HighlightsGain": rgba(4.)}),
         input="ramp", tolerance=1e-4,
         known=318, twin=twin(300, 0.012)),
    case("ColorCorrect shadows, midtones and highlights offsets, greys",
         ("ColorCorrect", {"shadows.offset": Script("0.1 0 0 0"),
                           "midtones.offset": Script("0 0.1 0 0"),
                           "highlights.offset": Script("0 0 0.1 0")}),
         (ofx_id("ColorCorrectPlugin"), {
             "ShadowsOffset": [.1, 0., 0., 0.],
             "MidtonesOffset": [0., .1, 0., 0.],
             "HighlightsOffset": [0., 0., .1, 0.]}),
         input="grey_ramp", tolerance=1e-4),
    case("ColorCorrect all master knobs",
         ("ColorCorrect", {"saturation": .5, "contrast": 1.5, "gamma": 1.2,
                           "gain": 1.1, "offset": .05}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterSaturation": rgba(.5), "MasterContrast": rgba(1.5),
             "MasterGamma": rgba(1.2), "MasterGain": rgba(1.1),
             "MasterOffset": rgba(.05)}),
         input="hues01", tolerance=SATURATION_TOLERANCE),
    case("ColorCorrect all master knobs, values outside [0, 1]",
         ("ColorCorrect", {"saturation": .5, "contrast": 1.5, "gamma": 1.2,
                           "gain": 1.1, "offset": .05}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterSaturation": rgba(.5), "MasterContrast": rgba(1.5),
             "MasterGamma": rgba(1.2), "MasterGain": rgba(1.1),
             "MasterOffset": rgba(.05)}),
         input="hues", tolerance=SATURATION_TOLERANCE),
    case("ColorCorrect midtones saturation 2, gamma 0.8",
         ("ColorCorrect", {"midtones.saturation": 2., "midtones.gamma": .8}),
         (ofx_id("ColorCorrectPlugin"), {"MidtonesSaturation": rgba(2.),
                                         "MidtonesGamma": rgba(.8)}),
         input="hues", tolerance=1e-4,
         known=318, twin=twin(665, 0.014)),
    case("ColorCorrect gain 2, mix luminance 1",
         ("ColorCorrect", {"gain": 2., "mix_luminance": 1.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGain": rgba(2.),
                                         "mixLuminance": 1.}),
         input="hues01", nuke_warmup=True, tolerance=1e-4),
    case("ColorCorrect gain 2, offset -0.1, gamma 1.5, mix luminance 0.7",
         ("ColorCorrect", {"gain": 2., "offset": -.1, "gamma": 1.5,
                           "mix_luminance": .7}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterGain": rgba(2.), "MasterOffset": rgba(-.1),
             "MasterGamma": rgba(1.5), "mixLuminance": .7}),
         input="hues01", nuke_warmup=True, tolerance=1e-4),
    case("ColorCorrect test, greys", ("ColorCorrect", {"test": True}),
         (ofx_id("ColorCorrectPlugin"), {"test": 1}), input="grey_ramp",
         tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    # The Master group's params; the other groups' are named
    # e.g. ShadowsGain, Nuke's shadows.gain.
    "MasterSaturation": "saturation", "MasterContrast": "contrast",
    "MasterGamma": "gamma", "MasterGain": "gain",
    "MasterOffset": "offset",
    "range": "lookup"}  # the tonal ranges (Nuke: a curve)
