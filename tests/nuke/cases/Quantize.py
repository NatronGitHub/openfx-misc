"""The compatibility cases of Quantize (net.sf.openfx.Quantize)."""

from cases.common import DOCUMENTED, case, ofx_id

CASES = []

CASES += [
    case("Posterize (Quantize) defaults", ("Posterize", {}),
         (ofx_id("Quantize"), {}), input="ramp"),
    # With (Un)premult, alpha is left out even if A is checked, and the
    # colour is multiplied back by the input alpha (Quantize 2,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    # (7 colours: the levels of the default 16 fall on the colours of the
    # image, multiples of 1/16, where a rounding of the unpremult picks one
    # level or the other)
    case("Posterize (Quantize) unpremult by alpha, A checked",
         ("Posterize", {"unpremult": "rgba.alpha", "Colors": 7,
                        "channels": "rgba"}),
         (ofx_id("Quantize"), {"premult": 1, "colors": 7,
                               "NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba"),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("Posterize (Quantize) unpremult by alpha, alpha outside [0, 1]",
         ("Posterize", {"unpremult": "rgba.alpha"}),
         (ofx_id("Quantize"), {"premult": 1}), input="Aa", channels="rgba"),
    case("Posterize (Quantize) invert unpremult by alpha, alpha outside "
         "[0, 1]",
         ("Posterize", {"unpremult": "rgba.alpha",
                        "invert_unpremult": True}),
         (ofx_id("Quantize"), {"premult": 1, "premultInvert": 1}),
         input="Aa", channels="rgba"),
    # Colors 0 of an infinite colour, (inf, 0.5, 0.25) from the (Un)premult
    # of a tiny alpha: the reference renders NaN in red in all 16 pixels,
    # ours 0, as for every finite value; green and blue are 0 on both
    # sides (the next case, which compares them). A NaN output is a defect,
    # not copied; no twin of red, since every compared pixel is NaN on the
    # reference side.
    case("Posterize (Quantize) colors 0, infinite red",
         ("Posterize", {"unpremult": "rgba.alpha", "Colors": 0}),
         (ofx_id("Quantize"), {"premult": 1, "colors": 0}),
         input="inf_red", region=(0, 0, 4, 4), channels="rgb",
         known=DOCUMENTED, twin=None),
    case("Posterize (Quantize) colors 0, infinite red, green and blue",
         ("Posterize", {"unpremult": "rgba.alpha", "Colors": 0}),
         (ofx_id("Quantize"), {"premult": 1, "colors": 0}),
         input="inf_red", region=(0, 0, 4, 4), channels="gb"),
]
