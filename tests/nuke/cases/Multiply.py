"""The compatibility cases of Multiply (net.sf.openfx.MultiplyPlugin)."""

from cases.common import DOCUMENTED, case, ofx_id, rgba, twin

CASES = []

CASES += [
    case("Multiply defaults", ("Multiply", {}),
         (ofx_id("MultiplyPlugin"), {}), input="Aa", channels="rgba"),
    case("Multiply 2", ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2)}), input="ramp"),
    case("Multiply 2, alpha (all channels)",
         ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2)}), input="Aa",
         channels="a"),
    case("Multiply 2, alpha processed", ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2),
                                     "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Process A is off by default on Multiply, which leaves alpha
        # unchanged (its description says how to process it); the reference
        # processes all channels by default (#271). Multiply's next major
        # processes alpha by default (maintainer's decision, 2026-12-11).
        ("Multiply 2, alpha (all channels)", twin(1002, 1.5))],
}
