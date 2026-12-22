"""The compatibility cases of CopyRectangle (net.sf.openfx.CopyRectanglePlugin)."""

from cases.common import PARAM_AREA, case, cx, ofx_id

CASES = []

CASES += [
    case("CopyRectangle area 8,8-24,20",
         ("CopyRectangle", {"area": [8, 8, 24, 20]}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(8), 8],
                                          "size": [cx(16), 12]}),
         nuke_inputs=["Ba", "Aa"], clips={"B": "Ba", "A": "Aa"},
         channels="rgba"),
    case("CopyRectangle area 6,6-26,26 softness 4",
         ("CopyRectangle", {"area": [6, 6, 26, 26], "softness": 4}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6), 6],
                                          "size": [cx(20), 20],
                                          "softness": 4}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
    case("CopyRectangle area 6,6-26,26 softness 8",
         ("CopyRectangle", {"area": [6, 6, 26, 26], "softness": 8}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6), 6],
                                          "size": [cx(20), 20],
                                          "softness": 8}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
    # Fractional edges; at the top and right edges, the last pixel of the
    # fade is A.
    case("CopyRectangle area 6.3,6.7-25.6,25.2 softness 4",
         ("CopyRectangle", {"area": [6.3, 6.7, 25.6, 25.2], "softness": 4}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6.3), 6.7],
                                          "size": [cx(19.3), 18.5],
                                          "softness": 4}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
    case("CopyRectangle area 6.3,6.7-25.6,25.2 softness 0",
         ("CopyRectangle", {"area": [6.3, 6.7, 25.6, 25.2]}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6.3), 6.7],
                                          "size": [cx(19.3), 18.5]}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
]

# No masked case: the reference node has two inputs (B and A) and no mask
# knob, only Mix.

# Parameter order (test_param_order.py).
PARAM_NAMES = PARAM_AREA
