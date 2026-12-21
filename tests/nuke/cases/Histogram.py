"""The compatibility cases of Histogram (net.sf.openfx.Histogram).

The rule, found by black-box renders of ramps (values from -0.5 to 1.5;
input ranges (0, 1, 1), (0.2, 0.8, 1), (0, 1, 2), (0, 1, 0.5), (0, 1, 0.3),
(0, 1, 0.7), (0.2, 0.8, 0.5), (0.8, 0.2, 1), (-0.5, 1.5, 1), (0.2, 0.8,
0.1), (0.2, 0.8, 0.21), (0.2, 0.8, 0.79) and (0.2, 0.8, 0.9); output ranges
(0, 1), (0.1, 0.9) and (-0.5, 2); and, on the review's probes, gamma 3, 10,
0 and -1, b = w with gamma 1 and 2, and reversed output ranges): the
reference's Input Range has three values, black b, gamma g and white w, and
its Output Range two, black B and white W. Each colour channel x becomes B +
r^g (W - B), where r = (x - b) / (w - b) clamped to [0, 1] (to 2e-7 on every
probe: for example, (0.2, 0.8, 1) sends 0.25 to 0.0625^0.8 = 0.1088). A
negative gamma gives r^g above 1, and +inf at r = 0; b = w is a step at b (x
< b gives B, x >= b gives W). The alpha is not changed (the reference has no
channels knob). The defaults clamp the values to [0, 1].

The reference also draws the histograms of its input and output in its
panel; Natron has no such param, and its viewer has a histogram.
"""

from cases.common import IMAGES, MASKED, case, ofx_id

CASES = []

HISTOGRAM = ofx_id("Histogram")


def _histogram(name, knobs, params, **kwargs):
    """A Histogram case (knobs: the reference's in and out, params: ours)."""
    return case("Histogram " + name, ("Histogram", knobs),
                (HISTOGRAM, params), **dict({"input": "ramp"}, **kwargs))


def _ranges(inputs=None, outputs=None):
    """The knobs and params of an input and an output range."""
    knobs, params = {}, {}
    if inputs is not None:
        knobs["in"], params["inputRange"] = list(inputs), list(inputs)
    if outputs is not None:
        knobs["out"], params["outputRange"] = list(outputs), list(outputs)
    return knobs, params


CASES += [
    # the defaults clamp to [0, 1]; the alpha is unchanged
    _histogram("defaults", {}, {}, channels="rgba"),
    _histogram("input 0.2-1, gamma 0.8", *_ranges((.2, .8, 1.))),
    _histogram("input white 2", *_ranges((0., 1., 2.))),
    _histogram("input 0.2-0.5, gamma 0.8", *_ranges((.2, .8, .5))),
    _histogram("input -0.5-1, gamma 1.5", *_ranges((-.5, 1.5, 1.))),
    # beyond the gamma's slider (0 to 1)
    _histogram("gamma 3", *_ranges((0., 3., 1.))),
    _histogram("gamma 0", *_ranges((0., 0., 1.))),
    # a negative gamma: r^-1, above 1, and +inf at r = 0 on both sides (the
    # pixels of the ramp whose R, G or B is 0 or less are left out)
    _histogram("gamma -1", *_ranges((0., -1., 1.)), region=(8, 6, 24, 32)),
    # Black == White: a step at Black, with any gamma
    _histogram("input black = white 0.5", *_ranges((.5, 1., .5))),
    _histogram("input black = white 0.5, gamma 2", *_ranges((.5, 2., .5))),
    _histogram("inverted input 0.8-0.2", *_ranges((.8, 1., .2))),
    _histogram("output 0.1-0.9", *_ranges(outputs=(.1, .9))),
    _histogram("output -0.5-2", *_ranges(outputs=(-.5, 2.))),
    _histogram("input 0.2-0.5, gamma 2, output 0.1-0.9",
               *_ranges((.2, 2., .5), (.1, .9))),
    _histogram("input 0.2-0.8, gamma 0.5, unpremult by alpha",
               dict(_ranges((.2, .5, .8))[0], unpremult="rgba.alpha"),
               dict(_ranges((.2, .5, .8))[1], premult=1), input="premult",
               channels="rgba"),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha
    # (https://github.com/NatronGitHub/openfx-supportext/issues/414); the
    # reference has no channels knob and leaves the alpha alone
    _histogram("input 0.2-0.8, unpremult by alpha, A checked",
               dict(_ranges((.2, 1., .8))[0], unpremult="rgba.alpha"),
               dict(_ranges((.2, 1., .8))[1], premult=1,
                    NatronOfxParamProcessA=1),
               input="premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    _histogram("input 0.2-0.8, unpremult by alpha, alpha outside [0, 1]",
               dict(_ranges((.2, 1., .8))[0], unpremult="rgba.alpha"),
               dict(_ranges((.2, 1., .8))[1], premult=1), input="Aa",
               channels="rgba"),
    _histogram("input 0.2-0.8, invert unpremult by alpha, alpha outside "
               "[0, 1]",
               dict(_ranges((.2, 1., .8))[0], unpremult="rgba.alpha",
                    invert_unpremult=True),
               dict(_ranges((.2, 1., .8))[1], premult=1, premultInvert=1),
               input="Aa", channels="rgba"),
    _histogram("input 0.2-0.8, gamma 0.5, masked, mix 0.5",
               dict(MASKED, mix=.5, **_ranges((.2, .5, .8))[0]),
               dict(_ranges((.2, .5, .8))[1], mix=.5),
               nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                                    "Mask": "mask"}),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"inputRange": "in", "outputRange": "out"}
