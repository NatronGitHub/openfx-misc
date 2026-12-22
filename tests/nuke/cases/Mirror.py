"""The compatibility cases of Mirror (net.sf.openfx.Mirror)."""

from cases.common import HEIGHT, IMAGES, WIDTH, case, ofx_id, twin

CASES = []

# An element in a box, with the WIDTH x HEIGHT format on the OFX side too, as
# the reference's: Mirror Around Format mirrors around it.
IMAGES["element_fmt"] = dict(IMAGES["element"], format=(0, 0, WIDTH, HEIGHT))

CASES += [
    case("Mirror2 flip", ("Mirror2", {"flip": True}),
         (ofx_id("Mirror"), {"flip": 1}), input="ramp", channels="rgba"),
    case("Mirror2 flop", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="ramp", channels="rgba"),
    # An element in a box of the format (x 2 to 12): the reference mirrors
    # around the format, so the element goes to x 20 to 30; ours mirrors
    # around the input's region of definition by default (Mirror Around:
    # Region of Definition, Mirror 1.0's rule, which Natron 2.5.0 shipped and
    # saved projects rely on), so the element stays in place: a difference
    # kept by design. 440 of the 1024 pixels differ, by up to 1.34: the
    # element's two boxes, and around the mirrored box the pixels where the
    # reference's renders repeat the element's edge pixels and ours is black
    # (the edge rule of cases/Transform.py). The twin allows 445 pixels past
    # the tolerance, each within 1.4. With Mirror Around Format, the
    # element is where the reference puts it, and its box (x 20 to 30, y 4
    # to 20) matches exactly (the next case); outside it, only the edge rule
    # differs (120 pixels).
    case("Mirror2 flop on an element (axis)", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="element_fmt",
         channels="rgba", known=318, twin=twin(445, 1.4)),
    case("Mirror2 flop on an element, Mirror Around Format",
         ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1, "mirrorAround": "Format"}),
         input="element_fmt", region=(20, 4, 30, 20), channels="rgba"),
]
