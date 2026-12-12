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
]
