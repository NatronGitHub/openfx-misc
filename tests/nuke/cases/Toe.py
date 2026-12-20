"""The compatibility cases of Toe (net.sf.openfx.Toe), the reference's Toe2
(the node its Color menu creates).

The formula, found by black-box renders of ramps (x from -1 to 3 in steps of
0.05, per channel, with lifts 0, 0.2, 0.5, 1, 1.5 and -0.2, and one lift per
channel): for a lift L > 0, f(x) = x + L (1 - x / (2 L))^2 for 0 <= x < 2 L,
and f(x) = x from 2 L up. For example, with L = 0.5: 0 -> 0.5, 1/9 -> 0.5062,
1/3 -> 0.5556, 2/3 -> 0.7222, 1 -> 1; with L = 1: 1 -> 1.25 and 1.1667 ->
1.3403. A lift below 0 renders as 0 (so its hard minimum is 0); a lift beyond
the slider (1.5) is used. Each channel uses its own lift. The reference sends every value below 0 to 0, whatever the lift, a jump
from 0 to L at 0; ours sends them to L (see KNOWN).
Alpha is processed only with channels rgba.
"""

from cases.common import (DOCUMENTED, HEIGHT, IMAGES, MASKED, WIDTH, case,
    ofx_id, rgba)

CASES = []

TOE = ofx_id("Toe")


def _toe_image(x, y):
    u = (x + .5) / WIDTH
    v = (y + .5) / HEIGHT
    return 2. * u, 1.5 * v, .5 * (u + v), 1.


def _toe_premult(x, y):
    a = y / (HEIGHT - 1.)
    r, g, b, _ = _toe_image(x, y)
    return r * a, g * a, b * a, a


_U = "((x + 0.5) / %d)" % WIDTH
_V = "((y + 0.5) / %d)" % HEIGHT

# non-negative channels: R from 0 to 2 (left to right), G from 0 to 1.5
# (bottom to top), B from 0 to 1 (diagonal); opaque
IMAGES["toe"] = {
    "nuke": ("2 * " + _U, "1.5 * " + _V, "0.5 * (%s + %s)" % (_U, _V), "1"),
    "py": _toe_image,
}

# the same, premultiplied by an alpha from 0 (bottom row) to 1 (top row)
IMAGES["toe_premult"] = {
    "nuke": tuple("(%s) * y / %d" % (e, HEIGHT - 1) for e in
                  ("2 * " + _U, "1.5 * " + _V, "0.5 * (%s + %s)" % (_U, _V)))
    + ("y / %d" % (HEIGHT - 1),),
    "py": _toe_premult,
    "premult": True,
}

# the "toe" colours with the alphas of "Aa", from -0.5 (bottom row) to 1.44
# (top row), multiples of 1/16: the colours stay non-negative, whatever the
# alpha, so that the cases of the (un)premult rule miss the known difference
# below 0
def _toe_aa(x, y):
    r, g, b, _ = _toe_image(x, y)
    return r, g, b, (y - 8.) / 16.


IMAGES["toe_aa"] = {
    "nuke": IMAGES["toe"]["nuke"][:3] + ("(y - 8) / 16",),
    "py": _toe_aa,
}

CASES += [
    case("Toe defaults", ("Toe2", {}), (TOE, {}), input="toe",
         channels="rgba"),
    case("Toe lift 0.3", ("Toe2", {"lift": .3}), (TOE, {"lift": rgba(.3)}),
         input="toe"),
    case("Toe lift per channel", ("Toe2", {"lift": [.1, .2, .5, .4]}),
         (TOE, {"lift": [.1, .2, .5, .4]}), input="toe", channels="rgba"),
    case("Toe lift 1.5", ("Toe2", {"lift": 1.5}), (TOE, {"lift": rgba(1.5)}),
         input="toe"),
    case("Toe lift 0.6, alpha processed",
         ("Toe2", {"lift": .6, "channels": "rgba"}),
         (TOE, {"lift": rgba(.6), "NatronOfxParamProcessA": 1}),
         input="toe", channels="rgba"),
    case("Toe lift 0.3, premultiplied input, (Un)premult off",
         ("Toe2", {"lift": .3}), (TOE, {"lift": rgba(.3), "premult": 0}),
         input="toe_premult"),
    case("Toe lift 0.3, unpremult by alpha",
         ("Toe2", {"lift": .3, "unpremult": "rgba.alpha"}),
         (TOE, {"lift": rgba(.3), "premult": 1}), input="toe_premult",
         channels="rgba"),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha
    # (https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Toe lift 0.3, unpremult by alpha, A checked",
         ("Toe2", {"lift": .3, "channels": "rgba",
                   "unpremult": "rgba.alpha"}),
         (TOE, {"lift": rgba(.3), "premult": 1,
                "NatronOfxParamProcessA": 1}),
         input="toe_premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("toe_aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("Toe lift 0.3, unpremult by alpha, alpha outside [0, 1]",
         ("Toe2", {"lift": .3, "unpremult": "rgba.alpha"}),
         (TOE, {"lift": rgba(.3), "premult": 1}), input="toe_aa",
         channels="rgba"),
    case("Toe lift 0.3, invert unpremult by alpha, alpha outside [0, 1]",
         ("Toe2", {"lift": .3, "unpremult": "rgba.alpha",
                   "invert_unpremult": True}),
         (TOE, {"lift": rgba(.3), "premult": 1, "premultInvert": 1}),
         input="toe_aa", channels="rgba"),
    case("Toe lift 0.3, masked, mix 0.5",
         ("Toe2", dict(MASKED, lift=.3, mix=.5)),
         (TOE, {"lift": rgba(.3), "mix": .5}),
         nuke_inputs=["toe", "mask"], clips={"Source": "toe",
                                             "Mask": "mask"}),
    # the mask is clamped to [0, 1] before it weights mix: a mask from -1 to
    # 3 at mix 0.5 gives no Toe where it is 0 or less, and half where it is 1
    # or more
    case("Toe lift 0.3, mask -1 to 3, mix 0.5",
         ("Toe2", dict(MASKED, lift=.3, mix=.5)),
         (TOE, {"lift": rgba(.3), "mix": .5}),
         nuke_inputs=["toe", "mask_wide"], clips={"Source": "toe",
                                                  "Mask": "mask_wide"}),
    # negative inputs: the reference sends them to 0, ours to L (KNOWN); with
    # the default lift (0) the two agree, and the negatives become 0
    case("Toe lift 0.2, negative inputs", ("Toe2", {"lift": .2}),
         (TOE, {"lift": rgba(.2)}), input="ramp"),
    case("Toe defaults, negative inputs", ("Toe2", {}), (TOE, {}),
         input="ramp"),
]


# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Negative inputs. The reference's rule: every value below 0 becomes
        # 0, whatever the lift, while 0 becomes L (measured on ramps from -1
        # to 3 with lifts 0, 0.2 and 1.5: -1 ... -1e-16 -> 0, 0 -> L), a jump
        # of L at 0 that puts the values just below black darker than black.
        # Ours sends them to L, the value at 0, so that the curve stays
        # continuous; with a lift of 0 both give 0 ("Toe defaults, negative
        # inputs" passes). The pixels that differ are those with a negative R
        # (x < 8), G (y < 6) or B (x >= 24) in the ramp, so the twin compares
        # the others.
        ("Toe lift 0.2, negative inputs", {"region": (8, 6, 24, HEIGHT)})],
}
