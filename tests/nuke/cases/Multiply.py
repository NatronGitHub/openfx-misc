"""The compatibility cases of Multiply (net.sf.openfx.MultiplyPlugin)."""

from cases.common import case, ofx_id, rgba

CASES = []

CASES += [
    case("Multiply defaults", ("Multiply", {}),
         (ofx_id("MultiplyPlugin"), {}), input="Aa", channels="rgba"),
    case("Multiply 2", ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2)}), input="ramp"),
    # Both process R, G, B and A by default (Multiply 3, #620), also where
    # alpha is 0 or less ("Aa": alpha from -0.5 to 1.44).
    case("Multiply 2, all channels", ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2)}), input="Aa",
         channels="rgba"),
    case("Multiply 2, alpha not processed",
         ("Multiply", {"value": 2, "channels": "rgb"}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2),
                                     "NatronOfxParamProcessA": 0}),
         input="Aa", channels="rgba"),
    # Both leave unpremult off by default, so that Value 0.5 fades a
    # premultiplied image.
    case("Multiply 0.5 on a premultiplied input",
         ("Multiply", {"value": .5}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(.5)}),
         input="premult", channels="rgba"),
    # With unpremult by alpha, both leave alpha unprocessed, though A is
    # checked: only the colours are multiplied, also where alpha is 0 or
    # less ("Aa", every row).
    case("Multiply 0.5 unpremult by alpha",
         ("Multiply", {"value": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(.5), "premult": 1,
                                     "NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba"),
    case("Multiply 0.5 unpremult by alpha, alpha <= 0",
         ("Multiply", {"value": .5, "unpremult": "rgba.alpha"}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(.5), "premult": 1,
                                     "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba"),
    # the same with Invert: the rule applies to 1 - alpha (the colour
    # processed as it is where alpha is 0 or less, black where it is 1 or
    # more; https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Multiply 0.5 invert unpremult by alpha, alpha outside [0, 1]",
         ("Multiply", {"value": .5, "unpremult": "rgba.alpha",
                       "invert_unpremult": True}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(.5), "premult": 1,
                                     "premultInvert": 1,
                                     "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba"),
]
