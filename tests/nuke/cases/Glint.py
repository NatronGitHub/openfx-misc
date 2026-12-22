"""The compatibility cases of Glint (net.sf.openfx.Glint, #613).

The compatibility mode, for a Glint built with -DGLINT_NK_COMPAT (Glint.cpp):
run the suite with GLINT_NK_COMPAT=1 in the environment. That build's lengths
are in pixels along x, as the reference's, so the cases give it the
reference's lengths, and "Glint defaults" passes (_COMPAT_FIXED, at the end).
"""

import os

from cases.common import (DOCUMENTED, IMAGES, MASKED, U, V, case, cx, ofx_id,
                          twin)

CASES = []

GLINT = ofx_id("Glint")
COMPAT = os.environ.get("GLINT_NK_COMPAT") == "1"

# The glint sources: three bright dots on a dim background (below the
# Tolerance of 0.5 in every measure), each of whose R alone is above
# 0.5 / 0.2126, so that the reference's per-channel measure (see KNOWN) and
# the luminance agree on every pixel. The dots are bright in alpha too,
# except the second one.
_DOTS = ((16, 16, (3., 2.5, 4., 3.)), (8, 24, (2.5, 3., 2.6, .2)),
         (24, 6, (4., 4., 4., 1.)))
_BG = (lambda x, y: .1 + .2 * (x + .5) / 32., lambda x, y: .2 * (y + .5) / 32.,
       lambda x, y: .3, lambda x, y: .2)
_BG_NUKE = ("0.1 + 0.2 * " + U, "0.2 * " + V, "0.3", "0.2")


def _dots_image(dots, bg, bg_nuke):
    def pixel(x, y):
        for dx, dy, v in dots:
            if (x, y) == (dx, dy):
                return v
        return tuple(f(x, y) for f in bg)
    nuke = []
    for c in range(4):
        expr = bg_nuke[c]
        for dx, dy, v in reversed(dots):
            expr = "(x == %d && y == %d) ? %r : (%s)" % (dx, dy, v[c], expr)
        nuke.append(expr)
    return {"nuke": tuple(nuke), "py": pixel}


IMAGES["glint_dots"] = _dots_image(_DOTS, _BG, _BG_NUKE)
# green dots of 3 and 1 on a green ramp from 0 to 0.5 (bottom to top), red and
# blue 0, alpha the green: the reference's measures (see KNOWN) and the
# luminance then agree at any Tolerance
IMAGES["glint_green"] = _dots_image(
    ((16, 16, (0., 3., 0., 3.)), (8, 24, (0., 1., 0., 1.))),
    (lambda x, y: 0., lambda x, y: .5 * (y + .5) / 32., lambda x, y: 0.,
     lambda x, y: .5 * (y + .5) / 32.),
    ("0", "0.5 * " + V, "0", "0.5 * " + V))
# white dots of 1.5 and 0.6 (their R alone is below 0.5 / 0.2126), on black
IMAGES["glint_white"] = _dots_image(
    ((16, 16, (1.5, 1.5, 1.5, 1.)), (8, 24, (.6, .6, .6, 1.))),
    (lambda x, y: 0.,) * 4, ("0",) * 4)


def _glint(name, knobs, params, image="glint_dots", **kwargs):
    """A Glint case: the reference knobs, and the OFX params (the lengths in
    canonical coordinates: the reference's are in pixels along x, at any
    pixel aspect ratio, and its rays keep their angles in canonical
    coordinates)."""
    kwargs.setdefault("channels", "rgba")
    kwargs.setdefault("tolerance", 1e-5)
    clips = {"Source": image}
    if kwargs.pop("masked", 0):
        kwargs["nuke_inputs"] = [image, "mask"]
        clips["Mask"] = "mask"
        knobs = dict(MASKED, **knobs)
    else:
        kwargs["input"] = image
    CASES.append(case("Glint " + name, ("Glint", knobs), (GLINT, params),
                      clips=clips, **kwargs))


def _len(length):
    """The OFX length of a reference length (the same in the compatibility
    mode, whose lengths are in pixels along x)."""
    return length if COMPAT else cx(length)


# Most cases use a length of 7.5 pixels along x, 8 in canonical coordinates:
# the passes then move the rays by multiples of 1/64 pixel along both axes,
# where the reference's filter, read from a table of 1/64 pixel (see
# GodRays.py), is exact. Along other angles and lengths, the reference's
# table rounds the positions of the taps (the tolerances of those cases are
# set just above the measured differences).


# the reference node at its defaults (2 rays, up and down, of 50 pixels
# along x: 50 canonical in ours, see KNOWN), and the same length in both
# (in the compatibility mode, the same lengths: the tolerance of "length 50")
_glint("defaults", {}, {}, **({"tolerance": 2.5e-2} if COMPAT else {}))
_glint("length 50", {"length": 50}, {"length": _len(50)},
       tolerance=2.5e-2)  # measured 0.022 (the filter table, see above)

# the rays: up (rotation 0), then clockwise; the length; every other ray's
# length; along x, the angles in canonical coordinates move the rays off the
# pixel grid, where the reference's filter differs (see the tolerances)
for _n in (1, 2, 4):
    _glint("repeat %d, length 7.5" % _n, {"repeat": _n, "length": 7.5},
           {"repeat": _n, "length": _len(7.5)})
_glint("repeat 0", {"repeat": 0}, {"repeat": 0})
_glint("repeat 0, effect only", {"repeat": 0, "effect_only": 1},
       {"repeat": 0, "effectOnly": 1})
_glint("repeat 3, length 7.5", {"repeat": 3, "length": 7.5},
       {"repeat": 3, "length": _len(7.5)}, tolerance=1.5e-3)  # measured 1.2e-3
_glint("repeat 4, length 7.5, odd ray length 0.5",
       {"repeat": 4, "length": 7.5, "oddlen": .5},
       {"repeat": 4, "length": _len(7.5), "oddLength": .5}, image="glint_green")
_glint("repeat 4, length 7.5, aspect ratio 2",
       {"repeat": 4, "length": 7.5, "aspect": 2},
       {"repeat": 4, "length": _len(7.5), "aspect": 2})
_glint("repeat 1, length 7.5, rotation 90",
       {"repeat": 1, "length": 7.5, "rotation": 90},
       {"repeat": 1, "length": _len(7.5), "rotation": 90})
_glint("repeat 1, length 7.5, rotation 30",
       {"repeat": 1, "length": 7.5, "rotation": 30},
       {"repeat": 1, "length": _len(7.5), "rotation": 30},
       tolerance=1.3e-2)  # measured 1.17e-2
_glint("repeat 2, length -7.5", {"repeat": 2, "length": -7.5},
       {"repeat": 2, "length": _len(-7.5)})

# the colors along the rays and the number of passes
_glint("from 2 1 0.5 1, to 0.2 0.5 1 0",
       {"length": 7.5, "from_color": [2, 1, .5, 1], "to_color": [.2, .5, 1, 0]},
       {"length": _len(7.5), "fromColor": [2, 1, .5, 1],
        "toColor": [.2, .5, 1, 0]})
# colors above 1 follow the same geometric law: the moved copies of a To Color
# above From Color are brighter than the sources, and win the Max (on the
# 1/64-pixel grid, see above: with the odd rays at 0.5, their fifth pass moves
# them by 7.5/64 pixel, off the grid of positions where the reference's
# renders match ours, and the brighter copies show it, up to 0.0127 at a To
# Color of 2 and 0.122 at 22: test_param_ranges.py, DOCUMENTED_RENDERS)
for _to in (3, 22):
    _glint("length 7.5, to color %g" % _to,
           {"length": 7.5, "to_color": [_to] * 4},
           {"length": _len(7.5), "toColor": [_to] * 4})
_glint("length 7.5, from color 3", {"length": 7.5, "from_color": [3] * 4},
       {"length": _len(7.5), "fromColor": [3] * 4})
_glint("repeat 4, length 7.5, odd ray length 0.5, steps 4, to color 22",
       {"repeat": 4, "length": 7.5, "oddlen": .5, "steps": 4,
        "to_color": [22] * 4},
       {"repeat": 4, "length": _len(7.5), "oddLength": .5, "steps": 4,
        "toColor": [22] * 4}, image="glint_green")
for _steps in (0, 1, 3, 8):
    _glint("length 7.5, steps %d" % _steps, {"length": 7.5, "steps": _steps},
           {"length": _len(7.5), "steps": _steps})

# how the rays combine with each other and with the input
_glint("repeat 4, length 7.5, max off", {"repeat": 4, "length": 7.5,
                                       "max": 0},
       {"repeat": 4, "length": _len(7.5), "max": 0})
_glint("length 7.5, effect only", {"length": 7.5, "effect_only": 1},
       {"length": _len(7.5), "effectOnly": 1})
_glint("length 7.5, max off, effect only",
       {"length": 7.5, "max": 0, "effect_only": 1},
       {"length": _len(7.5), "max": 0, "effectOnly": 1})

# the glint sources: Tolerance, Gamma, the W channel
for _tolerance in (.1, .25):
    _glint("length 7.5, tolerance %g" % _tolerance,
           {"length": 7.5, "tolerance": _tolerance},
           {"length": _len(7.5), "tolerance": _tolerance}, image="glint_green")
_glint("length 7.5, gamma 2", {"length": 7.5, "gamma": 2},
       {"length": _len(7.5), "gamma": 2})
_glint("length 7.5, gamma 0", {"length": 7.5, "gamma": 0},
       {"length": _len(7.5), "gamma": 0})
_glint("length 7.5, w alpha, effect only",
       {"length": 7.5, "w_channel": "rgba.alpha", "effect_only": 1},
       {"length": _len(7.5), "wChannel": 4, "effectOnly": 1})
_glint("length 7.5, w red, effect only",
       {"length": 7.5, "w_channel": "rgba.red", "effect_only": 1},
       {"length": _len(7.5), "wChannel": 1, "effectOnly": 1})

# the channels, the mask and the mix
_glint("length 7.5, channels rgb", {"length": 7.5, "channels": "rgb"},
       {"length": _len(7.5), "NatronOfxParamProcessA": 0})
_glint("length 7.5, mix 0.5", {"length": 7.5, "mix": .5},
       {"length": _len(7.5), "mix": .5})
_glint("length 7.5, masked", {"length": 7.5}, {"length": _len(7.5)}, masked=1)
_glint("length 7.5, masked, fringe", {"length": 7.5, "fringe": 1},
       {"length": _len(7.5), "maskFringe": 1}, masked=1)
# (Fringe with Invert Mask is the complement of Fringe, as in every plug-in:
# see the Copy cases, DOCUMENTED)
_glint("length 7.5, masked, invert, fringe",
       {"length": 7.5, "invert_mask": 1, "fringe": 1},
       {"length": _len(7.5), "maskInvert": 1, "maskFringe": 1},
       masked=1)

# Max on a negative input: the rays are 0 away from the sources, so the
# negative values become 0 (with No. of Rays 0, the output is the input)
IMAGES["glint_negative"] = _dots_image(
    ((16, 16, (3., 3., 3., 1.)),), (lambda x, y: -.5, lambda x, y: -.25,
                                    lambda x, y: -1., lambda x, y: -.5),
    ("-0.5", "-0.25", "-1", "-0.5"))
_glint("length 7.5, negative input", {"length": 7.5}, {"length": _len(7.5)},
       image="glint_negative")
_glint("repeat 0, negative input", {"repeat": 0}, {"repeat": 0},
       image="glint_negative")

# The glint sources of R, G and B are the pixels whose Rec. 709 luminance is
# above Tolerance: a white highlight glints white (the reference's measure
# depends on the pixel aspect ratio: DOCUMENTED below).
_glint("white highlights, length 7.5", {"length": 7.5}, {"length": _len(7.5)},
       image="glint_white")

# a mask outside [0, 1] (#557)
CASES.append(case("Glint length 7.5, mask -0.5 to 1.5",
                  ("Glint", dict(MASKED, length=7.5)),
                  (GLINT, {"length": _len(7.5)}),
                  nuke_inputs=["glint_dots", "mask_beyond"],
                  clips={"Source": "glint_dots", "Mask": "mask_beyond"},
                  channels="rgba", tolerance=1e-5))

KNOWN = {
    DOCUMENTED: [
        # The default Length, 50, is in canonical coordinates in ours (as
        # every length and position of openfx-misc) and in pixels along x in
        # the reference: the same at a pixel aspect ratio of 1, but at this
        # one (768/720) ours is 46.875 pixels, so the rays differ in length.
        # With the same length ("Glint length 50": ours 50 times the pixel
        # aspect ratio), they match within 0.022 (the filter table).
        # Measured: 0.998 at most (x = 24, y = 12, red: the reference 0.426,
        # ours 1.423); 87 of the 1024 pixels past the tolerance.
        ("Glint defaults", twin(88, 1.)),
        # Fringe with Invert Mask: the complement of Fringe in openfx-misc
        # (ofxsMaskFringe), continuous at every mask value m. The reference's
        # (the same in its Grade, Copy and Multiply, probe q4 of #794): Mix
        # times 1 - 4 m (1 - m) for m below 1, with m not clamped, then
        # clamped to [0, 1] (so 1 outside the mask, even at a Mix of 0.5),
        # and 0 from m = 1 on: the inside of the mask gets no effect, its
        # edge just below 1 the full effect, a jump that ours does not copy.
        # Measured: 10 pixels past the tolerance, up to 1.81 (x = 24, y = 5,
        # green: the reference 0.034, ours 1.846).
        ("Glint length 7.5, masked, invert, fringe", twin(11, 1.9)),
        # The glint sources: at a pixel aspect ratio of 1, the reference's
        # are ours, the pixels whose Rec. 709 luminance is above Tolerance,
        # for R, G and B alike (probe g9: grey, single- and two-channel dots
        # on one row, the thresholds at 0.5, 0.5 / 0.2126 for red alone,
        # 0.5 / 0.7152 for green, 0.5 / 0.0722 for blue). At this one
        # (768/720), its measure changes by channel and with the image: the
        # same row of dots gives R from 0.2126 R alone and G and B from
        # 0.7152 G + 0.0722 B (probe g11: a grey dot of 0.6 glints in no
        # channel, one of 0.65 in G and B, one of 2.4 in all; the same with
        # dots of 3x3 pixels, probe g12, so it is not a resampling of
        # one-pixel sources along x, which a 3x3 dot's center would
        # survive; with 3x3 dots at a pixel aspect ratio of 1, the measure
        # is the luminance again), and in this
        # case's image the dot of 0.6 glints in R alone (probe g10, the
        # case's own graph; in R, G and B at a pixel aspect ratio of 1; the
        # same in any order of sampling). The color of a glint should not
        # depend on the pixel aspect ratio: a defect of the reference, not
        # copied. Measured: the G and B rays of the dot of 0.6, 15 pixels
        # past the tolerance, up to 0.277 (x = 8, y = 23 and 25).
        ("Glint white highlights, length 7.5", twin(16, .3)),
    ],
}

# The compatibility mode (see the module's docstring): its lengths are the
# reference's, so the default Length renders the reference's rays (measured
# 2026-12-20 with that build: "Glint defaults" passes at the tolerance of
# "Glint length 50", up to 0.0223 (its rays off the 1/64-pixel grid); the
# other differences stay, with the same figures).
_COMPAT_FIXED = ["Glint defaults"]
if COMPAT:
    KNOWN = {_issue: [(_n, _t) for _n, _t in _entries if _n not in _COMPAT_FIXED]
             for _issue, _entries in KNOWN.items()}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"oddLength": "oddlen"}
