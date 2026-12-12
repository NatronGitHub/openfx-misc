"""The compatibility cases of RGBToYPbPr709 (net.sf.openfx.RGBToYPbPr709)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace linear to YPbPr (RGBToYPbPr709 sRGB)",
         ("Colorspace", {"colorspace_out": "YPbPr"}),
         (ofx_id("RGBToYPbPr709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
    case("Colorspace sRGB to YPbPr (RGBToYPbPr709 sRGB)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "YPbPr"}),
         (ofx_id("RGBToYPbPr709"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues01"], clips={"Source": "hues01_from_srgb"},
         tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
