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
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "output" + _c: "matrix" for _c in ("Red", "Green", "Blue", "Alpha")}
