"""The compatibility cases of Fill (net.sf.openfx.Fill).

The reference's Fill is not in its menus (it is created by name). Measured
black-box: each channel of its output channels becomes the matching
component of its color, the others are copied from the input; mask and mix
blend with the input. With "(un)premult by: rgba.alpha", the alpha keeps its
input value even with output rgba, and the colours are the fill colour
times the input alpha: (0.6, 0.5, 0.4, 0.9) on (0.4, 0.3, 0.2, 0.5) gives
(0.3, 0.25, 0.2, 0.5).
"""

from cases.common import (DOCUMENTED, MASKED, PARAM_OUTPUT, case, ofx_id,
    rgba)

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
    case("Fill masked, mix 0.5", ("Fill", dict(MASKED, color=_COLOR, mix=.5)),
         (FILL, {"color": _COLOR, "mix": .5}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # (Un)premult with A processed (the shared rule of the (Un)premult
        # helpers, https://github.com/NatronGitHub/openfx-supportext/issues/414):
        # the reference leaves the alpha out of the operation and multiplies
        # the fill colour by the input alpha, so with output rgba the alpha
        # keeps its input value; ours fills the alpha too (0.9) and multiplies
        # the colours by it, as the other colour plug-ins do. With A unchecked
        # the two agree ("Fill rgb, unpremult by alpha" passes). The input
        # alpha goes from 0 to 1 by rows, none at 0.9, so all 1024 compared
        # pixels differ, by up to 0.54 (0.6 times 0.9): no twin.
        ("Fill unpremult by alpha", None)],
}

# Parameter order (test_param_order.py): the channels are the reference's
# output.
PARAM_NAMES = dict(PARAM_OUTPUT)
