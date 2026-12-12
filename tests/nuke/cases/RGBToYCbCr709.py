"""The compatibility cases of RGBToYCbCr709 (net.sf.openfx.RGBToYCbCr709)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace linear to YCbCr (RGBToYCbCr709 sRGB)",
         ("Colorspace", {"colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
    case("Colorspace sRGB to YCbCr (RGBToYCbCr709 sRGB)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues01"], clips={"Source": "hues01_from_srgb"},
         tolerance=1e-4),
    case("Colorspace rec709 to YCbCr (RGBToYCbCr709 sRGB)",
         ("Colorspace", {"colorspace_in": "rec709",
                         "colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues01"], clips={"Source": "hues01_from_rec709"},
         tolerance=1e-4),
    case("Colorspace linear to YCbCr, values outside [0, 1]",
         ("Colorspace", {"colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         input="hues", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
