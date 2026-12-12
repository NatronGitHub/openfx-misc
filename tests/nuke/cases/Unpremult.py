"""The compatibility cases of Unpremult (net.sf.openfx.Unpremult)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Unpremult defaults", ("Unpremult", {}), (ofx_id("Unpremult"), {}),
         input="premult", channels="rgba"),
    case("Unpremult zero alpha", ("Unpremult", {}),
         (ofx_id("Unpremult"), {}), input="grey05_a0", channels="rgba"),
    case("Unpremult, RGB input", ("Unpremult", {}), (ofx_id("Unpremult"), {}),
         input="ramp_rgb", channels="rgb"),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"premultChannel": "alpha"}
