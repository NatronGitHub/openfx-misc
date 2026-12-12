"""The compatibility cases of LensDistortion (net.sf.openfx.LensDistortion)."""

from cases.common import (DOCUMENTED, HEIGHT, INNER, PAR, WIDTH, case, ofx_id,
    twin)

CASES = []

# LensDistortion: the knobs and params of a few cases (see the cases).
LENS_K1K2C = {"distortionDenominator0": .1, "distortionDenominator1": .05,
              "centre": [.1, .2]}

OFX_LENS_K1K2C = {"k1": .1, "k2": .05, "center": [.1, .2]}

LENS_ANAMORPHIC = {"lens": "Anamorphic", "anamorphicSqueeze": 2,
                   "distortionDenominator0": .1,
                   "distortionDenominatorX00": .1,
                   "distortionDenominatorY00": .05}

OFX_LENS_ANAMORPHIC = {"lens": "Anamorphic", "k1": .1, "anamorphicSqueeze": 2,
                       "asymmetricDistortion": [.1, .05]}

# version 5: Twist and Scale too (with all the other params of the model)
LENS_TWIST = dict(LENS_ANAMORPHIC, distortionDenominator1=.05,
                  centre=[.1, .2], anamorphicTwist=20,
                  anamorphicScale=[1.2, .9])

OFX_LENS_TWIST = dict(OFX_LENS_ANAMORPHIC, k2=.05, center=[.1, .2],
                      anamorphicTwist=20, anamorphicScale=[1.2, .9])

# The exact inverse of the Nuke model with K1 = 0.1 only (center 0, pixel
# aspect ratio PAR): see the "exact inverse" case. x and y are normalised by
# the same length, WIDTH / 2: the model normalises by the larger half size of
# the format, in pixels (here WIDTH = HEIGHT).
_LENS_NORM_X = "(%r * (x + 0.5 - %g) / %g)" % (PAR, WIDTH / 2, WIDTH / 2)

_LENS_NORM_Y = "((y + 0.5 - %g) / %g)" % (HEIGHT / 2, WIDTH / 2)

_LENS_RADIUS2 = "(%s * %s + %s * %s)" % (
    _LENS_NORM_X, _LENS_NORM_X, _LENS_NORM_Y, _LENS_NORM_Y)

# the distorted radius over the undistorted one
_LENS_RATIO = "(2 / (1 + sqrt(1 - 4 * 0.1 * %s)))" % _LENS_RADIUS2

_LENS_EXACT_U = "(%s * %s * %g / %r + %g) / %d" % (
    _LENS_NORM_X, _LENS_RATIO, WIDTH / 2, PAR, WIDTH / 2, WIDTH)

_LENS_EXACT_V = "(%s * %s * %g + %g) / %d" % (
    _LENS_NORM_Y, _LENS_RATIO, WIDTH / 2, HEIGHT / 2, HEIGHT)

# The exact inverse of the model with Twist 45, Scale 2,0.5 and no radial
# terms (center 0): the linear map R(45) diag(1/2, 2) R(-45) of the
# normalised coordinates, [[1.25, -0.75], [-0.75, 1.25]].
_LENS_LINEAR_U = "((1.25 * %s - 0.75 * %s) * %g / %r + %g) / %d" % (
    _LENS_NORM_X, _LENS_NORM_Y, WIDTH / 2, PAR, WIDTH / 2, WIDTH)

_LENS_LINEAR_V = "((1.25 * %s - 0.75 * %s) * %g + %g) / %d" % (
    _LENS_NORM_Y, _LENS_NORM_X, WIDTH / 2, HEIGHT / 2, HEIGHT)


def lens_map(layer):
    """The nuke_post that copies a LensDistortion2 STMap layer to R and G.

    Args:
        layer: "backward" (the map of Redistort) or "forward" (Undistort).

    Returns:
        The Python lines (a string) that replace `n` with a Copy node.
    """
    return ("copy = nuke.nodes.Copy(inputs=[n, n])\n"
            "copy['from0'].setValue('%s.u')\n"
            "copy['to0'].setValue('rgba.red')\n"
            "copy['from1'].setValue('%s.v')\n"
            "copy['to1'].setValue('rgba.green')\n"
            "n = copy" % (layer, layer))


CASES += [
    # LensDistortion, Nuke model: K1 and K2 are the first and second
    # radial denominator coefficients of the reference's NukeX Classic model
    # (distortionDenominator0, 1), Center its centre, Squeeze and Asymmetric
    # its anamorphic squeeze and X00, Y00 denominator coefficients (with the
    # Anamorphic lens type). Undistort is the reference's Mode when it is
    # created from the menu (nuke.nodes gives STMap, so the cases set it).
    # Redistort: tolerance 2e-3, as STMap.
    # Undistort: ours is the exact inverse of our Redistort; the reference
    # host's inversion is approximate (its tooltip: "not an exact process"),
    # and ours differs from it by up to 0.0117 and 0.0059.
    case("LensDistortion k1 0.1 (default: undistort)",
         ("LensDistortion2", {"output": "Undistort",
                              "distortionDenominator0": .1}),
         (ofx_id("LensDistortion"), {"k1": .1}),
         input="ramp", region=INNER, channels="rgba", tolerance=0.0125),
    case("LensDistortion k1 -0.1, undistort",
         ("LensDistortion2", {"output": "Undistort",
                              "distortionDenominator0": -0.1}),
         (ofx_id("LensDistortion"), {"k1": -0.1, "direction": "Undistort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=0.0065),
    case("LensDistortion k1 0.1, redistort (distort)",
         ("LensDistortion2", {"output": "Redistort",
                              "distortionDenominator0": .1}),
         (ofx_id("LensDistortion"), {"k1": .1, "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    case("LensDistortion k1 0.1, k2 0.05, center 0.1,0.2, redistort",
         ("LensDistortion2", dict(LENS_K1K2C, output="Redistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_K1K2C,
                                         direction="Distort")),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    case("LensDistortion squeeze 2, asymmetric 0.1,0.05, redistort",
         ("LensDistortion2", dict(LENS_ANAMORPHIC, output="Redistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_ANAMORPHIC,
                                         direction="Distort")),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    # A spherical lens (the default) ignores the anamorphic params (Undistort:
    # the tolerance of the first case)
    case("LensDistortion spherical lens, squeeze 2, twist 20, scale 1.5, asymmetric 0.1,0.05",
         ("LensDistortion2", {"output": "Undistort", "distortionDenominator0": .1,
                              "anamorphicSqueeze": 2, "anamorphicTwist": 20,
                              "anamorphicScale": [1.5, 1.5],
                              "distortionDenominatorX00": .1,
                              "distortionDenominatorY00": .05}),
         (ofx_id("LensDistortion"), {"k1": .1, "anamorphicSqueeze": 2, "anamorphicTwist": 20,
                                     "anamorphicScale": [1.5, 1.5],
                                     "asymmetricDistortion": [.1, .05]}),
         input="ramp", region=INNER, channels="rgba", tolerance=0.0125),
    # The STMap output mode against the reference's backward (Distort) and
    # forward (Undistort) maps, copied to red and green: the model itself,
    # without the filter. The reference's forward map is not the exact
    # inverse of its backward map (see KNOWN).
    case("LensDistortion STMap distort, k1 0.1, k2 0.05, center 0.1,0.2",
         ("LensDistortion2", dict(LENS_K1K2C, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_K1K2C, direction="Distort",
                                         outputMode="STMap")),
         nuke_post=lens_map("backward"),
         input="ramp", region=INNER, channels="rg", tolerance=1e-5),
    # Undistort: ours is the exact inverse of our Redistort; the reference
    # host's inversion is approximate (its tooltip: "not an exact process"),
    # and ours differs from it by up to 0.0067 in u, v (0.2 pixel) in the
    # compared region. Where the model has no inverse (the bottom-left corner
    # and the pixel 26,5), ours is transparent black: no source position maps
    # there, which only happens with extreme parameters (beyond a fold of the
    # model). The compared region (x from 8, y from 10) leaves out those
    # pixels and the ones next to them.
    case("LensDistortion STMap undistort, k1 0.1, k2 0.05, center 0.1,0.2",
         ("LensDistortion2", dict(LENS_K1K2C, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_K1K2C,
                                         direction="Undistort",
                                         outputMode="STMap")),
         nuke_post=lens_map("forward"),
         input="ramp", region=(8, 10, 27, 27), channels="rg", tolerance=0.0075),
    # Our own exactness: with K1 only, the inverse has a closed form (with r
    # the normalised radius of the output pixel, the source is at r times
    # 2 / (1 + sqrt(1 - 4 K1 r^2))); the reference host only evaluates it,
    # with an Expression node. Our Undistort STMap matches it to 3e-5 in u,
    # v (1e-3 pixel: our Newton solver stops at a step of 1e-4 pixel, with a
    # finite-difference Jacobian; it differs by up to 2.3e-5, in the
    # corners), on the whole inner region (the model has an inverse
    # everywhere there).
    case("LensDistortion STMap undistort k1 0.1, exact inverse",
         ("Expression", {"expr0": _LENS_EXACT_U, "expr1": _LENS_EXACT_V,
                         "expr2": "1", "expr3": "1"}),
         (ofx_id("LensDistortion"), {"k1": .1, "direction": "Undistort",
                                     "outputMode": "STMap"}),
         input="ramp", region=INNER, channels="rg", tolerance=3e-5),
    case("LensDistortion STMap distort, squeeze 2, asymmetric 0.1,0.05",
         ("LensDistortion2", dict(LENS_ANAMORPHIC, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_ANAMORPHIC,
                                         direction="Distort",
                                         outputMode="STMap")),
         nuke_post=lens_map("backward"),
         input="ramp", region=INNER, channels="rg", tolerance=1e-5),
    case("LensDistortion STMap distort, twist 20, scale 1.2,0.9",
         ("LensDistortion2", dict(LENS_TWIST, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST, direction="Distort",
                                         outputMode="STMap")),
         nuke_post=lens_map("backward"),
         input="ramp", region=INNER, channels="rg", tolerance=1e-5),
    # Undistort (the default) with Twist 45 and Scale 2,0.5 (DOCUMENTED,
    # below: a defect of the reference host). Ours is the exact inverse of
    # the model: its Undistort STMap matches an independent inverse to 0.01
    # pixel, and its Redistort matches the reference host to 1e-5, so both
    # use the same model. The reference host's inversion is approximate (its
    # tooltip: "not an exact process"): here it is off by a median of 0.33
    # pixel and up to 15 pixels. Of the 484 compared pixels, 444 differ by
    # more than the tolerance (2e-3) in a channel: 359 of the 360 where the
    # model has an inverse, and 85 of the 124 where it has none (a diagonal
    # band beyond its fold), where ours is transparent black and the
    # reference gives an opaque value; on the other 39, both are black.
    # The error comes from the anisotropic Scale, not from the radial
    # terms: with no radial distortion (the inverse is linear), Twist 45
    # and Scale 2,0.5, the reference host's map has no value (-1) over 346
    # of the 484 pixels, the centre included, and it renders them black.
    # "LensDistortion STMap undistort twist 45, scale 2,0.5, exact inverse"
    # below checks our exactness there.
    case("LensDistortion twist 45, scale 2,0.5, undistort",
         ("LensDistortion2", dict(LENS_TWIST, output="Undistort",
                                  anamorphicTwist=45,
                                  anamorphicScale=[2, .5])),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST, anamorphicTwist=45,
                                         anamorphicScale=[2, .5])),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    # Our own exactness where the reference host's inversion fails (above):
    # with no radial terms, Twist 45 and Scale 2,0.5, the inverse is the
    # linear map of _LENS_LINEAR_U and _LENS_LINEAR_V, which the reference
    # host only evaluates, with an Expression node. Our Undistort STMap
    # matches it to 3e-5 in u, v on the whole inner region.
    case("LensDistortion STMap undistort twist 45, scale 2,0.5, exact inverse",
         ("Expression", {"expr0": _LENS_LINEAR_U, "expr1": _LENS_LINEAR_V,
                         "expr2": "1", "expr3": "1"}),
         (ofx_id("LensDistortion"), {"lens": "Anamorphic",
                                     "anamorphicTwist": 45,
                                     "anamorphicScale": [2, .5],
                                     "direction": "Undistort",
                                     "outputMode": "STMap"}),
         input="ramp", region=INNER, channels="rg", tolerance=3e-5),
    # Undistort: ours is the exact inverse of our Redistort; the reference
    # host's inversion is approximate (its tooltip: "not an exact process"),
    # and ours differs from it by up to 0.025 (0.2 to 0.4 pixel on the ramp)
    # in the compared region. Where the model has no inverse (the bottom-right
    # corner, rows 5 to 7), ours is transparent black, as above: the compared
    # region (x 7 to 25, y from 10) leaves out those pixels and the ones next
    # to them.
    case("LensDistortion twist 20, scale 1.2,0.9, undistort",
         ("LensDistortion2", dict(LENS_TWIST, output="Undistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST)),
         input="ramp", region=(7, 10, 26, 27), channels="rgba", tolerance=0.027),
    # Where the model minifies (Scale above 1, or a negative K1, with
    # Redistort), ours stretches the filter's kernel over the footprint of
    # the output pixel in the source (with the one-pixel kernel, these three
    # cases differ by 0.013 to 0.017). "twist 20, scale 1.2,0.9, redistort"
    # and "k1 -0.1, redistort" differ by 1.97e-3 and 1.99e-3 (the shape of
    # the stretched kernel): tolerance 2.5e-3, for a margin.
    case("LensDistortion twist 20, scale 1.2,0.9, redistort",
         ("LensDistortion2", dict(LENS_TWIST, output="Redistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST, direction="Distort")),
         input="ramp", region=INNER, channels="rgba", tolerance=2.5e-3),
    case("LensDistortion scale 1.5,1.5, redistort",
         ("LensDistortion2", {"output": "Redistort", "lens": "Anamorphic",
                              "anamorphicScale": [1.5, 1.5]}),
         (ofx_id("LensDistortion"), {"lens": "Anamorphic", "anamorphicScale": [1.5, 1.5],
                                     "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    case("LensDistortion k1 -0.1, redistort",
         ("LensDistortion2", {"output": "Redistort",
                              "distortionDenominator0": -0.1}),
         (ofx_id("LensDistortion"), {"k1": -0.1, "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2.5e-3),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # The reference host's inversion is approximate, and has no value at
        # all over most of the image with an anisotropic Scale and no radial
        # terms; ours is the exact inverse (see the case): a reference
        # defect. 444 of the 484 compared pixels differ, so it keeps its
        # twin.
        ("LensDistortion twist 45, scale 2,0.5, undistort", twin(449, 3.0))],
}

# Parameter order (test_param_order.py).
    # the Nuke model's coefficients are LensDistortion2's NukeX Classic
    # knobs; Direction is its Mode (output)
PARAM_NAMES = {
    "k1": "distortionDenominator0", "k2": "distortionDenominator1",
    "center": "centre", "direction": "output"}
