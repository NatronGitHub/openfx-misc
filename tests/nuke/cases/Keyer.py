"""The compatibility cases of Keyer (net.sf.openfx.KeyerPlugin)."""

from cases.common import case, ofx_id

CASES = []

# Nuke's range A, B, C, D = 0.2, 0.4, 0.6, 0.8, with the conversion of
# openfx-misc's Keyer description.
KEYER_ABCD = {"softnessLower": -.2, "toleranceLower": -.1, "center": .5,
              "toleranceUpper": .1, "softnessUpper": .2}

# A, B, C, D = 0.1, 0.3, 0.5, 0.9 (not symmetric about 0.5, unlike KEYER_ABCD).
KEYER_ABCD_ASYM = {"softnessLower": -.2, "toleranceLower": -.1, "center": .4,
                   "toleranceUpper": .1, "softnessUpper": .4}

# The default A, B, C, D = 0, 1, 1, 1 (setting the key color changes them).
KEYER_DEFAULT_ABCD = {"softnessLower": -1., "toleranceLower": 0.,
                      "center": 1., "toleranceUpper": 0., "softnessUpper": 0.}

# Keyer's luminance (Rec. 709) differs from the reference by up to 3e-3 on
# non-grey colours: tolerance 5e-3.
KEYER_LUMINANCE_TOLERANCE = 5e-3

CASES += [
    # Nuke's knob default Keyer.keyer luminance (knobdefaults.py; keyer is
    # an obsolete knob that sets operation) makes it the luminance key. The
    # harness applies it too; it is pinned so that the case states it.
    case("Keyer defaults", ("Keyer", {"operation": "luminance key"}),
         (ofx_id("KeyerPlugin"), {}), input="ramp", channels="rgba",
         tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer luminance key, same A, B, C, D (polarity)",
         ("Keyer", {"operation": "luminance key",
                    "range": [.2, .4, .6, .8]}),
         (ofx_id("KeyerPlugin"), {**KEYER_ABCD, "show": "Unpremultiplied"}),
         input="grey3", channels="a", tolerance=1e-4),
    case("Keyer luminance key, inverted",
         ("Keyer", {"operation": "luminance key", "invert": True,
                    "range": [.2, .4, .6, .8]}),
         (ofx_id("KeyerPlugin"), {**KEYER_ABCD, "show": "Unpremultiplied",
                                  "invert": 1}),
         input="ramp", channels="a", tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer saturation key", ("Keyer", {"operation": "saturation key"}),
         (ofx_id("KeyerPlugin"), {"mode": "Saturation"}), input="ramp",
         channels="a", tolerance=1e-5),
    # The mode first: params are set in order.
    case("Keyer min keyer, range 0.2, 0.4, 0.6, 0.8",
         ("Keyer", {"operation": "min keyer", "range": [.2, .4, .6, .8]}),
         (ofx_id("KeyerPlugin"), {"mode": "Min", **KEYER_ABCD}),
         input="hues01", channels="a", tolerance=1e-5),
    case("Keyer max keyer", ("Keyer", {"operation": "max keyer"}),
         (ofx_id("KeyerPlugin"), {"mode": "Max"}), input="ramp",
         channels="a", tolerance=1e-5),
    # Setting the key color makes it transparent (alpha 1 - r here, while
    # the reference's red keyer gives r): A, B, C, D back to the defaults.
    case("Keyer red keyer (Color, key color red)",
         ("Keyer", {"operation": "red keyer"}),
         (ofx_id("KeyerPlugin"), {"mode": "Color", "keyColor": [1., 0., 0.],
                                  **KEYER_DEFAULT_ABCD}),
         input="ramp", channels="a", tolerance=1e-5),
    # The screen keys are 1 - (c - max(the other two)): the screen colour is
    # transparent with the default range.
    case("Keyer greenscreen", ("Keyer", {"operation": "greenscreen"}),
         (ofx_id("KeyerPlugin"), {"mode": "Green Screen"}), input="hues01",
         channels="a", tolerance=1e-5),
    case("Keyer bluescreen, range 0.1, 0.3, 0.5, 0.9",
         ("Keyer", {"operation": "bluescreen", "range": [.1, .3, .5, .9]}),
         (ofx_id("KeyerPlugin"), {"mode": "Blue Screen", **KEYER_ABCD_ASYM}),
         input="hues01", channels="a", tolerance=1e-5),
    case("Keyer redscreen", ("Keyer", {"operation": "redscreen"}),
         (ofx_id("KeyerPlugin"), {"mode": "Red Screen"}), input="ramp",
         channels="a", tolerance=1e-5),
    # At or below A, the key is 0, even if B <= 0 (above A, it is 1 for the
    # values <= 0): greys from -0.5 to 1.5.
    case("Keyer max keyer, range 0, 0, 0, 0.5",
         ("Keyer", {"operation": "max keyer", "range": [0., 0., 0., .5]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": 0.,
                                  "toleranceLower": 0., "center": 0.,
                                  "toleranceUpper": 0., "softnessUpper": .5}),
         input="grey_ramp", channels="a", tolerance=1e-5),
    case("Keyer max keyer, range -0.3, 0, 0.3, 1.2",
         ("Keyer", {"operation": "max keyer", "range": [-.3, 0., .3, 1.2]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": -.3,
                                  "toleranceLower": -.15, "center": .15,
                                  "toleranceUpper": .15, "softnessUpper": .9}),
         input="grey_ramp", channels="a", tolerance=1e-5),
    # Exactly at A: 0, also when B <= 0 (A = B = C = 0) and when A = B > 0.
    case("Keyer max keyer at A, black, range 0, 0, 0, 0.5",
         ("Keyer", {"operation": "max keyer", "range": [0., 0., 0., .5]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": 0.,
                                  "toleranceLower": 0., "center": 0.,
                                  "toleranceUpper": 0., "softnessUpper": .5}),
         input="black", channels="a", tolerance=1e-6),
    case("Keyer max keyer at A, grey 0.5, range 0.5, 0.5, 0.7, 0.9",
         ("Keyer", {"operation": "max keyer", "range": [.5, .5, .7, .9]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": 0.,
                                  "toleranceLower": -.1, "center": .6,
                                  "toleranceUpper": .1, "softnessUpper": .2}),
         input="grey05", channels="a", tolerance=1e-6),
    # Combine with the input alpha (0 at the bottom, 1 at the top).
    case("Keyer combine intersect",
         ("Keyer", {"operation": "luminance key", "combine": "intersect"}),
         (ofx_id("KeyerPlugin"), {"combine": "Intersect"}), input="premult",
         channels="a", tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer combine union, inverted",
         ("Keyer", {"operation": "luminance key", "combine": "union",
                    "invert": True, "range": [.1, .3, .5, .9]}),
         (ofx_id("KeyerPlugin"), {"combine": "Union", "invert": 1,
                                  **KEYER_ABCD_ASYM}),
         input="premult", channels="a", tolerance=KEYER_LUMINANCE_TOLERANCE),
    # An RGB Source has no alpha: 0 for Combine (Intersect 0, Union the matte).
    case("Keyer combine intersect, RGB source",
         ("Keyer", {"operation": "luminance key", "combine": "intersect"}),
         (ofx_id("KeyerPlugin"), {"combine": "Intersect"}), input="ramp_rgb",
         context="general", channels="a",
         tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer combine union, RGB source",
         ("Keyer", {"operation": "luminance key", "combine": "union"}),
         (ofx_id("KeyerPlugin"), {"combine": "Union"}), input="ramp_rgb",
         context="general", channels="a",
         tolerance=KEYER_LUMINANCE_TOLERANCE),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = dict(
    {"mode": "operation"},
    # The four points of the key are Nuke's range.
    **{_p: "range" for _p in ("softnessLower", "toleranceLower",
                              "center", "toleranceUpper",
                              "softnessUpper")})
