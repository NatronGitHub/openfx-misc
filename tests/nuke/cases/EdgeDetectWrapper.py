"""The compatibility cases of EdgeDetectWrapper (eu.cimg.EdgeDetectWrapper).

The node that the reference's menu creates for EdgeDetect: a blur (Blur,
size blursize, quality blurquality), the edge detection (EdgeDetect,
with its threshold), then an erosion, which renders as Erode (blur) with
blur 0 and quality 15, but with sizes (erodesize in pixels, -1) (see
KNOWN). Ours runs the code of BlurCImg 5, EdgeDetectCImg 5 and
ErodeBlurCImg 5 for these stages (#598), with sizes (erodesize,
erodesize).
"""

from cases.common import DOCUMENTED, EDGE_ALPHA_ONLY, IMAGES, case, twin

CASES = []

_ID = "eu.cimg.EdgeDetectWrapper"


def _steps(x, y):
    """The "edw_steps" image."""
    v = (.45 if y < 16 else .0375) if x >= 16 else 0.
    return v, v, v, 1.


# A grey step at x = 16, of 0.45 below y = 16 and 0.0375 above, opaque:
# Sobel edges (Sum of R, G and B) of 5.4 and 0.45 on columns 15 and 16, one
# past the slider of Threshold (0 to 5), one under a tenth of it (the probe
# case of Threshold, test_param_ranges).
IMAGES["edw_steps"] = {
    "nuke": ("x >= 16 ? (y < 16 ? 0.45 : 0.0375) : 0",) * 3 + ("1",),
    "py": _steps,
}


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
    # the probe case of Threshold (test_param_ranges): one pixel of each
    # edge of "edw_steps" (column 15, rows 3 and 28), far from where the two
    # meet, which the dilation fills on both sides whatever its geometry
    # (see KNOWN)
    _dilated("sobel, two edges, one pixel of each", {}, {},
             input="edw_steps", region=(15, 3, 16, 32, 25)),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
#
# The reference's erosion. Rendered black-box, the menu node's edges render
# as those of Erode (blur) (Blur 0, Quality 15) with sizes (Erode Size in
# pixels, -1): the x size is not divided by the pixel aspect ratio, and the
# y size dilates by 1 pixel whatever Erode Size, with Erode (blur)'s
# per-axis rules (ErodeBlur.py): sizes of different signs keep the larger
# one in pixels and raise the other axis to 0.2 pixel, and the thresholds
# of a radius up to 1 have no continuity term at 1. The evidence: the edges
# of a single-pixel impulse, dilated by Erode Size -0.5, -1, -1.5 and -2,
# fit radii of (0.5, 1), (1, 1), (1.5, 1) and (2, 1) pixels within 3e-7
# (square pixels); on stripes and on the checker, the renders at a pixel
# aspect ratio of 768/720 are those at 1 (Erode Size -1, -2 and 2); and a
# test build of ours with that geometry (not committed) matches every
# case of this file at 1e-4, Erode Size 0 (the defaults), 1.5 and 2, and
# the pre-blur above Blur Quality included (with our pre-blur: the reduced
# pre-blur matches, as BlurCImg's does). It is a defect: Erode Size does
# not set the y size (at 0 the edges still dilate by 1 pixel along y, and
# at 1.5 and 2 they erode along y by only 0.2 pixel), and the x size
# ignores the pixel aspect ratio that the pre-blur, like Blur and Erode
# (blur), applies.
# Ours erodes by Erode Size along both axes (x divided by the pixel aspect
# ratio), as ErodeBlurCImg does. The cases that dilate by 1 pixel (Erode Size
# -1) differ only where the edges are not saturated: the corners of the
# format, and everywhere after the pre-blur. Their twins allow those pixels,
# each within a bound.
KNOWN = {
    DOCUMENTED: [
        # Erode Size 0 (the default): ours leaves the edges unchanged, as
        # the param says (values above 1 included). The reference renders
        # as an x size of 0.2 pixel and a dilation by 1 pixel along y (see
        # above), so that a uniform 0.5 edge becomes 0.939 (0.886 and
        # 0.522 at the borders), wider along y than along x (on the grey
        # checker, 3 rows above an edge row get 0.992, 0.114, 0.003; 1
        # column beside an edge column gets 0.427), clamped to [0, 1]. All
        # 1024 pixels differ (by up to 13 on the checker, 0.866 on the
        # hues), so no twin: the other cases set an Erode Size on both
        # sides.
        ("EdgeDetectWrapper defaults", None),
        ("EdgeDetectWrapper defaults on hues", None),
        # The erosion's geometry (see above), at the corners of the format
        # where the edges of these images are not saturated: 4 pixels (8
        # with Erode Size 2, 12 on the grey checker), by up to 0.0397,
        # 0.0258, 0.0243, 0.0449, 0.243, 0.108 and 0.923 (case order).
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
        # The erosion's geometry after the pre-blur above Blur Quality (on a
        # reduced image, by 3 along both axes), whose edges are weaker: 600
        # of 1024 pixels differ, by up to 0.0307 (blursize 40), and 716, by
        # up to 0.0427 (blursize 10, Blur Quality 4).
        ("EdgeDetectWrapper blursize 40 (quality 15), erodesize -1",
         twin(606, 0.031)),
        ("EdgeDetectWrapper blursize 10, blurquality 4, erodesize -1",
         twin(724, 0.043)),
    ],
}
