"""The compatibility cases of Ramp (net.sf.openfx.Ramp)."""

from cases.common import DOCUMENTED, GEN, PARAM_OUTPUT, case, cx, ofx_id, twin

CASES = []

CASES += [
    case("Ramp defaults", ("Ramp", {}), (ofx_id("Ramp"), {}),
         **dict(GEN, tolerance=1e-4)),
]

for _nuke_type, _ofx_type in (("linear", "Linear"), ("plinear", "PLinear"),
                              ("smooth0", "Ease-in"), ("smooth1", "Ease-out"),
                              ("smooth", "Smooth")):
    CASES.append(case(
        "Ramp %s, horizontal" % _nuke_type,
        ("Ramp", {"type": _nuke_type, "p0": [100, 288], "p1": [600, 288]}),
        (ofx_id("Ramp"), {"type": _ofx_type, "point0": [cx(100), 288],
                          "point1": [cx(600), 288]}),
        **dict(GEN, tolerance=1e-4)))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Ramp: pixel centres. OFX pixel (i, j) covers [i, i+1) x [j, j+1),
        # and ours evaluates the ramp at the pixel centre (x + 0.5, y + 0.5);
        # the reference's values match the ramp at the pixel corner (x, y),
        # half a pixel earlier (#318): 0.84 for the reference and
        # 0.845 for ours at 0,184 with the defaults, by 0.001 to 0.003 along
        # the 500-pixel horizontal ramps. Only the pixels on the ramp
        # differ; both are flat outside it.
        ("Ramp defaults", twin(1091, 0.0052)),
        ("Ramp linear, horizontal", twin(4509, 0.0012)),
        ("Ramp plinear, horizontal", twin(3709, 0.0031)),
        ("Ramp smooth0, horizontal", twin(4364, 0.0015)),
        ("Ramp smooth1, horizontal", twin(4436, 0.0015)),
        ("Ramp smooth, horizontal", twin(4364, 0.0016))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = dict(PARAM_OUTPUT, point0="p0", point1="p1",
                           color1="color")
