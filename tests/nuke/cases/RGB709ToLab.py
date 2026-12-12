"""The compatibility cases of RGB709ToLab (net.sf.openfx.RGB709ToLab)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Colorspace linear to CIE-Lab (RGB709ToLab)",
         ("Colorspace", {"colorspace_out": "CIE-Lab"}),
         (ofx_id("RGB709ToLab"), {}), input="hues", tolerance=5e-3),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's Colorspace is a different node"
