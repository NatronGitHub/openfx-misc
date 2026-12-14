"""The compatibility cases of Crop (net.sf.openfx.CropPlugin)."""

from cases.common import case, cx, ofx_id

CASES = []

CASES += [
    case("Crop 8,8-24,20 defaults",
         ("Crop", {"box": [8, 8, 24, 20]}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(8), 8],
                                 "size": [cx(16), 12]}),
         input="ramp", channels="rgba"),
    case("Crop 8,8-24,20, edges seen downstream",
         ("Crop", {"box": [8, 8, 24, 20]}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(8), 8],
                                 "size": [cx(16), 12]}),
         input="ramp", channels="rgba", nuke_edges=True),
    # Softness is canonical: 4 is 3.75 pixels in x.
    case("Crop softness 4", ("Crop", {"box": [4, 4, 28, 28], "softness": 4}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 4}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Crop softness 8", ("Crop", {"box": [4, 4, 28, 28], "softness": 8}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 8}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Crop softness 1", ("Crop", {"box": [4, 4, 28, 28], "softness": 1}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 1}),
         input="ramp", channels="rgba", tolerance=1e-3),
    # Fractional edges: the fade starts half a pixel outside the box.
    case("Crop 4.3,4.7-27.6,27.2 softness 4",
         ("Crop", {"box": [4.3, 4.7, 27.6, 27.2], "softness": 4}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4.3), 4.7],
                                 "size": [cx(23.3), 22.5], "softness": 4}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Crop softness 4, no black outside",
         ("Crop", {"box": [4, 4, 28, 28], "softness": 4, "crop": False}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 4,
                                 "blackOutside": 0}),
         input="ramp", channels="rgba", tolerance=1e-3),
    # the probe case of Softness (test_param_ranges): a large rectangle,
    # where a Softness of 90 and 100 fade differently
    case("Crop 2,2-30,30",
         ("Crop", {"box": [2, 2, 30, 30]}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(2), 2],
                                 "size": [cx(28), 28]}),
         input="ramp", channels="rgba"),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "bottomLeft": "box", "size": "box", "blackOutside": "crop"}
