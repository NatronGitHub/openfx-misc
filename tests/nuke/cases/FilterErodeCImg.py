"""The compatibility cases of FilterErodeCImg (net.sf.cimg.CImgFilterErode)."""

from cases.common import CIMG, case

CASES = []

# the plug-in compared with the reference's weighted-structuring-element erode
FILTER_ERODE = CIMG + "CImgFilterErode"

# A minimum (erode, positive size) or maximum (dilate) over a weighted
# structuring element of width 2|size|+1 per axis; the alpha channel only by
# default (the "defaults" cases), all four channels in the others.
_FE_RGBA = {"NatronOfxParamProcessR": 1, "NatronOfxParamProcessG": 1,
            "NatronOfxParamProcessB": 1}


def _filter_erode(name, size, image, nuke_filter=None):
    """A FilterErodeCImg case on all channels (size: one value or (x, y))."""
    knobs = {"channels": "rgba", "size": list(size)
             if isinstance(size, tuple) else size}
    params = dict(_FE_RGBA, size=list(size) if isinstance(size, tuple)
                  else [size, size])
    if nuke_filter:
        knobs["filter"] = nuke_filter
        params["filter"] = nuke_filter.capitalize()
    return case(name, ("FilterErode", knobs), (FILTER_ERODE, params),
                input=image, channels="rgba")


CASES += [
    case("FilterErode defaults (FilterErodeCImg defaults)",
         ("FilterErode", {}), (FILTER_ERODE, {}), input="mask",
         channels="rgba"),
    case("FilterErode defaults on a checker (FilterErodeCImg defaults)",
         ("FilterErode", {}), (FILTER_ERODE, {}), input="checker",
         channels="rgba"),
] +     [
    _filter_erode("FilterErode %s size %s (FilterErodeCImg)" % (_f, _s), _s,
                  "hash", _f)
    for _f in ("box", "triangle", "quadratic", "gaussian")
    for _s in (1, -1.5, .5)
] + [
    _filter_erode("FilterErode box size -2.5 on the impulse", -2.5,
                  "impulse"),
    _filter_erode("FilterErode gaussian size 3 on the mask", 3, "mask",
                  "gaussian"),
    # values outside [0, 1]
    _filter_erode("FilterErode quadratic size 1 on the checker", 1,
                  "checker", "quadratic"),
    _filter_erode("FilterErode triangle size -1 on the checker", -1,
                  "checker", "triangle"),
    _filter_erode("FilterErode size 1, 2 (FilterErodeCImg 1, 2)", (1, 2),
                  "hash"),
    # different signs: the y pass first
    _filter_erode("FilterErode dilate x 1, erode y 2", (-1, 2), "hash"),
    _filter_erode("FilterErode gaussian size 2, -0.5", (2, -.5), "hash",
                  "gaussian"),
    # a size of 0 erodes with a width of 1 (Quadratic, Gaussian: not nothing)
    _filter_erode("FilterErode gaussian size 0", 0, "hash", "gaussian"),
    _filter_erode("FilterErode quadratic size 0, 1", (0, 1), "hash",
                  "quadratic"),
    _filter_erode("FilterErode size 1 on premultiplied input", 1,
                  "premult"),
]

CASES += [
    case("FilterErode size 0 (FilterErodeCImg size 0)",
         ("FilterErode", {"size": 0}),
         (FILTER_ERODE, {"size": [0, 0]}), input="mask", channels="rgba"),
]
