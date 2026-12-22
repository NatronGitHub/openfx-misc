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
    # Fringe: the effect only at the edge of the mask, 4 m (1 - m); with
    # Invert Mask, the reference's 1 - 4 m (1 - m) for m in [0, 1), 1 below
    # 0 and none where m >= 1 is a documented difference (see KNOWN): ours
    # is 1 - 4 c (1 - c), with c the mask clamped to [0, 1]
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
        # Fringe with Invert Mask: the reference's weight is 1 - 4m(1-m)
        # for a mask m in [0, 1), 1 below 0 (the -0.5 to 1.5 case matches
        # there) and 0 where the mask is 1 or more: inside the mask the
        # effect is absent, with a hard edge where the soft edge reaches 1
        # (a defect). Ours (ofxsMaskFringe) is 1 - 4c(1-c) for every m,
        # with c the mask clamped to [0, 1], so the effect applies fully
        # inside the mask. The 256 of the 1024 compared pixels where the
        # mask is 1 differ, by the whole effect, and the other pixels
        # match: at x=31, y=9, both Grade cases give 2.9375 where ours
        # gives 5.875 (up to 2.94), Exposure stops 1 the same values (1
        # relative), and at x=31, y=0 Copy rgba gives -0.9375 where ours
        # gives 2.9375 (up to 3.88).
        ("Grade fringe on an inverted mask", twin(259, 3.0)),
        ("Grade fringe on an inverted mask -0.5 to 1.5", twin(259, 3.0))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "offset": "add", "clampBlack": "black_clamp",
    "clampWhite": "white_clamp"}
