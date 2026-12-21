"""The compatibility cases of HSVTool (net.sf.openfx.HSVToolPlugin)."""

from cases.common import IMAGES, RGB_CHANNELS, case, channel_as_alpha, ofx_id

CASES = []


def hsv_matte(source, image, **knobs):
    """The kwargs of an HSVTool case whose masks read a matte image.

    Ours gets each channel of the matte as the alpha of a mask input
    (HMask, SMask, BMask). The reference node reads its masks from a layer
    of its input: the nuke_post copies the matte's R, G and B to the layer
    hsvmask of the input, then sets knobs (e.g. HMask="hsvmask.red"), which
    need the layer to exist.

    Args:
        source: the IMAGES name of the input (the reference's input, our
            Source).
        image: the IMAGES name of the matte.
        **knobs: the reference's mask channel knobs (HMask, SMask, BMask),
            which are also the names of our inputs: HMask="hsvmask.red"
            gives our HMask input the red of the matte as its alpha.

    Returns:
        The nuke_inputs, clips and nuke_post of the case.
    """
    lines = [
        "nuke.Layer('hsvmask', ['hsvmask.red', 'hsvmask.green', "
        "'hsvmask.blue'])",
        "matte = nuke.nodes.Expression(inputs=[c], expr0=%r, expr1=%r, "
        "expr2=%r, expr3=%r)" % IMAGES[image]["nuke"],
        "copy = nuke.nodes.Copy(inputs=[n.input(0), matte])",
    ]
    for i, channel in enumerate(RGB_CHANNELS):
        lines += ["copy['from%d'].setValue('rgba.%s')" % (i, channel),
                  "copy['to%d'].setValue('hsvmask.%s')" % (i, channel)]
    lines.append("n.setInput(0, copy)")
    lines += ["n[%r].setValue(%r)" % item for item in sorted(knobs.items())]
    clips = {"Source": source}
    for knob, layer_channel in knobs.items():
        clips[knob] = channel_as_alpha(
            image, layer_channel.split(".")[1])
    return {"nuke_inputs": [source], "clips": clips,
            "nuke_post": "\n".join(lines)}


# HSVTool: a saturation range with rolloff and Set Saturation 0.9.
HSV_SAT_ROLLOFF = {"satsrcs": [.2, .4], "satrolloffrange": .2,
                   "setsaturation": True, "saturation": .9}

OFX_HSV_SAT_ROLLOFF = {"saturationRange": [.2, .4],
                       "saturationRangeRolloff": .2, "setSaturation": 1,
                       "saturationAdjustment": .9}

# HSVTool: the three ranges with rolloffs, a hue rotation, and Set
# Saturation and Set Brightness.
HSV_ALL_RANGES = {"huesrcs": [40., 80.], "huerolloffrange": 30.,
                  "huerotation": 60., "satsrcs": [.2, .6],
                  "satrolloffrange": .2, "setsaturation": True,
                  "saturation": .8, "brtsrcs": [.5, .8],
                  "brtrolloffrange": .2, "setbrightness": True,
                  "brightness": .7}

OFX_HSV_ALL_RANGES = {"hueRange": [40., 80.], "hueRangeRolloff": 30.,
                      "hueRotation": 60., "saturationRange": [.2, .6],
                      "saturationRangeRolloff": .2, "setSaturation": 1,
                      "saturationAdjustment": .8,
                      "brightnessRange": [.5, .8],
                      "brightnessRangeRolloff": .2, "setBrightness": 1,
                      "brightnessAdjustment": .7}

# HSVTool: saturation and brightness ranges that include the "negative"
# image, whose saturation is -2 and brightness -0.1.
HSV_NEGATIVE_RANGES = {"satsrcs": [-3., 1.], "brtsrcs": [-1., 1.]}

OFX_HSV_NEGATIVE_RANGES = {"saturationRange": [-3., 1.],
                           "brightnessRange": [-1., 1.]}

CASES += [
    case("HSVTool defaults (negatives)", ("HSVTool", {}),
         (ofx_id("HSVToolPlugin"), {}), input="ramp", channels="rgba"),
    # The full hue range (the default) with a Hue Range Rolloff: the range
    # ends at 360 (hue 0), and the hue coefficient fades from 1 at hue 0 to
    # 0 at the rolloff; a negative rolloff shrinks the range (version 2)
    case("HSVTool full hue range, rolloff 90",
         ("HSVTool", {"huerolloffrange": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRangeRolloff": 90.}), input="ramp",
         channels="rgba", tolerance=1e-4),
    case("HSVTool full hue range, rolloff 400",
         ("HSVTool", {"huerolloffrange": 400.}),
         (ofx_id("HSVToolPlugin"), {"hueRangeRolloff": 400.}), input="ramp",
         channels="rgba", tolerance=1e-4),
    case("HSVTool full hue range, rolloff -30",
         ("HSVTool", {"huerolloffrange": -30.}),
         (ofx_id("HSVToolPlugin"), {"hueRangeRolloff": -30.}), input="ramp",
         channels="rgba", tolerance=1e-4),
    case("HSVTool full hue range, rolloff 90, hue rotation 60",
         ("HSVTool", {"huerolloffrange": 90., "huerotation": 60.}),
         (ofx_id("HSVToolPlugin"), {"hueRangeRolloff": 90.,
                                    "hueRotation": 60.}),
         input="hues", channels="rgba", tolerance=1e-4),
    # a full range that does not start at 0
    case("HSVTool hue range 30 to 390, rolloff 90, hue rotation 60",
         ("HSVTool", {"huesrcs": [30., 390.], "huerolloffrange": 90.,
                      "huerotation": 60.}),
         (ofx_id("HSVToolPlugin"), {"hueRange": [30., 390.],
                                    "hueRangeRolloff": 90.,
                                    "hueRotation": 60.}),
         input="hues", channels="rgba", tolerance=1e-4),
    case("HSVTool hue rotation 90, saturation -0.3, brightness 0.2",
         ("HSVTool", {"huerotation": 90., "saturation": -.3,
                      "brightness": .2}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.,
                                    "saturationAdjustment": -.3,
                                    "brightnessAdjustment": .2}),
         input="hues", tolerance=1e-4),
    case("HSVTool force saturation 0.2", ("HSVTool", {
        "setsaturation": True, "saturation": .2}),
         (ofx_id("HSVToolPlugin"), {"setSaturation": 1,
                                    "saturationAdjustment": .2}),
         input="hues", tolerance=1e-4),
    case("HSVTool force brightness 0.5", ("HSVTool", {
        "setbrightness": True, "brightness": .5}),
         (ofx_id("HSVToolPlugin"), {"setBrightness": 1,
                                    "brightnessAdjustment": .5}),
         input="hues", tolerance=1e-4),
    # The adjustments are weighted by the Output Alpha coefficient (Hue by
    # default, 1 for all hues here): the saturation and brightness rolloffs
    # only select the pixels that are adjusted.
    case("HSVTool force saturation 0.9, saturation rolloff",
         ("HSVTool", HSV_SAT_ROLLOFF),
         (ofx_id("HSVToolPlugin"), OFX_HSV_SAT_ROLLOFF),
         input="hues", channels="rgba", tolerance=1e-4),
    case("HSVTool force saturation 0.9, saturation rolloff, output "
         "saturation",
         ("HSVTool", dict(HSV_SAT_ROLLOFF, Conversion="saturation")),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_SAT_ROLLOFF, outputAlpha=2)),
         input="hues", channels="rgba", tolerance=1e-4),
    # Output Alpha = Source: the alpha is not written, and the adjustments are
    # weighted by the default (hue) coefficient.
    case("HSVTool force saturation 0.9, saturation rolloff, output source",
         ("HSVTool", dict(HSV_SAT_ROLLOFF, output="none")),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_SAT_ROLLOFF, outputAlpha=0)),
         input="hues", channels="rgba", tolerance=1e-4),
    case("HSVTool brightness 0.3, hue rotation 30, brightness rolloff, "
         "output brightness",
         ("HSVTool", {"brtsrcs": [.6, .8], "brtrolloffrange": .15,
                      "brightness": .3, "huerotation": 30.,
                      "Conversion": "brightness"}),
         (ofx_id("HSVToolPlugin"), {"brightnessRange": [.6, .8],
                                    "brightnessRangeRolloff": .15,
                                    "brightnessAdjustment": .3,
                                    "hueRotation": 30., "outputAlpha": 3}),
         input="hues", channels="rgba", tolerance=1e-4),
] +     [
    case("HSVTool hue range 40-80, rotation 60, force saturation and "
         "brightness, output " + _output,
         ("HSVTool", dict(HSV_ALL_RANGES, Conversion=_conversion)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_ALL_RANGES,
                                        outputAlpha=_option)),
         input="hues", channels="rgba", tolerance=1e-4)
    for _output, _conversion, _option in (
        ("hue", "hue", 1), ("min(hue,saturation)", "min(hue,sat)", 4),
        ("min(hue,brightness)", "min(hue,brt)", 5),
        ("min(saturation,brightness)", "min(sat,brt)", 6),
        ("min(all)", "all", 7))
] + [
    # The adjusted brightness is clamped to zero: the result, not the
    # target (in the rolloff, -0.5 at weight 0.5 on 0.6 gives 0.05).
    case("HSVTool force brightness -0.5",
         ("HSVTool", {"setbrightness": True, "brightness": -.5}),
         (ofx_id("HSVToolPlugin"), {"setBrightness": 1,
                                    "brightnessAdjustment": -.5}),
         input="hues", tolerance=1e-4),
    case("HSVTool force brightness -0.5, brightness rolloff, output "
         "brightness",
         ("HSVTool", {"brtsrcs": [.9, 1.1], "brtrolloffrange": .3,
                      "setbrightness": True, "brightness": -.5,
                      "Conversion": "brightness"}),
         (ofx_id("HSVToolPlugin"), {"brightnessRange": [.9, 1.1],
                                    "brightnessRangeRolloff": .3,
                                    "setBrightness": 1,
                                    "brightnessAdjustment": -.5,
                                    "outputAlpha": 3}),
         input="hues", channels="rgba", tolerance=1e-4),
    case("HSVTool brightness -0.7",
         ("HSVTool", {"brightness": -.7}),
         (ofx_id("HSVToolPlugin"), {"brightnessAdjustment": -.7}),
         input="hues", tolerance=1e-4),
    # Negative colours: (-0.1, -0.2, -0.3) has the brightness -0.1 and the
    # saturation -2. Within the ranges, the adjusted saturation and
    # brightness are clamped to 0 (black, or grey with a brightness offset);
    # with a saturation range of (-1, 1), it is left unchanged.
    case("HSVTool negative colour, ranges include it, hue rotation 30",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, huerotation=30.)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        hueRotation=30.)),
         input="negative", tolerance=1e-5),
    case("HSVTool negative colour, ranges include it, brightness 0.5",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, brightness=.5)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        brightnessAdjustment=.5)),
         input="negative", tolerance=1e-5),
    case("HSVTool negative colour, saturation range (-1, 1), hue rotation 30",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, satsrcs=[-1., 1.],
                          huerotation=30.)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        saturationRange=[-1., 1.],
                                        hueRotation=30.)),
         input="negative", tolerance=1e-5),
    # The HMask, SMask and BMask inputs (#293, #495): the alpha of each one
    # (here a channel of the hsv_matte image, from -0.5 to 1, not clamped),
    # and a channel of a layer of the reference's input, multiply the
    # coefficient, for the weight of the adjustments and for the output
    # alpha; the unmasked ranges still select the pixels.
    case("HSVTool hue rotation 90, hue mask red",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", HMask="hsvmask.red")),
    # A matte above 1 (the R of hues, up to about 1.5) amplifies the
    # rotation and the output alpha.
    case("HSVTool hue rotation 90, hue mask red above 1",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hues", HMask="hsvmask.red")),
    # The saturation coefficient does not weight the adjustments with Output
    # Alpha = Hue: a masked coefficient of 0 or less does not unselect the
    # pixel.
    case("HSVTool hue rotation 90, saturation mask green",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", SMask="hsvmask.green")),
    # Inverted, the matte goes up to 1.5.
    case("HSVTool saturation -0.3, saturation mask green inverted, output "
         "saturation",
         ("HSVTool", {"saturation": -.3, "invert_sat_mask": True,
                      "Conversion": "saturation"}),
         (ofx_id("HSVToolPlugin"), {"saturationAdjustment": -.3,
                                    "saturationMaskInvert": 1,
                                    "outputAlpha": 2}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", SMask="hsvmask.green")),
    case("HSVTool brightness 0.3, brightness mask blue, hue mask red "
         "inverted, output min(all)",
         ("HSVTool", {"brightness": .3, "invert_hue_mask": True,
                      "Conversion": "all"}),
         (ofx_id("HSVToolPlugin"), {"brightnessAdjustment": .3,
                                    "hueMaskInvert": 1, "outputAlpha": 7}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", BMask="hsvmask.blue",
                     HMask="hsvmask.red")),
    case("HSVTool hue range 40-80, rotation 60, force saturation and "
         "brightness, all masks, output min(hue,saturation)",
         ("HSVTool", dict(HSV_ALL_RANGES, Conversion="min(hue,sat)")),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_ALL_RANGES, outputAlpha=4)),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", HMask="hsvmask.red",
                     SMask="hsvmask.green", BMask="hsvmask.blue")),
    # A matte equal to the alpha of the premultiplied ramp (from 0 to 1):
    # the reference has no unpremultiply, so Premultiply is off here. Output
    # Alpha = Source keeps the alpha and still weights by the masked hue
    # coefficient.
    case("HSVTool premult input, hue rotation 90, hue mask red",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90., "premult": 0}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("premult", "premult_alpha_matte",
                     HMask="hsvmask.red")),
    case("HSVTool premult input, hue rotation 90, hue mask red inverted, "
         "output source",
         ("HSVTool", {"huerotation": 90., "invert_hue_mask": True,
                      "output": "none"}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90., "hueMaskInvert": 1,
                                    "outputAlpha": 0, "premult": 0}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("premult", "premult_alpha_matte",
                     HMask="hsvmask.red")),
    case("HSVTool premult input, saturation -0.3, saturation mask green, "
         "output saturation",
         ("HSVTool", {"saturation": -.3, "Conversion": "saturation"}),
         (ofx_id("HSVToolPlugin"), {"saturationAdjustment": -.3,
                                    "outputAlpha": 2, "premult": 0}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("premult", "premult_alpha_matte",
                     SMask="hsvmask.green")),
    # A mask of 0 (the inverted white matte) on a negative colour that the
    # ranges select: the saturation and brightness are still clamped to 0
    # (black), as without the mask.
    case("HSVTool negative colour, ranges include it, hue rotation 30, hue "
         "mask red inverted",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, huerotation=30.,
                          invert_hue_mask=True)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        hueRotation=30., hueMaskInvert=1)),
         **hsv_matte("negative", "white", HMask="hsvmask.red")),
] +     [
    case("HSVTool hue range 40-80, rotation 60, force saturation and "
         "brightness, output %s inverted" % _output,
         ("HSVTool", dict(HSV_ALL_RANGES, Conversion=_conversion,
                          invert_alpha_mask=True)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_ALL_RANGES,
                                        outputAlpha=_option,
                                        outputAlphaInvert=1)),
         input="hues", channels="rgba", tolerance=1e-4)
    for _output, _conversion, _option in (("hue", "hue", 1),
                                          ("min(all)", "all", 7))
] +     [
    case("HSVTool premult input, hue range 40-80, rotation 60, output %s "
         "inverted" % _output,
         ("HSVTool", {"huesrcs": [40., 80.], "huerolloffrange": 30.,
                      "huerotation": 60., "Conversion": _conversion,
                      "invert_alpha_mask": True}),
         (ofx_id("HSVToolPlugin"), {"hueRange": [40., 80.],
                                    "hueRangeRolloff": 30.,
                                    "hueRotation": 60.,
                                    "outputAlpha": _option,
                                    "outputAlphaInvert": 1, "premult": 0}),
         input="premult", channels="rgba", tolerance=1e-4)
    for _output, _conversion, _option in (("hue", "hue", 1),
                                          ("min(all)", "all", 7))
]

# Saturation from 0 to 1 left to right, value from 0 to 1.5 bottom to top
# (a red hue): every saturation and brightness range, and its rolloff, has
# pixels on both sides of its ends.
def _sv_sweep(x, y):
    s, v = (x + .5) / 32., 1.5 * (y + .5) / 32.
    return v, v * (1. - s), v * (1. - s), 1.


IMAGES["sv_sweep"] = {
    "nuke": ("1.5 * ((y + 0.5) / 32)",) + (
        "1.5 * ((y + 0.5) / 32) * (1 - (x + 0.5) / 32)",) * 2 + ("1",),
    "py": _sv_sweep,
}

CASES += [
    # Output Alpha Saturation (or Brightness) weights the adjustments by
    # that coefficient, which goes below 1 in the rolloffs: an adjustment
    # below -1 changes those pixels (-2 renders differently from -1 in
    # both), and the rolloffs above 1 widen the fades (test_param_ranges
    # probes the four params with these cases).
    case("HSVTool saturation range 0.2-0.6, rolloff 0.2, saturation -1, "
         "output saturation",
         ("HSVTool", {"satsrcs": [.2, .6], "satrolloffrange": .2,
                      "saturation": -1., "Conversion": "saturation"}),
         (ofx_id("HSVToolPlugin"), {"saturationRange": [.2, .6],
                                    "saturationRangeRolloff": .2,
                                    "saturationAdjustment": -1.,
                                    "outputAlpha": 2}),
         input="sv_sweep", channels="rgba", tolerance=1e-4),
    case("HSVTool brightness range 0.5-1, rolloff 0.2, brightness -0.5, "
         "output brightness",
         ("HSVTool", {"brtsrcs": [.5, 1.], "brtrolloffrange": .2,
                      "brightness": -.5, "Conversion": "brightness"}),
         (ofx_id("HSVToolPlugin"), {"brightnessRange": [.5, 1.],
                                    "brightnessRangeRolloff": .2,
                                    "brightnessAdjustment": -.5,
                                    "outputAlpha": 3}),
         input="sv_sweep", channels="rgba", tolerance=1e-4),
] + [
    # A negative rolloff shrinks its range by its magnitude at both ends,
    # without a fade (0.2-0.6 with -0.1: 0.3-0.5), and empties it from
    # half of the range on.
    case("HSVTool saturation range 0.2-0.6, rolloff %g, output saturation"
         % _r,
         ("HSVTool", {"satsrcs": [.2, .6], "satrolloffrange": _r,
                      "saturation": -.5, "Conversion": "saturation"}),
         (ofx_id("HSVToolPlugin"), {"saturationRange": [.2, .6],
                                    "saturationRangeRolloff": _r,
                                    "saturationAdjustment": -.5,
                                    "outputAlpha": 2}),
         input="sv_sweep", channels="rgba", tolerance=1e-4)
    for _r in (-.1, -.3)
] + [
    case("HSVTool brightness range 0.5-1, rolloff %g, output brightness"
         % _r,
         ("HSVTool", {"brtsrcs": [.5, 1.], "brtrolloffrange": _r,
                      "brightness": .3, "Conversion": "brightness"}),
         (ofx_id("HSVToolPlugin"), {"brightnessRange": [.5, 1.],
                                    "brightnessRangeRolloff": _r,
                                    "brightnessAdjustment": .3,
                                    "outputAlpha": 3}),
         input="sv_sweep", channels="rgba", tolerance=1e-4)
    for _r in (-.1, -.3)
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "hueRange": "huesrcs", "hueRangeRolloff": "huerolloffrange",
    "saturationRange": "satsrcs", "saturationAdjustment": "saturation",
    "saturationRangeRolloff": "satrolloffrange",
    "brightnessRange": "brtsrcs", "brightnessAdjustment": "brightness",
    "brightnessRangeRolloff": "brtrolloffrange",
    # The reference's HMask, SMask and BMask channel knobs are our
    # HMask, SMask and BMask inputs.
    "hueMaskInvert": "invert_hue_mask",
    "saturationMaskInvert": "invert_sat_mask",
    "brightnessMaskInvert": "invert_bright_mask",
    "outputAlpha": "output", "outputAlphaInvert": "invert_alpha_mask"}
