"""The compatibility cases of ColorMatrix (net.sf.openfx.ColorMatrixPlugin)."""

from cases.common import Script, case, ofx_id

CASES = []

CASES += [
    case("ColorMatrix identity (negatives)",
         ("ColorMatrix", {"matrix": Script("{1 0 0} {0 1 0} {0 0 1}")}),
         (ofx_id("ColorMatrixPlugin"), {}), input="ramp"),
    case("ColorMatrix Rec.709 to XYZ",
         ("ColorMatrix", {"matrix": Script(
             "{0.4124 0.3576 0.1805} {0.2126 0.7152 0.0722}"
             " {0.0193 0.1192 0.9505}")}),
         (ofx_id("ColorMatrixPlugin"), {
             "outputRed": [.4124, .3576, .1805, 0.],
             "outputGreen": [.2126, .7152, .0722, 0.],
             "outputBlue": [.0193, .1192, .9505, 0.]}),
         input="ramp", tolerance=1e-4),
    case("ColorMatrix invert",
         ("ColorMatrix", {"matrix": Script("{2 0 0} {0 1 0} {0 0 1}"),
                          "invert": True}),
         (ofx_id("ColorMatrixPlugin"), {"outputRed": [2., 0., 0., 0.],
                                        "invert": 1}),
         input="ramp"),
    # With (Un)premult, alpha is left out (A is on by default), and the
    # colour is multiplied back by the input alpha (ColorMatrix 3,
    # https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("ColorMatrix Rec.709 to XYZ, unpremult by alpha",
         ("ColorMatrix", {"matrix": Script(
             "{0.4124 0.3576 0.1805} {0.2126 0.7152 0.0722}"
             " {0.0193 0.1192 0.9505}"), "unpremult": "rgba.alpha"}),
         (ofx_id("ColorMatrixPlugin"), {
             "outputRed": [.4124, .3576, .1805, 0.],
             "outputGreen": [.2126, .7152, .0722, 0.],
             "outputBlue": [.0193, .1192, .9505, 0.], "premult": 1}),
         input="premult", channels="rgba", tolerance=1e-4),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the
    # colour processed as it is where it is 1 or more
    case("ColorMatrix scale 2, unpremult by alpha, alpha outside [0, 1]",
         ("ColorMatrix", {"matrix": Script("{2 0 0} {0 1 0} {0 0 0.5}"),
                          "unpremult": "rgba.alpha"}),
         (ofx_id("ColorMatrixPlugin"), {"outputRed": [2., 0., 0., 0.],
                                        "outputBlue": [0., 0., .5, 0.],
                                        "premult": 1}),
         input="Aa", channels="rgba"),
    case("ColorMatrix scale 2, invert unpremult by alpha, alpha outside "
         "[0, 1]",
         ("ColorMatrix", {"matrix": Script("{2 0 0} {0 1 0} {0 0 0.5}"),
                          "unpremult": "rgba.alpha",
                          "invert_unpremult": True}),
         (ofx_id("ColorMatrixPlugin"), {"outputRed": [2., 0., 0., 0.],
                                        "outputBlue": [0., 0., .5, 0.],
                                        "premult": 1, "premultInvert": 1}),
         input="Aa", channels="rgba"),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "output" + _c: "matrix" for _c in ("Red", "Green", "Blue", "Alpha")}
