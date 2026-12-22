"""The compatibility cases of Add (net.sf.openfx.AddPlugin)."""

from cases.common import DOCUMENTED, MASKED, case, ofx_id, rgba, value_twin

CASES = []

CASES += [
    case("Add defaults", ("Add", {}), (ofx_id("AddPlugin"), {}),
         input="Aa", channels="rgba"),
    case("Add 0.5", ("Add", {"value": 0.5}),
         (ofx_id("AddPlugin"), {"value": rgba(.5)}), input="ramp"),
    case("Add 0.1, alpha (all channels)", ("Add", {"value": .1}),
         (ofx_id("AddPlugin"), {"value": rgba(.1)}), input="Aa",
         channels="a"),
    case("Add 0.1 alpha processed", ("Add", {"value": .1}),
         (ofx_id("AddPlugin"), {"value": rgba(.1),
                                "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba"),
    case("Add 0.2 premultiplied input, (Un)premult off",
         ("Add", {"value": .2}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 0}),
         input="premult"),
    case("Add 0.2 unpremult by alpha", ("Add", {"value": .2,
                                                "unpremult": "rgba.alpha"}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 1}),
         input="premult", channels="rgba"),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (Add 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Add 0.2 unpremult by alpha, A checked",
         ("Add", {"value": .2, "unpremult": "rgba.alpha"}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 1,
                                "NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("Add 0.2 unpremult by alpha, alpha outside [0, 1]",
         ("Add", {"value": .2, "unpremult": "rgba.alpha"}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 1}),
         input="Aa", channels="rgba"),
    case("Add 0.2 invert unpremult by alpha, alpha outside [0, 1]",
         ("Add", {"value": .2, "unpremult": "rgba.alpha",
                  "invert_unpremult": True}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 1,
                                "premultInvert": 1}),
         input="Aa", channels="rgba"),
    # an Alpha input: its alpha is left out as well, A checked or not
    case("Add 0.2 unpremult by alpha, A checked, Alpha input",
         ("Add", {"value": .2, "unpremult": "rgba.alpha"}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 1,
                                "NatronOfxParamProcessA": 1}),
         input="Aa_alpha", channels="rgba"),
    case("Add 0.3 masked, mix 0.5",
         ("Add", dict(MASKED, value=.3, mix=.5)),
         (ofx_id("AddPlugin"), {"value": rgba(.3), "mix": .5}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
]

# A mask from -0.5 to 1.5 (#557): the weight mask x Mix is clamped to
# [0, 1], so the effect is not extrapolated where the mask is outside
# [0, 1] (none where it is 0 or less, all of it where it is 1 or more).
CASES += [
    case("Add 0.3, mask -0.5 to 1.5", ("Add", dict(MASKED, value=.3)),
         (ofx_id("AddPlugin"), {"value": rgba(.3)}),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}),
    case("Add 0.3, inverted mask -1 to 3, mix 0.5",
         ("Add", dict(MASKED, value=.3, invert_mask=True, mix=.5)),
         (ofx_id("AddPlugin"), {"value": rgba(.3), "maskInvert": 1,
                                "mix": .5}),
         nuke_inputs=["ramp", "mask_wide"],
         clips={"Source": "ramp", "Mask": "mask_wide"}),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Add and Gamma: a different default by design (maintainer's
        # decision, 2026-12-11). The reference host's rule: both process R,
        # G, B and A by default, so Add 0.1 adds 0.1 to alpha and Gamma 0.5
        # applies to alpha. Ours leave alpha unchanged by default: on a
        # premultiplied image, scaling all four channels together (Multiply)
        # is a fade, but adding to alpha or bending it with a gamma changes
        # the coverage, which is rarely what compositing wants. Process A
        # does it ("Add 0.1 alpha processed", "Gamma 0.5, alpha processed"
        # pass). Add: all 1024 compared pixels differ, by 0.1 on alphas from
        # -0.5 to 1.54, so its twin bounds the value only.
        # Gamma: 704 of the 1024 differ, every one whose alpha the gamma
        # changes; the other 320 have an alpha of 1 or of 0 or less, which
        # both leave unchanged.
        ("Add 0.1, alpha (all channels)", value_twin(0.11))],
}
