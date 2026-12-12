"""The compatibility cases of AdjustRoD (net.sf.openfx.AdjustRoDPlugin)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("AdjBBox defaults (AdjustRoD)", ("AdjBBox", {}),
         (ofx_id("AdjustRoDPlugin"), {}), input="ramp", channels="rgba",
         region=(0, 0, 64, 64), nuke_edges=False),
    # Shrinking: whole pixels, truncated toward zero (-4 / PAR: 3 in x).
    case("AdjBBox -4 (AdjustRoD -4)", ("AdjBBox", {"numpixels": -4}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [-4, -4]}),
         input="ramp", channels="rgba", nuke_edges=False),
    case("AdjBBox -16 (AdjustRoD -16)", ("AdjBBox", {"numpixels": -16}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [-16, -16]}),
         input="ramp", channels="rgba", nuke_edges=False),
    case("AdjBBox -5.6 (AdjustRoD -5.6)", ("AdjBBox", {"numpixels": -5.6}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [-5.6, -5.6]}),
         input="ramp", channels="rgba", nuke_edges=False),
    # Both amounts are in square pixels: 16 / (768 / 720) = 15 pixels in
    # x; the renders differ by one column there, which x < 26 avoids.
    case("AdjBBox 16, AdjustRoD 16 (both divided by the PAR in x)",
         ("AdjBBox", {"numpixels": 16}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [16, 16]}),
         input="element", channels="rgba", region=(0, 0, 26, 32)),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "one param in common (numpixels)"
