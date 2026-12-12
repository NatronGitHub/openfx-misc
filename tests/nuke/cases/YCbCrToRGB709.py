"""The compatibility cases of YCbCrToRGB709 (net.sf.openfx.YCbCrToRGB709)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace YCbCr to linear (YCbCrToRGB709 sRGB)",
         ("Colorspace", {"colorspace_in": "YCbCr"}),
         (ofx_id("YCbCrToRGB709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
