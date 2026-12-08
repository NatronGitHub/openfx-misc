"""The compatibility cases of ReConverge (net.sf.openfx.reConvergePlugin)."""

from cases.common import IMAGES, case, cx, ofx_id

CASES = []

# The cases cover the convergence modes (shift right, left, both), the
# offset, converge points inside and outside the image, no disparity, and
# non-integer shifts (see #267 for the expected behaviour). The offset is
# an integer on both sides: a fractional reference offset (truncated by its
# knob) is compared with its truncation. Only the Source channels are
# compared. Not compared: three views (hostDemo renders
# two) and proxy scale.

# The disparity (disparityR.x in the reference, red of the OFX Disparity
# clip), the same in both views, non-integer: d(13, 9) = 4.75, d(20, 3) = 6.75.
_DISP_EXPR = "(x - 8) * 0.5 + y * 0.25"


def _disparity(x, y):
    return (x - 8) * .5 + y * .25, 0., 0., 1.


IMAGES["disparity"] = {
    "nuke": (_DISP_EXPR, "0", "0", "1"),  # unused: see _RECONVERGE_DISP
    "py": _disparity,
}

# The reference node has one input: the disparity goes in its disparityR.x.
_RECONVERGE_DISP = (
    "d = nuke.nodes.Expression(inputs=[n.input(0)],"
    " channel0='disparityR.x', expr0=%r)\n"
    "for _i in (1, 2, 3):\n"
    "    d['channel%%d' %% _i].setValue('none')\n"
    "n.setInput(0, d)" % _DISP_EXPR)


def _reconverge(name, knobs, params, disparity=True):
    """A ReConverge case: both views, RGBA; params are the OFX ones."""
    extra = ({"nuke_post": _RECONVERGE_DISP,
              "clips": {"Source": "ramp", "Disparity": "disparity"}}
             if disparity else {})
    return case(name, ("ReConverge", knobs),
                (ofx_id("reConvergePlugin"), params), input="ramp",
                context="general", views=["left", "right"], channels="rgba",
                tolerance=1e-6, **extra)


def _point(x, y):
    """The converge point knobs: Nuke's in pixels, OFX's canonical."""
    return {"convergepoint": [x, y]}, {"convergePoint": [cx(x), y]}


# (name, x, y, Nuke knobs, OFX params, disparity); convergeMode is the
# index (0 shift right, 1 shift left, 2 shift both).
_RECONVERGE = [
    ("shift right", 13.5, 9.5, {"convergemode": "shift right"},
     {"convergeMode": 0}, True),
    ("shift left", 13.5, 9.5, {"convergemode": "shift left"},
     {"convergeMode": 1}, True),
    ("shift both", 13.5, 9.5, {"convergemode": "shift both"},
     {"convergeMode": 2}, True),
    ("offset 2.6", 13.5, 9.5, {"offset": 2.6}, {"offset": 2}, True),
    ("shift both offset 3", 13.5, 9.5,
     {"offset": 3, "convergemode": "shift both"},
     {"offset": 3, "convergeMode": 2}, True),
    ("converge point 20.9,3.2", 20.9, 3.2, {}, {}, True),
    ("converge point outside", -5, 40, {}, {}, True),
    ("no disparity, offset -3", None, None, {"offset": -3},
     {"offset": -3}, False),
    ("no disparity, shift left, offset 5.9", None, None,
     {"offset": 5.9, "convergemode": "shift left"},
     {"offset": 5, "convergeMode": 1}, False),
    # Truncation: d(30, 0) = 11, d(10, 0) = 1, d(2, 1) = -2.75.
    ("shift both d=11 o=3", 30.5, .5,
     {"offset": 3, "convergemode": "shift both"},
     {"offset": 3, "convergeMode": 2}, True),
    ("shift both d=1 o=1", 10.5, .5,
     {"offset": 1, "convergemode": "shift both"},
     {"offset": 1, "convergeMode": 2}, True),
    ("shift right d=-2.75 o=2.6", 2.5, 1.5, {"offset": 2.6},
     {"offset": 2}, True),
    ("shift both d=-2.75 o=-3", 2.5, 1.5,
     {"offset": -3, "convergemode": "shift both"},
     {"offset": -3, "convergeMode": 2}, True),
]

for _name, _x, _y, _knobs, _params, _disparity in _RECONVERGE:
    _nuke_point, _ofx_point = _point(_x, _y) if _x is not None else ({}, {})
    CASES.append(_reconverge("ReConverge " + _name,
                             dict(_nuke_point, **_knobs),
                             dict(_ofx_point, **_params), _disparity))
