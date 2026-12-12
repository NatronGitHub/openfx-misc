"""The compatibility cases of Position (net.sf.openfx.Position)."""

from cases.common import DOCUMENTED, case, cx, ofx_id, twin

CASES = []

CASES += [
    case("Position 3,-2", ("Position", {"translate": [3, -2]}),
         (ofx_id("Position"), {"translate": [cx(3), -2]}), input="ramp",
         channels="rgba"),
    case("Position 3,4 on an element, edges seen downstream",
         ("Position", {"translate": [3, 4]}),
         (ofx_id("Position"), {"translate": [cx(3), 4]}), input="element",
         channels="rgba", nuke_edges=True),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Position: a difference of host model, by design (maintainer's
        # decision, 2026-12-11). The reference host's rule:
        # every node that reads outside an image's bounding box sees the
        # edge pixels repeated, so a moved element shows its edge pixels
        # smeared over the whole frame downstream; that is the host's
        # general model, not something its Position does. OFX
        # (ofxRendering.rst): "If an effect is asked to render outside of its
        # region of definition, it should fill those pixels in with black
        # transparent pixels", which ours does. Repeating the edges by
        # default would need an infinite region of definition. To get the
        # edges: AdjustRoD (Border Conditions: Nearest) before Position, as
        # its description says. 864 of the 1024 compared pixels differ: all
        # but the 160 of the moved element itself (10x16 pixels, from 5,8),
        # where both match.
        ("Position 3,4 on an element, edges seen downstream",
         twin(873, 1.4))],
}

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "one param in common (translate)"
