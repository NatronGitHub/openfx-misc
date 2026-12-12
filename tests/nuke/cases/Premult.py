"""The compatibility cases of Premult (net.sf.openfx.Premult)."""

from cases.common import DOCUMENTED, case, ofx_id

CASES = []

CASES += [
    case("Premult defaults", ("Premult", {}), (ofx_id("Premult"), {}),
         input="Aa01", channels="rgba"),
    case("Premult, alpha outside [0, 1]", ("Premult", {}),
         (ofx_id("Premult"), {}), input="Aa", channels="rgba"),
    case("Premult invert", ("Premult", {"invert": True}),
         (ofx_id("Premult"), {"invert": 1}), input="Aa"),
    # An RGB input has no alpha: the host converts it to RGBA, and Premult
    # passes it through (issue #474; DOCUMENTED below), and so does
    # Unpremult, as the reference.
    case("Premult, RGB input", ("Premult", {}), (ofx_id("Premult"), {}),
         input="ramp_rgb", channels="rgb"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Premult supports only RGBA: the host converts an RGB input to RGBA
        # (ofxClipPreferences.rst), with an alpha of 1 in hostDemo and Natron,
        # so Premult passes it through (issue #474); the reference gives black
        # (as if the alpha were 0). The difference is by design (the host
        # model); all 1024 compared pixels differ, by up to 2.94, the whole
        # range of the input, so no twin.
        ("Premult, RGB input", None)],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"premultChannel": "alpha"}
