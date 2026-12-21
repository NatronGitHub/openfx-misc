"""The compatibility cases of Gamma (net.sf.openfx.GammaPlugin)."""

from cases.common import DOCUMENTED, case, ofx_id, rgba, twin

CASES = []

CASES += [
    case("Gamma defaults", ("Gamma", {}), (ofx_id("GammaPlugin"), {}),
         input="ramp", channels="rgba"),
    case("Gamma 0.7", ("Gamma", {"value": 0.7}),
         (ofx_id("GammaPlugin"), {"value": rgba(.7)}), input="ramp",
         tolerance=1e-4),
    case("Gamma 2 (negatives)", ("Gamma", {"value": 2.}),
         (ofx_id("GammaPlugin"), {"value": rgba(2.)}), input="ramp",
         tolerance=1e-4),
    case("Gamma 0.5, alpha (all channels)",
         ("Gamma", {"value": .5}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5)}), input="Aa",
         channels="a", tolerance=1e-4),
    case("Gamma 0.5, alpha processed", ("Gamma", {"value": .5}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5),
                                  "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (Gamma 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Gamma 0.5 unpremult by alpha, A checked",
         ("Gamma", {"value": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5), "premult": 1,
                                  "NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba", tolerance=1e-4),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("Gamma 0.5 unpremult by alpha, alpha outside [0, 1]",
         ("Gamma", {"value": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5), "premult": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
    case("Gamma 0.5 invert unpremult by alpha, alpha outside [0, 1]",
         ("Gamma", {"value": .5, "unpremult": "rgba.alpha",
                    "invert_unpremult": True}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5), "premult": 1,
                                  "premultInvert": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
    # an Alpha input: its alpha is left out as well, A checked or not
    case("Gamma 0.5 unpremult by alpha, A checked, Alpha input",
         ("Gamma", {"value": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5), "premult": 1,
                                  "NatronOfxParamProcessA": 1}),
         input="Aa_alpha", channels="rgba"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Add and Gamma process alpha by default in the reference host, ours
        # don't (a different default by design): the note is in cases/Add.py
        ("Gamma 0.5, alpha (all channels)", twin(712, 0.63))],
}
