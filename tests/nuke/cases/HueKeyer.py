"""The compatibility cases of HueKeyer (net.sf.openfx.HueKeyer)."""

import math

from cases.common import HEIGHT, IMAGES, U, WIDTH, Script, case, ofx_id

CASES = []

# HueKeyer with the default curves (hostDemo can't set the points of a
# parametric param, https://github.com/NatronGitHub/openfx/issues/578);
# Invert (#598) is on by default: the output alpha is 1 - key, and
# unchecked the key itself. The colour is the source's.
HUEKEYER = ofx_id("HueKeyer")

# The image only has the six hues of the control points of the default
# curves (red, yellow, green, cyan, blue, magenta, in bands along y), where
# the two hosts' curves agree, the saturation growing along x from 1/64
# (below the default sat_thrsh, 0.1) to 63/64; value 1, opaque.
_BAND = "floor(y * 6 / %d)" % HEIGHT

# The bands where each of R, G, B is 1 (the other channels are 1 - s).
_FULL = ((0, 1, 5), (1, 2, 3), (3, 4, 5))


def _band_channel(bands):
    full = " + ".join("(%s == %d)" % (_BAND, b) for b in bands)
    return "1 - %s * (1 - (%s))" % (U, full)


def _huekeyer_bands(x, y):
    band = math.floor(y * 6 / HEIGHT)
    s = (x + .5) / WIDTH
    return tuple(1 - s * (1 - (band in bands)) for bands in _FULL) + (1.,)


# Between their control points, the two hosts interpolate the curves
# differently (hostDemo's are cubic Hermite curves with Catmull-Rom slopes):
# the alpha differs by up to 2.14e-3 (measured: the blue band, at a
# saturation of 0.3, between the control points of the saturation curve).
HUEKEYER_TOLERANCE = 2.5e-3

IMAGES["huekeyer_bands"] = {
    "nuke": tuple(_band_channel(bands) for bands in _FULL) + ("1",),
    "py": _huekeyer_bands}

CASES += [
    case("HueKeyer defaults", ("HueKeyer", {}), (HUEKEYER, {}),
         input="huekeyer_bands", channels="rgba", tolerance=HUEKEYER_TOLERANCE),
    case("HueKeyer invert off", ("HueKeyer", {"invert": False}),
         (HUEKEYER, {"invert": 0}), input="huekeyer_bands", channels="rgba",
         tolerance=HUEKEYER_TOLERANCE),
]

# Output and Channels (#687), on the same bands with an alpha that is not
# 1 (0.25 + x / 64), so that a channel the key does not go to shows that it
# is the source's. Output is the channel that receives the key (1 - key with
# Invert), None the source. Channels are the channels that the hue and
# saturation are computed from: the reference keys nothing (a key of 0
# everywhere) unless red, green and blue are all in them, its alpha
# included or not; the R, G and B checkboxes do the same.
IMAGES["huekeyer_bands_alpha"] = {
    "nuke": IMAGES["huekeyer_bands"]["nuke"][:3] + ("0.25 + x / 64",),
    "py": lambda x, y: _huekeyer_bands(x, y)[:3] + (.25 + x / 64.,)}
_NO_BLUE = {"NatronOfxParamProcessB": 0}
for _name, _nuke, _ofx in (
        ("output alpha", {}, {}),
        ("output red", {"output": "rgba.red"}, {"output": 1}),
        ("output green, invert off", {"output": "rgba.green",
                                      "invert": False},
         {"output": 2, "invert": 0}),
        ("output blue", {"output": "rgba.blue"}, {"output": 3}),
        ("output none", {"output": "none"}, {"output": 0}),
        ("channels red green",
         {"channels": Script("{rgba.red rgba.green -rgba.blue none}")},
         _NO_BLUE),
        ("channels green blue, output red",
         {"channels": Script("{-rgba.red rgba.green rgba.blue none}"),
          "output": "rgba.red"},
         {"NatronOfxParamProcessR": 0, "output": 1}),
        ("channels none, invert off", {"channels": "none", "invert": False},
         {"NatronOfxParamProcessR": 0, "NatronOfxParamProcessG": 0,
          "NatronOfxParamProcessB": 0, "invert": 0}),
):
    CASES.append(case("HueKeyer " + _name, ("HueKeyer", _nuke),
                      (HUEKEYER, _ofx), input="huekeyer_bands_alpha",
                      channels="rgba", tolerance=HUEKEYER_TOLERANCE))

# Parameter order (test_param_order.py).
PARAM_NAMES = {"hue": "lut"}
