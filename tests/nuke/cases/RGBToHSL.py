"""The compatibility cases of RGBToHSL (net.sf.openfx.RGBToHSL)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace linear to HSL (RGBToHSL sRGB)",
         ("Colorspace", {"colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace sRGB to HSL (RGBToHSL)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {}), input="hues01", tolerance=1e-4),
    # S (green) goes up to about 150 near L = 1 (the pole of (max - min) /
    # (2 - max - min)): relative tolerance for S
    case("Colorspace linear to HSL, values outside [0, 1]",
         ("Colorspace", {"colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {"transferFunction": "sRGB"}), input="hues",
         tolerance=1e-4, relative="g"),
    # Transfer Function None takes the saturation of colours outside [0, 1]
    # from the colour clamped to [0, 1] (#399): sRGB, on the decoded image
    case("Colorspace sRGB to HSL, values outside [0, 1] (RGBToHSL sRGB)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues"], clips={"Source": "hues_from_srgb"},
         tolerance=1e-4, relative="g"),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
