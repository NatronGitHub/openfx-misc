"""The compatibility cases of Sampler (net.sf.openfx.Sampler).

The image passes through unchanged, on the reference as in ours: the cases here check that. The
curves, which the reference fills only on its interface, are compared by test_sampler.py with the
measurements of sampler/reference.json (see its docstring for the rule they show).
"""

from cases.common import case, ofx_id

CASES = []

SAMPLER = ofx_id("Sampler")

CASES += [
    case("Sampler defaults", ("Sampler", {}), (SAMPLER, {}), input="ramp", channels="rgba",
         tolerance=1e-6),
    case("Sampler row 10, normalize x off", ("Sampler", {"sampler": [3., 10.], "normalize_x": False}),
         (SAMPLER, {"sampler": [3., 10.], "normalizeX": 0}), input="ramp", channels="rgba",
         tolerance=1e-6),
]

# Parameter order (test_param_order.py).
# (the Samples curves, the reference's lut, are a parametric param, which this test's hostDemo
# doesn't describe without --parametric)
PARAM_NAMES = {"normalizeX": "normalize_x", "sampleCurrent": "sample_current"}
