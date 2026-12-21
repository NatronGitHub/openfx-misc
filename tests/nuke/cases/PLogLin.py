"""The compatibility cases of PLogLin (net.sf.openfx.PLogLin)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("PLogLin defaults", ("PLogLin", {}), (ofx_id("PLogLin"), {}),
         input="ramp", region=(0, 0, 16, 19), tolerance=1e-3),
    case("PLogLin lin to log", ("PLogLin", {"operation": "lin to log"}),
         (ofx_id("PLogLin"), {"operation": "Lin to Log"}), input="ramp",
         tolerance=1e-4),
    # With (Un)premult, the alpha is left unchanged, and the colour is
    # multiplied back by the input alpha (PLogLin 2,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414); alpha
    # from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the colour
    # processed as it is where it is 1 or more
    case("PLogLin lin to log unpremult by alpha, alpha outside [0, 1]",
         ("PLogLin", {"operation": "lin to log", "unpremult": "rgba.alpha"}),
         (ofx_id("PLogLin"), {"operation": "Lin to Log", "premult": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
    case("PLogLin lin to log invert unpremult by alpha, alpha outside "
         "[0, 1]",
         ("PLogLin", {"operation": "lin to log", "unpremult": "rgba.alpha",
                      "invert_unpremult": True}),
         (ofx_id("PLogLin"), {"operation": "Lin to Log", "premult": 1,
                              "premultInvert": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
]
