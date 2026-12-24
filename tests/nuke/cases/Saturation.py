"""The compatibility cases of Saturation (net.sf.openfx.SaturationPlugin)."""

from cases.common import DOCUMENTED, MASKED, SATURATION_TOLERANCE, case, ofx_id

CASES = []

CASES += [
    case("Saturation 0.5", ("Saturation", {"saturation": 0.5}),
         (ofx_id("SaturationPlugin"), {"saturation": 0.5}), input="ramp",
         tolerance=SATURATION_TOLERANCE),
    case("Saturation 2 on (.9, .1, .1)", ("Saturation", {"saturation": 2.}),
         (ofx_id("SaturationPlugin"), {"saturation": 2.}), input="red",
         tolerance=SATURATION_TOLERANCE),
    case("Saturation 2, hues",
         ("Saturation", {"saturation": 2.}),
         (ofx_id("SaturationPlugin"), {"saturation": 2.}),
         input="hues", tolerance=SATURATION_TOLERANCE),
    case("Saturation -1 (negative)", ("Saturation", {"saturation": -1.}),
         (ofx_id("SaturationPlugin"), {"saturation": -1.}),
         input="orange", tolerance=SATURATION_TOLERANCE),
    case("Saturation mode Maximum, 0.3",
         ("Saturation", {"saturation": .3, "mode": "Maximum"}),
         (ofx_id("SaturationPlugin"), {"saturation": .3,
                                       "luminanceMath": "Max"}),
         input="hues", tolerance=1e-4),
    # With (Un)premult, the colour is multiplied back by the input alpha
    # (Saturation 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414): alpha
    # from -0.5 to 1.44 ("Aa"), black where it is 0 or less, the colour
    # processed as it is where it is 1 or more; alpha is kept
    case("Saturation 0.5 unpremult by alpha, alpha outside [0, 1]",
         ("Saturation", {"saturation": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("SaturationPlugin"), {"saturation": .5, "premult": 1}),
         input="Aa", channels="rgba", tolerance=SATURATION_TOLERANCE),
    case("Saturation 0.5 invert unpremult by alpha, alpha outside [0, 1]",
         ("Saturation", {"saturation": .5, "unpremult": "rgba.alpha",
                         "invert_unpremult": True}),
         (ofx_id("SaturationPlugin"), {"saturation": .5, "premult": 1,
                                       "premultInvert": 1}),
         input="Aa", channels="rgba", tolerance=SATURATION_TOLERANCE),
    # An infinite colour from the (Un)premult of a tiny alpha: (inf, 0.5,
    # 0.25) gives +inf in every channel on both sides. The opposite
    # infinities (-inf, inf, 0.25): the reference renders NaN in red, green
    # and blue of all 16 pixels; ours gives the limit of the formula (its
    # luminance is +inf, green weighing more than red): -inf, +inf, +inf. A
    # NaN output is a defect, not copied; no twin, since every compared pixel
    # is NaN on the reference side.
    case("Saturation 0.5, infinite red",
         ("Saturation", {"saturation": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("SaturationPlugin"), {"saturation": .5, "premult": 1}),
         input="inf_red", region=(0, 0, 4, 4), channels="rgb"),
    case("Saturation 0.5, opposite infinities",
         ("Saturation", {"saturation": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("SaturationPlugin"), {"saturation": .5, "premult": 1}),
         input="inf_opposite", region=(0, 0, 4, 4), channels="rgb",
         known=DOCUMENTED, twin=None),
]

# A mask from -0.5 to 1.5 (#557): the weight mask x Mix is clamped to
# [0, 1], so the effect is not extrapolated where the mask is outside
# [0, 1] (none where it is 0 or less, all of it where it is 1 or more).
CASES += [
    case("Saturation 2, mask -0.5 to 1.5",
         ("Saturation", dict(MASKED, saturation=2.)),
         (ofx_id("SaturationPlugin"), {"saturation": 2.}),
         nuke_inputs=["hues", "mask_beyond"],
         clips={"Source": "hues", "Mask": "mask_beyond"},
         tolerance=SATURATION_TOLERANCE),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"luminanceMath": "mode"}
