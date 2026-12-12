"""The compatibility cases of CornerPin (net.sf.openfx.CornerPinPlugin)."""

from cases.common import DOCUMENTED, INNER, ROWS, case, cx, ofx_id, twin

CASES = []

CASES += [
    # a perspective that shrinks the image
    case("CornerPin2D shrink, checker",
         ("CornerPin2D", {"from1": [0, 0], "from2": [32, 0],
                          "from3": [32, 32], "from4": [0, 32],
                          "to1": [8, 9], "to2": [22, 8], "to3": [24, 23],
                          "to4": [9, 21]}),
         (ofx_id("CornerPinPlugin"), dict(
             ROWS, from1=[0, 0], from2=[cx(32), 0], from3=[cx(32), 32],
             from4=[0, 32], to1=[cx(8), 9], to2=[cx(22), 8],
             to3=[cx(24), 23], to4=[cx(9), 21])),
         input="checker", region=(10, 10, 21, 20), channels="rgba",
         tolerance=1e-3),
]

CASES += [
    case("CornerPin2D four pins",
         ("CornerPin2D", {"from1": [0, 0], "from2": [32, 0],
                          "from3": [32, 32], "from4": [0, 32],
                          "to1": [2, 1], "to2": [30, 3], "to3": [29, 31],
                          "to4": [1, 30]}),
         (ofx_id("CornerPinPlugin"), {
             "from1": [0, 0], "from2": [cx(32), 0], "from3": [cx(32), 32],
             "from4": [0, 32], "to1": [cx(2), 1], "to2": [cx(30), 3],
             "to3": [cx(29), 31], "to4": [cx(1), 30]}),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
]

# Two pins, geometry only: a rotation by 90 degrees of the pixel grid, with
# Impulse (pixel centres map to pixel centres): the similarity is computed
# on the pixel grid, as the reference.
_TWO_PINS_90 = {"enable3": False, "enable4": False,
                "from1": [0, 0], "from2": [32, 0],
                "to1": [32, 0], "to2": [32, 32]}

_TWO_PINS_90_OFX = {"enable3": 0, "enable4": 0, "filter": "Impulse",
                    "from1": [0, 0], "from2": [cx(32), 0],
                    "to1": [cx(32), 0], "to2": [cx(32), 32]}

CASES += [
    case("CornerPin2D two pins rotate 90 impulse",
         ("CornerPin2D", dict(_TWO_PINS_90, filter="impulse")),
         (ofx_id("CornerPinPlugin"), _TWO_PINS_90_OFX),
         input="ramp", channels="rgba"),
]

for _pins in (1, 2, 3):
    _enables = {"enable%d" % i: i <= _pins for i in range(1, 5)}
    CASES.append(case(
        "CornerPin2D %d pin(s) enabled" % _pins,
        ("CornerPin2D", dict(_enables, **{
            "from1": [0, 0], "from2": [32, 0], "from3": [32, 32],
            "from4": [0, 32], "to1": [2, 1], "to2": [30, 3],
            "to3": [29, 31], "to4": [1, 30]})),
        (ofx_id("CornerPinPlugin"), dict(
            {k: int(v) for k, v in _enables.items()}, **{
                "from1": [0, 0], "from2": [cx(32), 0], "from3": [cx(32), 32],
                "from4": [0, 32], "to1": [cx(2), 1], "to2": [cx(30), 3],
                "to3": [cx(29), 31], "to4": [cx(1), 30]})),
        input="ramp", region=INNER, channels="rgba", tolerance=1e-3))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Accepted differences (maintainer's decision on #270, 2026-12-07).
        # CornerPin with two and three pins (a similarity and an affine
        # transform), with Exact (the default): by 0.0013 and 0.0012 on the
        # ramp (Rows: 0.0022 and 0.0023). Rows, which matches the
        # reference's Transform on the rotation, skew, scale and filter cases
        # above, does not help, so the difference is probably in the matrix
        # CornerPin builds from the pins, not in the filter.
        ("CornerPin2D 2 pin(s) enabled", twin(78, 0.0023)),
        ("CornerPin2D 3 pin(s) enabled", twin(58, 0.0023)),
        # Perspectives: by 0.0016 with Exact (the default, kept; 0.0025 with
        # Rows) for CornerPin with four pins on the ramp, 0.037 with Rows
        # (0.059 with Exact) for the CornerPin shrink on the hard-edged
        # checker, 0.0025 with Rows (0.2 with Exact) for the Card3D rotation
        # out of the image plane. There, the measured width of the
        # reference's filter across the rows differs from Rows' by a few
        # percent, by no rule found (SupportExt/doc/filtering.md, "What
        # still differs").
        ("CornerPin2D four pins", twin(88, 0.0026)),
        ("CornerPin2D shrink, checker", twin(96, 0.039))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = dict(
    {"setToInputRod": "set_to_input"},
    **{"transform_row%d" % _i: "transform_matrix" for _i in (1, 2, 3)})
