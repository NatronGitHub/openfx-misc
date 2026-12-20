"""The compatibility cases of LaplacianCImg (net.sf.cimg.CImgLaplacian)."""

from cases.common import CIMG, case

CASES = []

CASES += [
    case("Laplacian size 3, tail", ("Laplacian", {"size": 3}),
         (CIMG + "CImgLaplacian", {"size": [3, 3]}),
         input="impulse", tolerance=1e-5),
    case("Laplacian defaults on the checker", ("Laplacian", {}),
         (CIMG + "CImgLaplacian", {}), input="checker", channels="rgb",
         tolerance=1e-5),
    # Quality: reduced by 3 and by 5 (see SharpenCImg.py)
    case("Laplacian size 40, default Quality", ("Laplacian", {"size": 40}),
         (CIMG + "CImgLaplacian", {"size": [40, 40]}), input="checker",
         channels="rgb", tolerance=1e-5),
    case("Laplacian size 20, Quality 4",
         ("Laplacian", {"size": 20, "quality": 4}),
         (CIMG + "CImgLaplacian", {"size": [20, 20], "quality": 4}),
         input="checker", channels="rgb", tolerance=1e-5),
]
