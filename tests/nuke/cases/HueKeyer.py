"""The compatibility cases of HueKeyer (net.sf.openfx.HueKeyer)."""

import math

from cases.common import HEIGHT, IMAGES, U, WIDTH, case, ofx_id

CASES = []

# HueKeyer with the default curves (hostDemo can't set the points of a
# parametric param, https://github.com/NatronGitHub/openfx/issues/578);
# Invert (#598) is on by default: the output alpha is 1 - key, and
# unchecked the key itself. The colour is the source's.
HUEKEYER = ofx_id("HueKeyer")

# hostDemo's curves are linear between their control points, the
# reference's are smooth: the image only has the six hues of the control
# points of the default curves (red, yellow, green, cyan, blue, magenta, in
# bands along y), where both agree, the saturation growing along x from
# 1/64 (below the default sat_thrsh, 0.1) to 63/64; value 1, opaque.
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


# HueKeyer samples the curves in a lookup table of 1024 entries, linear
# between entries, which cuts the corner that hostDemo's curves have at each
# control point: up to 1.5e-3 at the peak of the amount curve (green, cyan).
HUEKEYER_TOLERANCE = 2e-3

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

# Parameter order (test_param_order.py).
PARAM_NAMES = {"hue": "lut"}
