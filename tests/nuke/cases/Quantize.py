"""The compatibility cases of Quantize (net.sf.openfx.Quantize)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Posterize (Quantize) defaults", ("Posterize", {}),
         (ofx_id("Quantize"), {}), input="ramp"),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (Quantize 2,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    # (7 colours: the levels of the default 16 fall on the colours of the
    # image, multiples of 1/16, where a rounding of the unpremult picks one
    # level or the other)
    case("Posterize (Quantize) unpremult by alpha, A checked",
         ("Posterize", {"unpremult": "rgba.alpha", "Colors": 7,
                        "channels": "rgba"}),
         (ofx_id("Quantize"), {"premult": 1, "colors": 7,
                               "NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("Posterize (Quantize) unpremult by alpha, alpha outside [0, 1]",
         ("Posterize", {"unpremult": "rgba.alpha"}),
         (ofx_id("Quantize"), {"premult": 1}), input="Aa", channels="rgba"),
    case("Posterize (Quantize) invert unpremult by alpha, alpha outside "
         "[0, 1]",
         ("Posterize", {"unpremult": "rgba.alpha",
                        "invert_unpremult": True}),
         (ofx_id("Quantize"), {"premult": 1, "premultInvert": 1}),
         input="Aa", channels="rgba"),
]
