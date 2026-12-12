"""The compatibility cases of PLogLin (net.sf.openfx.PLogLin)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("PLogLin defaults", ("PLogLin", {}), (ofx_id("PLogLin"), {}),
         input="ramp", region=(0, 0, 16, 19), tolerance=1e-3),
    case("PLogLin lin to log", ("PLogLin", {"operation": "lin to log"}),
         (ofx_id("PLogLin"), {"operation": "Lin to Log"}), input="ramp",
         tolerance=1e-4),
]
