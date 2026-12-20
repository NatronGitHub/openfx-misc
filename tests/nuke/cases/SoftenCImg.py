"""The compatibility cases of SoftenCImg (net.sf.cimg.CImgSoften)."""

from cases.common import CIMG, case

CASES = []

CASES += [
    case("Soften defaults on the checker", ("Soften", {}),
         (CIMG + "CImgSoften", {}), input="checker", channels="rgb",
         tolerance=1e-5),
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
