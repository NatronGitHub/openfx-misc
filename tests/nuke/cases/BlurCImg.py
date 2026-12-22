"""The compatibility cases of BlurCImg (net.sf.cimg.CImgBlur)."""

from cases.common import (CIMG, DOCUMENTED, EDGE_ALPHA_ONLY, MASKED, case,
    twin, value_twin)

CASES = []

CASES += [
    case("Blur defaults (size 0)", ("Blur", {}), (CIMG + "CImgBlur", {}),
         input="ramp", channels="rgba"),
    # The impulse response peaks at about 0.01: a tight tolerance.
    case("Blur size 10, impulse (BlurCImg size 10)",
         ("Blur", {"size": 10}), (CIMG + "CImgBlur", {"size": [10, 10]}),
         input="impulse", tolerance=1e-4),
    case("Blur size 3, impulse (BlurCImg size 3)",
         ("Blur", {"size": 3}), (CIMG + "CImgBlur", {"size": [3, 3]}),
         input="impulse", tolerance=1e-5),
    case("Blur size 1, impulse (BlurCImg size 1)",
         ("Blur", {"size": 1}), (CIMG + "CImgBlur", {"size": [1, 1]}),
         input="impulse", tolerance=1e-5),
    # A size that differs along x and y (#564): the first value is the x
    # size, on both sides, with the default filter and with Box.
    case("Blur size 12,4, impulse (BlurCImg size 12,4)",
         ("Blur", {"size": [12, 4]}),
         (CIMG + "CImgBlur", {"size": [12, 4], "uniform": 0}),
         input="impulse", tolerance=1e-4),
    case("Blur size 4,12, box, impulse (BlurCImg size 4,12, Box)",
         ("Blur", {"size": [4, 12], "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [4, 12], "uniform": 0,
                              "filter": "Box"}),
         input="impulse", tolerance=1e-4),
    # The size of the report, [24, 12], with the default Quality (15): x is
    # reduced by 2, y is not.
    case("Blur size 24,12, impulse (BlurCImg size 24,12)",
         ("Blur", {"size": [24, 12]}),
         (CIMG + "CImgBlur", {"size": [24, 12], "uniform": 0}),
         input="impulse", tolerance=1e-4),
    # The same with the axes swapped: y is reduced by 2, x is not.
    case("Blur size 12,24, impulse (BlurCImg size 12,24)",
         ("Blur", {"size": [12, 24]}),
         (CIMG + "CImgBlur", {"size": [12, 24], "uniform": 0}),
         input="impulse", tolerance=1e-4),
    # Both sizes are canonical: the x size in pixels is the size / PAR.
    case("Blur size 4 on the ramp (edges)", ("Blur", {"size": 4}),
         (CIMG + "CImgBlur", {"size": [4, 4]}),
         input="ramp", channels="rgba", tolerance=2e-3),
    case("Blur size 4 on the ramp, BlurCImg boundary Nearest",
         ("Blur", {"size": 4}),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=2e-3),
    # the mask, Mix and the channels (Boundary Nearest, as above)
    case("Blur size 4, mix 0.5 on a mask, BlurCImg boundary Nearest",
         ("Blur", dict(MASKED, size=4, mix=.5)),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest",
                              "mix": .5}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba", tolerance=2e-3),
    case("Blur size 4 on an inverted mask, BlurCImg boundary Nearest",
         ("Blur", dict(MASKED, size=4, invert_mask=True)),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest",
                              "maskInvert": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba", tolerance=2e-3),
    # a mask outside [0, 1] (#557): the weight of the mask is clamped
    case("Blur size 4, mask -0.5 to 1.5, BlurCImg boundary Nearest",
         ("Blur", dict(MASKED, size=4)),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest"}),
         nuke_inputs=["checker", "mask_beyond"],
         clips={"Source": "checker", "Mask": "mask_beyond"},
         channels="rgba", tolerance=2e-3),
    case("Blur size 4, fringe on a mask, BlurCImg boundary Nearest",
         ("Blur", dict(MASKED, size=4, fringe=True)),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest",
                              "maskFringe": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba", tolerance=2e-3),
    case("Blur size 4, alpha only, BlurCImg boundary Nearest",
         ("Blur", {"size": 4, "channels": "alpha"}),
         (CIMG + "CImgBlur", dict(EDGE_ALPHA_ONLY, size=[4, 4],
                                  boundary="Nearest")),
         input="ramp", channels="rgba", tolerance=2e-3),
    # Quality (#543): above a size of Quality pixels, the image is reduced by
    # ceil(size / Quality), blurred and enlarged (size 12 with Quality 4: by
    # 3; size 5: by 2); Box, Triangle and Quadratic are the continuous
    # filters sampled at the pixels.
    # The reference crops its output to the format, which is the picture
    # here: Expand RoD is off, for the lines to end at the same pixel.
    case("Blur size 12, Quality 4, gaussian",
         ("Blur", {"size": 12, "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # Quality 0 (the strongest reduction, as Quality 1: by 12) and 2 (box
    # size 7: by 4), and two sizes (12 and 4: by 3 along x, none along y;
    # Uniform off)
    case("Blur size 12, Quality 0, gaussian",
         ("Blur", {"size": 12, "quality": 0, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 0,
                              "expandRoD": 0, "filter": "FIR Gaussian",
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 7, Quality 2, box",
         ("Blur", {"size": 7, "quality": 2, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [7, 7], "quality": 2,
                              "expandRoD": 0, "filter": "Box",
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12,4, Quality 4, gaussian",
         ("Blur", {"size": [12, 4], "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [12, 4], "uniform": 0, "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian",
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, Quality 4, box",
         ("Blur", {"size": 12, "quality": 4, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "Box", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 5, Quality 4, box",
         ("Blur", {"size": 5, "quality": 4, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [5, 5], "quality": 4,
                              "expandRoD": 0, "filter": "Box", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, Quality 4, triangle",
         ("Blur", {"size": 12, "quality": 4, "filter": "triangle"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "Triangle", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 5, Quality 4, triangle",
         ("Blur", {"size": 5, "quality": 4, "filter": "triangle"}),
         (CIMG + "CImgBlur", {"size": [5, 5], "quality": 4,
                              "expandRoD": 0, "filter": "Triangle", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, Quality 4, quadratic",
         ("Blur", {"size": 12, "quality": 4, "filter": "quadratic"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "Quadratic", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 5, Quality 4, quadratic",
         ("Blur", {"size": 5, "quality": 4, "filter": "quadratic"}),
         (CIMG + "CImgBlur", {"size": [5, 5], "quality": 4,
                              "expandRoD": 0, "filter": "Quadratic", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # even factors (2 and 4)
    case("Blur size 7, Quality 4, gaussian",
         ("Blur", {"size": 7, "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [7, 7], "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 16, Quality 4, gaussian",
         ("Blur", {"size": 16, "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [16, 16], "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # the default Quality (15, as the reference's): Triangle sampled at the
    # pixels (size 12: no reduction), and reduced by 2 (sizes 24 and 30)
    case("Blur size 12, default Quality, triangle",
         ("Blur", {"size": 12, "filter": "triangle"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "expandRoD": 0,
                              "filter": "Triangle", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, default Quality, gaussian (not reduced)",
         ("Blur", {"size": 12}),
         (CIMG + "CImgBlur", {"size": [12, 12], "expandRoD": 0,
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 30, default Quality, box",
         ("Blur", {"size": 30, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [30, 30], "expandRoD": 0,
                              "filter": "Box", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 24, default Quality, gaussian",
         ("Blur", {"size": 24}),
         (CIMG + "CImgBlur", {"size": [24, 24], "expandRoD": 0,
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 30, default Quality, quadratic",
         ("Blur", {"size": 30, "filter": "quadratic"}),
         (CIMG + "CImgBlur", {"size": [30, 30], "expandRoD": 0,
                              "filter": "Quadratic", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # an odd factor (3) on the checker, where the reduction, the reduced
    # kernel and the enlargement all matter (a linear ramp hides them):
    # EdgeDetectWrapper's pre-blur at these sizes
    case("Blur size 40, default Quality, gaussian, checker",
         ("Blur", {"size": 40}),
         (CIMG + "CImgBlur", {"size": [40, 40], "expandRoD": 0,
                              "boundary": "Nearest"}),
         input="checker", channels="rgba", tolerance=1e-5),
    case("Blur size 10, Quality 4, gaussian, checker",
         ("Blur", {"size": 10, "quality": 4}),
         (CIMG + "CImgBlur", {"size": [10, 10], "quality": 4,
                              "expandRoD": 0, "boundary": "Nearest"}),
         input="checker", channels="rgba", tolerance=1e-5),
    # the default (Black) boundary on the impulse (its edges are black: both
    # boundaries give the reference)
    case("Blur size 12, Quality 4, box, impulse, Black boundary",
         ("Blur", {"size": 12, "quality": 4, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "filter": "Box"}),
         input="impulse", tolerance=1e-5),
    # Expand RoD (the default) is the reference's crop off: the output
    # grows (even factor 4)
    case("Blur size 16, Quality 4, gaussian, Expand RoD (crop off)",
         ("Blur", {"size": 16, "quality": 4, "crop": False}),
         (CIMG + "CImgBlur", {"size": [16, 16], "quality": 4,
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # On the ramp defined in a box only, Expand RoD grows the output by the
    # reach of the blur: floor(1.5 size) at size 7 (not reduced), the reach
    # of the reduced blur at size 17 (by 2). With Boundary Nearest, a larger
    # RoD would show the repeated edges of the box beyond that reach.
    case("Blur size 7, ramp in a box, Expand RoD (crop off), BlurCImg "
         "boundary Nearest",
         ("Blur", {"size": 7, "crop": False}),
         (CIMG + "CImgBlur", {"size": [7, 7], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", tolerance=1e-5),
    case("Blur size 17, ramp in a box, Expand RoD (crop off), BlurCImg "
         "boundary Nearest",
         ("Blur", {"size": 17, "crop": False}),
         (CIMG + "CImgBlur", {"size": [17, 17], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", tolerance=1e-5),
    case("Blur size 7, ramp in a box, Expand RoD (crop off), RoD",
         ("Blur", {"size": 7, "crop": False}),
         (CIMG + "CImgBlur", {"size": [7, 7], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", compare="rod", tolerance=1e-6),
    case("Blur size 17, ramp in a box, Expand RoD (crop off), RoD",
         ("Blur", {"size": 17, "crop": False}),
         (CIMG + "CImgBlur", {"size": [17, 17], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", compare="rod", tolerance=1e-6),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Edges: the reference host repeats the edge pixels of the input
        # outside its bounding box, ours filters them against black (#318):
        # the note is in cases/Transform.py
        ("Blur size 4 on the ramp (edges)", twin(546, 1.8)),
        # The reduced blur with an even factor f (#543). The reference
        # enlarges the reduced image at other positions than the pixel
        # centres, which ours uses along both axes ((X + 0.5)/f - 0.5, the
        # centre of the block of f pixels). Reference rules (they were in
        # the first version of this PR, for ErodeBlur and Blur): along x,
        # pixel X takes the reduced value at (X - f/2)/f, half a pixel
        # before the block centre (ErodeBlur: an odd f too, ErodeBlur.py),
        # along y at (Y + 0.5)/f - 0.5; and (Blur)
        # from pixel kT f + f/2 to the last pixel L, with
        # kT = floor((L - f/2)/f), both axes use (X + 0.5)/f - 0.5, and if
        # L = kT f + f/2 that pixel takes the reduced pixel kT as it is. L
        # is the end of the output region of definition cut to the format
        # (the smaller of the two, on each axis): with crop off, on a source
        # in a box smaller than the format, the tail ends with the box plus
        # the blur's margin, or at the format (measured on 10 cases: the
        # ramp in 5 boxes, sizes 7 and 16, Quality 4).
        # Measured at the fix: Blur size 5 triangle and quadratic, size 7
        # gaussian (Quality 4), size 24 gaussian and size 30 quadratic
        # (Quality 15): all 1024 pixels differ, by up to 0.0625, 0.0625,
        # 0.0625, 0.056 and 0.045; size 16 gaussian (Quality 4, crop on and
        # off): 960 of 1024 pixels, up to 0.0614; ErodeBlur size 12
        # (Quality 15, also with the source at 3,5): 32 pixels (x = 29), up
        # to 0.42; size -12, Blur 0.5: 288 pixels, up to 0.076; size 4,
        # Quality 5: 64 pixels (x = 23, 24), up to 0.29; Blur size 17
        # gaussian on the ramp in a box (Quality 15, crop off): all 1024
        # pixels, up to 0.030. Twins: the six Blur cases where every pixel
        # differs bound the value (value_twin); the others allow their
        # pixels past the tolerance, each within a bound (twin). Why not
        # copied: the reference's positions shift the enlarged blur by up to
        # half a reduced pixel, and by another rule along x than along y,
        # so a lower Quality moves the image (a defect); ours keeps it
        # centred.
        ("Blur size 5, Quality 4, triangle", value_twin(0.063)),
        ("Blur size 5, Quality 4, quadratic", value_twin(0.063)),
        ("Blur size 7, Quality 4, gaussian", value_twin(0.063)),
        ("Blur size 24, default Quality, gaussian", value_twin(0.056)),
        ("Blur size 30, default Quality, quadratic", value_twin(0.045)),
        ("Blur size 17, ramp in a box, Expand RoD (crop off), BlurCImg "
         "boundary Nearest", value_twin(0.031)),
        ("Blur size 16, Quality 4, gaussian", twin(970, 0.062)),
        ("Blur size 16, Quality 4, gaussian, Expand RoD (crop off)",
         twin(970, 0.062)),
        # Size 24,12 at the default Quality 15 reduces x by 2 and leaves y
        # as it is, so only the x rule above differs: 16 of 1024 pixels, up
        # to 1.03e-4 (x = 25, y = 16). Size 12,24 reduces y only and passes,
        # so the size's x and y are not swapped.
        ("Blur size 24,12, impulse (BlurCImg size 24,12)",
         twin(18, 1.1e-4)),
        # The reduction factor (#543). Ours is the one the Quality hint
        # describes, ceil(size / Quality), the smallest that makes the
        # filter no larger than Quality pixels on the reduced image. The
        # reference's factors follow thresholds fitted to its output, which
        # the first version of this PR had (for the FIR Gaussian, and for
        # Box, Triangle and Quadratic), with q = Quality: FIR Gaussian, with
        # R = floor(1.5 size): f = 1 + the number of k >= 1 such that
        # 2R >= T(k), T(k) = 3qk + 2 for an even q; for an odd q, 3qk + 1
        # (k = 1), 3qk (even k), 3qk - 1 (odd k >= 3). Box, Triangle,
        # Quadratic: f = 1 + the number of k >= 1 such that v >= T(k),
        # T(k) = uk + 1 (k = 1), uk (even k), uk - 1 (odd k >= 3), with Box:
        # v = ceil(size), u = q made odd; Triangle: v = 2 (ceil(size) - 1),
        # u = 2q - 1; Quadratic: v = 2 (ceil(1.5 size) - 1), u = 3q, less 1
        # if even (v changes only just above the whole sizes, the whole
        # thirds for Quadratic). Fitted on Quality 4, 5, 6, 9, 10 and 15,
        # factors up to 8, sizes by steps of 0.25. Where they differ here:
        # box size 5, Quality 4: 1 (reference) and 2 (ours); triangle and
        # quadratic size 12, Quality 4: 4 and 3; box size 30, Quality 15: 3
        # and 2; box size 7, Quality 2: 3 and 4. Measured with the
        # reference's factor and the PR's other rules: 0.067, 0.0625, 0.063
        # and 0.017; at the fix (with the centred enlargement): box size 5:
        # 348 of 1024 pixels, up to 0.02; box size 7, Quality 2: 624
        # pixels, up to 0.048; the three others: all 1024 pixels differ, by
        # up to 0.0625, 0.063 and 0.0625. Twins: box sizes 5 and 7 allow
        # their pixels past the tolerance, each within a bound (twin); the
        # three others bound the value (value_twin). Why not copied: ours
        # follows what the Quality hint says, and the reference's factors
        # follow thresholds that we fitted to its renders, with no meaning
        # that its documentation states: an accepted difference, not a
        # feature.
        ("Blur size 5, Quality 4, box", twin(352, 0.021)),
        ("Blur size 7, Quality 2, box", twin(631, 0.049)),
        ("Blur size 12, Quality 4, triangle", value_twin(0.063)),
        ("Blur size 12, Quality 4, quadratic", value_twin(0.064)),
        ("Blur size 30, default Quality, box", value_twin(0.063)),
        # Quality 0 (#543): ours is the strongest reduction, the same as
        # Quality 1 (by 12 at size 12): the factor of the Quality hint,
        # ceil(size / Quality), has no value at 0, and 1 is its smallest
        # meaningful Quality; the reference renders something else, which
        # no rule found explains (an accepted difference). With a FIR
        # Gaussian size 12, on the ramp (values from -1 to 3): all 1024
        # pixels differ, by up to 0.78, a fifth of the range of the values,
        # so no twin.
        ("Blur size 12, Quality 0, gaussian", None),
        # Expand RoD with a reduction (#543). Ours grows the output by the
        # reach of the reduced blur: the reduced pixels whose block meets
        # the source, the radius of the reduced kernel, and the pixels
        # that the enlargement gives a weight. The reference's bounding box
        # is one pixel larger on each side. Measured: size 17 on the ramp in
        # the box 4,4-14,14 (Quality 15, by 2), in pixels: ours -19,-21 to
        # 37,39, the reference's -20,-22 to 38,40. Without a reduction (size
        # 7), both pad the source by floor(1.5 size). Ours is the reach of
        # the blur, so the reference's extra pixel on each side holds
        # nothing that the blur puts there: an accepted difference, which
        # only costs the reference a larger region. The twin bounds the
        # difference at one pixel, so that a larger RoD still fails.
        ("Blur size 17, ramp in a box, Expand RoD (crop off), RoD",
         value_twin(1.1))],
}
