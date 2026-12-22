"""The compatibility cases of Unpremult (net.sf.openfx.Unpremult)."""

from cases.common import IMAGES, U, V, case, ofx_id

CASES = []


def _tiny(x, y):
    # the straight colour (0.2 + 0.6 v, 0.5, 0.8 - 0.6 v) premultiplied by
    # an alpha from 10^-11.8 (x = 0) to 10^-0.19 = 0.65 (x = 31), at most
    # FLT_EPSILON (1.19e-7) in the first 14 columns
    a = 10. ** (-12. + 12. * (x + .5) / 32.)
    v = (y + .5) / 32.
    return ((.2 + .6 * v) * a, .5 * a, (.8 - .6 * v) * a, a)


_TINY_ALPHA = "pow(10, -12 + 12 * %s)" % U

# An alpha that falls over twelve orders of magnitude, as the edge of a
# blurred matte does before it reaches 0 (a blur followed by an Unpremult):
# every pixel divides, the tiny alphas too.
IMAGES["unpremult_tiny"] = {
    "nuke": ("(0.2 + 0.6 * %s) * %s" % (V, _TINY_ALPHA),
             "0.5 * " + _TINY_ALPHA,
             "(0.8 - 0.6 * %s) * %s" % (V, _TINY_ALPHA),
             _TINY_ALPHA),
    "py": _tiny,
}

IMAGES["unpremult_a1e8"] = {
    "nuke": ("0.3e-8", "0.5e-8", "0.7e-8", "1e-8"),
    "py": lambda x, y: (.3e-8, .5e-8, .7e-8, 1e-8),
}

CASES += [
    case("Unpremult defaults", ("Unpremult", {}), (ofx_id("Unpremult"), {}),
         input="premult", channels="rgba"),
    case("Unpremult zero alpha", ("Unpremult", {}),
         (ofx_id("Unpremult"), {}), input="grey05_a0", channels="rgba"),
    case("Unpremult, RGB input", ("Unpremult", {}), (ofx_id("Unpremult"), {}),
         input="ramp_rgb", channels="rgb"),
    # Every alpha in (0, 1) divides, with no FLT_EPSILON threshold: 1e-8
    # gives the straight colour (0.3, 0.5, 0.7).
    case("Unpremult, alpha 1e-8", ("Unpremult", {}),
         (ofx_id("Unpremult"), {}), input="unpremult_a1e8", channels="rgba"),
    case("Unpremult, tiny alphas", ("Unpremult", {}),
         (ofx_id("Unpremult"), {}), input="unpremult_tiny", channels="rgba"),
    # An alpha of 0 or less, or of 1 or more, keeps the colour (alpha from
    # -0.5 to 1.44).
    case("Unpremult, alpha outside [0, 1]", ("Unpremult", {}),
         (ofx_id("Unpremult"), {}), input="Aa", channels="rgba"),
    case("Unpremult invert, alpha outside [0, 1]",
         ("Unpremult", {"invert": True}),
         (ofx_id("Unpremult"), {"invert": 1}), input="Aa", channels="rgba"),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"premultChannel": "alpha"}
