"""The compatibility cases of Rectangle (net.sf.openfx.Rectangle)."""

from cases.common import (DOCUMENTED, GEN, MASKED, PARAM_AREA,
    PARAM_NOT_COLOR0, PARAM_OUTPUT, case, cx, ofx_id, twin)

CASES = []

CASES += [
    case("Rectangle area 100,100-600,476",
         ("Rectangle", {"area": [100, 100, 600, 476]}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(100), 100],
                                "size": [cx(500), 376]}),
         **dict(GEN, tolerance=1e-4)),
    # Softness is canonical: 40 is 37.5 pixels in x.
    case("Rectangle softness 40",
         ("Rectangle", {"area": [100, 100, 600, 476], "softness": 40}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(100), 100],
                                "size": [cx(500), 376], "softness": 40}),
         **dict(GEN, tolerance=1e-4)),
]

# Radial and Rectangle 3 (#288): Smooth, the default Falloff, is the curve
# of the reference (the cases above). Below: a tiny Softness, and the RoD.
CASES += [
    # Over a connected input (#533): the RoD is the input's, with no border where the area reaches its edges (right
    # and bottom; the input is the format, and the reference crops to the format by default).
    case("Rectangle area 16,0-32,24 over the input, RoD",
         ("Rectangle", {"area": [16, 0, 32, 24]}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(16), 0],
                                "size": [cx(16), 24]}),
         input="checker", compare="rod", channels="rgba", tolerance=1e-6),
    # a mask outside [0, 1] (#557, see KNOWN)
    case("Rectangle area 4,4-28,28 over the input, mask -0.5 to 1.5",
         ("Rectangle", dict(MASKED, area=[4, 4, 28, 28])),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(4), 4],
                                "size": [cx(24), 24]}),
         nuke_inputs=["checker", "mask_beyond"],
         clips={"Source": "checker", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-5),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # A mask m outside [0, 1]: inside the rectangle, the reference gives
        # color x m + input x max(0, 1 - m), unclamped (below 0 it
        # extrapolates away from the color, past 1 it scales the color by m);
        # outside it, the input. Ours clamps m to [0, 1] (#557: the
        # maintainer's decision, the rule of every masked plug-in).
        # At x=4, y=9, green (m = -0.242, input -0.25): the reference
        # -0.552, ours -0.25. 192 of the 1024 pixels differ, by up to
        # 0.302: those inside the rectangle where m is below 0 or past 1.
        ("Rectangle area 4,4-28,28 over the input, mask -0.5 to 1.5",
         twin(194, 0.31))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = dict(PARAM_OUTPUT, color1="color", **PARAM_AREA,
                   **PARAM_NOT_COLOR0)
