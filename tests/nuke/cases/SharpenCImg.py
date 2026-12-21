"""The compatibility cases of SharpenCImg (net.sf.cimg.CImgSharpen)."""

from cases.common import CIMG, DOCUMENTED, case, twin

CASES = []

CASES += [
    # Sharpen and Soften: RGB (SharpenCImg and SoftenCImg leave alpha
    # alone by default); the edges are repeated on both sides.
    case("Sharpen defaults on the checker", ("Sharpen", {}),
         (CIMG + "CImgSharpen", {}), input="checker", channels="rgb",
         tolerance=1e-5),
    # The 3x3 kernel in its box, whose differences from its blur exceed 1,
    # so that a Minimum or a Maximum above 1 changes the render: the whole
    # image (a documented edge difference, below) and the box alone, where
    # both agree (test_param_ranges probes Minimum and Maximum with it)
    case("Sharpen defaults on the kernel", ("Sharpen", {}),
         (CIMG + "CImgSharpen", {}), input="kernel", channels="rgb",
         tolerance=1e-5),
    case("Sharpen defaults on the kernel box", ("Sharpen", {}),
         (CIMG + "CImgSharpen", {}), input="kernel", region=(14, 14, 17, 17),
         channels="rgb", tolerance=1e-5),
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
    # Quality (Blur 5's): above a size of Quality pixels the blur runs on a
    # reduced image, here by an odd factor (3 at size 40, Quality 15; 5 at
    # size 20, Quality 4); an even factor is the documented #543 case below.
    case("Sharpen size 40, default Quality", ("Sharpen", {"size": 40}),
         (CIMG + "CImgSharpen", {"size": [40, 40]}), input="checker",
         channels="rgb", tolerance=1e-5),
    case("Sharpen size 20, Quality 4",
         ("Sharpen", {"size": 20, "quality": 4}),
         (CIMG + "CImgSharpen", {"size": [20, 20], "quality": 4}),
         input="checker", channels="rgb", tolerance=1e-5),
    case("Sharpen size 24, default Quality, box",
         ("Sharpen", {"size": 24, "filter": "box"}),
         (CIMG + "CImgSharpen", {"size": [24, 24], "filter": "Box"}),
         input="checker", channels="rgb", tolerance=1e-5),
    # the Triangle filter sampled at the pixels (Blur 5's), not reduced
    case("Sharpen size 6, triangle",
         ("Sharpen", {"size": 6, "filter": "triangle"}),
         (CIMG + "CImgSharpen", {"size": [6, 6], "filter": "Triangle"}),
         input="checker", channels="rgb", tolerance=1e-5),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # The reduced blur with an even factor (#543, see BlurCImg.py): size
        # 24, Quality 15, reduced by 2. Measured: 632 of 1024 pixels differ,
        # by up to 0.0332.
        ("Sharpen size 24, default Quality, box", twin(640, 0.034)),
        # Edges (#318, the note is in cases/Transform.py): the reference's
        # output covers the kernel's box grown by 4 pixels, and matches a
        # filter of the box with its edge pixels repeated around it; ours
        # keeps the box and filters it against black. The 108 pixels
        # around the box differ, by up to 10 (inside it, both
        # agree within 1e-6: "Sharpen defaults on the kernel box").
        ("Sharpen defaults on the kernel", twin(110, 11))],
}
