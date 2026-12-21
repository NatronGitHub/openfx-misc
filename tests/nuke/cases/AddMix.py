"""The compatibility cases of AddMix (net.sf.openfx.AddMix).

The compatibility mode, for an AddMix built with -DADDMIX_NK_COMPAT (see the
comment in AddMix.cpp): run the suite with ADDMIX_NK_COMPAT=1 in the
environment. That build weights a premultiplied A so that its renders match
the reference's (see the curves cases below), so those known differences are
expected to pass: they are then plain cases, with no twin.
"""

import os

from cases.common import DOCUMENTED, IMAGES, Script, case, ofx_id, twin

CASES = []

# AddMix: A x lutA(a) + B x lutB(a), a the alpha of A clamped to [0, 1]
# (default curves a and 1 - a), alpha 1 - lutB(a) (1 - alpha of B). The "a"
# images have alphas from -0.5 to 1.44, multiples of 1/16. The reference has no
# mask (its AddMix has no mask knobs), so the Mask input is checked by
# rendertest only. The cases below set other curves (straight lines, which both
# hosts render the same); Nonlinear with curves that add up to more than 1 (the
# reference gives inf for finite inputs, a defect; ours the largest float) is
# checked by rendertest only.
ADDMIX = ofx_id("AddMix")

# The compatibility mode (see the module's docstring).
COMPAT = os.environ.get("ADDMIX_NK_COMPAT") == "1"

_ADDMIX = {"nuke_inputs": ["Ba", "Aa"], "clips": {"B": "Ba", "A": "Aa"},
           "channels": "rgba"}

CASES += [
    case("AddMix defaults", ("AddMix", {}), (ADDMIX, {}), **_ADDMIX),
    case("AddMix premultiplied", ("AddMix", {"premultiplied": True}),
         (ADDMIX, {"premultiplied": 1}), **_ADDMIX),
    case("AddMix nonlinear", ("AddMix", {"nonlinear": True}),
         (ADDMIX, {"nonlinear": 1}), **_ADDMIX),
    case("AddMix nonlinear, premultiplied",
         ("AddMix", {"nonlinear": True, "premultiplied": True}),
         (ADDMIX, {"nonlinear": 1, "premultiplied": 1}), **_ADDMIX),
    case("AddMix mix 0.5", ("AddMix", {"mix": .5}), (ADDMIX, {"mix": .5}),
         **_ADDMIX),
    case("AddMix A channels rgb", ("AddMix", {"A": "rgb"}),
         (ADDMIX, {"AChannelsA": 0}), **_ADDMIX),
    case("AddMix B channels rgb", ("AddMix", {"B": "rgb"}),
         (ADDMIX, {"BChannelsA": 0}), **_ADDMIX),
    case("AddMix B channels none", ("AddMix", {"B": "none"}),
         (ADDMIX, {"BChannels" + _c: 0 for _c in "RGBA"}), **_ADDMIX),
    case("AddMix output rgb", ("AddMix", {"output": "rgb"}),
         (ADDMIX, {"OutputChannelsA": 0}), **dict(_ADDMIX, channels="rgb")),
    # The alpha that output rgb leaves: B's here (the channels that are not
    # written are those of B); the reference writes A's alpha x lutA(a) + B's
    # alpha x lutB(a) there (DOCUMENTED, with its bound twin). The two are
    # the same where the alpha of A is at most 0 (rows 0 to 8).
    case("AddMix output rgb, alpha", ("AddMix", {"output": "rgb"}),
         (ADDMIX, {"OutputChannelsA": 0}), **dict(_ADDMIX, channels="a")),
    # A disconnected: B. The reference reads B as A there, which leaves B's
    # colors (lutA + lutB = 1) but gives the alpha 1 - (1 - b)^2, b the alpha
    # of B clamped to [0, 1] (DOCUMENTED, with its bound twin). The two
    # alphas are the same where the alpha of B is at most 0 (columns 0 to 8).
    case("AddMix A disconnected", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba", None], clips={"B": "Ba"}),
    case("AddMix A disconnected, alpha", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba", None], clips={"B": "Ba"}, channels="a"),
    case("AddMix B disconnected", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=[None, "Aa"], clips={"A": "Aa"}, channels="rgba"),
    # An Alpha A or B: its colours are 0 (with the default curves, an Alpha
    # A is a holdout of B).
    case("AddMix alpha-only A", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba", "Aa_alpha"], clips={"B": "Ba", "A": "Aa_alpha"},
         channels="rgba"),
    case("AddMix alpha-only B", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba_alpha", "Aa"], clips={"B": "Ba_alpha", "A": "Aa"},
         channels="rgba"),
]


def _lut(a=None, b=None):
    """The reference's lut knob and our lut params, with the A and B curves
    set to the lines through (0, y0) and (1, y1) given as (y0, y1)."""
    knob = "A {%s}\nB {%s}" % tuple("curve L %r %r" % c if c else ""
                                     for c in (a, b))
    params = {"lut:%d" % i: [0., c[0], 1., c[1]]
              for i, c in enumerate((a, b)) if c}
    return {"lut": Script(knob)}, params


def _curves_case(name, curves, nuke_extra=None, ofx_extra=None, **kwargs):
    knob, params = curves
    return case("AddMix " + name, ("AddMix", dict(knob, **(nuke_extra or {}))),
                (ADDMIX, dict(params, **(ofx_extra or {}))),
                **dict(_ADDMIX, **kwargs))


# A and B only defined on a box each (the reference: a Crop without black
# outside), for the region of definition.
IMAGES["Aa_box"] = dict(IMAGES["Aa"], box=(4, 4, 20, 20))
IMAGES["Ba_box"] = dict(IMAGES["Ba"], box=(12, 12, 28, 28))


def _small(x, y):
    """A whose alpha goes up by 1/1024 along x, from 1/2048 to 63/2048, plus
    y / 32: its colours are 0.8, -0.4 and 0.3 times its alpha in row 0."""
    a0 = (x + .5) / 1024.
    return .8 * a0, -.4 * a0, .3 * a0, a0 + y / 32.


_A0 = "((x + 0.5) / 1024)"
IMAGES["Aa_small"] = {
    "nuke": ("0.8 * " + _A0, "-0.4 * " + _A0, "0.3 * " + _A0,
             _A0 + " + y / 32"),
    "py": _small,
}

# Curves other than the defaults (#628), read at the alpha a of A clamped to
# [0, 1]. With Premultiplied, A is weighted by lutA(a) / a: ours computes it at
# max(a, 1/1024) (the curve's own resolution); the reference's renders match
# that weight sampled every 1/128 of alpha, interpolated linearly, constant
# below 1/128, and with Nonlinear, for a positive A, that weight x a A / (a +
# A), where ours gives lutA(a) A / (a + A) (DOCUMENTED, see KNOWN; the build
# with ADDMIX_NK_COMPAT matches those renders). Only a curve that is not a line
# through 0 tells them apart: lutA(0) != 0 here. The region of definition is
# the union of the inputs', in both, even where lutB(0) != 1 gives an alpha of
# 1 - lutB(0) outside both. "Aa_small" has alphas every 1/1024 from 1/2048 to
# 1/32 in row 0, across 1/1024 and 1/128.
_LUT_A = _lut(a=(0., .5))  # lutA(a) = a / 2
_LUT_A_LIFT = _lut(a=(.1, .6))  # lutA(a) = 0.1 + a / 2: lutA(0) = 0.1
_LUT_B = _lut(b=(.5, 0.))  # lutB(a) = (1 - a) / 2: lutB(0) = 0.5
_SMALL = {"nuke_inputs": ["Ba", "Aa_small"],
          "clips": {"B": "Ba", "A": "Aa_small"}}
_BOXES = {"nuke_inputs": ["Ba_box", "Aa_box"],
          "clips": {"B": "Ba_box", "A": "Aa_box"}, "compare": "rod"}
CASES += [
    _curves_case("lut A half", _LUT_A),
    _curves_case("lut A half, premultiplied", _LUT_A,
                 nuke_extra={"premultiplied": True},
                 ofx_extra={"premultiplied": 1}),
    _curves_case("lut A half, nonlinear", _LUT_A,
                 nuke_extra={"nonlinear": True}, ofx_extra={"nonlinear": 1}),
    _curves_case("lut B half", _LUT_B),
    _curves_case("lut A lifted, premultiplied, small alphas",
                 _LUT_A_LIFT, nuke_extra={"premultiplied": True},
                 ofx_extra={"premultiplied": 1}, **_SMALL),
    _curves_case("lut A lifted, nonlinear, premultiplied, small alphas",
                 _LUT_A_LIFT,
                 nuke_extra={"premultiplied": True, "nonlinear": True},
                 ofx_extra={"premultiplied": 1, "nonlinear": 1}, **_SMALL),
    _curves_case("lut B half, region of definition", _LUT_B, **_BOXES),
]

# An RGB A or B (#745): its alpha is 1 here (an opaque image), 0 in the
# reference (DOCUMENTED, see KNOWN). The colours and the alpha are separate
# cases: an RGB B gives the same colours (they depend on A's alpha only).
for _side, _inputs in (("A", ["Ba", "A_rgb"]), ("B", ["B_rgb", "Aa"])):
    for _suffix, _channels in (("", "rgb"), (", alpha", "a")):
        CASES.append(case(
            "AddMix RGB %s%s" % (_side, _suffix), ("AddMix", {}),
            (ADDMIX, {}), nuke_inputs=_inputs,
            clips={"B": _inputs[0], "A": _inputs[1]}, channels=_channels))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # where the output is RGB only, the reference writes A's alpha times
        # the A curve plus B's alpha times the B curve into alpha, which it
        # was not asked to write; ours keeps B's (see the case): 713 of 1024
        # pixels, by up to 1.94
        ("AddMix output rgb, alpha", twin(721, 2.)),
        # where A is disconnected, the reference reads B as A, so its alpha
        # is 1 - (1 - b)^2 (b the alpha of B); ours is B's, as a disconnected
        # A adds nothing (a defect of the reference, not copied; see the
        # case):
        # 704 of 1024 pixels, by up to 0.44
        ("AddMix A disconnected, alpha", twin(712, 0.44)),
        # An RGB input has an alpha of 1 here, as an OFX host makes an RGB
        # image opaque (kOfxImageOpaque), where the reference gives it 0
        # (maintainer's decision, 2026-12-18, #745: an RGB input keeps
        # alpha 1).
        # an RGB A: A's alpha of 1 weights A by the A curve at 1 (A) and B by
        # the B curve at 1 (0), so the colours are A's here and B's in the
        # reference: 1024 of 1024 pixels, by up to 3.88 (no twin: every
        # pixel, no tight bound)
        ("AddMix RGB A", None),
        # its alpha: 1 here, B's in the reference: 992 of 1024 pixels
        # (where B's alpha is not 1), by up to 1.5
        ("AddMix RGB A, alpha", twin(1002, 1.6)),
        # an RGB B: the same colours; the alpha is 1 here, A's alpha clamped
        # to [0, 1] in the reference: 768 of 1024 pixels (where A's alpha is
        # under 1), by up to 1
        ("AddMix RGB B, alpha", twin(776, 1.1))],
}

# The weight of a premultiplied A with a curve that is not a line through 0
# (see the curves cases): the reference's renders match lutA(a) / a sampled
# every 1/128 of alpha, interpolated linearly, and constant below 1/128; ours
# computes it at max(a, 1/1024). With lutA(a) = 0.1 + a / 2 on "Aa_small", the
# weight in its renders is 13.3 below 1/128 where ours goes from 102.9 (at
# 1/1024 and below) down to 13.3, and between the table's points the
# interpolated weight is off lutA(a) / a by up to 12 %. That is a sampling
# resolution, not a feature: ours keeps the exact weight, and ADDMIX_NK_COMPAT
# samples it the same way. Measured: 102 of 1024 pixels past the tolerance, by
# up to 0.065 (in rows 0 to 3, the alphas below 4/128), and with Nonlinear 133,
# by up to 0.246 (rows 0 to 4); the twins bound them.
_COMPAT_KNOWN = [
    ("AddMix lut A lifted, premultiplied, small alphas", twin(110, .07)),
    ("AddMix lut A lifted, nonlinear, premultiplied, small alphas",
     twin(140, .26)),
]
if not COMPAT:
    KNOWN[DOCUMENTED] += _COMPAT_KNOWN

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    _side + "Channels" + _c: _knob
    for _side, _knob in (("A", "A"), ("B", "B"), ("Output", "output"))
    for _c in "RGBA"}
