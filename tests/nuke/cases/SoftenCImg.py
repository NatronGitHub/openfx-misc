"""The compatibility cases of SoftenCImg (net.sf.cimg.CImgSoften)."""

from cases.common import CIMG, DOCUMENTED, case, twin

CASES = []

CASES += [
    case("Soften defaults on the checker", ("Soften", {}),
         (CIMG + "CImgSoften", {}), input="checker", channels="rgb",
         tolerance=1e-5),
    # The 3x3 kernel in its box (see SharpenCImg.py): the whole image (a
    # documented edge difference, below) and the box alone, where both
    # agree (test_param_ranges probes Minimum and Maximum with it)
    case("Soften defaults on the kernel", ("Soften", {}),
         (CIMG + "CImgSoften", {}), input="kernel", channels="rgb",
         tolerance=1e-5),
    case("Soften defaults on the kernel box", ("Soften", {}),
         (CIMG + "CImgSoften", {}), input="kernel", region=(14, 14, 17, 17),
         channels="rgb", tolerance=1e-5),
    case("Soften minimum -10, maximum 10",
         ("Soften", {"minimum": -10, "maximum": 10}),
         (CIMG + "CImgSoften", {"minimum": -10, "maximum": 10}),
         input="impulse", channels="rgb", tolerance=1e-5),
    case("Soften minimum 0.2, maximum 0.7",
         ("Soften", {"minimum": .2, "maximum": .7}),
         (CIMG + "CImgSoften", {"minimum": .2, "maximum": .7}),
         input="checker", channels="rgb", tolerance=1e-5),
    # Quality: reduced by 3 (see SharpenCImg.py)
    case("Soften size 40, default Quality", ("Soften", {"size": 40}),
         (CIMG + "CImgSoften", {"size": [40, 40]}), input="checker",
         channels="rgb", tolerance=1e-5),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Edges, as in SharpenCImg.py: the 112 pixels around the box differ,
        # by up to 9.
        ("Soften defaults on the kernel", twin(114, 9.1))],
}
