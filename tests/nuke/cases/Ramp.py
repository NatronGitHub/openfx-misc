"""The compatibility cases of Ramp (net.sf.openfx.Ramp)."""

from cases.common import (DOCUMENTED, GEN, MASKED, PARAM_OUTPUT, case, cx,
    ofx_id, twin)

CASES = []

CASES += [
    case("Ramp defaults", ("Ramp", {}), (ofx_id("Ramp"), {}),
         **dict(GEN, tolerance=1e-4)),
    # a mask outside [0, 1] (#557, see KNOWN): a step ramp, compared above
    # its first row, which the pixel-centre difference below changes
    case("Ramp over the input, mask -0.5 to 1.5",
         ("Ramp", dict(MASKED, p0=[0, 0], p1=[0, 1])),
         (ofx_id("Ramp"), {"point0": [0, 0], "point1": [0, 1]}),
         nuke_inputs=["checker", "mask_beyond"],
         clips={"Source": "checker", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-4, region=(0, 1, 32, 32)),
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
        # A mask m outside [0, 1]: where the ramp is 1 (every compared pixel
        # of this step ramp), the reference gives ramp x m + input x max(0,
        # 1 - m), unclamped (below 0 it extrapolates away from the ramp, past
        # 1 it scales the ramp by m). Ours clamps m to [0, 1] (#557: the
        # maintainer's decision, the rule of every masked plug-in).
        # At x=0, y=9, red (m = -0.5, input -0.25, ramp 1): the reference
        # -0.875, ours -0.25. 496 of the 992 compared pixels differ, by up
        # to 0.625: those where m is below 0 or past 1.
        ("Ramp over the input, mask -0.5 to 1.5", twin(501, 0.63)),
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
