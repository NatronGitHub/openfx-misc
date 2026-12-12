"""The compatibility cases of TimeDissolve (net.sf.openfx.TimeDissolvePlugin)."""

from cases.common import case, ofx_id, retime_post

CASES = []

CASES += [
    case("TimeDissolve in 1, out 10",
         ("TimeDissolve", {"in": 1, "out": 10}),
         (ofx_id("TimeDissolvePlugin"), {}),
         nuke_inputs=["black", "white"],
         clips={"Source": "black", "A": "white"},
         frames=[0, 1, 2, 5, 9, 10, 11], channels="rgba", tolerance=1e-4),
    case("TimeDissolve in 5, out 5",
         ("TimeDissolve", {"in": 5, "out": 5}),
         (ofx_id("TimeDissolvePlugin"), {"dissolveIn": 5, "dissolveOut": 5}),
         nuke_inputs=["black", "white"],
         clips={"Source": "black", "A": "white"},
         frames=[4, 5, 6], channels="rgba", tolerance=1e-4),
    case("TimeDissolve in 1, out 10, at fractional times",
         ("TimeDissolve", {"in": 1, "out": 10}),
         (ofx_id("TimeDissolvePlugin"), {}),
         nuke_inputs=["black", "white"],
         clips={"Source": "black", "A": "white"},
         nuke_post=retime_post(0.5),
         frames=[1, 3, 13, 21], ofx_times=[0.5, 1.5, 6.5, 10.5],
         channels="rgba", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "dissolveIn": "in", "dissolveOut": "out"}
