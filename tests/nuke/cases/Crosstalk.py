"""The compatibility cases of Crosstalk (net.sf.openfx.Crosstalk), the
reference's CCrosstalk (the node its Color menu creates as Crosstalk).

Measured black-box (ramps from -1 to 3 with each curve set alone): each
output channel is the sum of three curves read at the input channels,
R' = red(R) + G->R(G) + B->R(B), and so on; the default curves (red, green
and blue the identity, the others 0) leave the image unchanged for every
value, negatives and values above 1 included. A curve with control points
keeps the value of its first point below it and of its last point above it
(R->G through (0, 0) and (1, 0.5): R = -1 adds 0, R = 0.4 adds 0.2, R = 1.1
and 2.85 add 0.5). Alpha is left unchanged.

The curves are set with straight lines through two points, which the
reference interpolates linearly ("curve L") and hostDemo's smooth curves too.
"""

from cases.common import MASKED, Script, case, ofx_id

CASES = []

CROSSTALK = ofx_id("Crosstalk")

# the curves of the reference's crossover knob, by name
_CURVES = ("red", "green", "blue", "R->G", "R->B", "G->R", "G->B", "B->R",
           "B->G")


def _crossover(**curves):
    """The reference's crossover knob (keyword: curve index -> (y0, y1) at
    x = 0 and 1) and our params, with those curves set."""
    knob = "\n".join(
        "%s {%s}" % (n, "curve L %r %r" % curves["c%d" % i]
                     if "c%d" % i in curves else "")
        for i, n in enumerate(_CURVES))
    params = {"crossover:%d" % int(k[1:]): [0., v[0], 1., v[1]]
              for k, v in curves.items()}
    return {"crossover": Script(knob)}, params


def _ct(name, knobs_params, input="ramp", nuke_extra=None, ofx_extra=None,
        **kwargs):
    knobs, params = knobs_params
    return case("Crosstalk " + name,
                ("CCrosstalk", dict(knobs, **(nuke_extra or {}))),
                (CROSSTALK, dict(params, **(ofx_extra or {}))),
                **dict(kwargs, **({"input": input} if input else {})))


CASES += [
    _ct("defaults", ({}, {}), channels="rgba"),
    # R->G (index 3) from 0 to 0.5
    _ct("R->G", _crossover(c3=(0., .5))),
    # red (index 0) doubled, B->R (index 7) from 0 to 0.3
    _ct("red x2, B->R", _crossover(c0=(0., 2.), c7=(0., .3))),
    # G->B (index 6) removes a quarter of green, B->G (index 8) adds 0.1 at
    # B = 0 down to 0 at 1; alpha unchanged
    _ct("G->B and B->G", _crossover(c6=(0., -.25), c8=(.1, 0.)), input="Aa",
        channels="rgba"),
    # all nine curves at once, each a different line, so that any two
    # curves swapped (an input or an output) change the render
    _ct("all nine curves", _crossover(c0=(0., 1.2), c1=(.1, .9), c2=(-.05, 1.1),
                                      c3=(0., .3), c4=(.02, -.2),
                                      c5=(0., .15), c6=(-.1, .25),
                                      c7=(.05, .4), c8=(0., -.15))),
    _ct("R->G, unpremult by alpha", _crossover(c3=(0., .5)),
        input="premult", nuke_extra={"unpremult": "rgba.alpha"},
        ofx_extra={"premult": 1}, channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    # (https://github.com/NatronGitHub/openfx-supportext/issues/414)
    _ct("R->G, unpremult by alpha, alpha outside [0, 1]",
        _crossover(c3=(0., .5)), input="Aa",
        nuke_extra={"unpremult": "rgba.alpha"}, ofx_extra={"premult": 1},
        channels="rgba"),
    _ct("R->G, invert unpremult by alpha, alpha outside [0, 1]",
        _crossover(c3=(0., .5)), input="Aa",
        nuke_extra={"unpremult": "rgba.alpha", "invert_unpremult": True},
        ofx_extra={"premult": 1, "premultInvert": 1}, channels="rgba"),
    _ct("R->G, masked, mix 0.5", _crossover(c3=(0., .5)), input=None,
        nuke_extra=dict(MASKED, mix=.5), ofx_extra={"mix": .5},
        nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                             "Mask": "mask"}),
]
