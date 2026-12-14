"""The compatibility cases of Difference (net.sf.openfx.DifferencePlugin)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("Difference defaults", ("Difference", {}),
         (ofx_id("DifferencePlugin"), {}),
         nuke_inputs=["B", "A"], clips={"A": "A", "B": "B"},
         channels="a", tolerance=1e-4),
    case("Difference, RGB passes through", ("Difference", {}),
         (ofx_id("DifferencePlugin"), {}),
         nuke_inputs=["B", "A"], clips={"A": "A", "B": "B"},
         channels="rgb"),
    case("Difference gain 2 offset 0.01", ("Difference", {"gain": 2.,
                                                          "offset": .01}),
         (ofx_id("DifferencePlugin"), {"gain": 2., "offset": .01}),
         nuke_inputs=["B", "A"], clips={"A": "A", "B": "B"},
         channels="a", tolerance=1e-4),
    # a negative Offset: a negative Gain gives another matte than a Gain of
    # 0 (the probe case of Gain, test_param_ranges)
    case("Difference offset -0.5", ("Difference", {"offset": -.5}),
         (ofx_id("DifferencePlugin"), {"offset": -.5}),
         nuke_inputs=["B", "A"], clips={"A": "A", "B": "B"},
         channels="a", tolerance=1e-4),
]
