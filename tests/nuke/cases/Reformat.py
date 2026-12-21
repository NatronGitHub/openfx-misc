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
    # the same with our Black Outside on too
    case("Reformat to box 20x12 fit, black outside",
         ("Reformat", {"type": "to box", "box_width": 20, "box_height": 12,
                       "box_fixed": True, "resize": "fit",
                       "box_pixel_aspect": PAR, "black_outside": True}),
         (ofx_id("Reformat"), {"reformatType": "To Box",
                               "boxSize": [20, 12], "boxFixed": 1,
                               "boxPar": PAR, "resize": "Fit",
                               "black_outside": 1}),
         input="ramp", channels="rgba", tolerance=1e-3),
]

# Clamp in version 3, as in Transform 2 (#571): it sets the negative values to
# 0 and keeps the overshoot above 1 of a sharp filter (versions 2 and 1 limit
# the output to the range of the nearby source values). Scaled down by 0.5,
# with Rifman, which rings on both sides of the checker's edges.
CASES.append(case(
    "Reformat scale 0.5, filter Rifman, clamp",
    ("Reformat", {"type": "scale", "scale": .5, "filter": "Rifman",
                  "clamp": True}),
    (ofx_id("Reformat"), {"reformatType": "Scale", "reformatScale": [.5, .5],
                          "filter": "Rifman", "clamp": 1}),
    input="checker", channels="rgba", tolerance=1e-3))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Reformat to a 20x12 box, Fit: the 32x32 input becomes 12x12 pixels
        # in the box, columns 4 to 15. Outside it, inside the box, the
        # reference repeats the image's edge columns (the edge rule of
        # cases/Transform.py: the reference repeats a node's edge pixels
        # outside its bounding box), ours is black, as OFX images are
        # outside their region of definition (ofxRendering.rst), a
        # difference that follows the OFX image model: the columns 3 and 16
        # of the compared region (24 pixels; by 2.94 at 16,0). With the
        # reference's Black Outside on and ours at its default, off: the
        # reference's 44 edge pixels of the fitted image are blended with
        # black (an alpha of 0.83), ours keep alpha 1 (by up to 0.48), a
        # difference of the settings only. With Black Outside on both sides
        # (the next case), those edge pixels match (alpha 0.913 at 4,9 on
        # both), and only the columns just outside the fitted image, 3 and
        # 16, differ: ours keeps the tail of the filter there (alpha 0.087
        # at 3,9 and 16,9), where the reference's renders are 0, cut at the
        # fitted image: 24 pixels, by up to 0.255. Ours is the filtered image
        # with black beyond its edge, an accepted difference.
        ("Reformat to box 20x12 fit, box PAR = PAR", twin(26, 3.0)),
        ("Reformat to box 20x12 fit, reference black outside",
         twin(46, 0.48)),
        ("Reformat to box 20x12 fit, black outside", twin(26, 0.26)),
        # Reformat 3, Clamp with a sharp filter on an image whose first
        # filtering pass goes below 0 (Rifman on the checker, scaled down by
        # 0.5, Downscale Filtering Exact): the reference's values are higher
        # near the edges, as if the negative results of its first filtering
        # pass were also set to 0, as well as those of the output (0.0843 at
        # 14,15 in red, where ours gives 0). Ours sets only the negative
        # output values to 0, as Transform 2 does with Exact: the maintainer
        # kept SupportExt's Clamp so
        # (https://github.com/NatronGitHub/openfx-supportext/issues/402).
        # The 256 pixels of the scaled image differ, by up to 0.0843 (without
        # Clamp, the case matches at 1e-3; with the Clamp of version 2, to the
        # range of the nearby source values, by up to 0.282).
        ("Reformat scale 0.5, filter Rifman, clamp", twin(259, 0.086))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "reformatType": "type", "boxSize": "box_width",
    "boxPar": "box_pixel_aspect", "reformatScale": "scale",
    "reformatCentered": "center", "preserveBB": "pbb"}
