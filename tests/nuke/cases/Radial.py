"""The compatibility cases of Radial (net.sf.openfx.Radial)."""

from cases.common import (DOCUMENTED, GEN, MASKED, PARAM_AREA,
    PARAM_NOT_COLOR0, PARAM_OUTPUT, case, cx, ofx_id, twin)

CASES = []

CASES += [
    case("Radial area 100,100-600,476 softness 1",
         ("Radial", {"area": [100, 100, 600, 476]}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376]}),
         **dict(GEN, tolerance=1e-4)),
    case("Radial softness 0.3, plinear",
         ("Radial", {"area": [100, 100, 600, 476], "softness": .3,
                     "plinear": True}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376], "softness": .3,
                             "plinear": 1}),
         **dict(GEN, tolerance=1e-4)),
]

# Radial and Rectangle 3 (#288): Smooth, the default Falloff, is the curve
# of the reference (the cases above). Below: a tiny Softness, and the RoD.
CASES += [
    case("Radial softness 0.001",
         ("Radial", {"area": [100, 100, 600, 476], "softness": .001}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376], "softness": .001}),
         **dict(GEN, tolerance=1e-4)),
    # Over a connected input (#533), as the Rectangle case below.
    case("Radial area 16,0-32,24 over the input, RoD",
         ("Radial", {"area": [16, 0, 32, 24]}),
         (ofx_id("Radial"), {"bottomLeft": [cx(16), 0],
                             "size": [cx(16), 24]}),
         input="checker", compare="rod", channels="rgba", tolerance=1e-6),
]

CASES += [
    case("Radial softness 0",
         ("Radial", {"area": [100, 100, 600, 476], "softness": 0}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376], "softness": 0}),
         **dict(GEN, tolerance=1e-4)),
]

CASES += [
    # a mask outside [0, 1] (#557)
    # (the ellipse's core where the mask is past 1)
    case("Radial area 16,4-32,28 over the input, mask -0.5 to 1.5",
         ("Radial", dict(MASKED, area=[16, 4, 32, 28])),
         (ofx_id("Radial"), {"bottomLeft": [cx(16), 4],
                             "size": [cx(16), 24]}),
         nuke_inputs=["checker", "mask_beyond"],
         clips={"Source": "checker", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-4),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # A mask m outside [0, 1]: inside the ellipse, the reference gives
        # shape x m + input x max(0, 1 - m), unclamped (below 0 it
        # extrapolates away from the shape, past 1 it scales the shape by m);
        # outside it, the input. Ours clamps m to [0, 1] (#557: the
        # maintainer's decision, the rule of every masked plug-in).
        # Here only past 1 (the ellipse is 0 where m is below 0): at x=27,
        # y=16, red, the reference 0.666, ours 0.488. 152 of the 1024
        # pixels differ, by up to 0.179.
        ("Radial area 16,4-32,28 over the input, mask -0.5 to 1.5",
         twin(154, 0.18)),
        # Radial, softness 0 or 0.001: the ellipse's edge. Ours anti-aliases
        # it, as its Softness hint says ("Draws an anti-aliased disc or
        # ellipse if zero"; #318), and the reference's edge pixels take
        # other values (0.13 for the reference, 0.72 for ours at 584,352):
        # a difference by design, so that a hard edge doesn't alias. On the
        # 31 compared pixels of the edge, the two differ by up to 0.58.
        # Inside and outside the ellipse both match.
        ("Radial softness 0", twin(33, 0.59)),
        ("Radial softness 0.001", twin(33, 0.59))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = dict(PARAM_OUTPUT, color1="color", **PARAM_AREA,
                   **PARAM_NOT_COLOR0)
