"""The compatibility cases of HueShift (net.sf.openfx.HueShift)."""

from cases.common import DOCUMENTED, HEIGHT, MASKED, case, ofx_id

CASES = []

# HueShift: both use the classic sRGB RGB to CIE XYZ matrix. The largest
# difference measured on the matrices of 21 parameter sets (inputs up to 3,
# outputs up to 11) is 1.04e-5: the reference's float arithmetic.
HUESHIFT = ofx_id("HueShift")

HUESHIFT_TOLERANCE = 1e-4

HUESHIFT_ALL = {"ingray": [.5, .25, .1], "outgray": [.1, .3, .6],
                "saturation": 1.5, "hue_rotation": 45,
                "color": [.2, .9, .4], "color_saturation": .5,
                "brightness": 1.3}

OFX_HUESHIFT_ALL = {"inGray": [.5, .25, .1], "outGray": [.1, .3, .6],
                    "saturation": 1.5, "hueRotation": 45,
                    "color": [.2, .9, .4], "colorSaturation": .5,
                    "brightness": 1.3}

CASES += [
    case("HueShift defaults", ("HueShift", {}), (HUESHIFT, {}),
         input="ramp", channels="rgba"),
    case("HueShift overall saturation 0", ("HueShift", {"saturation": 0}),
         (HUESHIFT, {"saturation": 0}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift overall saturation 2", ("HueShift", {"saturation": 2}),
         (HUESHIFT, {"saturation": 2}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90", ("HueShift", {"hue_rotation": 90}),
         (HUESHIFT, {"hueRotation": 90}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation -30, values outside [0, 1]",
         ("HueShift", {"hue_rotation": -30}),
         (HUESHIFT, {"hueRotation": -30}), input="ramp",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift input graypoint", ("HueShift", {"ingray": [.5, .25, .1]}),
         (HUESHIFT, {"inGray": [.5, .25, .1]}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift input graypoint of luminance 0",
         ("HueShift", {"ingray": [0, 0, 0]}),
         (HUESHIFT, {"inGray": [0, 0, 0]}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift output graypoint",
         ("HueShift", {"outgray": [.1, .3, .6]}),
         (HUESHIFT, {"outGray": [.1, .3, .6]}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift saturation along the default axis 2",
         ("HueShift", {"color_saturation": 2}),
         (HUESHIFT, {"colorSaturation": 2}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift color axis green, saturation along axis 0",
         ("HueShift", {"color": [0, 1, 0], "color_saturation": 0}),
         (HUESHIFT, {"color": [0, 1, 0], "colorSaturation": 0}),
         input="hues", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift brightness 2", ("HueShift", {"brightness": 2}),
         (HUESHIFT, {"brightness": 2}), input="ramp",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift all params", ("HueShift", HUESHIFT_ALL),
         (HUESHIFT, OFX_HUESHIFT_ALL), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift green channel only, hue rotation 90",
         ("HueShift", {"hue_rotation": 90, "channels": "rgba.green"}),
         (HUESHIFT, {"hueRotation": 90, "NatronOfxParamProcessR": 0,
                     "NatronOfxParamProcessB": 0}),
         input="hues", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask and mix 0.5",
         ("HueShift", dict(MASKED, hue_rotation=90, mix=.5)),
         (HUESHIFT, {"hueRotation": 90, "mix": .5}),
         nuke_inputs=["hues", "mask"], clips={"Source": "hues",
                                              "Mask": "mask"},
         tolerance=HUESHIFT_TOLERANCE),
    # Mask From Input: the alpha of Ba (-0.5 to 1.44 along x), over the Mask
    # input; its red (-1 to 3 along y), inverted; the weight, mask x Mix, is
    # clamped to [0, 1], not the mask. The Fringe case leaves out the masks of
    # 1 or more, at the end of the rows (see KNOWN in cases/Grade.py). Inject
    # writes the mask.a layer, which these cases don't compare.
    case("HueShift hue rotation 90, mask from input alpha",
         ("HueShift", {"hue_rotation": 90, "maskChannelInput": "rgba.alpha"}),
         (HUESHIFT, {"hueRotation": 90, "maskChannelInput": "A"}),
         nuke_inputs=["Ba", "mask"], clips={"Source": "Ba", "Mask": "mask"},
         channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask from input alpha, mix 0.5",
         ("HueShift", {"hue_rotation": 90, "maskChannelInput": "rgba.alpha",
                       "mix": .5}),
         (HUESHIFT, {"hueRotation": 90, "maskChannelInput": "A", "mix": .5}),
         input="Ba", channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, fringe on the inverted mask from input "
         "alpha, mix 0.5",
         ("HueShift", {"hue_rotation": 90, "maskChannelInput": "rgba.alpha",
                       "invert_mask": True, "fringe": True, "mix": .5}),
         (HUESHIFT, {"hueRotation": 90, "maskChannelInput": "A",
                     "maskInvert": 1, "maskFringe": 1, "mix": .5}),
         input="Ba", channels="rgba", region=(0, 0, 24, HEIGHT),
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask from input red, inverted",
         ("HueShift", {"hue_rotation": 90, "maskChannelInput": "rgba.red",
                       "invert_mask": True}),
         (HUESHIFT, {"hueRotation": 90, "maskChannelInput": "R",
                     "maskInvert": 1}),
         input="Ba", channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, unpremult by alpha",
         ("HueShift", {"hue_rotation": 90, "unpremult": "rgba.alpha"}),
         (HUESHIFT, {"hueRotation": 90, "premult": 1}),
         input="premult", channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the colour
    # processed as it is where it is 1 or more, the alpha kept
    # (https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("HueShift hue rotation 90, unpremult by alpha, alpha outside [0, 1]",
         ("HueShift", {"hue_rotation": 90, "unpremult": "rgba.alpha"}),
         (HUESHIFT, {"hueRotation": 90, "premult": 1}),
         input="Aa", channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, unpremult by inverted alpha",
         ("HueShift", {"hue_rotation": 90, "unpremult": "rgba.alpha",
                       "invert_unpremult": True}),
         (HUESHIFT, {"hueRotation": 90, "premult": 1, "premultInvert": 1}),
         input="premult", channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, unpremult by inverted alpha, alpha "
         "outside [0, 1]",
         ("HueShift", {"hue_rotation": 90, "unpremult": "rgba.alpha",
                       "invert_unpremult": True}),
         (HUESHIFT, {"hueRotation": 90, "premult": 1, "premultInvert": 1}),
         input="Aa", channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask with fringe",
         ("HueShift", dict(MASKED, hue_rotation=90, fringe=True)),
         (HUESHIFT, {"hueRotation": 90, "maskFringe": 1}),
         nuke_inputs=["hues", "mask"], clips={"Source": "hues",
                                              "Mask": "mask"},
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask inverted",
         ("HueShift", dict(MASKED, hue_rotation=90, invert_mask=True)),
         (HUESHIFT, {"hueRotation": 90, "maskInvert": 1}),
         nuke_inputs=["hues", "mask"], clips={"Source": "hues",
                                              "Mask": "mask"},
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, fringe on an inverted mask, mix 0.5, "
         "mask -0.5 to 1.5 in the middle",
         ("HueShift", dict(MASKED, hue_rotation=90, fringe=True,
                           invert_mask=True, mix=.5)),
         (HUESHIFT, {"hueRotation": 90, "maskFringe": 1, "maskInvert": 1,
                     "mix": .5}),
         nuke_inputs=["hues", "mask_beyond_middle"],
         clips={"Source": "hues", "Mask": "mask_beyond_middle"},
         tolerance=HUESHIFT_TOLERANCE),
    # Opposite infinities, (-inf, inf, 0.25) from the (Un)premult of a tiny
    # alpha: the reference renders NaN in red, green and blue of all 16
    # pixels; ours gives the limit of the matrix product, +inf in every
    # channel (the luminance weighs green more than red). A NaN output is a
    # defect, not copied; no twin, since every compared pixel is NaN on the
    # reference side.
    case("HueShift overall saturation 0, opposite infinities",
         ("HueShift", {"saturation": 0, "unpremult": "rgba.alpha"}),
         (HUESHIFT, {"saturation": 0, "premult": 1}),
         input="inf_opposite", region=(0, 0, 4, 4), channels="rgb",
         known=DOCUMENTED, twin=None),
]
