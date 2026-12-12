"""The compatibility cases of SharpenCImg (net.sf.cimg.CImgSharpen)."""

from cases.common import CIMG, case

CASES = []

CASES += [
    # Sharpen and Soften: RGB (SharpenCImg and SoftenCImg leave alpha
    # alone by default); the edges are repeated on both sides.
    case("Sharpen defaults on the checker", ("Sharpen", {}),
         (CIMG + "CImgSharpen", {}), input="checker", channels="rgb",
         tolerance=1e-5),
    case("Sharpen defaults, values in [0, 1]", ("Sharpen", {}),
         (CIMG + "CImgSharpen", {}), input="mask", channels="rgb",
         tolerance=1e-5),
    # The difference is 0 away from the impulse: with a negative Minimum,
    # a flat area whose difference rounds to +-1e-8 would get +-10.
    case("Sharpen minimum -10, maximum 10",
         ("Sharpen", {"minimum": -10, "maximum": 10}),
         (CIMG + "CImgSharpen", {"minimum": -10, "maximum": 10}),
         input="impulse", channels="rgb", tolerance=1e-5),
    case("Sharpen minimum 0.2, maximum 0.7",
         ("Sharpen", {"minimum": .2, "maximum": .7}),
         (CIMG + "CImgSharpen", {"minimum": .2, "maximum": .7}),
         input="checker", channels="rgb", tolerance=1e-5),
    # A negative Maximum gives a change of -Maximum against the sign of the
    # difference; a negative Minimum adds -Minimum to its magnitude.
    case("Sharpen maximum -0.2", ("Sharpen", {"maximum": -.2}),
         (CIMG + "CImgSharpen", {"maximum": -.2}), input="hash",
         channels="rgb", tolerance=1e-5),
    case("Sharpen minimum -0.1, maximum 0.3",
         ("Sharpen", {"minimum": -.1, "maximum": .3}),
         (CIMG + "CImgSharpen", {"minimum": -.1, "maximum": .3}),
         input="hash", channels="rgb", tolerance=1e-5),
    case("Sharpen maximum 0", ("Sharpen", {"maximum": 0}),
         (CIMG + "CImgSharpen", {"maximum": 0}), input="hash",
         channels="rgb", tolerance=1e-5),
    case("Sharpen amount 2, size 6",
         ("Sharpen", {"amount": 2, "size": 6}),
         (CIMG + "CImgSharpen", {"amount": 2, "size": [6, 6]}),
         input="checker", channels="rgb", tolerance=1e-5),
]
