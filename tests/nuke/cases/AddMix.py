"""The compatibility cases of AddMix (net.sf.openfx.AddMix)."""

from cases.common import DOCUMENTED, case, ofx_id, twin

CASES = []

# AddMix: A x lutA(a) + B x lutB(a), a the alpha of A clamped to [0, 1]
# (default curves a and 1 - a), alpha 1 - lutB(a) (1 - alpha of B). The "a"
# images have alphas from -0.5 to 1.44, multiples of 1/16: none of them is in
# (0, 1/1024), where Premultiplied reads the curve at 1/1024 (without
# Nonlinear, or for a negative A; with Nonlinear, a positive A gives
# lutA(a) A / (a + A), as the reference does at alpha 0 and 0.0001: rendertest
# checks both). The reference has no mask (its AddMix has no mask knobs), so
# the Mask input is checked by rendertest only. The curves are the defaults:
# the harness doesn't set the points of a parametric param, so other curves,
# and Nonlinear with curves that add up to more than 1 (the reference gives inf
# for finite inputs, a defect; ours the largest float), are checked by
# rendertest only (hostDemo --parametric -s lut:C=X0,Y0,...).
ADDMIX = ofx_id("AddMix")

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

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # where the output is RGB only, the reference writes A's alpha times
        # the A curve plus B's alpha times the B curve into alpha, which it
        # was not asked to write; ours keeps B's (see the case): 713 of 1024
        # pixels, by up to 1.94
        ("AddMix output rgb, alpha", twin(721, 2.)),
        # where A is disconnected, the reference reads B as A, so its alpha
        # is 1 - (1 - b)^2 (b the alpha of B); ours is B's (see the case):
        # 704 of 1024 pixels, by up to 0.44
        ("AddMix A disconnected, alpha", twin(712, 0.44))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    _side + "Channels" + _c: _knob
    for _side, _knob in (("A", "A"), ("B", "B"), ("Output", "output"))
    for _c in "RGBA"}
