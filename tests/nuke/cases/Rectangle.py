"""The compatibility cases of Rectangle (net.sf.openfx.Rectangle)."""

from cases.common import (GEN, PARAM_AREA, PARAM_NOT_COLOR0, PARAM_OUTPUT,
    case, cx, ofx_id)

CASES = []

CASES += [
    case("Rectangle area 100,100-600,476",
         ("Rectangle", {"area": [100, 100, 600, 476]}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(100), 100],
                                "size": [cx(500), 376]}),
         **dict(GEN, tolerance=1e-4)),
    # Softness is canonical: 40 is 37.5 pixels in x.
    case("Rectangle softness 40",
         ("Rectangle", {"area": [100, 100, 600, 476], "softness": 40}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(100), 100],
                                "size": [cx(500), 376], "softness": 40}),
         **dict(GEN, tolerance=1e-4)),
]

# Radial and Rectangle 3 (#288): Smooth, the default Falloff, is the curve
# of the reference (the cases above). Below: a tiny Softness, and the RoD.
CASES += [
    # Over a connected input (#533): the RoD is the input's, with no border where the area reaches its edges (right
    # and bottom; the input is the format, and the reference crops to the format by default).
    case("Rectangle area 16,0-32,24 over the input, RoD",
         ("Rectangle", {"area": [16, 0, 32, 24]}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(16), 0],
                                "size": [cx(16), 24]}),
         input="checker", compare="rod", channels="rgba", tolerance=1e-6),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = dict(PARAM_OUTPUT, color1="color", **PARAM_AREA,
                   **PARAM_NOT_COLOR0)
