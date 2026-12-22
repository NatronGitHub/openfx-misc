"""The compatibility cases of DefocusCImg (net.sf.cimg.CImgDefocus)."""

from cases.common import (CIMG, DOCUMENTED, HEIGHT, IMAGES, MASKED, Script,
    WIDTH, case, twin)

CASES = []

# The ramp element on the left of the image (see common.py), in the
# WIDTH x HEIGHT format on both sides.
IMAGES["element_in_format"] = dict(IMAGES["element"],
                                   format=(0, 0, WIDTH, HEIGHT))

# Defocus: the reference's Disc (its only aperture) is DefocusCImg's Disc
# at Filter Shape 1, the span disc of CImgAperture.h: the ellipse of radii
# (Defocus*Aspect Ratio/PAR, Defocus) in pixels, its quarters one pixel
# apart, each row a span with a partially covered end pixel. Edge pixels
# are repeated outside the input, and the bounding box grows by the kernel.


def defocus_case(name, nuke_knobs, ofx_params, image="impulse", **kwargs):
    """Defocus against DefocusCImg.

    Args:
        name: what the case checks (the case name is "Defocus " + name).
        nuke_knobs: the knobs of the reference node.
        ofx_params: the params of DefocusCImg.
        image: the Source input.
        **kwargs: more case() arguments (channels, tolerance, ...).

    Returns:
        The case.
    """
    return case("Defocus " + name, ("Defocus", nuke_knobs),
                (CIMG + "CImgDefocus", ofx_params), input=image, **kwargs)


CASES += [
    defocus_case("defaults, %s (DefocusCImg defaults)" % _image, {}, {},
                 image=_image)
    for _image in ("impulse", "ramp", "white")]
CASES += [
    defocus_case("%g, %s (DefocusCImg Defocus)" % (_d, _image),
                 {"defocus": _d}, {"defocus": _d}, image=_image)
    for _d, _images in ((.5, ("impulse",)), (2.5, ("impulse", "ramp")),
                        (5., ("impulse", "ramp", "white")),
                        (7.7, ("impulse",)), (10., ("impulse", "ramp")),
                        (20., ("ramp",)))
    for _image in _images]
CASES += [
    defocus_case("5, aspect ratio 2 (DefocusCImg Aspect Ratio)",
                 {"defocus": 5., "ratio": 2.}, {"defocus": 5., "ratio": 2.}),
    defocus_case("5, aspect ratio 0.5 (DefocusCImg Aspect Ratio)",
                 {"defocus": 5., "ratio": .5}, {"defocus": 5., "ratio": .5}),
    defocus_case("5, scaling 2 1 (DefocusCImg Scaling)",
                 {"defocus": 5., "scale": [2., 1.]},
                 {"defocus": 5., "scale": [2., 1.]}),
    defocus_case("5, scaling 1 0.5, ramp (DefocusCImg Scaling)",
                 {"defocus": 5., "scale": [1., .5]},
                 {"defocus": 5., "scale": [1., .5]}, image="ramp"),
    # all the channels, premultiplied (alpha blurred as the colours)
    defocus_case("5, premultiplied (DefocusCImg)", {"defocus": 5.},
                 {"defocus": 5.}, image="premult", channels="rgba"),
    # alpha not processed: the premultiplied image's alpha passes through
    defocus_case("5, channels rgb (DefocusCImg Process A off)",
                 {"defocus": 5., "channels": Script("rgb")},
                 {"defocus": 5., "NatronOfxParamProcessA": 0},
                 image="premult", channels="rgba"),
    defocus_case("5, mix 0.5 (DefocusCImg Mix)", {"defocus": 5., "mix": .5},
                 {"defocus": 5., "mix": .5}, image="ramp"),
]
CASES += [
    case("Defocus 5, masked%s (DefocusCImg Mask%s)" % (_what, _what),
         ("Defocus", dict(MASKED, defocus=5., **_knobs)),
         (CIMG + "CImgDefocus", dict({"defocus": 5.}, **_params)),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"})
    for _what, _knobs, _params in (
        ("", {}, {}),
        (", invert", {"invert_mask": True}, {"maskInvert": 1}),
        (", fringe", {"fringe": True}, {"maskFringe": 1}))]
CASES += [
    # an input defined in a box: its edge pixels repeated around it, and
    # the bounding box (the region of definition) grown by the kernel,
    # 3 pixels (ceil(3/PAR) along x), but not beyond the format (x = 0)
    defocus_case("3, ramp in a box (DefocusCImg Defocus)", {"defocus": 3.},
                 {"defocus": 3.}, image="element_in_format"),
    # Below twice Quality (20 by default), every row of the input is used;
    # from twice Quality on, one row in n = floor(Defocus/Quality), the
    # rows y where y is a multiple of n (each output pixel normalized by
    # the weights of its rows): the impulse at an even y gives twice its
    # blur at Defocus 45, at an odd y none. The reference leaves out the
    # lowest of these rows below the image (DOCUMENTED, below): the strict
    # cases on the hash image (and the impulse at Defocus 10, Quality 4)
    # stay xfail, and their twins allow the differing pixels of the bottom
    # rows that it changes (y < Defocus).
    defocus_case("30, hash (DefocusCImg Defocus, below twice the Quality)",
                 {"defocus": 30.}, {"defocus": 30.}, image="hash"),
    defocus_case("45, impulse (DefocusCImg Quality)",
                 {"defocus": 45.}, {"defocus": 45.}),
    defocus_case("12, quality 4, impulse (DefocusCImg Quality)",
                 {"defocus": 12., "quality": 4.},
                 {"defocus": 12., "quality": 4}),
]


def _defocus_quality_case(d, q, image, extra_nuke=None, extra_ofx=None,
                          label="", what="Quality"):
    """A reduced-Quality case (see above).

    Args:
        d: Defocus.
        q: the reference's Quality (DefocusCImg's is int(q)).
        image: the Source input.
        extra_nuke: more knobs of the reference node.
        extra_ofx: more params of DefocusCImg.
        label: what the extra knobs and params set, in the case name (e.g.
            "full precision, ").
        what: the param that the case checks.

    Returns:
        The case.
    """
    name = "%g, %squality %g, %s" % (d, label, q, image)
    knobs = dict({"defocus": d, "quality": q}, **(extra_nuke or {}))
    params = dict({"defocus": d, "quality": int(q)}, **(extra_ofx or {}))
    return defocus_case("%s (DefocusCImg %s)" % (name, what), knobs, params,
                        image=image)


CASES += [
    _defocus_quality_case(_d, _q, _image) for _d, _q, _image in (
        (45., 20., "hash"), (10., 4., "impulse"), (10., 4., "hash"),
        (12., 4., "hash"), (16., 4., "hash"),
        # the reference truncates Quality to an integer
        (10., 2.5, "hash"), (5., 1., "hash"))]
CASES += [
    # Full Precision: the same blur, without the FFT
    defocus_case("5, full precision, impulse (DefocusCImg Method)",
                 {"defocus": 5., "method": "full precision"},
                 {"defocus": 5., "method": 1})]
CASES += [_defocus_quality_case(45., 20., "hash",
                                {"method": "full precision"},
                                {"method": 1}, label="full precision, ",
                                what="Method")]
CASES += [
    # Quality 0 (DOCUMENTED, below)
    defocus_case("10, quality 0, hash (DefocusCImg Quality)",
                 {"defocus": 10., "quality": 0.},
                 {"defocus": 10., "quality": 0}, image="hash"),
    defocus_case("3, ramp in a box, bounding box (DefocusCImg Defocus)",
                 {"defocus": 3.}, {"defocus": 3.}, image="element_in_format",
                 context="general", compare="rod", channels="rgba",
                 tolerance=1e-6),
]
CASES += [
    # one channel: red only (the others pass through)
    defocus_case("5, channels red (DefocusCImg Process R, G, B, A)",
                 {"defocus": 5., "channels": "rgba.red"},
                 {"defocus": 5., "NatronOfxParamProcessR": 1,
                  "NatronOfxParamProcessG": 0, "NatronOfxParamProcessB": 0,
                  "NatronOfxParamProcessA": 0},
                 image="premult", channels="rgba"),
]

# DefocusCImg's other apertures (Filter Type, Filter Shape, the Bladed and
# Image params), which the reference's Defocus does not have, against
# ZDefocus2's: its depth 2 everywhere and its focus 1, at Size 20 and
# Maximum Size 40, give the blur radius 10, whose kernel level has the
# radius 10.0925 (see zdefocus_case() in ZDefocusCImg.py). At that
# Defocus, DefocusCImg blurs with the same kernels as ZDefocusCImg, whose
# cases these follow, with their tolerances.
_DEFOCUS_LEVEL_RADIUS = 10.092493016503026
# the Bladed filter's tolerance, as for ZDefocusCImg's cases at that radius
_DEFOCUS_BLADED_TOLERANCE = 2.5e-3


def defocus_aperture_case(name, nuke_params, ofx_params, filter_image=None,
                          **kwargs):
    """ZDefocus2 at depth 2 against DefocusCImg at the same blur radius.

    Args:
        name: what the case checks (the case name is "Defocus aperture, "
            + name).
        nuke_params: the knobs of ZDefocus2 (beyond its size, max_size,
            math and center).
        ofx_params: the params of DefocusCImg (beyond defocus).
        filter_image: the Filter input, if any.
        **kwargs: more case() arguments (tolerance, region).

    Returns:
        The case.
    """
    kwargs.setdefault("tolerance", 1e-3)
    return case("Defocus aperture, " + name,
                ("ZDefocus2", dict({"size": 20., "max_size": 40.,
                                    "math": "depth", "center": 1.},
                                   **nuke_params)),
                (CIMG + "CImgDefocus",
                 dict({"defocus": _DEFOCUS_LEVEL_RADIUS}, **ofx_params)),
                nuke_inputs=["impulse"] + ([filter_image] if filter_image
                                           else []),
                clips=dict({"Source": "impulse"},
                           **({"Filter": filter_image} if filter_image
                              else {})),
                nuke_post=("d = nuke.nodes.Expression("
                           "inputs=[images['impulse']], expr0='2')\n"
                           "d['channel0'].fromScript('depth.Z')\n"
                           "n.setInput(0, d)"),
                **kwargs)


_IMAGE = {"filter_type": "image", "legacy_resize_mode": False}
CASES += [
    defocus_aperture_case("filter shape 0 (DefocusCImg Filter Shape)",
                          {"shape": 0.}, {"filterShape": 0.}),
    defocus_aperture_case("filter shape 0.5 (DefocusCImg Filter Shape)",
                          {"shape": .5}, {"filterShape": .5}),
    defocus_aperture_case("bladed (DefocusCImg Filter Type)",
                          {"filter_type": "bladed"}, {"filterType": "Bladed"},
                          tolerance=_DEFOCUS_BLADED_TOLERANCE),
    defocus_aperture_case("bladed, 6 blades, roundness 0, rotation 90 "
                          "(DefocusCImg Blades, Roundness, Rotation)",
                          {"filter_type": "bladed", "blades": 6,
                           "roundness": 0., "rotation": 90.},
                          {"filterType": "Bladed", "blades": 6,
                           "roundness": 0., "rotation": 90.},
                          tolerance=_DEFOCUS_BLADED_TOLERANCE),
    defocus_aperture_case("bladed, roundness -0.5, interior (DefocusCImg "
                          "Roundness)",
                          {"filter_type": "bladed", "roundness": -.5},
                          {"filterType": "Bladed", "roundness": -.5},
                          region=(10, 10, 23, 23)),
    # the interior, where the inner controls move the reference by 2.1e-3
    # (see the ZDefocusCImg case)
    defocus_aperture_case("bladed, inner size 0.5, feather 0.2, brightness "
                          "0.3, interior (DefocusCImg Inner Size, Inner "
                          "Feather, Inner Brightness)",
                          {"filter_type": "bladed", "inner_size": .5,
                           "inner_feather": .2, "inner_brightness": .3},
                          {"filterType": "Bladed", "innerSize": .5,
                           "innerFeather": .2, "innerBrightness": .3},
                          region=(10, 10, 23, 23)),
    defocus_aperture_case("bladed, catadioptric 0.5 (DefocusCImg "
                          "Catadioptric, Catadioptric Size)",
                          {"filter_type": "bladed", "catadioptric": True,
                           "catadioptric_size": .5},
                          {"filterType": "Bladed", "catadioptric": 1,
                           "catadioptricSize": .5},
                          tolerance=_DEFOCUS_BLADED_TOLERANCE),
    defocus_aperture_case("image, cubic (DefocusCImg Image Filter)",
                          _IMAGE, {"filterType": "Image"},
                          filter_image="bokeh_kernel"),
    defocus_aperture_case("image, impulse (DefocusCImg Image Filter)",
                          dict(_IMAGE, image_filter="impulse"),
                          {"filterType": "Image", "imageFilter": "Impulse"},
                          filter_image="bokeh_kernel"),
    defocus_aperture_case("image, filter channel red (DefocusCImg Filter "
                          "Channel)",
                          dict(_IMAGE, filter_channel=Script("rgba.red")),
                          {"filterType": "Image", "filterChannel": "R"},
                          filter_image="bokeh_kernel"),
    defocus_aperture_case("image, use input channels (DefocusCImg Use "
                          "Input Channels)",
                          dict(_IMAGE, use_input_channels=True),
                          {"filterType": "Image", "useInputChannels": 1},
                          filter_image="bokeh_kernel"),
    # the Lanczos4 resize of the Filter's sharp edges has negative lobes
    # (Cubic has none), which Clamp Image Filter sets to 0
    defocus_aperture_case("image, lanczos4, clamp (DefocusCImg Clamp Image "
                          "Filter)",
                          dict(_IMAGE, image_filter="lanczos4",
                               clamp_image_filter=True),
                          {"filterType": "Image", "imageFilter": "Lanczos4",
                           "clampImageFilter": 1},
                          filter_image="bokeh_kernel"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # The reference's Quality is the row step of its blur: from
        # Defocus = 2*Quality on, it uses one input row in
        # n = floor(Defocus/floor(Quality)), the rows whose y is a multiple
        # of n, each output pixel normalized by the weights of the rows it
        # uses (its renders of the impulse and the hash image follow that
        # rule within 2.3e-10). DefocusCImg does the same (a feature: fewer
        # rows, faster), and a Quality below 1 is 1 on both sides. Below
        # the image, the reference leaves out a row: when y - R is negative
        # and not a multiple of n (R = ceil(Defocus), the kernel's vertical
        # half-size), the first row that it uses for the output row y is one
        # row step above the lowest multiple of n within the kernel, which
        # it leaves out (its renders follow this rule within 4.5e-8, on the
        # hash image at Defocus 5, Quality 1 and at Defocus 10, Quality 4).
        # DefocusCImg uses every sampled row within the kernel: leaving out a
        # row that the kernel covers, only below the image and only for some
        # rows, darkens and shifts the blur there by a rule that no knob
        # asks for (a defect, not copied). Only the rows y < R differ (at
        # Defocus 45, every row of the image). Each
        # twin allows the pixels of those rows that differ, up to the
        # count and the largest difference measured (in its comment), plus
        # a margin.
        # measured: 512 pixels past the tolerance, up to 0.00318
        ("Defocus 45, quality 20, hash (DefocusCImg Quality)",
         twin(520, 0.0033)),
        # measured: 30 pixels, up to 0.000451
        ("Defocus 10, quality 4, impulse (DefocusCImg Quality)",
         twin(32, 0.00047)),
        # measured: 160 pixels, up to 0.0307
        ("Defocus 10, quality 4, hash (DefocusCImg Quality)",
         twin(165, 0.032)),
        # measured: 256 pixels, up to 0.0332
        ("Defocus 12, quality 4, hash (DefocusCImg Quality)",
         twin(260, 0.035)),
        # measured: 384 pixels, up to 0.0519
        ("Defocus 16, quality 4, hash (DefocusCImg Quality)",
         twin(390, 0.054)),
        # measured: 256 pixels, up to 0.118
        ("Defocus 10, quality 2.5, hash (DefocusCImg Quality)",
         twin(260, 0.123)),
        # measured: 128 pixels, up to 0.255
        ("Defocus 5, quality 1, hash (DefocusCImg Quality)",
         twin(130, 0.265)),
        # measured: 288 pixels, up to 0.278
        ("Defocus 10, quality 0, hash (DefocusCImg Quality)",
         twin(292, 0.29)),
        # measured: 512 pixels, up to 0.00318
        ("Defocus 45, full precision, quality 20, hash (DefocusCImg Method)",
         twin(520, 0.0033)),
        # DefocusCImg's Image filter is ZDefocusCImg's (CImgAperture.h), so
        # it differs from the reference's as in ZDefocusCImg's image cases
        # (see their note): the reference's kernel size goes in steps of one
        # pixel, and DefocusCImg's follows the blur radius continuously (the
        # Filter's larger dimension spans 2r pixels: 21 x 11 pixels here),
        # so that a defocus that grows by a fraction of a pixel grows the
        # blur too, where the reference's jumps by whole pixels (an accepted
        # difference).
        # The differences are at the kernel's edges; the twins allow those
        # pixels, up to the count and the largest difference measured (in
        # each comment), plus a margin.
        # measured: 96 pixels, up to 0.00811
        ("Defocus aperture, image, cubic (DefocusCImg Image Filter)",
         twin(98, 0.0085)),
        # measured: 20 pixels, up to 0.015
        ("Defocus aperture, image, impulse (DefocusCImg Image Filter)",
         twin(22, 0.016)),
        # measured: 184 pixels, up to 0.00595
        ("Defocus aperture, image, filter channel red (DefocusCImg Filter "
         "Channel)", twin(186, 0.0063)),
        # measured: 231 pixels, up to 0.00595
        ("Defocus aperture, image, use input channels (DefocusCImg Use "
         "Input Channels)", twin(234, 0.0063)),
        # measured: 108 pixels, up to 0.00656
        ("Defocus aperture, image, lanczos4, clamp (DefocusCImg Clamp Image "
         "Filter)", twin(110, 0.0069))],
}
