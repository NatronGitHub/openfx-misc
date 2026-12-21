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
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (Invert 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Invert unpremult by alpha", ("Invert", {"unpremult": "rgba.alpha"}),
         (ofx_id("Invert"), {"premult": 1}), input="premult",
         channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("Invert unpremult by alpha, alpha outside [0, 1]",
         ("Invert", {"unpremult": "rgba.alpha"}),
         (ofx_id("Invert"), {"premult": 1}), input="Aa", channels="rgba"),
    case("Invert invert unpremult by alpha, alpha outside [0, 1]",
         ("Invert", {"unpremult": "rgba.alpha", "invert_unpremult": True}),
         (ofx_id("Invert"), {"premult": 1, "premultInvert": 1}),
         input="Aa", channels="rgba"),
]
