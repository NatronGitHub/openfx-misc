"""The compatibility cases of Grade (net.sf.openfx.GradePlugin)."""

from cases.common import (DOCUMENTED, HEIGHT, MASKED, WIDTH, case, ofx_id,
    rgba, twin)

CASES = []

CASES += [
    case("Grade defaults", ("Grade", {}), (ofx_id("GradePlugin"), {}),
         input="ramp"),
    case("Grade gamma 0.7", ("Grade", {"gamma": 0.7}),
         (ofx_id("GradePlugin"), {"gamma": rgba(.7)}), input="ramp",
         tolerance=1e-4),
    case("Grade gamma 2, black clamp off (negatives)",
         ("Grade", {"gamma": 2., "black_clamp": False}),
         (ofx_id("GradePlugin"), {"gamma": rgba(2.), "clampBlack": 0}),
         input="ramp", region=(0, 0, 8, HEIGHT), channels="r",
         tolerance=1e-4),
    case("Grade gamma 2 reverse, black clamp off",
         ("Grade", {"gamma": 2., "black_clamp": False, "reverse": True}),
         (ofx_id("GradePlugin"), {"gamma": rgba(2.), "clampBlack": 0,
                                  "reverse": 1}),
         input="ramp", tolerance=1e-4),
    case("Grade black/white points, lift, gain, multiply, offset",
         ("Grade", {"blackpoint": .1, "whitepoint": .9, "black": .05,
                    "white": 1.2, "multiply": 1.1, "add": -.02,
                    "black_clamp": False}),
         (ofx_id("GradePlugin"), {"blackPoint": rgba(.1),
                                  "whitePoint": rgba(.9),
                                  "black": rgba(.05), "white": rgba(1.2),
                                  "multiply": rgba(1.1),
                                  "offset": rgba(-.02), "clampBlack": 0}),
         input="ramp", tolerance=1e-4),
    case("Grade white clamp", ("Grade", {"white_clamp": True}),
         (ofx_id("GradePlugin"), {"clampWhite": 1}), input="ramp"),
    # Fringe: the effect only at the edge of the mask, v = 4 m (1 - m), or
    # 1 - 4 m (1 - m) with Invert Mask, on the raw mask m; the weight is
    # v x Mix clamped to [0, 1] on both sides. The reference's row ends
    # with Invert Mask are a documented difference (see KNOWN)
    case("Grade fringe on a mask", ("Grade", dict(MASKED, multiply=2.,
                                                  fringe=True)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
    case("Grade fringe on an inverted mask",
         ("Grade", dict(MASKED, multiply=2., fringe=True, invert_mask=True)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "maskInvert": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
    case("Grade fringe, mix 0.5, mask -0.5 to 1.5",
         ("Grade", dict(MASKED, multiply=2., fringe=True, mix=.5)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "mix": .5}),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}),
    case("Grade fringe on an inverted mask -0.5 to 1.5",
         ("Grade", dict(MASKED, multiply=2., fringe=True, invert_mask=True)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "maskInvert": 1}),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}),
    # with Mix 0.5, the weight is 0.72 at a mask of -0.1 and 1 at -0.5 and
    # 1.5: Fringe applies to the raw mask, not to the mask clamped to [0, 1]
    # (0.5 on all three)
    case("Grade fringe on an inverted mask, mix 0.5, mask -0.5 to 1.5",
         ("Grade", dict(MASKED, multiply=2., fringe=True, invert_mask=True,
                        mix=.5)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "maskInvert": 1, "mix": .5}),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}),
    case("Grade fringe on an inverted mask, mix 0.5, mask -0.5 to 1.5 in "
         "the middle",
         ("Grade", dict(MASKED, multiply=2., fringe=True, invert_mask=True,
                        mix=.5)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "maskInvert": 1, "mix": .5}),
         nuke_inputs=["ramp", "mask_beyond_middle"],
         clips={"Source": "ramp", "Mask": "mask_beyond_middle"}),
    case("Grade multiply 2 on a mask", ("Grade", dict(MASKED, multiply=2.)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.)}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
    # the weight mask x Mix is clamped to [0, 1] (#557): no extrapolation
    # where the mask is outside [0, 1]
    case("Grade multiply 2, mask -0.5 to 1.5",
         ("Grade", dict(MASKED, multiply=2.)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.)}),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}),
    case("Grade invert (un)premult (1 - alpha)",
         ("Grade", {"multiply": 2., "unpremult": "rgba.alpha",
                    "invert_unpremult": True}),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "premult": 1,
                                  "premultInvert": 1}),
         input="Aa", channels="rgba"),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (Grade 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Grade multiply 2 unpremult by alpha, A checked",
         ("Grade", {"multiply": 2., "unpremult": "rgba.alpha"}),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "premult": 1,
                                  "NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour graded as it is where it is 1 or more
    case("Grade multiply 2, offset 0.1 unpremult by alpha, alpha outside "
         "[0, 1]",
         ("Grade", {"multiply": 2., "add": .1, "black_clamp": False,
                    "unpremult": "rgba.alpha"}),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "offset": rgba(.1),
                                  "clampBlack": 0, "premult": 1}),
         input="Aa", channels="rgba"),
    # Invert (un)premult with alpha outside [0, 1]: no division where
    # 1 - alpha >= 1, and 0 where 1 - alpha <= 0 (#271)
    case("Grade gamma 0.5 invert (un)premult, alpha -0.25 to 1.25",
         ("Grade", {"gamma": .5, "black_clamp": False,
                    "unpremult": "rgba.alpha", "invert_unpremult": True}),
         (ofx_id("GradePlugin"), {"gamma": rgba(.5), "clampBlack": 0,
                                  "premult": 1, "premultInvert": 1}),
         input="alpha_beyond", channels="rgba", tolerance=1e-4),
    # Beyond the float range, the output is +inf on both sides (#661):
    # Gamma 0 of the greys above 1.
    case("Grade gamma 0, greys above 1", ("Grade", {"gamma": 0.}),
         (ofx_id("GradePlugin"), {"gamma": rgba(0.)}), input="grey_ramp",
         region=(0, 24, WIDTH, HEIGHT), channels="rgb", tolerance=1e-4),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Fringe with Invert Mask: both sides weigh the effect by
        # 1 - 4m(1-m), on the raw mask m, times Mix, clamped to [0, 1]
        # (ofxsMaskClampedWeight), but the reference gives 0, no effect, on
        # the runs of masks of 1 or more that touch the start or the end of
        # a row (a defect, not copied), where its own rule, which it follows
        # on the same values away from the ends (the case "in the middle",
        # which matches), gives 1 or more. In these cases the masks of 1 or
        # more are the last 8 columns: those 256 of the 1024 compared
        # pixels differ, by the whole effect, and the other pixels match.
        # At x=31, y=9, the three Grade cases give 2.9375 where ours gives
        # 5.875 (up to 2.94), Exposure stops 1 the same values (1 relative),
        # and at x=31, y=0 Copy rgba gives -0.9375 where ours gives 2.9375
        # (up to 3.88).
        ("Grade fringe on an inverted mask", twin(259, 3.0)),
        ("Grade fringe on an inverted mask -0.5 to 1.5", twin(259, 3.0)),
        ("Grade fringe on an inverted mask, mix 0.5, mask -0.5 to 1.5",
         twin(259, 3.0))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "offset": "add", "clampBlack": "black_clamp",
    "clampWhite": "white_clamp"}
