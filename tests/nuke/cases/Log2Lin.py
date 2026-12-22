"""The compatibility cases of Log2Lin (net.sf.openfx.Log2Lin)."""

from cases.common import DOCUMENTED, HEIGHT, WIDTH, case, ofx_id

CASES = []

CASES += [
    # Code values above 1023 give huge values: only up to 1.
    case("Log2Lin defaults", ("Log2Lin", {}), (ofx_id("Log2Lin"), {}),
         input="ramp", region=(0, 0, 16, 19), tolerance=1e-3),
    case("Log2Lin lin2log", ("Log2Lin", {"operation": "lin2log"}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log"}), input="ramp",
         tolerance=1e-4),
    case("Log2Lin lin2log, positive values",
         ("Log2Lin", {"operation": "lin2log"}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log"}), input="ramp",
         region=(8, 7, 24, HEIGHT), tolerance=1e-4),
    # Gamma 0.01: the code values above 877 overflow the float range, +inf
    # on both sides (#661); relative, since the result multiplies the float
    # rounding of the input by about 470.
    case("Log2Lin gamma 0.01, greys from 0.86",
         ("Log2Lin", {"gamma": .01}),
         (ofx_id("Log2Lin"), {"gamma": [.01] * 3}),
         input="grey_ramp", region=(0, 22, WIDTH, HEIGHT), channels="rgb",
         tolerance=1e-4, relative="rgb"),
    # With (Un)premult, the alpha is left unchanged, and the colour is
    # multiplied back by the input alpha (Log2Lin 2,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414); alpha
    # from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the colour
    # processed as it is where it is 1 or more. Lin to Log only on the
    # positive colours (x from 9 to 20).
    case("Log2Lin lin2log unpremult by alpha, alpha outside [0, 1]",
         ("Log2Lin", {"operation": "lin2log", "unpremult": "rgba.alpha"}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log", "premult": 1}),
         input="Aa", region=(9, 0, 21, HEIGHT), channels="rgba",
         tolerance=1e-4),
    case("Log2Lin lin2log invert unpremult by alpha, alpha outside [0, 1]",
         ("Log2Lin", {"operation": "lin2log", "unpremult": "rgba.alpha",
                      "invert_unpremult": True}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log", "premult": 1,
                              "premultInvert": 1}),
         input="Aa", region=(9, 0, 21, HEIGHT), channels="rgba",
         tolerance=1e-4),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Lin to Log of 0 or less: the reference gives -inf, ours a finite
        # value (608 of the 1024 compared pixels): ours clamps the argument
        # of the logarithm to 1e-10, as its description says (with the
        # default Black, White and Gamma, about -2.263 for the inputs below
        # about -0.0109), so that a log-encoded image holds no infinite
        # value that would turn into NaN downstream: a difference by
        # design. The twin counts those as equal ("nuke_inf_finite"), so a
        # NaN or an infinite value of ours still fails, and the other pixels
        # match at the tolerance (to 6e-8; "Log2Lin lin2log, positive
        # values"). On those 608 pixels the twin checks only that ours is
        # finite, not its value.
        ("Log2Lin lin2log", {"nuke_inf_finite": True})],
}
