"""The compatibility cases of Log2Lin (net.sf.openfx.Log2Lin)."""

from cases.common import DOCUMENTED, HEIGHT, case, ofx_id

CASES = []

CASES += [
    # Code values above 1023 give huge values: only up to 1.
    case("Log2Lin defaults", ("Log2Lin", {}), (ofx_id("Log2Lin"), {}),
         input="ramp", region=(0, 0, 16, 19), tolerance=1e-3),
    case("Log2Lin lin2log", ("Log2Lin", {"operation": "lin2log"}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log"}), input="ramp",
         tolerance=1e-4),
    case("Log2Lin lin2log, positive values",
         ("Log2Lin", {"operation": "lin2log"}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log"}), input="ramp",
         region=(8, 7, 24, HEIGHT), tolerance=1e-4),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Lin to Log of 0 or less: the reference gives -inf, ours a finite
        # value (608 of the 1024 compared pixels). The twin counts those as
        # equal ("nuke_inf_finite"), so a NaN or an infinite value of ours
        # still fails, and the other pixels match at the tolerance (to 6e-8;
        # "Log2Lin lin2log, positive values"). On those 608 pixels the twin
        # checks only that ours is finite, not its value.
        ("Log2Lin lin2log", {"nuke_inf_finite": True})],
}
