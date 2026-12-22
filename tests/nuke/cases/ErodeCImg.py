"""The compatibility cases of ErodeCImg (net.sf.cimg.CImgErode)."""

from cases.common import CIMG, MASKED, case

CASES = []

CASES += [
    case("Dilate size -1 (ErodeCImg 1)", ("Dilate", {"size": -1}),
         (CIMG + "CImgErode", {"size": [1, 1]}), input="checker",
         channels="rgba"),
    case("Dilate size -0.5 (ErodeCImg 0.5)", ("Dilate", {"size": -.5}),
         (CIMG + "CImgErode", {"size": [.5, .5]}), input="hash",
         channels="rgba"),
    # the weight mask x Mix is clamped to [0, 1] (#557)
    case("Dilate size -1 (ErodeCImg 1), mask -0.5 to 1.5",
         ("Dilate", dict(MASKED, size=-1)),
         (CIMG + "CImgErode", {"size": [1, 1]}),
         nuke_inputs=["checker", "mask_beyond"],
         clips={"Source": "checker", "Mask": "mask_beyond"},
         channels="rgba"),
    case("Dilate size -1.5 (ErodeCImg 1.5)", ("Dilate", {"size": -1.5}),
         (CIMG + "CImgErode", {"size": [1.5, 1.5]}), input="hash",
         channels="rgba"),
    # The reference's "Erode (fast)" menu entry creates a Dilate with its
    # defaults (size 0): ErodeCImg's default is 0 too.
    case("ErodeCImg defaults (Erode (fast): Dilate defaults)", ("Dilate", {}),
         (CIMG + "CImgErode", {}), input="checker", channels="rgba"),
]
