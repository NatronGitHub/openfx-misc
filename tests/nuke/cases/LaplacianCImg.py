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
]
