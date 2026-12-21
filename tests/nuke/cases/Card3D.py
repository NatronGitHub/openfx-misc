"""The compatibility cases of Card3D (net.sf.openfx.Card3D)."""

from cases.common import (DOCUMENTED, INNER, MINIFY, ROWS, case, cx, ofx_id,
    twin)

CASES = []

CASES += [
    case("Card3D scale 0.5",
         ("Card3D", {"scaling": [.5, .5, 1]}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardScaling": [.5, .5, 1]}),
         **MINIFY),
]

CASES += [
    # Mirror Around Format (#301) is not compared: hostDemo gives a file input (the element) the format of its
    # box, so that the format and the RoD are the same.
    case("Card3D defaults", ("Card3D", {}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32]}),
         input="checker", channels="rgba", tolerance=1e-3),
    # a real camera's Lens-In (the card is scaled by H.Aperture / Focal,
    # 0.72); with Rows (Exact, the default, differs by 0.01 at this
    # minification, #318)
    case("Card3D lens-in focal 50, aperture 36, Rows",
         ("Card3D", {"lens_in_focal": 50, "lens_in_haperture": 36}),
         (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                                 lensInFocal=50, lensInHAperture=36)),
         input="checker", channels="rgba", tolerance=1e-3),
    # quarter turns (#473): Card3D's rotations are exact at multiples of 90
    # degrees (the 90-degree pixel-edge tie: #492)
    case("Card3D rotate z 90 impulse (exact quarter turn)",
         ("Card3D", {"rotate": [0, 0, 90], "filter": "impulse"}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardRotate": [0, 0, 90], "filter": "Impulse"}),
         input="ramp", channels="rgba", tolerance=0.),
    case("Card3D rotate z 180 impulse (exact quarter turn)",
         ("Card3D", {"rotate": [0, 0, 180], "filter": "impulse"}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardRotate": [0, 0, 180], "filter": "Impulse"}),
         input="ramp", channels="rgba", tolerance=0.),
    case("Card3D rotate z 30",
         ("Card3D", {"rotate": [0, 0, 30]}),
         (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                                 cardRotate=[0, 0, 30])),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
    case("Card3D rotate y 20, z 30",
         ("Card3D", {"rotate": [0, 20, 30]}),
         (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                                 cardRotate=[0, 20, 30])),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
    case("Card3D skew x 20, rotate z 30",
         ("Card3D", {"skew": [20, 0, 0], "rotate": [0, 0, 30]}),
         (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                                 cardSkew=[20, 0, 0], cardRotate=[0, 0, 30])),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
    # the card's depth (#436): Translate Z -2 and -1.6 scale the card by 0.5
    # and 0.625 (on the 1/64 grid of the Transform minification cases)
    case("Card3D translate z -2 (depth)",
         ("Card3D", {"translate": [0, 0, -2]}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardTranslate": [0, 0, -2]}),
         **MINIFY),
    case("Card3D translate z -1.6 (depth)",
         ("Card3D", {"translate": [0, 0, -1.6]}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardTranslate": [0, 0, -1.6]}),
         **MINIFY),
]

# Clamp in version 2, as in Transform 2 and CornerPin 2: it sets the
# negative values to 0 and keeps the overshoot above 1 of a sharp filter
# (version 1 limited the output to the range of the nearby source values,
# which removes that overshoot: 1.5 where the reference gives 2.02). The card
# is 1 unit wide, the 32 pixels of the format, so this is the translation of
# the Transform Clamp cases, 0.3125,0.59375 pixels: Rifman rings on both
# sides of the checker's edges, whose red and green also go below 0. With the
# default Downscale Filtering, Exact, it differs as the Transform Clamp cases
# with Exact do (only the negative output values are set to 0,
# https://github.com/NatronGitHub/openfx-supportext/issues/402), so it uses
# Rows.
CASES.append(case(
    "Card3D filter Rifman, translate 0.3125,0.59375 pixels, clamp",
    ("Card3D", {"translate": [.3125 / 32, .59375 / 32, -1],
                "filter": "Rifman", "clamp": True}),
    (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                            cardTranslate=[.3125 / 32, .59375 / 32, -1],
                            filter="Rifman", clamp=1)),
    input="checker", region=INNER, channels="rgba", tolerance=1e-3))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # A rotation out of the image plane (a perspective): both sides
        # resample the same card, each with its own filter width across the
        # rows, by 0.0025 with Rows, which these cases use (0.2 with Exact);
        # the note, an accepted difference, is CornerPin's "Perspectives"
        # (cases/CornerPin.py).
        ("Card3D rotate y 20, z 30", twin(11, 0.0036)),
        # A Card3D skew with a rotation about z (affine), by 0.0027 with
        # Rows (0.0087 with Exact), probably comes from the matrix Card3D
        # builds, as for CornerPin's two and three pins: an accepted
        # difference for the same reasons (cases/CornerPin.py), a few
        # thousandths of the ramp's range, with no rule found that the
        # plug-in could follow.
        ("Card3D skew x 20, rotate z 30", twin(8, 0.0038))],
}

# Parameter order (test_param_order.py): the knobs of the node's transform
# are those of the card (the Axis group is the transform of the axis
# input), as in the cases.
PARAM_NAMES = dict(
    {"cardXformOrder": "xform_order", "cardRotOrder": "rot_order",
     "cardTranslate": "translate", "cardRotate": "rotate",
     "cardScaling": "scaling", "cardUniformScale": "uniform_scale",
     "cardSkew": "skew", "cardPivot": "pivot_translate",
     "cardUseMatrix": "useMatrix"},
    **{"cardMatrix%d%d" % (_i, _j): "matrix"
       for _i in range(1, 5) for _j in range(1, 5)})
