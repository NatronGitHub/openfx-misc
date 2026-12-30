"""The compatibility cases of Copy (net.sf.openfx.CopyPlugin)."""

from cases.common import DOCUMENTED, HEIGHT, MASKED, WIDTH, case, ofx_id, twin

CASES = []

# The reference's Copy: input 0 is B, input 1 is A, input 2 the mask. B has
# an alpha from -0.5 to 1.44 along x, A one along y (see "Aa", "Ba"), so that
# the alpha (un)premult factor and the mask from B are clamped.
_COPY = {"nuke_inputs": ["Ba", "Aa"], "clips": {"B": "Ba", "A": "Aa"},
         "channels": "rgba", "context": "general"}

_COPY_MASK = dict(_COPY, nuke_inputs=["Ba", "Aa", "mask"],
                  clips={"B": "Ba", "A": "Aa", "Mask": "mask"})

_COPY_ROD = {"channels": "rgba", "context": "general", "compare": "rod",
             "tolerance": 1e-6}

# Every channel from A, by the four pairs; and the same Layer Copy (with
# the first pair, that copies alpha by default, turned off).
COPY_ALL_FROM_A = {"from%d" % _i: "rgba." + _c for _i, _c in
                   enumerate(("red", "green", "blue", "alpha"))}

COPY_ALL_FROM_A.update({"to%d" % _i: "rgba." + _c for _i, _c in
                        enumerate(("red", "green", "blue", "alpha"))})

OFX_COPY_ALL_FROM_A = {"from%d" % _i: _c for _i, _c in enumerate("RGBA")}

OFX_COPY_ALL_FROM_A.update({"to%d" % _i: _c for _i, _c in enumerate("RGBA")})

COPY_RGB = {"to0": "none", "channels": "rgb"}

OFX_COPY_RGB = {"to0": "None", "layerCopy": "RGB"}

COPY_RGBA = {"to0": "none", "channels": "rgba"}

OFX_COPY_RGBA = {"to0": "None", "layerCopy": "RGBA"}

CASES += [
    case("Copy defaults", ("Copy", {}), (ofx_id("CopyPlugin"), {}),
         **_COPY),
    # A disconnected: the channels are read from B (alpha into alpha: B).
    case("Copy defaults, A disconnected", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    # B disconnected: black RGB, with A's alpha.
    case("Copy defaults, B disconnected", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=[None, "Aa"], clips={"A": "Aa"})),
    # A without alpha: copying alpha into alpha leaves B's.
    case("Copy defaults, A without alpha", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["Ba", "ramp_rgb"],
                clips={"B": "Ba", "A": "ramp_rgb"})),
    # B without alpha: the output gets A's.
    case("Copy defaults, B without alpha", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["ramp_rgb", "Aa"],
                clips={"B": "ramp_rgb", "A": "Aa"})),
    # Each pair reads A (no chaining: red is A's green, not A's blue);
    # None writes 0.
    case("Copy four pairs",
         ("Copy", {"from0": "rgba.green", "to0": "rgba.red",
                   "from1": "rgba.blue", "to1": "rgba.green",
                   "from2": "none", "to2": "rgba.blue",
                   "from3": "rgba.red", "to3": "rgba.alpha"}),
         (ofx_id("CopyPlugin"), {"from0": "G", "to0": "R", "from1": "B",
                                 "to1": "G", "from2": "None", "to2": "B",
                                 "from3": "R", "to3": "A"}),
         **_COPY),
    # Two pairs into the same channel: the later one wins.
    case("Copy two pairs into red, the later wins",
         ("Copy", {"from0": "rgba.green", "to0": "rgba.red",
                   "from1": "rgba.blue", "to1": "rgba.red"}),
         (ofx_id("CopyPlugin"), {"from0": "G", "to0": "R", "from1": "B",
                                 "to1": "R"}),
         **_COPY),
    case("Copy all from A by pairs", ("Copy", COPY_ALL_FROM_A),
         (ofx_id("CopyPlugin"), OFX_COPY_ALL_FROM_A), **_COPY),
    case("Copy Layer Copy rgb", ("Copy", COPY_RGB),
         (ofx_id("CopyPlugin"), OFX_COPY_RGB), **_COPY),
    case("Copy Layer Copy rgba", ("Copy", COPY_RGBA),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA), **_COPY),
    # (with red into green, so that it differs from the default)
    case("Copy Layer Copy alpha, red into green",
         ("Copy", {"from0": "rgba.red", "to0": "rgba.green",
                   "channels": "alpha"}),
         (ofx_id("CopyPlugin"), {"from0": "R", "to0": "G",
                                 "layerCopy": "Alpha"}),
         **_COPY),
    # A pair wins over Layer Copy.
    case("Copy Layer Copy rgb, then alpha into red",
         ("Copy", {"from0": "rgba.alpha", "to0": "rgba.red",
                   "channels": "rgb"}),
         (ofx_id("CopyPlugin"), {"from0": "A", "to0": "R",
                                 "layerCopy": "RGB"}),
         **_COPY),
    # Layer Copy copies only the channels A has (B's alpha stays).
    case("Copy Layer Copy rgba, A without alpha", ("Copy", COPY_RGBA),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA),
         **dict(_COPY, nuke_inputs=["Ba", "ramp_rgb"],
                clips={"B": "Ba", "A": "ramp_rgb"})),
    # A disconnected: a pair reads B; None still writes 0.
    case("Copy alpha into red, A disconnected",
         ("Copy", {"to0": "rgba.red"}),
         (ofx_id("CopyPlugin"), {"to0": "R"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    case("Copy none into alpha, A disconnected",
         ("Copy", {"from0": "none"}),
         (ofx_id("CopyPlugin"), {"from0": "None"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    # B disconnected: black RGB (no alpha), A's red in red.
    case("Copy red, B disconnected",
         ("Copy", {"from0": "rgba.red", "to0": "rgba.red"}),
         (ofx_id("CopyPlugin"), {"from0": "R", "to0": "R"}),
         **dict(_COPY, nuke_inputs=[None, "Aa"], clips={"A": "Aa"},
                channels="rgb")),
    # The mask (input 2, its alpha) mixes the copy with B, as Mix does.
    case("Copy rgba on a mask", ("Copy", dict(MASKED, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA), **_COPY_MASK),
    case("Copy rgba on an inverted mask",
         ("Copy", dict(MASKED, invert_mask=True, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskInvert=1)),
         **_COPY_MASK),
    case("Copy rgba, fringe on a mask",
         ("Copy", dict(MASKED, fringe=True, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskFringe=1)),
         **_COPY_MASK),
    case("Copy rgba, fringe on an inverted mask",
         ("Copy", dict(MASKED, fringe=True, invert_mask=True, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskFringe=1,
                                     maskInvert=1)),
         **_COPY_MASK),
    # The weight, mask x Mix, is clamped to [0, 1], not the mask: with Mix
    # 0.5, a mask of 1.5 gives 0.75; with Fringe and Invert Mask, a mask of
    # -0.5 or 1.5 gives 1.
    case("Copy rgba, mix 0.5, mask -0.5 to 1.5",
         ("Copy", dict(MASKED, mix=.5, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=.5)),
         **dict(_COPY_MASK, nuke_inputs=["Ba", "Aa", "mask_beyond"],
                clips={"B": "Ba", "A": "Aa", "Mask": "mask_beyond"})),
    case("Copy rgba, fringe on an inverted mask, mix 0.5, mask -0.5 to 1.5 "
         "in the middle",
         ("Copy", dict(MASKED, fringe=True, invert_mask=True, mix=.5,
                       **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskFringe=1,
                                     maskInvert=1, mix=.5)),
         **dict(_COPY_MASK, nuke_inputs=["Ba", "Aa", "mask_beyond_middle"],
                clips={"B": "Ba", "A": "Aa", "Mask": "mask_beyond_middle"})),
    case("Copy rgba, mask -0.5 to 1.5",
         ("Copy", dict(MASKED, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA),
         **dict(_COPY_MASK, nuke_inputs=["Ba", "Aa", "mask_beyond"],
                clips={"B": "Ba", "A": "Aa", "Mask": "mask_beyond"})),
    # The reference's maskChannelMask none: no mask (an OFX Mask input
    # left disconnected).
    case("Copy rgba, mask channel none",
         ("Copy", dict(COPY_RGBA, maskChannelMask="none")),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA),
         **dict(_COPY_MASK, clips={"B": "Ba", "A": "Aa"})),
    # The mask from B's alpha (-0.5 to 1.44), over the Mask input.
    case("Copy rgba, mask from B's alpha",
         ("Copy", dict(COPY_RGBA, maskChannelInput="rgba.alpha")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskChannelInput="A")),
         **_COPY_MASK),
    case("Copy rgba, mask from B's alpha, mix 0.5",
         ("Copy", dict(COPY_RGBA, maskChannelInput="rgba.alpha", mix=.5)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskChannelInput="A",
                                     mix=.5)),
         **_COPY),
    case("Copy rgba, mask from B's red, inverted",
         ("Copy", dict(COPY_RGBA, maskChannelInput="rgba.red",
                       invert_mask=True)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskChannelInput="R",
                                     maskInvert=1)),
         **_COPY),
    case("Copy rgba, mix 0.5", ("Copy", dict(COPY_RGBA, mix=.5)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=.5)), **_COPY),
    case("Copy rgba, mix 0.5 on a mask",
         ("Copy", dict(MASKED, mix=.5, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=.5)),
         **_COPY_MASK),
    # Mix outside [0, 1] is clamped.
    case("Copy rgba, mix 1.5", ("Copy", dict(COPY_RGBA, mix=1.5)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=1.5)), **_COPY),
    case("Copy rgba, mix -1", ("Copy", dict(COPY_RGBA, mix=-1.)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=-1.)), **_COPY),
    # Unpremult by B's alpha: the copied channels are multiplied by it,
    # clamped to [0, 1] (B's alpha goes from -0.5 to 1.44).
    case("Copy rgb, unpremult by alpha",
         ("Copy", dict(COPY_RGB, unpremult="rgba.alpha")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGB, unpremult="A")), **_COPY),
    case("Copy rgb, unpremult by alpha, inverted",
         ("Copy", dict(COPY_RGB, unpremult="rgba.alpha",
                       invert_unpremult=True)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGB, unpremult="A",
                                     premultInvert=1)), **_COPY),
    # By green (B's green goes from -1 to 2), which is not copied.
    case("Copy rgba, unpremult by green",
         ("Copy", dict(COPY_RGBA, unpremult="rgba.green")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, unpremult="G")), **_COPY),
    case("Copy rgba, unpremult by alpha, mask and mix 0.5",
         ("Copy", dict(MASKED, unpremult="rgba.alpha", mix=.5,
                       **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, unpremult="A", mix=.5)),
         **_COPY_MASK),
    # A disconnected: what is read from B is unchanged.
    case("Copy alpha into red, unpremult by green, A disconnected",
         ("Copy", {"to0": "rgba.red", "unpremult": "rgba.green"}),
         (ofx_id("CopyPlugin"), {"to0": "R", "unpremult": "G"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    # A disconnected and unpremult: B's alpha is 0 or less for x <= 8, where
    # B's red is not 0.
    case("Copy red into red, unpremult by alpha, A disconnected",
         ("Copy", {"from0": "rgba.red", "to0": "rgba.red",
                   "unpremult": "rgba.alpha"}),
         (ofx_id("CopyPlugin"), {"from0": "R", "to0": "R", "unpremult": "A"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    case("Copy Layer Copy rgb, unpremult by alpha, A disconnected",
         ("Copy", dict(COPY_RGB, unpremult="rgba.alpha")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGB, unpremult="A")),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    case("Copy defaults, A disconnected, B without alpha", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["ramp_rgb", None],
                clips={"B": "ramp_rgb"})),
    # Set BBox to (B is the 3x3 box of "kernel", A the whole format): the
    # union by default, also when nothing is copied (from0 none writes 0
    # into alpha: rgb compared).
    case("Copy nothing, RoD is the union of A and B",
         ("Copy", {"from0": "none"}),
         (ofx_id("CopyPlugin"), {"from0": "None"}),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, **_COPY_ROD),
    # B and A: the bounding box of that input, and what is read from the
    # other one outside it is clipped.
    case("Copy alpha, bbox B, RoD is B's",
         ("Copy", {"bbox": "B"}), (ofx_id("CopyPlugin"), {"bbox": "B"}),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, **_COPY_ROD),
    case("Copy alpha, bbox B, A clipped",
         ("Copy", {"bbox": "B"}), (ofx_id("CopyPlugin"), {"bbox": "B"}),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, channels="rgba",
         context="general"),
    case("Copy nothing, bbox A, RoD is A's",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["checker", "kernel"],
         clips={"A": "kernel", "B": "checker"}, **_COPY_ROD),
    case("Copy nothing, bbox A, B clipped",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["checker", "kernel"],
         clips={"A": "kernel", "B": "checker"}, channels="rgb",
         context="general"),
    # Every channel from A: still the union (not A's box).
    case("Copy all from A, RoD is the union",
         ("Copy", COPY_ALL_FROM_A),
         (ofx_id("CopyPlugin"), OFX_COPY_ALL_FROM_A),
         nuke_inputs=["checker", "kernel"],
         clips={"A": "kernel", "B": "checker"}, **_COPY_ROD),
    case("Copy all from A, bbox B, RoD is B's",
         ("Copy", dict(COPY_ALL_FROM_A, bbox="B")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_ALL_FROM_A, bbox="B")),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, **_COPY_ROD),
    case("Copy all from A, bbox B, A clipped",
         ("Copy", dict(COPY_ALL_FROM_A, bbox="B")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_ALL_FROM_A, bbox="B")),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, channels="rgba",
         context="general"),
    # Disjoint boxes: the union differs from both.
    case("Copy alpha, disjoint boxes, RoD is the union",
         ("Copy", {}), (ofx_id("CopyPlugin"), {}),
         nuke_inputs=["kernel", "element"],
         clips={"A": "element", "B": "kernel"}, **_COPY_ROD),
    # A disconnected: B's box (bbox A and Union); B disconnected: bbox B is
    # empty (the reference's empty box is 0,0-1,1, so column 0 is left out)
    # and Union is A's.
    case("Copy nothing, bbox A, A disconnected, RoD is B's",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["kernel", None], clips={"B": "kernel"}, **_COPY_ROD),
    case("Copy nothing, bbox A, A disconnected, B passed through",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["kernel", None], clips={"B": "kernel"},
         channels="rgb", context="general"),
    case("Copy alpha, bbox B, B disconnected, empty",
         ("Copy", {"bbox": "B"}), (ofx_id("CopyPlugin"), {"bbox": "B"}),
         nuke_inputs=[None, "checker"], clips={"A": "checker"},
         channels="rgba", context="general", region=(1, 0, WIDTH, HEIGHT)),
    case("Copy alpha, B disconnected, RoD is A's",
         ("Copy", {}), (ofx_id("CopyPlugin"), {}),
         nuke_inputs=[None, "kernel"], clips={"A": "kernel"}, **_COPY_ROD),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Fringe with Invert Mask: the reference leaves the effect out on the
        # masks of 1 that touch the end of the rows; ours applies it fully
        # there. The note, with this case's values, is in cases/Grade.py.
        ("Copy rgba, fringe on an inverted mask", twin(259, 3.9))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "layerCopy": "channels", "metadataFrom": "metainput",
    "rangeFrom": "rangeinput"}
