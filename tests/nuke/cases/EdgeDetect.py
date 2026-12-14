"""The compatibility cases of EdgeDetect (eu.cimg.EdgeDetect)."""

from cases.common import EDGE_ALPHA_ONLY, case

CASES = []

CASES += [
    # EdgeDetectCImg version 5 writes one edge matte into alpha and keeps
    # RGB by default, as the reference: the sum, over the processed
    # channels, of |gx| + |gy| (Sobel and Prewitt kernels not normalized).
    case("EdgeDetect defaults", ("EdgeDetect", {}),
         ("eu.cimg.EdgeDetect", {}), input="checker", channels="rgba",
         tolerance=1e-4),
    case("EdgeDetect sobel", ("EdgeDetect", {"edgedetector": "sobel"}),
         ("eu.cimg.EdgeDetect", {"filter": "Sobel"}), input="checker",
         channels="rgba", tolerance=1e-4),
    case("EdgeDetect prewitt", ("EdgeDetect", {"edgedetector": "prewitt"}),
         ("eu.cimg.EdgeDetect", {"filter": "Prewitt"}), input="checker",
         channels="rgba", tolerance=1e-4),
    case("EdgeDetect defaults on hues", ("EdgeDetect", {}),
         ("eu.cimg.EdgeDetect", {}), input="hues", channels="rgba",
         tolerance=1e-4),
    # on the hues, 1.87 inside and 0.93 on the borders: the borders go
    case("EdgeDetect sobel, threshold 1.5 on hues",
         ("EdgeDetect", {"edgedetector": "sobel", "threshold": 1.5}),
         ("eu.cimg.EdgeDetect", {"filter": "Sobel", "threshold": 1.5}),
         input="hues", channels="rgba", tolerance=1e-4),
    # Sum on a single channel (red), into alpha
    case("EdgeDetect sobel, red only",
         ("EdgeDetect", {"edgedetector": "sobel", "channels": "rgba.red"}),
         ("eu.cimg.EdgeDetect", {"NatronOfxParamProcessR": 1,
                                 "NatronOfxParamProcessG": 0,
                                 "NatronOfxParamProcessB": 0,
                                 "NatronOfxParamProcessA": 0,
                                 "filter": "Sobel"}),
         input="hues", channels="rgba", tolerance=1e-4),
    # TODO: a "simple" case, known=<the follow-up issue for a Laplacian
    # detector> once it is filed
    case("EdgeDetect sobel, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "sobel", "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Sobel")),
         input="greychecker", channels="rgba", tolerance=1e-4),
    case("EdgeDetect prewitt, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "prewitt",
                         "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Prewitt")),
         input="greychecker", channels="rgba", tolerance=1e-4),
    # the edges are 2: an edge equal to the threshold is kept
    case("EdgeDetect sobel, threshold 2, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "sobel", "threshold": 2,
                         "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Sobel",
                                     threshold=2)),
         input="greychecker", channels="rgba", tolerance=1e-4),
    case("EdgeDetect sobel, threshold 2.5, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "sobel", "threshold": 2.5,
                         "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Sobel",
                                     threshold=2.5)),
         input="greychecker", channels="rgba", tolerance=1e-4),
    # edges of several magnitudes, weak ones included (the probe case of
    # Threshold, test_param_ranges)
    case("EdgeDetect defaults on the bokeh kernel", ("EdgeDetect", {}),
         ("eu.cimg.EdgeDetect", {}), input="bokeh_kernel", channels="rgba",
         tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"filter": "edgedetector"}
