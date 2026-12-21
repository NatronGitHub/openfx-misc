"""The compatibility cases of ErodeBlur (eu.cimg.ErodeBlur)."""

from cases.common import DOCUMENTED, MASKED, case, twin

CASES = []

CASES += [
    # ErodeBlurCImg 5 (#433): a FIR Gaussian blur of width r+max(r,1) per
    # axis (x: the size divided by the PAR), the edge pixels repeated, then
    # a remap between thresholds that depend on the geometric mean of the x
    # and y sizes and on Blur; Size is per axis (#491), and above a blur
    # width of about Quality pixels the blur is computed on a reduced image
    # (#490).
    case("Erode (blur) defaults (ErodeBlur)", ("Erode", {}),
         ("eu.cimg.ErodeBlur", {}), input="mask", channels="rgba",
         tolerance=1e-4),
    case("Erode (blur) size -3, blur 0.5 (ErodeBlur -3)",
         ("Erode", {"size": -3, "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [-3, -3], "blur": .5}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 3, blur 0.5", ("Erode", {"size": 3,
                                                     "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [3, 3], "blur": .5}), input="mask",
         channels="rgba", tolerance=1e-4),
    # the mask, Mix and the channels (by default, alpha only)
    case("Erode (blur) size 2, blur 0.5, mix 0.5 on a mask, square",
         ("Erode", dict(MASKED, size=2, blur=.5, mix=.5)),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "blur": .5, "mix": .5}),
         nuke_inputs=["rect", "mask"], clips={"Source": "rect",
                                              "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2 on an inverted mask, square",
         ("Erode", dict(MASKED, size=2, invert_mask=True)),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "maskInvert": 1}),
         nuke_inputs=["rect", "mask"], clips={"Source": "rect",
                                              "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2, fringe on a mask, square",
         ("Erode", dict(MASKED, size=2, fringe=True)),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "maskFringe": 1}),
         nuke_inputs=["rect", "mask"], clips={"Source": "rect",
                                              "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2, all channels, square",
         ("Erode", {"size": 2, "channels": "rgba"}),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "NatronOfxParamProcessR": 1,
                                "NatronOfxParamProcessG": 1,
                                "NatronOfxParamProcessB": 1}),
         input="rect", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 1.5, blur -0.3 (ErodeBlur 1.5)",
         ("Erode", {"size": 1.5, "blur": -.3}),
         ("eu.cimg.ErodeBlur", {"size": [1.5, 1.5], "blur": -.3}), input="mask",
         channels="rgba", tolerance=1e-4),
    # sizes below 1 pixel: a partial erosion or dilation of the edge pixels
    case("Erode (blur) size 0.5, square (ErodeBlur 0.5)",
         ("Erode", {"size": .5}), ("eu.cimg.ErodeBlur", {"size": [.5, .5]}),
         input="rect", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -0.3, blur 1, square (ErodeBlur -0.3)",
         ("Erode", {"size": -.3, "blur": 1}),
         ("eu.cimg.ErodeBlur", {"size": [-.3, -.3], "blur": 1}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2, square (ErodeBlur 2)",
         ("Erode", {"size": 2}), ("eu.cimg.ErodeBlur", {"size": [2, 2]}),
         input="rect", channels="rgba", tolerance=1e-4),
    # the edge pixels are repeated outside the image (the mask is 1 at the
    # right edge, and constant along y up to the top and bottom edges)
    case("Erode (blur) size -5, blur 0.25, image edges",
         ("Erode", {"size": -5, "blur": .25}),
         ("eu.cimg.ErodeBlur", {"size": [-5, -5], "blur": .25}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 5, image edges", ("Erode", {"size": 5}),
         ("eu.cimg.ErodeBlur", {"size": [5, 5]}), input="mask",
         channels="rgba", tolerance=1e-4),
    # The source goes beyond the format (its RoD is 0..48, the square 8..40):
    # the edge is repeated at the RoD, not at the format; the whole RoD is
    # compared
    case("Erode (blur) size -5, blur 0.25, square beyond the image",
         ("Erode", {"size": -5, "blur": .25}),
         ("eu.cimg.ErodeBlur", {"size": [-5, -5], "blur": .25}),
         input="rect_beyond", region=(0, 0, 48, 48), channels="rgba",
         tolerance=1e-4),
    # Quality on a source whose RoD starts at 3, 5 (not a multiple of the
    # reduction factors, 2 at size 12 and 3 at size 20): the blocks of the
    # reduced blur are aligned on the pixel coordinates, not on the RoD
    case("Erode (blur) size 12, source at 3,5", ("Erode", {"size": 12}),
         ("eu.cimg.ErodeBlur", {"size": [12, 12]}), input="mask_box35",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -20, source at 3,5", ("Erode", {"size": -20}),
         ("eu.cimg.ErodeBlur", {"size": [-20, -20]}), input="mask_box35",
         channels="rgba", tolerance=1e-4),
    # tiny sizes: the blur of width 1 still moves the edge pixels (only size
    # 0 is an identity)
    case("Erode (blur) size 0.05, square", ("Erode", {"size": .05}),
         ("eu.cimg.ErodeBlur", {"size": [.05, .05]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -0.05, square", ("Erode", {"size": -.05}),
         ("eu.cimg.ErodeBlur", {"size": [-.05, -.05]}), input="rect",
         channels="rgba", tolerance=1e-4),
    # just above a radius of 1 (the geometric mean of 1.2/PAR and 1.2): the
    # other branch of the thresholds
    case("Erode (blur) size 1.2, square", ("Erode", {"size": 1.2}),
         ("eu.cimg.ErodeBlur", {"size": [1.2, 1.2]}), input="rect",
         channels="rgba", tolerance=1e-4),
    # Blur 3: the far threshold stops at 1 (dilation) or 0 (erosion), so the
    # inside or the background of the mask stays 1 or 0
    case("Erode (blur) size 3, blur 3", ("Erode", {"size": 3, "blur": 3}),
         ("eu.cimg.ErodeBlur", {"size": [3, 3], "blur": 3}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -3, blur 3", ("Erode", {"size": -3, "blur": 3}),
         ("eu.cimg.ErodeBlur", {"size": [-3, -3], "blur": 3}), input="mask",
         channels="rgba", tolerance=1e-4),
    # a negative Blur past the crossing of the thresholds: a step at the
    # first threshold (the erosion removes the whole mask)
    case("Erode (blur) size 7, blur -0.5", ("Erode", {"size": 7,
                                                      "blur": -.5}),
         ("eu.cimg.ErodeBlur", {"size": [7, 7], "blur": -.5}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -7, blur -0.5", ("Erode", {"size": -7,
                                                       "blur": -.5}),
         ("eu.cimg.ErodeBlur", {"size": [-7, -7], "blur": -.5}), input="mask",
         channels="rgba", tolerance=1e-4),
    # Quality (#490): blur widths above about Quality pixels (default 15),
    # at sizes 8 (x: 15 pixels wide, not reduced; y: 16), 12 and 20
    case("Erode (blur) size 8, Quality 15", ("Erode", {"size": 8}),
         ("eu.cimg.ErodeBlur", {"size": [8, 8]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 12, Quality 15", ("Erode", {"size": 12}),
         ("eu.cimg.ErodeBlur", {"size": [12, 12]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 20, Quality 15", ("Erode", {"size": 20}),
         ("eu.cimg.ErodeBlur", {"size": [20, 20]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 8, Quality 15, square", ("Erode", {"size": 8}),
         ("eu.cimg.ErodeBlur", {"size": [8, 8]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -12, blur 0.5, Quality 15",
         ("Erode", {"size": -12, "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [-12, -12], "blur": .5}),
         input="mask", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -20, square", ("Erode", {"size": -20}),
         ("eu.cimg.ErodeBlur", {"size": [-20, -20]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 4, Quality 5", ("Erode", {"size": 4,
                                                      "quality": 5}),
         ("eu.cimg.ErodeBlur", {"size": [4, 4], "quality": 5}),
         input="mask", channels="rgba", tolerance=1e-4),
    # an odd factor (5) at Quality 4
    case("Erode (blur) size 9, Quality 4", ("Erode", {"size": 9,
                                                      "quality": 4}),
         ("eu.cimg.ErodeBlur", {"size": [9, 9], "quality": 4}),
         input="mask", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -6, blur 0.3, Quality 4, square",
         ("Erode", {"size": -6, "blur": .3, "quality": 4}),
         ("eu.cimg.ErodeBlur", {"size": [-6, -6], "blur": .3,
                                "quality": 4}),
         input="rect", channels="rgba", tolerance=1e-4),
    # per-axis sizes (#491); with different signs, only the larger size (in
    # pixels: x is divided by the PAR) is applied
    case("Erode (blur) size 3,1, square", ("Erode", {"size": [3, 1]}),
         ("eu.cimg.ErodeBlur", {"size": [3, 1]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -1,-3, square", ("Erode", {"size": [-1, -3]}),
         ("eu.cimg.ErodeBlur", {"size": [-1, -3]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 0,4", ("Erode", {"size": [0, 4]}),
         ("eu.cimg.ErodeBlur", {"size": [0, 4]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -2,1, square", ("Erode", {"size": [-2, 1]}),
         ("eu.cimg.ErodeBlur", {"size": [-2, 1]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2,-3, blur 0.5, square",
         ("Erode", {"size": [2, -3], "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [2, -3], "blur": .5}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 4,-0.5, square", ("Erode", {"size": [4, -.5]}),
         ("eu.cimg.ErodeBlur", {"size": [4, -.5]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -3,3, square (y is larger in pixels)",
         ("Erode", {"size": [-3, 3]}),
         ("eu.cimg.ErodeBlur", {"size": [-3, 3]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 12,-2, square", ("Erode", {"size": [12, -2]}),
         ("eu.cimg.ErodeBlur", {"size": [12, -2]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 0 (ErodeBlur 0: no change)",
         ("Erode", {"size": 0, "blur": 1}),
         ("eu.cimg.ErodeBlur", {"size": [0, 0], "blur": 1}), input="mask",
         channels="rgba"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # The reduced blur with an odd factor (#565): the reference's
        # enlargement along x samples half a pixel before the block centre,
        # for an odd factor as for an even one (BlurCImg.py, #543); ours
        # samples at the block centre. Reference rule: along x, pixel X
        # takes the reduced value at (X - f/2)/f, for an odd f too, where
        # ours takes (X + 0.5)/f - 0.5, the centre of the block on its
        # reduced pixel. It is a defect: a half-pixel shift of the image
        # along x only, with no counterpart along y and none without a
        # reduction, so that the eroded edge moves half a pixel right of
        # where the source and the unreduced blur put it. Measured (size 9,
        # Quality 4: f = 5 along both axes, on the mask, which varies along
        # x only): ours with the reference's x position leaves 32 of 1024
        # pixels (x = 27) past the tolerance, within 0.017 (the remap is
        # steep there: shifted by 0.48 pixel instead of 0.5, they are within
        # 0.004); with the centred one, 64 pixels (x = 26, 27), up to 0.374.
        # The twin allows those pixels, each within 0.38.
        ("Erode (blur) size 9, Quality 4", twin(66, 0.38)),
        ("Erode (blur) size 12, Quality 15", twin(34, 0.43)),
        ("Erode (blur) size 12, source at 3,5", twin(34, 0.43)),
        ("Erode (blur) size -12, blur 0.5, Quality 15", twin(291, 0.076)),
        ("Erode (blur) size 4, Quality 5", twin(66, 0.3)),
        # ErodeBlur's per-axis sizes (#543). Both apply only the larger
        # size in pixels (x if they are equal) when the signs differ, the
        # other taken as 0, and one pass with the thresholds of the radius
        # sqrt(rx ry) when both axes are blurred. Ours does not blur an axis
        # of size 0, and its thresholds then use the other radius alone.
        # Reference rule (in the first version of this PR): an axis below
        # 0.2 pixel (also 0, or the axis dropped for its sign) is raised to
        # min(0.2, the other radius), so that both axes are always blurred
        # and the thresholds use sqrt(r 0.2): size 0,4 erodes as 4,0.2.
        # Measured at the fix: size 0,4 (on the mask): 160 of 1024 pixels,
        # up to 0.37; on the square, size -2,1: 212 pixels, 2,-3 with Blur
        # 0.5: 320, 4,-0.5: 192, -3,3: 220, up to 0.52, 0.25, 0.59 and 0.54.
        # Why not copied: a size of 0 on an axis asks for no erosion along
        # it, and the reference's raise to 0.2 pixel erodes along it anyway
        # and changes the thresholds of the other axis (a defect). Their
        # twins allow those pixels, each within a bound.
        ("Erode (blur) size 0,4", twin(162, 0.37)),
        ("Erode (blur) size -2,1, square", twin(215, 0.53)),
        ("Erode (blur) size 2,-3, blur 0.5, square", twin(324, 0.26)),
        ("Erode (blur) size 4,-0.5, square", twin(194, 0.59)),
        ("Erode (blur) size -3,3, square (y is larger in pixels)",
         twin(223, 0.55)),
        # ErodeBlur's thresholds at radii up to 1 pixel (#543). Ours meets
        # the r > 1 branch at r = 1: the high threshold of r <= 1 is
        # (1 + r - r^2)/(1 + 3r) - d r^2 and its Blur step r^2/(1 + 3r) +
        # d r^2, with d = 1/4 - c - kHigh = 0.00646. Reference (in the
        # first version of this PR): no d r^2 term, so at r = 1 the high
        # threshold jumps from 0.25 (r <= 1) to c + kHigh = 0.2435 (r > 1),
        # and its step from 0.25 to 0.2565: the output jumps by about 0.003
        # next to the edge; c = 0.1192628, kLow = 0.1094728 and
        # kHigh = 0.1242772, fitted to the reference within 1e-6 (sizes up
        # to 7.5 pixels; ours: 0.119263, 0.109473, 0.124277). Measured at
        # the fix: defaults (size -1, r = 0.968): 160 of 1024 pixels, up to
        # 0.023; size 0.5: 60 pixels, up to 0.002; sizes 0.05 and -0.05: 68
        # pixels, up to 0.0017. Their twins allow those pixels, each within
        # a bound.
        ("Erode (blur) defaults (ErodeBlur)", twin(162, 0.023)),
        ("Erode (blur) size 0.5, square (ErodeBlur 0.5)", twin(62, 0.0021)),
        ("Erode (blur) size 0.05, square", twin(70, 0.0019)),
        ("Erode (blur) size -0.05, square", twin(70, 0.0019))],
}
