"""The compatibility cases of Fill (net.sf.openfx.Fill).

The reference's Fill is not in its menus (it is created by name). Measured
black-box: each channel of its output channels becomes the matching
component of its color, the others are copied from the input; mask and mix
blend with the input. With "(un)premult by: rgba.alpha", the alpha keeps its
input value even with output rgba, and the colours are the fill colour
times the input alpha: (0.6, 0.5, 0.4, 0.9) on (0.4, 0.3, 0.2, 0.5) gives
(0.3, 0.25, 0.2, 0.5); where the input alpha is 0 or less the colours are
black, and where it is 1 or more they are the fill colour. Ours does the same:
with (Un)premult on, A is left out of the fill and its checkbox is disabled
(the rule of the color plug-ins,
https://github.com/NatronGitHub/openfx-supportext/issues/414), and connecting
an input never changes (Un)premult.
"""

from cases.common import MASKED, PARAM_OUTPUT, case, ofx_id

CASES = []

FILL = ofx_id("Fill")

_COLOR = [.6, .5, .4, .9]

CASES += [
    case("Fill defaults", ("Fill", {}), (FILL, {}), input="Aa",
         channels="rgba"),
    case("Fill color", ("Fill", {"color": _COLOR}), (FILL, {"color": _COLOR}),
         input="ramp", channels="rgba"),
    case("Fill rgb", ("Fill", {"color": _COLOR, "output": "rgb"}),
         (FILL, {"color": _COLOR, "NatronOfxParamProcessA": 0}),
         input="Aa", channels="rgba"),
    case("Fill rgb, unpremult by alpha",
         ("Fill", {"color": _COLOR, "output": "rgb",
                   "unpremult": "rgba.alpha"}),
         (FILL, {"color": _COLOR, "NatronOfxParamProcessA": 0,
                 "premult": 1}),
         input="premult", channels="rgba"),
    case("Fill unpremult by alpha",
         ("Fill", {"color": _COLOR, "unpremult": "rgba.alpha"}),
         (FILL, {"color": _COLOR, "premult": 1}),
         input="premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour where it is 1 or more
    case("Fill unpremult by alpha, alpha outside [0, 1]",
         ("Fill", {"color": _COLOR, "unpremult": "rgba.alpha"}),
         (FILL, {"color": _COLOR, "premult": 1}),
         input="Aa", channels="rgba"),
    # the same with Invert: the rule applies to 1 - alpha (the colour where
    # alpha is 0 or less, black where it is 1 or more)
    case("Fill invert unpremult by alpha, alpha outside [0, 1]",
         ("Fill", {"color": _COLOR, "unpremult": "rgba.alpha",
                   "invert_unpremult": True}),
         (FILL, {"color": _COLOR, "premult": 1, "premultInvert": 1}),
         input="Aa", channels="rgba"),
    case("Fill masked, mix 0.5", ("Fill", dict(MASKED, color=_COLOR, mix=.5)),
         (FILL, {"color": _COLOR, "mix": .5}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba"),
]

# Parameter order (test_param_order.py): the channels are the reference's
# output.
PARAM_NAMES = dict(PARAM_OUTPUT)
