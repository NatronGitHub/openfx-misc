"""The compatibility cases of Quantize (net.sf.openfx.Quantize)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Posterize (Quantize) defaults", ("Posterize", {}),
         (ofx_id("Quantize"), {}), input="ramp"),
]
