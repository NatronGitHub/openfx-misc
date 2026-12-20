"""The compatibility cases of Clamp (net.sf.openfx.Clamp)."""

from cases.common import case, ofx_id, rgba

CASES = []

CASES += [
    case("Clamp defaults", ("Clamp", {}), (ofx_id("Clamp"), {}),
         input="Aa", channels="rgba"),
    case("Clamp -0.5..2 with clamp to 0.1..0.9",
         ("Clamp", {"minimum": -.5, "maximum": 2., "MinClampTo": .1,
                    "MinClampTo_enable": True, "MaxClampTo": .9,
                    "MaxClampTo_enable": True}),
         (ofx_id("Clamp"), {"minimum": rgba(-.5), "maximum": rgba(2.),
                            "minClampTo": rgba(.1), "minClampToEnable": 1,
                            "maxClampTo": rgba(.9),
                            "maxClampToEnable": 1}),
         input="ramp"),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (Clamp 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Clamp unpremult by alpha",
         ("Clamp", {"maximum": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("Clamp"), {"maximum": rgba(.5), "premult": 1}),
         input="premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("Clamp unpremult by alpha, alpha outside [0, 1]",
         ("Clamp", {"maximum": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("Clamp"), {"maximum": rgba(.5), "premult": 1}),
         input="Aa", channels="rgba"),
    case("Clamp invert unpremult by alpha, alpha outside [0, 1]",
         ("Clamp", {"maximum": .5, "unpremult": "rgba.alpha",
                    "invert_unpremult": True}),
         (ofx_id("Clamp"), {"maximum": rgba(.5), "premult": 1,
                            "premultInvert": 1}),
         input="Aa", channels="rgba"),
]
