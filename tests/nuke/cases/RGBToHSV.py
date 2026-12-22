"""The compatibility cases of RGBToHSV (net.sf.openfx.RGBToHSV)."""

from cases.common import MASKED, case, ofx_id

CASES = []

CASES += [
    # RGBToHSV, RGBToHSL, the 709 Y'CbCr and Y'PbPr conversions and their
    # inverses (#296). Transfer Function sRGB gives the reference's
    # Colorspace conventions, from or to linear RGB; with an sRGB (or rec709)
    # Colorspace input, our input is the image decoded to linear
    # (*_from_srgb). HSV and HSL with Transfer Function None (the default)
    # match an sRGB input, on the same image, where the conventions agree.
    case("Colorspace linear to HSV (RGBToHSV sRGB)",
         ("Colorspace", {"colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace sRGB to HSV (RGBToHSV)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {}), input="hues01", tolerance=1e-4),
    # values outside [0, 1], negative ones included
    case("Colorspace linear to HSV, values outside [0, 1]",
         ("Colorspace", {"colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {"transferFunction": "sRGB"}), input="hues",
         tolerance=1e-4),
    case("Colorspace sRGB to HSV, values outside [0, 1] (RGBToHSV)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {}), input="hues", tolerance=1e-4),
    # the Mask input and Mix (#296)
    case("Colorspace sRGB to HSV on a mask, mix 0.5 (RGBToHSV)",
         ("Colorspace", dict(MASKED, colorspace_in="sRGB",
                             colorspace_out="HSV", mix=.5)),
         (ofx_id("RGBToHSV"), {"mix": .5}),
         nuke_inputs=["hues01", "mask"],
         clips={"Source": "hues01", "Mask": "mask"}, tolerance=1e-4),
    # the weight mask x Mix is clamped to [0, 1] (#557)
    case("Colorspace sRGB to HSV, mask -0.5 to 1.5 (RGBToHSV)",
         ("Colorspace", dict(MASKED, colorspace_in="sRGB",
                             colorspace_out="HSV")),
         (ofx_id("RGBToHSV"), {}),
         nuke_inputs=["hues01", "mask_beyond"],
         clips={"Source": "hues01", "Mask": "mask_beyond"}, tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
