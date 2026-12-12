"""The compatibility cases of HSLToRGB (net.sf.openfx.HSLToRGB)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace HSL to linear (HSLToRGB sRGB)",
         ("Colorspace", {"colorspace_in": "HSL"}),
         (ofx_id("HSLToRGB"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace HSL to sRGB (HSLToRGB)",
         ("Colorspace", {"colorspace_in": "HSL", "colorspace_out": "sRGB"}),
         (ofx_id("HSLToRGB"), {}), input="hues01", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
