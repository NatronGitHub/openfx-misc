"""The compatibility cases of Reformat (net.sf.openfx.Reformat)."""

from cases.common import DOCUMENTED, PAR, case, ofx_id, twin

CASES = []

CASES += [
    case("Reformat scale 0.5 defaults",
         ("Reformat", {"type": "scale", "scale": .5}),
         (ofx_id("Reformat"), {"reformatType": "Scale",
                               "reformatScale": [.5, .5]}),
         input="checker", channels="rgba", tolerance=1e-3),
    case("Reformat scale 0.5, black outside",
         ("Reformat", {"type": "scale", "scale": .5, "black_outside": True}),
         (ofx_id("Reformat"), {"reformatType": "Scale",
                               "reformatScale": [.5, .5],
                               "black_outside": 1}),
         input="checker", channels="rgba", tolerance=1e-3),
    case("Reformat scale 0.5 impulse",
         ("Reformat", {"type": "scale", "scale": .5, "filter": "impulse"}),
         (ofx_id("Reformat"), {"reformatType": "Scale",
                               "reformatScale": [.5, .5],
                               "filter": "Impulse"}),
         input="checker", channels="rgba", tolerance=1e-3),
    case("Reformat to box 20x12 fit, box PAR = PAR",
         ("Reformat", {"type": "to box", "box_width": 20, "box_height": 12,
                       "box_fixed": True, "resize": "fit",
                       "box_pixel_aspect": PAR}),
         (ofx_id("Reformat"), {"reformatType": "To Box",
                               "boxSize": [20, 12], "boxFixed": 1,
                               "boxPar": PAR, "resize": "Fit"}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Reformat to box 20x12 fit, reference black outside",
         ("Reformat", {"type": "to box", "box_width": 20, "box_height": 12,
                       "box_fixed": True, "resize": "fit",
                       "box_pixel_aspect": PAR, "black_outside": True}),
         (ofx_id("Reformat"), {"reformatType": "To Box",
                               "boxSize": [20, 12], "boxFixed": 1,
                               "boxPar": PAR, "resize": "Fit"}),
         input="ramp", channels="rgba", tolerance=1e-3),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Reformat to a 20x12 box, Fit: the 32x32 input becomes 12x12 pixels
        # in the box, columns 4 to 15. Outside it, inside the box, the
        # reference repeats the image's edge columns (the edge rule above),
        # ours is black: the columns 3 and 16 of the compared region (24
        # pixels; by 2.94 at 16,0). With the reference's Black Outside (ours
        # has no such param): the reference's 44 edge pixels of the fitted
        # image are blended with black (an alpha of 0.83), ours keep alpha 1
        # (by up to 0.48).
        ("Reformat to box 20x12 fit, box PAR = PAR", twin(26, 3.0)),
        ("Reformat to box 20x12 fit, reference black outside",
         twin(46, 0.48))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "reformatType": "type", "boxSize": "box_width",
    "boxPar": "box_pixel_aspect", "reformatScale": "scale",
    "reformatCentered": "center", "preserveBB": "pbb"}
