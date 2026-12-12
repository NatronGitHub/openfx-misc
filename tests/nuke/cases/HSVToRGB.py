"""The compatibility cases of HSVToRGB (net.sf.openfx.HSVToRGB)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace HSV to linear (HSVToRGB sRGB)",
         ("Colorspace", {"colorspace_in": "HSV"}),
         (ofx_id("HSVToRGB"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace HSV to sRGB (HSVToRGB)",
         ("Colorspace", {"colorspace_in": "HSV", "colorspace_out": "sRGB"}),
         (ofx_id("HSVToRGB"), {}), input="hues01", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
