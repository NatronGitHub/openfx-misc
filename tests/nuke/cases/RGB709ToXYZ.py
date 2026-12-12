"""The compatibility cases of RGB709ToXYZ (net.sf.openfx.RGB709ToXYZ)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace linear to CIE-XYZ (RGB709ToXYZ)",
         ("Colorspace", {"colorspace_out": "CIE-XYZ"}),
         (ofx_id("RGB709ToXYZ"), {}), input="hues", tolerance=5e-4),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
