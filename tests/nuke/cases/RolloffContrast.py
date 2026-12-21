"""The compatibility cases of RolloffContrast (net.sf.openfx.RolloffContrast).

The curve, found by black-box renders of fine ramps (steps of 1.6e-5 on [0,
1], Contrast 0, 0.25, 0.5, 0.75, 0.9, 1, 1.25, 1.5, 2, 3 and 5, Center 0.3,
0.5 and 0.7, Soft Clip from 0 to 1 in steps of 0.05, and Override Values
with several shoulder values): the line L(x) = c (x - m) + m (Contrast c,
Center m), clamped to [0, 1], whose ends become cubic Bezier shoulders with
Soft Clip s > 0. For c >= 1, the low shoulder joins the black point (b xz,
0) to the line at xj = xz + s (m - xz), where xz = m - m / c is the line's
black crossing, through the control points (b xz + m1 (xz - b xz), 0) and P3
- m2 (P3 - (xz, 0)) (P3 = (xj, L(xj))). For c < 1, it is the same
construction with x and y swapped: from (0, b L(0)) to the line at xj = s m.
The high shoulder is the low one rotated by a half turn around (1/2, 1/2).
Override Values sets m1 (Slope Mag 1 Low), m2 (Slope Mag 2 Low) and b (Black
Point), and Slope Mag 2 Upper (at white), Slope Mag 1 Upper (at the line)
and White Point; otherwise they are computed from Soft Clip: the slope
magnitude at black (white) is 0.8 - 0.6 s, the one at the line 1, and the
black and white points 2^(-10 s) (fitted to 1e-3 on each probe; 2^(-10 s) is
exact at s = 0.1, 0.2, 0.3 and 0.4 to within the probes' noise).

Beyond the sliders: a negative Contrast renders the line, not clamped (1 - x
at Contrast -1, and -0.8 at 1 with Contrast -2 and Center 0.4, exactly,
measured); negative black and white points start the shoulders beyond the
crossing, as the same construction gives (within 5.3e-4, measured). Slope
magnitudes outside [0, 1] put the control points of a shoulder out of order:
the reference's renders follow the Bezier curve of these points as they are,
its y not clamped (only the line is clamped), and so does RolloffContrast;
they differ only on the few pixels where x(t) turns back (the two sides then
pick different points of the fold) or is nearly vertical. The reference's
curves break (jumps, non-monotone bumps) at Soft Clip outside [0, 1], points
above 1 and the shoulders of a negative Contrast: RolloffContrast keeps Soft
Clip within [0, 1], renders a negative Contrast as the line and a point
above 1 as the Bezier curve, which stays continuous. These are documented
render differences of the range test (DOCUMENTED_RENDERS); the rule that the
reference's renders follow there is the compatibility mode's (below).

The reference's renders are linear between 128 points per octave of the
input (to 1e-7, measured), and at those points they equal the exact curve at
an x up to 1e-4 lower (a smooth error, and isolated points up to 2.5e-4 off
the exact curve, no rule found): they are within ROLLOFF_TOLERANCE of the
exact curve, which RolloffContrast evaluates (a table of 16384 cells on [0,
1], whose cells that bend more than 2.5e-7 off the chord, and the first and
last ones, are evaluated exactly). The reference's renders also cut the
corner of a kink between those points: the clamped line of Contrast 1.5 is
1.1e-3 off at its kink near 5/6 (up to c h / 4, with h = 1/256 the spacing
of the points); the cases' kinks fall on those points (Contrast 2) or are
shouldered. Where the curve has a vertical tangent (Contrast below 1, at 0
and 1), the reference's renders, linear between those points, are far from
the curve near the ends; the cases with Contrast below 1 leave out the
values within 0.02 of 0 and 1. Range sets the extent of those points: a
larger Range spreads them (Range 16 differs from Range 1 by up to 7e-2 near
the vertical tangents of Contrast 0.5, Soft Clip 0.25, and by 3.7e-2 just
above 1, measured); with a Range between 0 and 1, the renders follow the
curve itself (up to 6.5e-3 off Range 1 near the vertical tangent of Contrast
0.5, Soft Clip 1, measured), and a Range of 0 or less renders as 1. The
default build ignores it (see the compatibility mode below).

Known differences (KNOWN): the reference drops the computed black and white
points to 0 when 2^(-10 s) is below 0.05 (Soft Clip above 0.432), a jump in
the curve as Soft Clip changes; ours keeps 2^(-10 s). The cut applies only
to the computed points: an overridden Black Point of 0.03 is used as it is
(measured, to 1.6e-4). With Contrast below 1, the reference sends the values
below 0 to 0 and above 1 to 1, a jump at 0 and 1 where the curve is not 0 or
1 there; ours gives them the curve's value at 0 and 1.

The compatibility mode, for a RolloffContrast built with
-DROLLOFFCONTRAST_NK_COMPAT (see the comment in RolloffContrast.cpp): run
the suite with ROLLOFFCONTRAST_NK_COMPAT=1 in the environment. That build
reproduces the known differences above, so they are expected to pass
(_COMPAT_FIXED). It also renders as the reference's renders are measured:
linear between 128 points per octave on [Range / 1024, Range] and on a
straight segment from 0 to Range / 1024, 1 above 1 and above Range (a Range
of 0 or less acts as 1, and one between 0 and 1 is the curve itself), and
with their rules beyond the sliders (test_param_ranges.py). Not
reproduced: the reference's renders equal the exact curve at an x up to
1e-4 lower, by an amount that varies along the curve (no rule found), which
shows near the vertical tangents of a Contrast below 1 or negative and on
steep shoulders.
"""

import os

from cases.common import (DOCUMENTED, HEIGHT, IMAGES, MASKED, WIDTH, case,
                          ofx_id, twin, value_twin)

CASES = []

ROLLOFF = ofx_id("RolloffContrast")

# The compatibility mode (see the module's docstring).
COMPAT = os.environ.get("ROLLOFFCONTRAST_NK_COMPAT") == "1"

# the reference's renders (see above): linear between points 1/256 apart
# (in [0.5, 1]), they are off the curve by up to h^2 |f''| / 8, 5e-4 for the
# strongest shoulders of these cases (measured), and their offset in x adds
# up to 2.5e-4
ROLLOFF_TOLERANCE = 1e-3

_N = WIDTH * HEIGHT


def _fine(x, y):
    r = (x + WIDTH * y + .5) / _N
    g = (y + HEIGHT * x + .5) / _N
    return r, g, 1. - r, 1.


def _fine_inner(x, y):
    r, g, b, a = _fine(x, y)
    return tuple(.02 + .96 * v for v in (r, g, b)) + (a,)


# R from 0 to 1 by rows, G by columns, B = 1 - R (1024 values each); opaque
IMAGES["rc_fine"] = {
    "nuke": ("(x + %d * y + 0.5) / %d" % (WIDTH, _N),
             "(y + %d * x + 0.5) / %d" % (HEIGHT, _N),
             "1 - (x + %d * y + 0.5) / %d" % (WIDTH, _N), "1"),
    "py": _fine,
}

# the same in [0.02, 0.98] (Contrast below 1, see above)
IMAGES["rc_inner"] = {
    "nuke": tuple("0.02 + 0.96 * (%s)" % e for e in IMAGES["rc_fine"]["nuke"][:3])
    + ("1",),
    "py": _fine_inner,
}


def _rc(name, knobs, params, **kwargs):
    """A RolloffContrast case on rc_fine, at ROLLOFF_TOLERANCE."""
    return case("RolloffContrast " + name, ("RolloffContrast", knobs),
                (ROLLOFF, params),
                **dict({"input": "rc_fine", "tolerance": ROLLOFF_TOLERANCE},
                       **kwargs))


_OVERRIDE_KNOBS = {"value_override": True, "slope_mag_low1": .4,
                   "slope_mag_low2": .7, "black_low": .2,
                   "slope_mag_high1": .6, "slope_mag_high2": .3,
                   "white_high": .5}
_OVERRIDE_PARAMS = {"valueOverride": 1, "slopeMagLow1": .4,
                    "slopeMagLow2": .7, "blackLow": .2, "slopeMagHigh1": .6,
                    "slopeMagHigh2": .3, "whiteHigh": .5}

CASES += [
    # the defaults: the identity on [0, 1], clamped outside (alpha included)
    _rc("defaults", {}, {}, input="ramp", channels="rgba", tolerance=1e-5),
    _rc("contrast 2", {"contrast": 2.}, {"contrast": 2.}, input="ramp"),
    _rc("contrast 2, soft clip 0.4", {"contrast": 2., "soft_clip": .4},
        {"contrast": 2., "softClip": .4}),
    _rc("contrast 3, soft clip 0.2", {"contrast": 3., "soft_clip": .2},
        {"contrast": 3., "softClip": .2}),
    _rc("contrast 1.5, center 0.3, soft clip 0.8",
        {"contrast": 1.5, "center": .3, "soft_clip": .8},
        {"contrast": 1.5, "center": .3, "softClip": .8}),
    _rc("contrast 2, center 0.7, soft clip 1",
        {"contrast": 2., "center": .7, "soft_clip": 1.},
        {"contrast": 2., "center": .7, "softClip": 1.}),
    _rc("contrast 5, soft clip 0.05", {"contrast": 5., "soft_clip": .05},
        {"contrast": 5., "softClip": .05}),
    _rc("contrast 0.5, soft clip 0.25", {"contrast": .5, "soft_clip": .25},
        {"contrast": .5, "softClip": .25}, input="rc_inner"),
    _rc("contrast 0.5, center 0.3, soft clip 0.4",
        {"contrast": .5, "center": .3, "soft_clip": .4},
        {"contrast": .5, "center": .3, "softClip": .4}, input="rc_inner"),
    _rc("contrast 0, soft clip 0.4", {"contrast": 0., "soft_clip": .4},
        {"contrast": 0., "softClip": .4}, input="rc_inner"),
    _rc("contrast 3, soft clip 0.3, override values",
        dict(_OVERRIDE_KNOBS, contrast=3., soft_clip=.3),
        dict(_OVERRIDE_PARAMS, contrast=3., softClip=.3)),
    _rc("override values with defaults",
        {"contrast": 3., "soft_clip": .3, "value_override": True},
        {"contrast": 3., "softClip": .3, "valueOverride": 1}),
    _rc("contrast 2, soft clip 0.3, alpha unchecked",
        {"contrast": 2., "soft_clip": .3, "channels": "rgb"},
        {"contrast": 2., "softClip": .3, "NatronOfxParamProcessA": 0},
        input="Aa", channels="rgba"),
    _rc("contrast 2, soft clip 0.3, unpremult by alpha",
        {"contrast": 2., "soft_clip": .3, "channels": "rgb",
         "unpremult": "rgba.alpha"},
        {"contrast": 2., "softClip": .3, "NatronOfxParamProcessA": 0,
         "premult": 1}, input="premult", channels="rgba"),
    # With (Un)premult, alpha is left out though A is checked (the
    # default), and the colour is multiplied back by the input alpha
    # (https://github.com/NatronGitHub/openfx-supportext/issues/414)
    _rc("contrast 2, soft clip 0.3, unpremult by alpha, A checked",
        {"contrast": 2., "soft_clip": .3, "unpremult": "rgba.alpha"},
        {"contrast": 2., "softClip": .3, "premult": 1}, input="premult",
        channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more (the flat feet of
    # Contrast 2 make both sides agree outside [0, 1])
    _rc("contrast 2, soft clip 0.3, unpremult by alpha, alpha outside "
        "[0, 1]",
        {"contrast": 2., "soft_clip": .3, "unpremult": "rgba.alpha"},
        {"contrast": 2., "softClip": .3, "premult": 1}, input="Aa",
        channels="rgba"),
    _rc("contrast 2, soft clip 0.3, invert unpremult by alpha, alpha "
        "outside [0, 1]",
        {"contrast": 2., "soft_clip": .3, "unpremult": "rgba.alpha",
         "invert_unpremult": True},
        {"contrast": 2., "softClip": .3, "premult": 1, "premultInvert": 1},
        input="Aa", channels="rgba"),
    _rc("contrast 2, soft clip 0.3, masked, mix 0.5",
        dict(MASKED, contrast=2., soft_clip=.3, mix=.5),
        {"contrast": 2., "softClip": .3, "mix": .5},
        nuke_inputs=["rc_fine", "mask"], clips={"Source": "rc_fine",
                                                 "Mask": "mask"}),
    # beyond the sliders: a negative Contrast inverts around Center, and
    # negative black and white points start the shoulders beyond the
    # crossings
    # (on [0, 1]: below 0 and above 1, the reference's clip to 0 and 1 is
    # the jump of "contrast 0.5, soft clip 0.25, outside 0-1", here of 1)
    _rc("contrast -1", {"contrast": -1.}, {"contrast": -1.}),
    _rc("contrast -2, center 0.4", {"contrast": -2., "center": .4},
        {"contrast": -2., "center": .4}),
    _rc("contrast 3, soft clip 0.3, override, black point -0.5",
        dict(_OVERRIDE_KNOBS, contrast=3., soft_clip=.3, black_low=-.5),
        dict(_OVERRIDE_PARAMS, contrast=3., softClip=.3, blackLow=-.5)),
    _rc("contrast 3, soft clip 0.3, override, white point -0.5",
        dict(_OVERRIDE_KNOBS, contrast=3., soft_clip=.3, white_high=-.5),
        dict(_OVERRIDE_PARAMS, contrast=3., softClip=.3, whiteHigh=-.5)),
    # the known differences (see KNOWN)
    _rc("contrast 2, soft clip 0.45", {"contrast": 2., "soft_clip": .45},
        {"contrast": 2., "softClip": .45}),
    _rc("contrast 0.5, soft clip 0.25, outside 0-1",
        {"contrast": .5, "soft_clip": .25}, {"contrast": .5, "softClip": .25},
        input="ramp"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # The reference sets the black and white points to 0 where 2^(-10 s)
        # is below 0.05 (measured: Soft Clip 0.43 gives 0.0508, 0.44 gives
        # 0), so the curve jumps as Soft Clip crosses 0.432; ours keeps the
        # black point 2^(-10 s) = 0.044 at 0.45, which moves the start of
        # the shoulder from 0 to 0.011: the values below 0.1 differ, by at
        # most 1.6e-3 (measured), so the twin has a bound of 2e-3.
        ("RolloffContrast contrast 2, soft clip 0.45", value_twin(2e-3)),
        # The reference sends the values below 0 to 0 and above 1 to 1,
        # whatever the curve: with Contrast 0.5 and Soft Clip 0.25, the
        # curve is 0.044 at 0 and 0.956 at 1, so the reference jumps there;
        # ours gives the values outside [0, 1] the curve's value at 0 and 1.
        # One could read the reference's clip as the continuation of the
        # shoulder's vertical tangent at (0, y0), the x/y-swapped image of
        # the flat foot of Contrast 1 or more; as a function of x, it is
        # still a jump of y0 between -epsilon and 0, as Toe's was.
        # The twin compares the pixels whose three channels are in [0.02,
        # 0.98] (the ramp's R for 8 <= x < 16, G for 7 <= y < 19, B for
        # 8 <= x < 24).
        ("RolloffContrast contrast 0.5, soft clip 0.25, outside 0-1",
         {"region": (8, 7, 16, 19)}),
        # A narrow shoulder: with Contrast 5 and Soft Clip 0.05, each
        # shoulder is 0.005 wide, less than two of the reference's lookup
        # table cells (1/256 above 0.5), so its linear interpolation cuts
        # the corner between the shoulder and the line, by up to 2.1e-3
        # (measured, on at most 17 pixels next to the junction); ours
        # evaluates the curve there. The twin bounds those pixels.
        ("RolloffContrast contrast 5, soft clip 0.05", twin(17, 2.5e-3)),
    ],
}

# The compatibility mode (see the module's docstring): the known differences
# are the ones that build reproduces, so they pass there.
_COMPAT_FIXED = [_name for _name, _twin in KNOWN[DOCUMENTED]]
if COMPAT:
    KNOWN = {_issue: [(_n, _t) for _n, _t in _entries
                      if _n not in _COMPAT_FIXED]
             for _issue, _entries in KNOWN.items()}
    KNOWN = {_issue: _entries for _issue, _entries in KNOWN.items()
             if _entries}
