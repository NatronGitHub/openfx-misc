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
    # gamma below 0.001 is 0.001 (the cases up to 1 here; above 1, after
    # the negative values).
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
    # Beyond the float range, the outputs are infinite on both sides
    # (#661): Gamma 0.001 of the greys above 1 (relative: the largest
    # measured difference of the finite values is 5.4e-6), and Contrast 2,
    # Gamma 0.01 of the negative red, -inf.
    case("ColorCorrect gamma 0.001, greys above 1",
         ("ColorCorrect", {"gamma": .001}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(.001)}),
         input="grey_ramp", region=(0, 24, WIDTH, HEIGHT), channels="rgb",
         tolerance=1e-5, relative="rgb"),
    case("ColorCorrect contrast 2, gamma 0.01, negative red",
         ("ColorCorrect", {"contrast": 2., "gamma": .01}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(2.),
                                         "MasterGamma": rgba(.01)}),
         input="ramp", region=(0, 0, 8, HEIGHT), channels="r",
         tolerance=1e-4),
    # The tone ranges are weighted by the luminance of the input. Since
    # ColorCorrect 3 both sides weigh them alike on colours too: with Test
    # on, the tone weights of all 1024 pixels of the ramp (luminances from
    # -0.42 to 1.99) match ("ColorCorrect test, ramp"). What is left of the
    # difference with gains on the shadows and the highlights: 1 of the 1024
    # pixels is past the tolerance, by 1.07e-4 (at 4,6, a luminance of
    # 0.0005: the reference -0.87496, ours -0.87492 in red), and the other
    # pixels differ by at most 9e-5, about 5e-5 of their values. No rule was
    # found for it; ours evaluates the tone curves at each luminance. It is
    # kept as a documented difference with a tight twin, since a tolerance
    # that hides it would also hide a real weighting error of that size.
    case("ColorCorrect shadows gain 2, highlights gain 4",
         ("ColorCorrect", {"shadows.gain": 2., "highlights.gain": 4.}),
         (ofx_id("ColorCorrectPlugin"), {"ShadowsGain": rgba(2.),
                                         "HighlightsGain": rgba(4.)}),
         input="ramp", tolerance=1e-4,
         known=318, twin=twin(3, 2.1e-4)),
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
    # The same small difference with the midtones' Saturation and Gamma, on
    # the hues: 11 of the 1024 pixels are past the tolerance, by up to
    # 1.57e-4 (at 11,0, a luminance of 0.011: the reference 1.58237, ours
    # 1.58253 in blue), about 1e-4 of the value; the tone weights match (see
    # above), and no rule was found.
    case("ColorCorrect midtones saturation 2, gamma 0.8",
         ("ColorCorrect", {"midtones.saturation": 2., "midtones.gamma": .8}),
         (ofx_id("ColorCorrectPlugin"), {"MidtonesSaturation": rgba(2.),
                                         "MidtonesGamma": rgba(.8)}),
         input="hues", tolerance=1e-4,
         known=318, twin=twin(13, 2.6e-4)),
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
    # Mix Luminance 0.5 with Gamma 0.001 on the ramp at x 17 to 31 (red
    # 1.19 to 2.94, which Gamma 0.001 overflows: above 1.09) and y 0 to 11
    # (green -0.46 to 0.40, blue 0.41 to -0.47, which don't) (#661). The
    # reference renders NaN in red, green and blue of all 180 pixels
    # (measured); ours gives the limit of the shift of the encoded values,
    # -inf, so red stays +inf and green and blue become -inf. A NaN output
    # is a defect, not copied; no twin, since every compared pixel is NaN
    # on the reference side. Where nothing overflows (x 7 to 16), the
    # outputs match (the next case; up to 1e9, where v^1000 amplifies the
    # float rounding: the largest measured relative difference is 3.5e-4).
    case("ColorCorrect gamma 0.001, mix luminance 0.5, red infinite",
         ("ColorCorrect", {"gamma": .001, "mix_luminance": .5}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(.001),
                                         "mixLuminance": .5}),
         input="ramp", region=(17, 0, WIDTH, 12), channels="rgb",
         nuke_warmup=True, tolerance=1e-4, relative="rgb",
         known=318, twin=None),
    case("ColorCorrect gamma 0.001, mix luminance 0.5, no overflow",
         ("ColorCorrect", {"gamma": .001, "mix_luminance": .5}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(.001),
                                         "mixLuminance": .5}),
         input="ramp", region=(7, 0, 17, 12), channels="rgb",
         nuke_warmup=True, tolerance=5e-4, relative="rgb"),
    # Mix Luminance after a Contrast (the probe case of test_param_ranges),
    # on colours in [0, 1]: within 2e-4 of the reference (relatively above
    # 1); the ramp's pixels with a negative channel and another above 1
    # differ (see test_param_ranges)
    case("ColorCorrect contrast 2, mix luminance 1",
         ("ColorCorrect", {"contrast": 2., "mix_luminance": 1.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(2.),
                                         "mixLuminance": 1.}),
         input="hues01", nuke_warmup=True, relative="rgba", tolerance=2e-4),
    case("ColorCorrect test, greys", ("ColorCorrect", {"test": True}),
         (ofx_id("ColorCorrectPlugin"), {"test": 1}), input="grey_ramp",
         tolerance=1e-4),
    # the tone weights of colours (luminances from -0.42 to 1.99)
    case("ColorCorrect test, ramp", ("ColorCorrect", {"test": True}),
         (ofx_id("ColorCorrectPlugin"), {"test": 1}), input="ramp",
         tolerance=1e-4),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (ColorCorrect 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("ColorCorrect gain 2, offset 0.1 unpremult by alpha, alpha "
         "processed",
         ("ColorCorrect", {"gain": 2., "offset": .1,
                           "unpremult": "rgba.alpha"}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterGain": rgba(2.), "MasterOffset": rgba(.1), "premult": 1,
             "NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba", tolerance=1e-4),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour corrected as it is where it is 1 or more
    case("ColorCorrect gain 2, offset 0.1 unpremult by alpha, alpha outside "
         "[0, 1]",
         ("ColorCorrect", {"gain": 2., "offset": .1,
                           "unpremult": "rgba.alpha"}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterGain": rgba(2.), "MasterOffset": rgba(.1), "premult": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
    case("ColorCorrect gain 2, offset 0.1 invert unpremult by alpha, alpha "
         "outside [0, 1]",
         ("ColorCorrect", {"gain": 2., "offset": .1,
                           "unpremult": "rgba.alpha",
                           "invert_unpremult": True}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterGain": rgba(2.), "MasterOffset": rgba(.1), "premult": 1,
             "premultInvert": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
    # Saturation 0.5 of an infinite colour, (inf, 0.5, 0.25) from the
    # (Un)premult of a tiny alpha: +inf in every channel on both sides.
    case("ColorCorrect saturation 0.5, infinite red",
         ("ColorCorrect", {"saturation": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("ColorCorrectPlugin"), {"MasterSaturation": rgba(.5),
                                         "premult": 1}),
         input="inf_red", region=(0, 0, 4, 4), channels="rgb"),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    # The Master group's params; the other groups' are named
    # e.g. ShadowsGain, Nuke's shadows.gain.
    "MasterSaturation": "saturation", "MasterContrast": "contrast",
    "MasterGamma": "gamma", "MasterGain": "gain",
    "MasterOffset": "offset",
    "range": "lookup"}  # the tonal ranges (Nuke: a curve)
