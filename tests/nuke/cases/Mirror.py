"""The compatibility cases of Mirror (net.sf.openfx.Mirror)."""

from cases.common import case, ofx_id, twin

CASES = []

CASES += [
    case("Mirror2 flip", ("Mirror2", {"flip": True}),
         (ofx_id("Mirror"), {"flip": 1}), input="ramp", channels="rgba"),
    case("Mirror2 flop", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="ramp", channels="rgba"),
    case("Mirror2 flop on an element (axis)", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="element", channels="rgba",
         known=318, twin=twin(445, 1.4)),
]
