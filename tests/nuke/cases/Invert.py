"""The compatibility cases of Invert (net.sf.openfx.Invert)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    # TODO: hue-keyer issue (not filed yet) - add the hue range 0-40 with
    # rolloff 30 (no wrap below 0 degrees) and the inverted hue range 350-20,
    # which differ, with known=<issue>.
    case("Invert defaults", ("Invert", {}), (ofx_id("Invert"), {}),
         input="Aa", channels="rgba"),
    case("Invert clamp", ("Invert", {"clamp": True}),
         (ofx_id("Invert"), {"clamp": 1}), input="ramp"),
]
