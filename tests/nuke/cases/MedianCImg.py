"""The compatibility cases of MedianCImg (net.sf.cimg.CImgMedian)."""

from cases.common import CIMG, case

CASES = []

CASES += [
    # MedianCImg 3: the size is a radius per axis, rounded half up, default
    # 3 (a 7x7 box), with the edge pixels repeated, as in the reference.
    case("Median defaults (MedianCImg defaults)", ("Median", {}),
         (CIMG + "CImgMedian", {}), input="hash", channels="rgba",
         nuke_par=1),
    case("Median size 1 (MedianCImg 1)", ("Median", {"size": 1}),
         (CIMG + "CImgMedian", {"size": [1, 1]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 5 (MedianCImg 5)", ("Median", {"size": 5}),
         (CIMG + "CImgMedian", {"size": [5, 5]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 2.5 (MedianCImg 2.5)", ("Median", {"size": 2.5}),
         (CIMG + "CImgMedian", {"size": [2.5, 2.5]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 3, 1 (MedianCImg 3, 1)", ("Median", {"size": [3, 1]}),
         (CIMG + "CImgMedian", {"size": [3, 1]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 0 (MedianCImg 0)", ("Median", {"size": 0}),
         (CIMG + "CImgMedian", {"size": [0, 0]}), input="hash",
         channels="rgb", nuke_par=1),
    # With non-square pixels too, the radius is in pixels, in x and y.
    case("Median size 3, PAR 1.07 (MedianCImg 3)", ("Median", {}),
         (CIMG + "CImgMedian", {}), input="hash", channels="rgb"),
    case("Median size 2.5, PAR 1.07 (MedianCImg 2.5)",
         ("Median", {"size": 2.5}),
         (CIMG + "CImgMedian", {"size": [2.5, 2.5]}), input="hash",
         channels="rgb"),
    case("Median defaults on premultiplied input (MedianCImg defaults)",
         ("Median", {"channels": "rgba"}),
         (CIMG + "CImgMedian", {"NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba"),
]
