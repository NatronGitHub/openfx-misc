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

# Clamp in version 2, as in Transform 2 (#571, Natron#2865): it sets the
# negative values to 0 and keeps the overshoot above 1 of a sharp filter.
# The four pins translated by 0.3125,0.59375 (the Transform Clamp cases):
# Rifman rings on both sides of the checker's edges, whose red and green also
# go below 0. With Downscale Filtering Rows, which also sets to 0 the negative
# results of its first pass, it matches the reference; with the default,
# Exact, only the negative output values are set to 0
# (DOCUMENTED, https://github.com/NatronGitHub/openfx-supportext/issues/402).
_FROM = {"from1": [0, 0], "from2": [32, 0], "from3": [32, 32],
         "from4": [0, 32]}


def pins_translated(dx, dy):
    """The "to" points: the "from" points (_FROM) translated by dx,dy."""
    return {"to%d" % i: [_FROM["from%d" % i][0] + dx,
                         _FROM["from%d" % i][1] + dy] for i in range(1, 5)}


def ofx_pins(to):
    """The OFX values of _FROM and of the "to" points to (x canonical)."""
    pins = dict(_FROM, **to)
    return {k: [cx(v[0]), v[1]] for k, v in pins.items()}


_TO = pins_translated(.3125, .59375)
for _plugin, _kwargs in (
        ("CornerPin", {}),
        # its Mask clip is mandatory in hostDemo's general context
        ("CornerPinMasked", dict(clips={"Source": "checker",
                                        "Mask": "white"}))):
    for _suffix, _downscale in ((", Rows", ROWS), (" (Exact)", {})):
        CASES.append(case(
            "%s filter Rifman, pins translated 0.3125,0.59375, clamp%s"
            % (_plugin, _suffix),
            ("CornerPin2D", dict(_FROM, filter="Rifman", clamp=True, **_TO)),
            (ofx_id(_plugin + "Plugin"), dict(
                _downscale, filter="Rifman", clamp=1, **ofx_pins(_TO))),
            input="checker", region=INNER, channels="rgba", tolerance=1e-3,
            **_kwargs))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Accepted differences (maintainer's decision on #270, 2026-12-07).
        # CornerPin with two and three pins (a similarity and an affine
        # transform), with Exact (the default): by 0.0013 and 0.0012 on the
        # ramp (Rows: 0.0022 and 0.0023). Rows, which matches the
        # reference's Transform on the rotation, skew, scale and filter cases
        # above, does not help, so the difference is probably in the matrix
        # CornerPin builds from the pins, not in the filter. Neither render
        # is wrong: both map the pins where they go, and they differ by about
        # 0.1 % of the ramp's range, with no rule found to follow.
        ("CornerPin2D 2 pin(s) enabled", twin(78, 0.0023)),
        ("CornerPin2D 3 pin(s) enabled", twin(58, 0.0023)),
        # Perspectives: by 0.0016 with Exact (the default, kept; 0.0025 with
        # Rows) for CornerPin with four pins on the ramp, 0.037 with Rows
        # (0.059 with Exact) for the CornerPin shrink on the hard-edged
        # checker, 0.0025 with Rows (0.2 with Exact) for the Card3D rotation
        # out of the image plane. There, the measured width of the
        # reference's filter across the rows differs from Rows' by a few
        # percent, by no rule found (SupportExt/doc/filtering.md, "What
        # still differs"). Both are valid filters of the same perspective
        # (ours follows the footprint of the transform), so this is an
        # accepted difference, not a defect to copy.
        ("CornerPin2D four pins", twin(88, 0.0026)),
        ("CornerPin2D shrink, checker", twin(96, 0.039)),
        # CornerPin and CornerPinMasked 2, Clamp with a sharp filter on an
        # image whose first filtering pass goes below 0, as Transform's
        # (cases/Transform.py): the reference sets to 0 the negative results
        # of its first filtering pass as well as those of the output; ours
        # sets only the negative output values to 0, except with Downscale
        # Filtering Rows, which matches the reference (the ", Rows" cases):
        # the maintainer kept SupportExt's Clamp so
        # (https://github.com/NatronGitHub/openfx-supportext/issues/402).
        # Measured on CornerPin and CornerPinMasked alike: 272 of 484 pixels,
        # by up to 0.344 (x = 8, y = 9, red: the reference 0.547, ours
        # 0.203)
        ("CornerPin filter Rifman, pins translated 0.3125,0.59375, clamp "
         "(Exact)", twin(275, 0.35)),
        ("CornerPinMasked filter Rifman, pins translated 0.3125,0.59375, "
         "clamp (Exact)", twin(275, 0.35))],
}

# The plug-ins of the cases of a loop of this module over several plug-ins
# (see __init__.py).
OTHER_PLUGINS = ("CornerPinMasked",)

# Parameter order (test_param_order.py).
PARAM_NAMES = dict(
    {"setToInputRod": "set_to_input"},
    **{"transform_row%d" % _i: "transform_matrix" for _i in (1, 2, 3)})
