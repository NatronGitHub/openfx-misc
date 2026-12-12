"""The compatibility cases of DilateCImg (net.sf.cimg.CImgDilate)."""

from cases.common import CIMG, case

CASES = []

CASES += [
    case("Dilate size 1 (DilateCImg 1)", ("Dilate", {"size": 1}),
         (CIMG + "CImgDilate", {"size": [1, 1]}), input="impulse",
         channels="rgba"),
    # Version 3: fractional sizes in canonical units, as in the reference:
    # each radius is the size (x: divided by the PAR) rounded half away from
    # 0, e.g. 1.5 is a radius of 1 in x (1.5 / PAR = 1.41) and 2 in y, and
    # 0.5 is 0 in x and 1 in y.
    case("Dilate size 1.5 (DilateCImg 1.5)", ("Dilate", {"size": 1.5}),
         (CIMG + "CImgDilate", {"size": [1.5, 1.5]}), input="impulse",
         channels="rgba"),
    case("Dilate size 2.5 (DilateCImg 2.5)", ("Dilate", {"size": 2.5}),
         (CIMG + "CImgDilate", {"size": [2.5, 2.5]}), input="impulse",
         channels="rgba"),
    case("Dilate size 0.5 (DilateCImg 0.5)", ("Dilate", {"size": .5}),
         (CIMG + "CImgDilate", {"size": [.5, .5]}), input="impulse",
         channels="rgba"),
    case("Dilate size 2, 0.75 (DilateCImg 2, 0.75)",
         ("Dilate", {"size": [2, .75]}),
         (CIMG + "CImgDilate", {"size": [2, .75]}), input="hash",
         channels="rgba"),
    case("Dilate size -1, 2 (DilateCImg -1, 2)",
         ("Dilate", {"size": [-1, 2]}),
         (CIMG + "CImgDilate", {"size": [-1, 2]}), input="hash",
         channels="rgba"),
    # Version 3 filters premultiplied inputs as they are (no unpremult).
    case("Dilate size 1.5 on premultiplied input (DilateCImg 1.5)",
         ("Dilate", {"size": 1.5}),
         (CIMG + "CImgDilate", {"size": [1.5, 1.5]}), input="premult",
         channels="rgba"),
    case("Dilate defaults (DilateCImg defaults)", ("Dilate", {}),
         (CIMG + "CImgDilate", {}), input="impulse", channels="rgba"),
]
