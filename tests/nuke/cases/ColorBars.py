"""The compatibility cases of ColorBars (net.sf.openfx.ColorBars)."""

from cases.common import GEN, case, ofx_id

CASES = []

CASES += [
    case("ColorBars defaults", ("ColorBars", {}), (ofx_id("ColorBars"), {}),
         **GEN),
    case("ColorBars PAL", ("ColorBars", {"PAL": True}),
         (ofx_id("ColorBars"), {"PAL": 1}), **GEN),
    case("ColorBars intensity 1", ("ColorBars", {"barintensity": 1.}),
         (ofx_id("ColorBars"), {"barIntensity": 1.}), **GEN),
    case("ColorBars PAL, intensity 0.75",
         ("ColorBars", {"PAL": True, "barintensity": .75}),
         (ofx_id("ColorBars"), {"PAL": 1, "barIntensity": .75}), **GEN),
]
