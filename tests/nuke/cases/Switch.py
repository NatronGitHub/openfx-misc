"""The compatibility cases of Switch (net.sf.openfx.switchPlugin)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Switch 1", ("Switch", {"which": 1}),
         (ofx_id("switchPlugin"), {"which": 1}),
         nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "1": "Aa"},
         channels="rgba"),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "one param in common (which)"
