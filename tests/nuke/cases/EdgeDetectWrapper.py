"""The compatibility cases of EdgeDetectWrapper (eu.cimg.EdgeDetectWrapper).

The node that the reference's menu creates for EdgeDetect: a blur (Blur,
size blursize, quality blurquality), the edge detection (EdgeDetect,
with its threshold), then an erosion (Erode (blur), size erodesize, blur
0, quality 15). Ours runs the code of BlurCImg 5, EdgeDetectCImg 5 and
ErodeBlurCImg 5 for these stages (#598).
"""

from cases.common import DOCUMENTED, EDGE_ALPHA_ONLY, case, twin

CASES = []

_ID = "eu.cimg.EdgeDetectWrapper"

# The issues of the two differences whose cause is not established yet.
ISSUE_CORNERS = 688
ISSUE_PREBLUR = 689


def _edw(name, nuke, ofx, **kwargs):
    """A case of EdgeDetectWrapper, RGBA compared, tolerance 1e-4."""
    kwargs.setdefault("input", "checker")
    kwargs.setdefault("channels", "rgba")
    kwargs.setdefault("tolerance", 1e-4)
    return case("EdgeDetectWrapper " + name, ("EdgeDetectWrapper", nuke),
                (_ID, ofx), **kwargs)


_ALPHA = {"channels": "rgba.alpha"}


def _dilated(name, nuke, ofx, **kwargs):
    """A case with Erode Size -1 (a dilation by 1 pixel) on both sides:
    the reference's Erode Size 0 is not an identity (see KNOWN)."""
    return _edw(name + ", erodesize -1", dict(nuke, erodesize=-1),
                dict(ofx, erodeSize=-1), **kwargs)


CASES += [
    # --- The defaults (Sobel, R, G and B into alpha, no blur, no erosion)
    _edw("defaults", {}, {}),
    _edw("defaults on hues", {}, {}, input="hues"),
    # --- The edge detection, as EdgeDetect, then a dilation by 1 pixel
    _dilated("sobel", {}, {}),
    _dilated("sobel on hues", {}, {}, input="hues"),
    _dilated("prewitt", {"edgedetector": "prewitt"}, {"filter": "Prewitt"}),
    _dilated("sobel, threshold 1.5 on hues", {"threshold": 1.5},
             {"threshold": 1.5}, input="hues"),
    _dilated("sobel, red only", {"channels": "rgba.red"},
             {"NatronOfxParamProcessG": 0, "NatronOfxParamProcessB": 0},
             input="hues"),
    _dilated("sobel, grey checker, alpha", _ALPHA, EDGE_ALPHA_ONLY,
             input="greychecker"),
    # --- The pre-blur (Blur's Gaussian; x in canonical units on our side)
    _dilated("blursize 2", {"blursize": 2}, {"blurSize": [2, 2]}),
    _dilated("blursize 3.5, prewitt",
             {"blursize": 3.5, "edgedetector": "prewitt"},
             {"blurSize": [3.5, 3.5], "filter": "Prewitt"}),
    _dilated("blursize 4,1", {"blursize": [4, 1]}, {"blurSize": [4, 1]}),
    _dilated("blursize 6 on hues", {"blursize": 6}, {"blurSize": [6, 6]},
             input="hues"),
    # above the Quality: the blur on a reduced image, by odd factors (3
    # along both axes: 40/15 and 37.5/15; 10/4 and 9.4/4)
    _dilated("blursize 40 (quality 15)", {"blursize": 40},
             {"blurSize": [40, 40]}),
    _dilated("blursize 10, blurquality 4",
             {"blursize": 10, "blurquality": 4},
             {"blurSize": [10, 10], "blurQuality": 4}),
    # --- The post-erosion (Erode (blur): radii above 1 pixel, clamped to
    # [0, 1]); a dilation and an erosion of the alpha edge matte
    _edw("erodesize -1.5", {"erodesize": -1.5}, {"erodeSize": -1.5}),
    _edw("erodesize 2", {"erodesize": 2}, {"erodeSize": 2}),
    _edw("erodesize -3, grey checker, alpha", dict(_ALPHA, erodesize=-3),
         dict(EDGE_ALPHA_ONLY, erodeSize=-3), input="greychecker"),
    _edw("erodesize 1.5 on hues", {"erodesize": 1.5}, {"erodeSize": 1.5},
         input="hues"),
    # --- The order: the threshold of the edge detection, then the erosion
    # (on the hues, 1.87 inside and 0.93 on the borders: the borders go
    # before the dilation)
    _edw("threshold 1.5, erodesize -2 on hues",
         {"threshold": 1.5, "erodesize": -2},
         {"threshold": 1.5, "erodeSize": -2}, input="hues"),
    _edw("blursize 2, threshold 0.5, erodesize 1.5",
         {"blursize": 2, "threshold": .5, "erodesize": 1.5},
         {"blurSize": [2, 2], "threshold": .5, "erodeSize": 1.5}),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Erode Size 0 (the default): ours leaves the edges unchanged, as
        # the param says (values above 1 included). The reference's wrapper
        # still dilates the edge matte at 0 and clamps it to [0, 1], though
        # its Erode (blur) at Size 0 is an identity and the wrapper at Erode
        # Size -1 gives our output at -1 (the "erodesize -1" cases): a
        # uniform 0.5 edge becomes 0.939 (0.886 and 0.522 at the borders),
        # wider along y than along x (on the grey checker, 3 rows above an
        # edge row get 0.992, 0.114, 0.003; 1 column beside an edge column
        # gets 0.427). All 1024 pixels differ (by up to 13 on the checker,
        # 0.866 on the hues), so no twin: the other cases set Erode Size -1
        # on both sides.
        ("EdgeDetectWrapper defaults", None),
        ("EdgeDetectWrapper defaults on hues", None),
    ],
    # The corners of the format: with an erosion or a dilation, the
    # reference's chain gives other values at the four corner pixels (and
    # their neighbours, for the larger sizes) than an erosion of the edges
    # with the nearest pixel repeated outside the image, which ours does
    # there as ErodeBlur does; the bare EdgeDetect and Erode (blur) match
    # ours at the corners. Measured: 4 pixels (8 with Erode Size 2, 12 on
    # the grey checker), by up to 0.0397, 0.0258, 0.0243, 0.0449, 0.243,
    # 0.108 and 0.923 (case order). The twins allow those pixels, each
    # within a bound.
    ISSUE_CORNERS: [
        ("EdgeDetectWrapper sobel, erodesize -1", twin(6, 0.040)),
        ("EdgeDetectWrapper prewitt, erodesize -1", twin(6, 0.026)),
        ("EdgeDetectWrapper sobel, threshold 1.5 on hues, erodesize -1",
         twin(6, 0.025)),
        ("EdgeDetectWrapper sobel, grey checker, alpha, erodesize -1",
         twin(14, 0.046)),
        ("EdgeDetectWrapper erodesize 2", twin(10, 0.25)),
        ("EdgeDetectWrapper threshold 1.5, erodesize -2 on hues",
         twin(6, 0.11)),
        ("EdgeDetectWrapper blursize 2, threshold 0.5, erodesize 1.5",
         twin(6, 0.93)),
    ],
    # The pre-blur above Blur Quality (on a reduced image, by 3 along both
    # axes): 600 of 1024 pixels differ, by up to 0.0307 (blursize 40), and
    # 716, by up to 0.0427 (blursize 10, Blur Quality 4), after the edge
    # detection and the dilation. BlurCImg alone matches the reference's
    # Blur at 1e-5 on the same checker, with the same sizes and factors
    # ("Blur size 40, default Quality, gaussian, checker" and "Blur size 10,
    # Quality 4, gaussian, checker", BlurCImg.py), so the reduced blur on
    # its own is not the cause. The twins allow those pixels, each within a
    # bound.
    ISSUE_PREBLUR: [
        ("EdgeDetectWrapper blursize 40 (quality 15), erodesize -1",
         twin(606, 0.031)),
        ("EdgeDetectWrapper blursize 10, blurquality 4, erodesize -1",
         twin(724, 0.043)),
    ],
}

# The titles of its issues (xfail reasons).
ISSUES = {
    ISSUE_CORNERS: "EdgeDetectWrapper: the format corners differ with an "
                   "erosion",
    ISSUE_PREBLUR: "EdgeDetectWrapper: the reduced pre-blur differs though "
                   "Blur matches",
}
