"""The compatibility cases of YPbPrToRGB709 (net.sf.openfx.YPbPrToRGB709)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace YPbPr to linear (YPbPrToRGB709 sRGB)",
         ("Colorspace", {"colorspace_in": "YPbPr"}),
         (ofx_id("YPbPrToRGB709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
