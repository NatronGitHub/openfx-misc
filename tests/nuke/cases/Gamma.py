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
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Add and Gamma process alpha by default in the reference host, ours
        # don't (a different default by design): the note is in cases/Add.py
        ("Gamma 0.5, alpha (all channels)", twin(712, 0.63))],
}
