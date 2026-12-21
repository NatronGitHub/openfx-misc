"""The compatibility cases of ZDefocusCImg (net.sf.cimg.CImgZDefocus).

The compatibility mode, for a ZDefocusCImg built with -DZDEFOCUS_NK_COMPAT
(CImg/ZDefocus/ZDefocus-compat.md): run the suite with ZDEFOCUS_NK_COMPAT=1
in the environment. The differences that this build reproduces (the Disc's
edge and the Blur Inside kernel) are then expected to pass (_COMPAT_FIXED),
and the known differences that change in that build are in _COMPAT_TWINS.
"""

import os

from cases.common import (CIMG, DOCUMENTED, IMAGES, MASKED, Script, WIDTH,
    case, const, ramp, twin, value_twin)

CASES = []

COMPAT = os.environ.get("ZDEFOCUS_NK_COMPAT") == "1"

CASES += [
    # The reference's default math (far = 0) behaves as Disparity: at a focus
    # of 1, the disparity 4 gets Size*|1 - 4| = 15 (Depth: 3.75), clamped to
    # Maximum Size, the last kernel level (radius 9.15).
    case("ZDefocus2 far = 0, focus 1, disparity 4 (ZDefocusCImg defaults)",
         ("ZDefocus2", {"center": 1.}),
         (CIMG + "CImgZDefocus", {"focus": 1., "useFocusPoint": 0}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "depth4"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='4')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-3),
    # Blur Inside: an in-focus impulse (depth 1 at focus 1) gets the fixed
    # 3x3 in-focus kernel.
    case("ZDefocus2 blur inside, in focus (ZDefocusCImg Blur Inside)",
         ("ZDefocus2", {"math": "depth", "center": 1.}),
         (CIMG + "CImgZDefocus", {"depthType": "Depth", "focus": 1.,
                                  "useFocusPoint": 0}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "white"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='1')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-5),
    # ZDefocusCImg's Disc against the reference's disc: zdefocus_case(),
    # below.
    case("ZDefocus2 defaults, depth 2 (ZDefocusCImg defaults)",
         ("ZDefocus2", {}), (CIMG + "CImgZDefocus", {}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "depth2"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='2')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-3),
]


def zdefocus_case(image, size, max_size=40., gaussian=False):
    """ZDefocus2's disc (or Gaussian) against ZDefocusCImg's, at depth 2.

    The Depth input is 2 everywhere (depth.Z in the reference) and the focus
    is 1, so the blur radius is Size/2 everywhere. The checks: the output
    near the image edges (edge repeat), the ellipse of the non-square pixels
    (Size is canonical) and the profile of the disc (the area coverage of
    the disc of radius r - 0.5, with r the kernel radius of its level; the
    ramp and impulse cases are documented differences, each with its
    passing twin, see KNOWN).

    The white cases are guards: a constant image stays constant with any
    normalized kernel, and they fail if the edge mode darkens or brightens
    the image edges (zero or mirrored pixels). On master they fail only
    because its parameters differ.

    The blur radius goes in steps (the kernel levels of ZDefocusCImg), as
    in the reference: at Maximum Size 40, the radii 5 and 4 (sizes 10 and 8)
    get the kernels of radius 4.89 and 3.90, the middles of their steps. The
    cases at Maximum Sizes 7.3 and 60 check the number of levels (2*7.3
    rounded up, 15; at most 50) and their spacing. The Gaussian case (the
    reference's shape 0) is a guard that the Gaussian aperture gets the same
    kernel levels.

    Args:
        image: the Source input (white, ramp or impulse).
        size: the Size (and size) of both nodes.
        max_size: the Maximum Size (and max_size) of both nodes.
        gaussian: compare the Gaussian apertures (shape 0) instead of the
            discs.

    Returns:
        The case.
    """
    name = "size %g" % size
    if max_size != 40.:
        name += ", maximum %g" % max_size
    nuke_params = {"math": "depth", "center": 1., "size": size,
                   "max_size": max_size}
    if gaussian:
        nuke_params["shape"] = 0.
    return case("ZDefocus2 depth 2, focus 1, %s, %s (ZDefocusCImg %s)"
                % (name, image, "Gaussian" if gaussian else "disc"),
                ("ZDefocus2", nuke_params),
                (CIMG + "CImgZDefocus", {"depthType": "Depth", "focus": 1.,
                                         "size": size, "maxSize": max_size,
                                         "useFocusPoint": 0,
                                         "filterShape": (0. if gaussian
                                                         else 1.)}),
                nuke_inputs=[image],
                clips={"Source": image, "Depth": "depth2"},
                nuke_post=("d = nuke.nodes.Expression("
                           "inputs=[images['%s']], expr0='2')\n"
                           "d['channel0'].fromScript('depth.Z')\n"
                           "n.setInput(0, d)" % image),
                channels="rgb", tolerance=1e-3)


CASES +=          [zdefocus_case(_image, _size) for _size in (20., 10., 8.)
          for _image in ("white", "ramp", "impulse")]

CASES +=          [zdefocus_case(_image, _size, _max) for _size, _max in
          ((9., 7.3), (14., 60.)) for _image in ("ramp", "impulse")]

CASES += [zdefocus_case("impulse", 20., gaussian=True)]


def _split_depth(near, far):
    """A Depth map: near on the left half (x < 16), far on the right."""
    def pixel(x, y):
        del y  # columns
        v = near if x < WIDTH // 2 else far
        return v, v, v, 1.
    return {"nuke": ("x < %d ? %r : %r" % (WIDTH // 2, near, far),) * 3
            + ("1",), "py": pixel}


# The Depth maps of the ZDefocus cases: uniform (zdepth<value>), the
# ramp's red (-1 to 3, left to right), and split in two halves.
for _z in (-1., -.5, -.25, .25, .5, .75):
    IMAGES["zdepth%g" % _z] = const(_z, _z, _z, 1.)

IMAGES["zdepth_ramp"] = {"nuke": (IMAGES["ramp"]["nuke"][0],) * 3 + ("1",),
                         "py": lambda x, y: (ramp(x, y)[0],) * 3 + (1.,)}

IMAGES["zdepth_split"] = _split_depth(.5, 1.)

IMAGES["zdepth_split_far1"] = _split_depth(.5, .75)

# an in-focus left half (focus 1) and a right half blurred by Size/2
IMAGES["zdepth_split_focus"] = _split_depth(1., 2.)


def _hdr_edge(x, y):
    """A dark left half (0.07) and a bright right half (4.0), opaque."""
    del y  # columns
    v = .07 if x < WIDTH // 2 else 4.
    return v, v, v, 1.


IMAGES["hdr_edge"] = {"nuke": ("x < %d ? 0.07 : 4.0" % (WIDTH // 2),) * 3
                      + ("1",), "py": _hdr_edge}


def zdefocus_param_case(name, nuke_params, ofx_params, depth,
                        image="impulse", filter=None, mask=None, **kwargs):
    """ZDefocus2 against ZDefocusCImg with these params, Size 20, Maximum 40.

    Args:
        name: what the case checks (the case name is "ZDefocus2 " + name).
        nuke_params: the knobs of ZDefocus2 (beyond size and max_size).
        ofx_params: the params of ZDefocusCImg (beyond size and maxSize).
        depth: the Depth image (its red, in depth.Z for the reference).
        image: the Source input.
        filter: the Filter input, if any.
        mask: the Mask input, if any (the reference's mask input is its
            third).
        **kwargs: more case() arguments (channels, tolerance).

    Returns:
        The case.
    """
    kwargs.setdefault("tolerance", 1e-3)
    nuke_expr = IMAGES[depth]["nuke"][0]
    return case("ZDefocus2 " + name,
                ("ZDefocus2", dict({"size": 20., "max_size": 40.},
                                   **nuke_params)),
                (CIMG + "CImgZDefocus", dict({"size": 20., "maxSize": 40.,
                                              "useFocusPoint": 0},
                                             **ofx_params)),
                nuke_inputs=([image, filter] if filter or mask else [image])
                + ([mask] if mask else []),
                clips=dict({"Source": image, "Depth": depth},
                           **({"Filter": filter} if filter else {}),
                           **({"Mask": mask} if mask else {})),
                nuke_post=("d = nuke.nodes.Expression("
                           "inputs=[images['%s']], expr0=%r)\n"
                           "d['channel0'].fromScript('depth.Z')\n"
                           "n.setInput(0, d)" % (image, nuke_expr)),
                **kwargs)


# The tolerance of the Bladed filter at a blur radius of 10 (see its cases).
_BLADED_TOLERANCE = 2.5e-3

_DEPTH1 = ({"math": "depth", "center": 1.},
           {"depthType": "Depth", "focus": 1.})

CASES += [
    # Math: each one gives the blur radius Size*0.5 = 10 here (Direct is a
    # guard: master has it, under another parameter name).
    zdefocus_param_case("direct, C 0, Z 0.5 (ZDefocusCImg Direct)",
                        {"math": "direct", "center": 0.},
                        {"depthType": "Direct", "focus": 0.}, "zdepth0.5"),
    zdefocus_param_case("-direct, C 0, Z -0.5 (ZDefocusCImg -Direct)",
                        {"math": "-direct", "center": 0.},
                        {"depthType": "-Direct", "focus": 0.},
                        "zdepth-0.5"),
    zdefocus_param_case("far=1, C 0.5, Z 0.25 (ZDefocusCImg Far = 1)",
                        {"math": "far=1", "center": .5},
                        {"depthType": "Far = 1", "focus": .5}, "zdepth0.25"),
    zdefocus_param_case("-depth, C -0.5, Z -1 (ZDefocusCImg -Depth)",
                        {"math": "-depth", "center": -.5},
                        {"depthType": "-Depth", "focus": -.5}, "zdepth-1"),
    zdefocus_param_case("far=-0, C -0.5, Z -0.25 (ZDefocusCImg Far = -0)",
                        {"math": "far=-0", "center": -.5},
                        {"depthType": "Far = -0", "focus": -.5},
                        "zdepth-0.25"),
    zdefocus_param_case("far=-1, C -0.5, Z -0.25 (ZDefocusCImg Far = -1)",
                        {"math": "far=-1", "center": -.5},
                        {"depthType": "Far = -1", "focus": -.5},
                        "zdepth-0.25"),
    # Reference defects (DOCUMENTED): -depth with C > 0 gives the blur
    # 2 - 0.5 (|C| = 0.5 is the distance in focus), and far=1 puts the
    # farther half (Z 0.75, the far plane is 1) in front of the half in
    # focus, so its blur covers it.
    zdefocus_param_case("-depth, C 0.5, Z -1 (ZDefocusCImg -Depth)",
                        {"math": "-depth", "center": .5},
                        {"depthType": "-Depth", "focus": .5}, "zdepth-1"),
    zdefocus_param_case("far=1, C 0.5, split depth (ZDefocusCImg Far = 1)",
                        {"math": "far=1", "center": .5, "blur_dof": False},
                        {"depthType": "Far = 1", "focus": .5,
                         "blurInside": 0}, "zdepth_split_far1",
                        image="ramp"),
    # Output: the setup views, on the depth ramp (-1 to 3, focus 1, so the
    # pixels Z <= 0 are at infinity).
    zdefocus_param_case("focal plane setup (ZDefocusCImg Focal Plane Setup)",
                        dict(_DEPTH1[0], output="focal plane setup"),
                        dict(_DEPTH1[1], output="Focal Plane Setup"),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    zdefocus_param_case("focal plane setup, no image "
                        "(ZDefocusCImg Show Image off)",
                        dict(_DEPTH1[0], output="focal plane setup",
                             show_image=False),
                        dict(_DEPTH1[1], output="Focal Plane Setup",
                             showImage=0),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    zdefocus_param_case("layer setup (ZDefocusCImg Layer Setup)",
                        dict(_DEPTH1[0], output="layer setup"),
                        dict(_DEPTH1[1], output="Layer Setup"),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    # Depth layers: 10 layers, evenly spaced (curve 0), blended (0.5), in
    # the square root of the radius (1, as the automatic spacing), and
    # concentrated near Maximum Size (negative curves).
    zdefocus_param_case("10 layers, curve 0 (ZDefocusCImg Depth Layers)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=0.),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=0.), "depth2"),
    zdefocus_param_case("10 layers, curve 0.5 (ZDefocusCImg Layer Curve)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=.5),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=.5), "depth2"),
    zdefocus_param_case("10 layers, curve -1 (ZDefocusCImg Layer Curve)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=-1.),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=-1.), "depth2"),
    # Curve -1 gives level 0 a radius of about 6 pixels, which blurs the
    # out-of-focus pixels of level 0 (above), but not the in-focus ones
    # (focus 2, Blur Inside off): the impulse passes through.
    zdefocus_param_case("10 layers, curve -1, in focus, blur inside off "
                        "(ZDefocusCImg Layer Curve, Blur Inside)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=-1., center=2., blur_dof=False),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=-1., focus=2., blurInside=0),
                        "depth2"),
    zdefocus_param_case("10 layers (ZDefocusCImg Automatic Layer Spacing "
                        "off)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10),
                        "depth2"),
    zdefocus_param_case("layer setup, 10 layers, curve 0.5 "
                        "(ZDefocusCImg Layer Setup, Layer Curve)",
                        dict(_DEPTH1[0], output="layer setup",
                             autoLayerSpacing=False, layers=10,
                             layerCurve=.5),
                        dict(_DEPTH1[1], output="Layer Setup",
                             autoLayerSpacing=0, layers=10, layerCurve=.5),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    zdefocus_param_case("layer setup, 10 layers, curve -0.5 "
                        "(ZDefocusCImg Layer Setup, Layer Curve)",
                        dict(_DEPTH1[0], output="layer setup",
                             autoLayerSpacing=False, layers=10,
                             layerCurve=-.5),
                        dict(_DEPTH1[1], output="Layer Setup",
                             autoLayerSpacing=0, layers=10, layerCurve=-.5),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    # The filter: shape 0.5 (flat, then the Gaussian's falloff), and the
    # aspect ratio (width over height) of the disc.
    zdefocus_param_case("filter shape 0.5 (ZDefocusCImg Filter Shape)",
                        dict(_DEPTH1[0], shape=.5),
                        dict(_DEPTH1[1], filterShape=.5), "depth2"),
    # With non-square pixels (the cases' PAR 1.0667) and aspect 2, the
    # disc is 0.13 pixel wider than the reference's (1.7e-3 at its edge).
    zdefocus_param_case("aspect 2 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], aspect=2.),
                        dict(_DEPTH1[1], aspectRatio=2.), "depth2",
                        tolerance=2e-3),
    zdefocus_param_case("aspect 0.5 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], aspect=.5),
                        dict(_DEPTH1[1], aspectRatio=.5), "depth2"),
    # The Bladed filter on the impulse (a blur radius of 10, the level
    # radius 10.09, 9.46 pixels along x at the PAR 1.0667: corners at 11.09
    # and 10.46, the reference's at 11.5 and 10.5): its defaults (5 blades,
    # roundness 0.2, an inner polygon at 0.8 of brightness 0.8), each
    # control, and the aspect ratio. Tolerance 2.5e-3 (up to 2.2e-3 at the
    # edge pixels): the maintainer chose a size that follows the blur radius
    # continuously (corners at r + 1), and the reference's goes in steps of
    # one pixel (corners at ceil(r) + 1/2), up to half a pixel apart.
    zdefocus_param_case("bladed (ZDefocusCImg Bladed)",
                        dict(_DEPTH1[0], filter_type="bladed"),
                        dict(_DEPTH1[1], filterType="Bladed"), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, 6 blades, roundness 0, rotation 90 "
                        "(ZDefocusCImg Blades, Roundness, Rotation)",
                        dict(_DEPTH1[0], filter_type="bladed", blades=6,
                             roundness=0., rotation=90.),
                        dict(_DEPTH1[1], filterType="Bladed", blades=6,
                             roundness=0., rotation=90.), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, roundness -0.5 (ZDefocusCImg Roundness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             roundness=-.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             roundness=-.5), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, inner size 0.5, feather 0.2, brightness "
                        "0.3 (ZDefocusCImg Inner Size, Inner Feather, "
                        "Inner Brightness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             inner_size=.5, inner_feather=.2,
                             inner_brightness=.3),
                        dict(_DEPTH1[1], filterType="Bladed",
                             innerSize=.5, innerFeather=.2,
                             innerBrightness=.3), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, catadioptric 0.5 (ZDefocusCImg "
                        "Catadioptric, Catadioptric Size)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             catadioptric=True, catadioptric_size=.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             catadioptric=1, catadioptricSize=.5), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, aspect 0.5 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], filter_type="bladed", aspect=.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             aspectRatio=.5), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    # A fractional blur radius (3.5, the level radius 3.46, 3.24 pixels
    # along x: corners at 4.46 and 4.24, the reference's at 4.5 and 4.5),
    # where the sizes differ most for this small kernel: tolerance 6e-3
    # (5.5e-3 at an edge pixel), for the same reason as above. The interior
    # (the 5 x 5 pixels at the center, away from the edge pixels) is
    # checked within 2e-3: it is 1.6e-3 brighter, as the filter's area is
    # 9% smaller.
    zdefocus_param_case("bladed, Size 7 (ZDefocusCImg Bladed: a fractional "
                        "blur radius)",
                        dict(_DEPTH1[0], filter_type="bladed", size=7.),
                        dict(_DEPTH1[1], filterType="Bladed", size=7.),
                        "depth2", tolerance=6e-3),
    zdefocus_param_case("bladed, Size 7, interior (ZDefocusCImg Bladed: a "
                        "fractional blur radius)",
                        dict(_DEPTH1[0], filter_type="bladed", size=7.),
                        dict(_DEPTH1[1], filterType="Bladed", size=7.),
                        "depth2", region=(14, 14, 19, 19), tolerance=2e-3),
    # The interior (13 x 13 pixels at the center) of two of the cases above,
    # within 1e-3 (2.8e-4 and 8.2e-4), where their controls move the
    # reference by 2.1e-3 and 3.3e-3 (the edge pixels differ by up to
    # 2.2e-3, because of the size, so the whole image does not show them).
    zdefocus_param_case("bladed, inner size 0.5, feather 0.2, brightness "
                        "0.3, interior (ZDefocusCImg Inner Size, Inner "
                        "Feather, Inner Brightness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             inner_size=.5, inner_feather=.2,
                             inner_brightness=.3),
                        dict(_DEPTH1[1], filterType="Bladed",
                             innerSize=.5, innerFeather=.2,
                             innerBrightness=.3), "depth2",
                        region=(10, 10, 23, 23)),
    zdefocus_param_case("bladed, roundness -0.5, interior (ZDefocusCImg "
                        "Roundness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             roundness=-.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             roundness=-.5), "depth2",
                        region=(10, 10, 23, 23)),
    # In focus, without Blur Inside: level 0 is not blurred, whatever the
    # filter (the image passes through).
    zdefocus_param_case("bladed, in focus, blur inside off (ZDefocusCImg "
                        "Bladed: level 0)",
                        dict(_DEPTH1[0], filter_type="bladed", center=2.,
                             blur_dof=False),
                        dict(_DEPTH1[1], filterType="Bladed", focus=2.,
                             blurInside=0), "depth2"),
    # The Filter Shape Setup of the Bladed filter with an inner polygon
    # (255 x 255 pixels, peak 1), one pixel in 4x4 over its center (a box of
    # 121 pixels, within the polygon), where the inner controls move the
    # reference by 0.5. Tolerance 5e-3 (3.8e-3 near the end of the feather):
    # the polygon of the setup has its corners at 127.5 pixels, the
    # reference's at about 128 (the continuous size, as above).
    zdefocus_param_case("bladed, filter shape setup, inner size 0.5, "
                        "feather 0.2, brightness 0.3 (ZDefocusCImg Filter "
                        "Shape Setup)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             output="filter shape setup", inner_size=.5,
                             inner_feather=.2, inner_brightness=.3),
                        dict(_DEPTH1[1], filterType="Bladed",
                             output="Filter Shape Setup", innerSize=.5,
                             innerFeather=.2, innerBrightness=.3), "depth2",
                        region=(67, 67, 188, 188, 4), nuke_par=1.,
                        tolerance=5e-3),
    # The Image filter on the impulse (the Filter is bokeh_kernel, 16 x 8),
    # with the Cubic (the default) and Impulse filters, its Filter Channel
    # and Use Input Channels: the reference's kernel is half a pixel off its
    # center (a documented difference). The reference's Legacy Resize Mode
    # (on its new nodes, a mode for older scripts) is off: ZDefocusCImg does
    # not have it.
    zdefocus_param_case("image, cubic (ZDefocusCImg Image Filter)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False),
                        dict(_DEPTH1[1], filterType="Image"),
                        "depth2", filter="bokeh_kernel"),
    zdefocus_param_case("image, impulse (ZDefocusCImg Image Filter)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             image_filter="impulse"),
                        dict(_DEPTH1[1], filterType="Image",
                             imageFilter="Impulse"),
                        "depth2", filter="bokeh_kernel"),
    zdefocus_param_case("image, filter channel red (ZDefocusCImg Filter "
                        "Channel)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             filter_channel=Script("rgba.red")),
                        dict(_DEPTH1[1], filterType="Image",
                             filterChannel="R"),
                        "depth2", filter="bokeh_kernel"),
    # The red of the Filter goes from -0.5 to 1.44: Clamp Image Filter
    # clamps it to [0, 1].
    zdefocus_param_case("image, filter channel red, clamp (ZDefocusCImg "
                        "Clamp Image Filter)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             filter_channel=Script("rgba.red"),
                             clamp_image_filter=True),
                        dict(_DEPTH1[1], filterType="Image",
                             filterChannel="R", clampImageFilter=1),
                        "depth2", filter="bokeh_kernel"),
    zdefocus_param_case("image, use input channels (ZDefocusCImg Use Input "
                        "Channels)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             use_input_channels=True),
                        dict(_DEPTH1[1], filterType="Image",
                             useInputChannels=1),
                        "depth2", filter="bokeh_kernel"),
    # In focus, without Blur Inside: level 0 is not blurred, whatever the
    # filter (the image passes through).
    zdefocus_param_case("image, in focus, blur inside off (ZDefocusCImg "
                        "Image: level 0)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False, center=2.,
                             blur_dof=False),
                        dict(_DEPTH1[1], filterType="Image", focus=2.,
                             blurInside=0),
                        "depth2", filter="bokeh_kernel"),
    # Gamma correction (2.2 between 0 and 1), on the ramp.
    zdefocus_param_case("gamma correction (ZDefocusCImg Gamma Correction)",
                        dict(_DEPTH1[0], bloom_gamma=True),
                        dict(_DEPTH1[1], bloomGamma=1), "depth2",
                        image="ramp"),
    # Bloom: the highlights (luminance above the threshold) are multiplied
    # by 1 + (gain - 1)*R/Maximum Size before the blur, in both, R the
    # radius of their kernel level. The defaults (threshold 0.8, gain 2), on
    # the ramp, where the reference's Rec. 601 luma and our Rec. 709
    # luminance select other pixels (see KNOWN); then threshold 0.5 and
    # gain 4 on the grey ramp (R = G = B, the same luminance with any
    # weights) at a blur of 10 at Maximum Size 20, 40 and 80 (R = 10.20,
    # 10.09 and 9.70: the boost 2.53, 1.76 and 1.36 in both). The cases at
    # Maximum Size 40 and 80 pass; the one at 20 differs by the Disc's edge
    # only (see KNOWN). The tolerance of these three is
    # relative above 1 (up to 5.7 here): the differences grow with the
    # boosted values. From x = 5: the leftmost 5 columns differ a little
    # more than the rest. The default bloom case covers the whole image.
    zdefocus_param_case("bloom (ZDefocusCImg Bloom)",
                        dict(_DEPTH1[0], bloom=True),
                        dict(_DEPTH1[1], bloom=1), "depth2", image="ramp"),
] +     [
    zdefocus_param_case("bloom threshold 0.5, gain 4, maximum %g "
                        "(ZDefocusCImg Bloom Threshold, Bloom Gain)" % m,
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., max_size=m),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., maxSize=m), "depth2",
                        image="grey_ramp", region=(5, 0, 32, 32),
                        relative="rgb")
    for m in (20., 40., 80.)
] + [
    # The out-of-focus pixels of level 0 (a blur of 0.2, not blurred) are
    # not boosted (the reference boosts them, see KNOWN); without Blur
    # Inside, which the reference does not apply to them. At square
    # pixels, and at the cases' PAR (1.0667), where the reference boosts
    # them by another amount.
    zdefocus_param_case("bloom, level 0, gain 4 (ZDefocusCImg Bloom)",
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., blur_dof=False),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., blurInside=0), "depth_r02",
                        image="grey_ramp", nuke_par=1.),
    zdefocus_param_case("bloom, level 0, gain 4, PAR 1.0667 (ZDefocusCImg "
                        "Bloom)",
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., blur_dof=False),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., blurInside=0), "depth_r02",
                        image="grey_ramp"),
    # The Bloom leaves the in-focus pixels unchanged (focus 2, Blur Inside
    # off): the ramp passes through.
    zdefocus_param_case("bloom, in focus (ZDefocusCImg Bloom)",
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., center=2., blur_dof=False),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., focus=2., blurInside=0),
                        "depth2", image="ramp"),
    # Blur Inside on level 0 (a blur of 0.2, which the defocus does not
    # blur): the impulse gets the 3x3 Blur Inside kernel, as in focus.
    zdefocus_param_case("blur inside, level 0 (ZDefocusCImg Blur Inside)",
                        dict(_DEPTH1[0]), dict(_DEPTH1[1]), "depth_r02",
                        tolerance=1e-5),
    # An in-focus dark half (0.07, depth 1) next to a bright half (4.0)
    # blurred by 10 pixels (depth 2), with Blur Inside off and on: the
    # in-focus pixels keep their values (#765).
    zdefocus_param_case("in-focus edge, bright background (ZDefocusCImg "
                        "Blur Inside)",
                        dict(_DEPTH1[0], blur_dof=False),
                        dict(_DEPTH1[1], blurInside=0),
                        "zdepth_split_focus", image="hdr_edge"),
    zdefocus_param_case("in-focus edge, bright background, blur inside "
                        "(ZDefocusCImg Blur Inside)",
                        dict(_DEPTH1[0]), dict(_DEPTH1[1]),
                        "zdepth_split_focus", image="hdr_edge"),
    # Depth of Field 0.4: the blur radius is Size*(|1 - C/Z| - 0.2) = 6.
    zdefocus_param_case("depth of field 0.4 (ZDefocusCImg Depth of Field)",
                        dict(_DEPTH1[0], dof=.4),
                        dict(_DEPTH1[1], depthOfFocus=.4), "depth2"),
    # Fill Foreground off: the blurred near half (Z 0.5) over the half in
    # focus.
    zdefocus_param_case("fill foreground off (ZDefocusCImg Fill Foreground)",
                        dict(_DEPTH1[0], fill_foreground=False,
                             blur_dof=False),
                        dict(_DEPTH1[1], fillForeground=0, blurInside=0),
                        "zdepth_split", image="ramp"),
    # Mix and the channels (alpha not processed: the premultiplied
    # image's alpha passes through).
    zdefocus_param_case("mix 0.5 (ZDefocusCImg Mix)",
                        dict(_DEPTH1[0], mix=.5),
                        dict(_DEPTH1[1], mix=.5), "depth2", image="ramp"),
    # The Mask (0 on the left, 1 on the right, a ramp between), and with
    # Invert Mask and Fringe.
    zdefocus_param_case("mask (ZDefocusCImg Mask)", dict(_DEPTH1[0], **MASKED),
                        dict(_DEPTH1[1]), "depth2", image="ramp",
                        mask="mask"),
    zdefocus_param_case("mask, inverted, fringe (ZDefocusCImg Invert Mask, "
                        "Fringe)",
                        dict(_DEPTH1[0], invert_mask=True, fringe=True,
                             **MASKED),
                        dict(_DEPTH1[1], maskInvert=1, maskFringe=1),
                        "depth2", image="ramp", mask="mask"),
    zdefocus_param_case("channels rgb (ZDefocusCImg Process A off)",
                        dict(_DEPTH1[0], channels=Script("rgb")),
                        dict(_DEPTH1[1], NatronOfxParamProcessA=0), "depth2",
                        image="premult", channels="rgba"),
    # Size and Aspect Ratio past their sliders' low ends, where the
    # reference's renders are defects (see KNOWN).
    zdefocus_param_case("size 0 (ZDefocusCImg Size)",
                        dict(_DEPTH1[0], size=0.),
                        dict(_DEPTH1[1], size=0.), "depth2"),
    zdefocus_param_case("size -10 (ZDefocusCImg Size)",
                        dict(_DEPTH1[0], size=-10.),
                        dict(_DEPTH1[1], size=-10.), "depth2"),
    zdefocus_param_case("aspect 0 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], aspect=0.),
                        dict(_DEPTH1[1], aspectRatio=0.), "depth2"),
    zdefocus_param_case("aspect -0.5 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], aspect=-.5),
                        dict(_DEPTH1[1], aspectRatio=-.5), "depth2"),
    # Filter Shape above 1 and Inner Size below 0: two reference defects,
    # not copied (#756, see KNOWN).
    zdefocus_param_case("filter shape 2 (ZDefocusCImg Filter Shape)",
                        dict(_DEPTH1[0], shape=2.),
                        dict(_DEPTH1[1], filterShape=2.), "depth2"),
    # (the interior, as in the interior cases above, so that the edge's
    # size difference stays out of it)
    zdefocus_param_case("bladed, inner size -0.5, brightness 0, interior "
                        "(ZDefocusCImg Inner Size)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             inner_size=-.5, inner_brightness=0.),
                        dict(_DEPTH1[1], filterType="Bladed",
                             innerSize=-.5, innerBrightness=0.), "depth2",
                        region=(10, 10, 23, 23)),
    zdefocus_param_case("bladed, inner size 1.5, feather 0.2, brightness "
                        "0.3 (ZDefocusCImg Inner Size)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             inner_size=1.5, inner_feather=.2,
                             inner_brightness=.3),
                        dict(_DEPTH1[1], filterType="Bladed",
                             innerSize=1.5, innerFeather=.2,
                             innerBrightness=.3), "depth2"),
    zdefocus_param_case("bladed, roundness -4 (ZDefocusCImg Roundness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             roundness=-4.),
                        dict(_DEPTH1[1], filterType="Bladed",
                             roundness=-4.), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, inner size 1, feather 1, brightness 0 "
                        "(ZDefocusCImg Inner Brightness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             inner_size=1., inner_feather=1.,
                             inner_brightness=0.),
                        dict(_DEPTH1[1], filterType="Bladed",
                             innerSize=1., innerFeather=1.,
                             innerBrightness=0.), "depth2",
                        tolerance=_BLADED_TOLERANCE),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Reference defects that ZDefocusCImg does not copy (it never
        # did): the reference's -depth gives the blur 2 - d instead of d
        # (in units of Size, d = |1 - C/w| the defocus of w = -v; here 1.5
        # instead of 0.5) for a positive C, and its -depth, far=1, far=-0
        # and far=-1 put the pixels farther than the focus plane in front
        # of it (contrary to their tooltips; the sign of the defocus is
        # swapped, in its setup views and in its renders, ZDefocus.md 1.3);
        # ZDefocusCImg follows the tooltips. -depth: 281 of the 1024
        # compared pixels differ, by up to 3.3e-3; far=1: 800, by up to
        # 0.45 (the 7 leftmost columns, which the swapped sides leave
        # alone, match).
        ("ZDefocus2 -depth, C 0.5, Z -1 (ZDefocusCImg -Depth)",
         twin(284, 0.0044)),
        ("ZDefocus2 far=1, C 0.5, split depth (ZDefocusCImg Far = 1)",
         twin(808, 0.45)),
        # The reference's Layer Setup does not show the layers that its
        # renders use: it rounds the blur to N - 1 even steps of the
        # square root of the radius (49 by default), where its renders
        # blur with the N levels that ZDefocusCImg decodes (2.1 of
        # ZDefocus.md). The radius it shows is about
        # r0 + M*((j + e)/(N - 1))^2, with j an integer, r0 = 10/23,
        # M = Maximum Size - r0 and e between 0.04 and 0.10 (fitted on
        # these cases, no exact rule found): at Maximum Size 40 it shows
        # 9.18, 9.96 and 10.77 where its renders use the levels 9.33,
        # 10.09 and 10.88. ZDefocusCImg never copied it: it shows the
        # levels it renders, as the option's tooltip says. With curve -0.5,
        # all 1024 compared pixels differ, by up to 0.29 on a Layer Setup
        # output of about 2 (15 % of the signal): not a tight bound, so no
        # twin. The other two differ on 896 and 928 of the 1024 pixels, by
        # up to 0.047 and 0.13.
        ("ZDefocus2 layer setup (ZDefocusCImg Layer Setup)", twin(905, 0.049)),
        ("ZDefocus2 layer setup, 10 layers, curve 0.5 "
         "(ZDefocusCImg Layer Setup, Layer Curve)", twin(938, 0.14)),
        ("ZDefocus2 layer setup, 10 layers, curve -0.5 "
         "(ZDefocusCImg Layer Setup, Layer Curve)", None),
        # The reference's Fill Foreground has no effect: its renders with
        # it off are those with it on (probed on a near half over an
        # in-focus half, a nearer one, and over a far half);
        # ZDefocusCImg's Fill Foreground off leaves the background hidden
        # by the blurred foreground unfilled, as its tooltip says (992 of
        # the 1024 pixels differ, by up to 0.95).
        ("ZDefocus2 fill foreground off (ZDefocusCImg Fill Foreground)",
         twin(1002, 0.96)),
        # The Image filter, with the reference's Legacy Resize Mode off:
        # its kernel has an even number of pixels and is half a pixel off
        # its center, to the bottom left of the blurred pixel (a defect);
        # ZDefocusCImg centers it. The reference's kernel size goes in steps
        # and also depends on the size of the Filter: 18 x 8 pixels here
        # (with a constant Filter and Impulse; 18 to 20 pixels for Filters
        # of 16 to 48 pixels at r = 10, ZDefocus.md 7.5). Commit 57a45edc
        # had the reference's nominal size (removed on review): the larger
        # Filter dimension became 2*floor(r) pixels and the other one
        # n*2*floor(r)/max(w, h) rounded to an even number, the centers of
        # the first and last Filter pixels on those of the kernel (so the
        # size went in steps of two pixels). ZDefocusCImg scales the Filter
        # so that its larger dimension spans 2r pixels, continuously: 21 x
        # 11 pixels here (the pixel centers within r = 10.09).
        # ZDefocusCImg has no Legacy Resize Mode (the reference documents
        # it as "Enabled automatically on older scripts", a compatibility
        # mode; it is on by default on its new nodes). The reference's rule
        # in that mode (commit 57a45edc implemented it): the kernel is
        # (2*ceil(rx') + 1) x (2*ceil(ry') + 1) pixels, with
        # rx' = r*w/max(w, h) and ry' = r*h/max(w, h) for a
        # Filter of w x h pixels, r the smallest blur radius of the kernel
        # level (the lower end of its step, R(k/(N + 1/2)) in KernelLevels),
        # so the size goes in steps of one pixel; the Filter's region of
        # definition (its format, with Filter Bounds Format) fills it,
        # resampled by area (each kernel pixel the mean of the Filter over
        # its footprint). The kernel is then centered. This matched the
        # reference within 1.8e-3 at the sharp edges of this Filter's alpha
        # (21 x 11 pixels at r = 10) and within 8e-5 on its red ramp, also
        # with Filter Channel red and Use Input Channels (tolerance 2e-3).
        # The four differ on 96, 20, 184 and 231 of the 1024 pixels, by up
        # to 8.1e-3, 0.015, 6.0e-3 and 6.0e-3.
        ("ZDefocus2 image, cubic (ZDefocusCImg Image Filter)",
         twin(98, 0.0092)),
        ("ZDefocus2 image, impulse (ZDefocusCImg Image Filter)",
         twin(22, 0.017)),
        ("ZDefocus2 image, filter channel red (ZDefocusCImg Filter Channel)",
         twin(186, 0.007)),
        ("ZDefocus2 image, use input channels (ZDefocusCImg Use Input "
         "Channels)", twin(234, 0.007)),
        # Clamp Image Filter on the red of the Filter (-0.5 to 1.44): the
        # same kernel offset and size as above, on 184 of the 1024 pixels,
        # by up to 5.95e-3, as with Filter Channel red alone.
        ("ZDefocus2 image, filter channel red, clamp (ZDefocusCImg Clamp "
         "Image Filter)", twin(186, 0.007)),
        # With Blur Inside, the reference softens only the pixels whose blur
        # is exactly 0 (within the depth of field, or at the focus) with a
        # kernel of about 0.5 pixel (see the in-focus case below), and
        # leaves the other pixels of level 0, which the defocus does not
        # blur, sharp: those with a blur above 0 and below the first step
        # boundary of the kernel levels (about r0 = 10/23 = 0.435 pixel
        # with the automatic spacing). Commit 4ada054b implemented that
        # rule (the Blur Inside kernel on the in-focus pixels only), with
        # which this case passed; commit 17e692ac removed it. ZDefocusCImg
        # applies the Blur Inside kernel to every pixel that the defocus
        # does not blur. A defect: sharpness is not monotonic in depth,
        # which makes a sharp band between the softened focus and the
        # blurred background. Only the 9 pixels of the 3x3 block around the
        # impulse differ (up to 0.44).
        ("ZDefocus2 blur inside, level 0 (ZDefocusCImg Blur Inside)",
         twin(11, 0.44)),
        # ZDefocusCImg's Blur Inside kernel is the separable binomial
        # [1/8, 3/4, 1/8] (a variance of 1/4, a standard deviation of 0.5
        # pixel; its center weight is 0.5625). The reference's in-focus
        # impulse gives the separable [a, 1 - 2a, a] with a = 0.126653 (a
        # variance of 0.253306; the center 0.557553 and the neighbours
        # 0.094571 and 0.016041), which the compatibility build uses
        # (ZDefocus-compat.md 2.2); it matches within 1e-5. The binomial differs by
        # 4.95e-3 at the center (9 of the 1024 pixels differ).
        ("ZDefocus2 blur inside, in focus (ZDefocusCImg Blur Inside)",
         twin(11, 0.005)),
        # An in-focus dark half (0.07) next to a bright half (4.0) blurred
        # by 10 pixels. The reference renders the edge column of the in-focus
        # half 0.5677, 0.07 + a*(4.0 - 0.07) with a = 0.126653 (the side
        # weight of its Blur Inside kernel, see "blur inside, in focus"),
        # with Blur Inside off as on: the background's light reaches the
        # in-focus pixels in front of it (a defect). With Blur Inside on, it
        # also renders the background column next to the edge 3.2485, a mix
        # with the in-focus side. ZDefocusCImg leaves the in-focus pixels as
        # they are, and its Blur Inside blurs them among themselves, in both
        # builds, so that the edge keeps its values both ways: 0.07 and 4.0
        # (#765; ZDefocus-compat.md 2.2). Off: 32 of the 1024 pixels differ
        # (the edge column), by up to 0.498; on: 64 (the two columns), by up
        # to 0.752.
        ("ZDefocus2 in-focus edge, bright background (ZDefocusCImg Blur "
         "Inside)", twin(34, 0.5)),
        ("ZDefocus2 in-focus edge, bright background, blur inside "
         "(ZDefocusCImg Blur Inside)", twin(66, 0.76)),
        # Bloom Gain: both multiply a highlight by
        # 1 + (gain - 1)*R/Maximum Size, with R the blur radius of its
        # kernel level, so the cases at Maximum Size 40 and 80 pass. The
        # reference also boosts level 0, which it does not blur
        # (R = 0.436, the boost 1.0327 at gain 4 and Maximum Size 40), and
        # with non-square pixels counts its level 0 as R times the pixel
        # aspect ratio (0.464 at PAR 1.0667: the boost 1.0348), its other
        # levels as R (renders at PAR 1.0667, gain 4, Maximum Size 40: a
        # highlight at a blur of 0.2, level 0, is boosted by
        # 1.0348 = 1 + 3*0.464/40, one at a blur of 10 by 1 + 3*R/40, as at
        # PAR 1). ZDefocusCImg leaves the unblurred pixels alone: the
        # level-0 cases differ by design (no boost against 1.0327 and
        # 1.0348: up to 0.049 and 0.052, on the 512 pixels above the
        # threshold). At Maximum Size 20, only the disc edges differ (see
        # the disc cases below): 194 of the 864 compared pixels, by up to
        # 1.79e-3 in the case's units (relative above 1; the largest is at
        # a value of 0.44, where it is absolute).
        ("ZDefocus2 bloom threshold 0.5, gain 4, maximum 20 "
         "(ZDefocusCImg Bloom Threshold, Bloom Gain)", twin(196, 0.0019)),
        ("ZDefocus2 bloom, level 0, gain 4 (ZDefocusCImg Bloom)",
         twin(518, 0.051)),
        ("ZDefocus2 bloom, level 0, gain 4, PAR 1.0667 (ZDefocusCImg Bloom)",
         twin(518, 0.054)),
        # Bloom Threshold applies to the Rec. 709 luminance (0.2126 R +
        # 0.7152 G + 0.0722 B), as ZDefocusCImg's Luminance options of Depth
        # Channel and Filter Channel; the reference thresholds the Rec. 601
        # luma, 0.299 R + 0.587 G + 0.114 B (after the gamma correction,
        # implemented in commit 06cc7362, removed on review), with which
        # this case matched within 1e-3 (with the disc of that time). The
        # weights select other pixels of the ramp, which get another boost:
        # up to 0.165 here (844 of the 1024 pixels differ). A difference by
        # design; the cases on the grey ramp (R = G = B) check the rest of
        # the bloom.
        ("ZDefocus2 bloom (ZDefocusCImg Bloom)", twin(853, 0.17)),
        # ZDefocusCImg's Disc of kernel radius r is the ellipse of radius
        # r - 0.5 (on non-square pixels, of radii rx, ry times
        # 1 - 0.5/max(rx, ry)), each pixel weighing the fraction of its area
        # inside it, so that along its larger axis the kernel pixels are
        # those whose centers are within r. The reference's disc edge is softer
        # and spreads a little farther out. The compatibility build has a fit
        # to the reference's renders (ZDefocus-compat.md 2.1): the edge at r - 0.57 (radii rx, ry
        # times 1 - 0.57/max(rx, ry)), smoothed by a Gaussian of standard
        # deviation 0.23 pixel across it: the pixel (dx, dy) weighed
        # 0.5*erfc((d - ey)/(0.23*sqrt(2))) with d = hypot(dx*ey/ex, dy)
        # and ex, ey the radii of the edge, 0 (1) where d is more than 1.1
        # outside (inside) the edge, normalized. That fit matches these
        # cases at their tolerance
        # (1e-3, 2e-3 for aspect 2; the disc cases within 9e-4), with
        # residuals on an impulse of 1.4e-4 at a radius of 9.9, 8.9e-4 at
        # 3.9 and 2.3e-3 at 2.9. The coverage
        # differs by up to 5.2e-3 (gamma correction), and on an impulse by
        # 5.9e-4 at a radius of 9.9 (Size 20, which passes), 1.1e-3 at
        # about 7, 2.2e-3 at 4.9, 2.7e-3 at 3.9 and 3.0e-3 at about 3.5.
        # In gamma correction, all 1024 compared pixels differ, by at most
        # 5.2e-3 on values up to 2.7 (0.2 % of the signal), a tight bound:
        # its twin bounds the value only. The same Disc edge gives the
        # differences of the cases below that name another knob (10 layers
        # with curve -1, aspect 2 and 0.5, depth of field 0.4, mix 0.5): each
        # renders Disc kernels, and differs only at their edges. Why not
        # copied: ours is the area of the pixel inside the disc, a rule that
        # follows the kernel's radius, and the reference's softer edge
        # follows a rule fitted to its renders (ZDefocus-compat.md), which
        # no documentation of the reference states (an accepted difference;
        # the compatibility build has the fit).
        ("ZDefocus2 depth 2, focus 1, size 20, ramp (ZDefocusCImg disc)",
         twin(453, 0.0041)),
        ("ZDefocus2 depth 2, focus 1, size 10, ramp (ZDefocusCImg disc)",
         twin(194, 0.0045)),
        ("ZDefocus2 depth 2, focus 1, size 10, impulse (ZDefocusCImg disc)",
         twin(20, 0.0032)),
        ("ZDefocus2 depth 2, focus 1, size 8, ramp (ZDefocusCImg disc)",
         twin(194, 0.0035)),
        ("ZDefocus2 depth 2, focus 1, size 8, impulse (ZDefocusCImg disc)",
         twin(22, 0.0038)),
        ("ZDefocus2 depth 2, focus 1, size 9, maximum 7.3, ramp "
         "(ZDefocusCImg disc)", twin(130, 0.0029)),
        ("ZDefocus2 depth 2, focus 1, size 9, maximum 7.3, impulse "
         "(ZDefocusCImg disc)", twin(20, 0.0041)),
        ("ZDefocus2 depth 2, focus 1, size 14, maximum 60, ramp "
         "(ZDefocusCImg disc)", twin(259, 0.0028)),
        ("ZDefocus2 depth 2, focus 1, size 14, maximum 60, impulse "
         "(ZDefocusCImg disc)", twin(4, 0.0021)),
        ("ZDefocus2 10 layers, curve -1 (ZDefocusCImg Layer Curve)",
         twin(18, 0.0024)),
        ("ZDefocus2 aspect 2 (ZDefocusCImg Aspect Ratio)", twin(10, 0.0043)),
        ("ZDefocus2 aspect 0.5 (ZDefocusCImg Aspect Ratio)", twin(10, 0.0029)),
        ("ZDefocus2 gamma correction (ZDefocusCImg Gamma Correction)",
         value_twin(0.0063)),
        ("ZDefocus2 depth of field 0.4 (ZDefocusCImg Depth of Field)",
         twin(6, 0.0027)),
        ("ZDefocus2 mix 0.5 (ZDefocusCImg Mix)", twin(324, 0.0026)),
        # The Mask: the Disc's coverage differs where the mask lets the blur
        # through, on 224 of the 1024 pixels, by up to 3.0e-3, in the
        # columns near the image edges.
        ("ZDefocus2 mask (ZDefocusCImg Mask)", twin(227, 0.004)),
        # With Invert Mask and Fringe, the reference's weight is 1 - 4m(1-m)
        # below a mask of 1 and 0 from 1 on, a hard line one pixel inside
        # the mask edge (a defect); ofxsMaskFringe's is 1 - 4c(1-c) for
        # every m (c the mask clamped to [0, 1]), so inside the mask the
        # effect applies fully. 480 of the 1024 pixels differ, by up to
        # 0.24 (the Disc's coverage as above, and the mask's inside).
        ("ZDefocus2 mask, inverted, fringe (ZDefocusCImg Invert Mask, "
         "Fringe)", twin(485, 0.24)),
        ("ZDefocus2 channels rgb (ZDefocusCImg Process A off)",
         twin(245, 0.0043)),
        # Size and Aspect Ratio below their sliders: three reference
        # defects, not copied, and the evidence for the Aspect Ratio clamp.
        # The reference renders black (every pixel 0) at a Size of 0, and
        # at a Size of -10 spreads the impulse into a haze of about 2.3e-4
        # over all 1024 pixels (0.23 in all); ZDefocusCImg uses a Size of 0
        # or less as 0: no defocus blur, only Blur Inside's 3x3 kernel (on
        # by default), whose 9 pixels differ, by up to 0.5625 at its
        # center. At an Aspect Ratio of 0 the reference renders black too;
        # ZDefocusCImg uses an Aspect Ratio in [0.01, 100] (0.01 below it),
        # where 19 pixels differ, by up to 0.066. The evidence: the
        # reference renders an Aspect Ratio of -0.5 exactly as 0.01 (the
        # same values at every pixel), as ZDefocusCImg does; there, the 19
        # pixels of the thin disc's edge differ by up to 0.030, the disc's
        # softer edge in the reference (as in the disc cases above).
        ("ZDefocus2 size 0 (ZDefocusCImg Size)", twin(10, 0.57)),
        ("ZDefocus2 size -10 (ZDefocusCImg Size)", twin(10, 0.57)),
        ("ZDefocus2 aspect 0 (ZDefocusCImg Aspect Ratio)", twin(20, 0.07)),
        ("ZDefocus2 aspect -0.5 (ZDefocusCImg Aspect Ratio)",
         twin(20, 0.032)),
        # The #756 decisions below (the maintainer's, on what is a defect):
        # https://github.com/NatronGitHub/openfx-misc/issues/756#issuecomment-7865158364
        # Filter Shape above 1, a reference defect, not copied (#756, the
        # maintainer's decision): ZDefocusCImg renders every Filter Shape
        # above 1 as the Disc of 1. The reference's weight is 1 out to
        # Filter Shape times the radius and falls off steeply beyond it
        # (from 0.98 to 0.01 between 23.6 and 26.4 pixels at Filter Shape
        # 1.2 and the radius 20), within its square kernel window of the
        # radius plus one pixel on each side (+-11 pixels at the radius 10,
        # +-21 at 20): from about 1.5 (sqrt(2)*(r + 1)/r) on, it renders the
        # whole window, a flat square box, whatever the value (1.5, 2 and 11
        # alike). Measured on an impulse at the radii 10 and 20, at Filter
        # Shape 1.1, 1.2, 1.3, 1.5, 2 and 11. Here (the radius 10) the
        # reference's 23x23 box against the Disc: 453 of the 1024 compared
        # pixels differ, by up to 0.0021.
        ("ZDefocus2 filter shape 2 (ZDefocusCImg Filter Shape)",
         twin(460, 0.0022)),
        # Inner Size below 0, a reference defect, not copied (#756, the
        # maintainer's decision): ZDefocusCImg uses an Inner Size below 0
        # as 0. The reference keeps the Inner Brightness b out to the
        # fraction |s| of the distance to the edge along each ray, then
        # steps up to the feather's line from the signed Inner Size s,
        # b + (1 - b)(p - s)/(f - s), with p that fraction and f the Inner
        # Feather (at s = -0.5, f = 1, b = 0.3: from 0.3 to 0.77 at p = 0.5,
        # in the corner and in the side directions alike). Measured on an
        # impulse at the radius 20, at Inner Size -0.5 (Feather 1) and -0.3
        # (Feather 0.6). Here (the interior, brightness 0): 68 of the 169
        # compared pixels differ, by up to 0.0029.
        ("ZDefocus2 bladed, inner size -0.5, brightness 0, interior "
         "(ZDefocusCImg Inner Size)", twin(75, 0.0033)),
        # Inner Size above 1, light outside the edge: a reference defect,
        # not copied (#756, the maintainer's decision). Inside the edge,
        # both follow the ramp from Inner Feather to Inner Size, beyond
        # the edge (here, along the center row, the center is 0.46 of the
        # brightest pixel in both; clamping Inner Size to 1, as before
        # #756, gives 0.34). Ours puts no light outside the edge; the
        # reference renders light there, as far as its kernel window shows
        # (+-11 pixels at the radius 10): negative at Inner Size 1.5 and 2
        # (here down to -0.0017), and at 3 negative inside the edge and
        # positive outside. Its normalization counts that light, so its
        # inside is brighter: 121 of the 1024 compared pixels differ, by up
        # to 0.0017.
        ("ZDefocus2 bladed, inner size 1.5, feather 0.2, brightness 0.3 "
         "(ZDefocusCImg Inner Size)", twin(130, 0.0019)),
        # Roundness beyond the star-shaped limit, a reference defect, not
        # copied (#756, the maintainer's decision): ZDefocusCImg stops at
        # the Roundness where the sides leave the corners along the radius
        # (-3.11 at 5 blades, the default), so that its filter stays a
        # star of thin spikes, filled to its center. The reference's sides
        # fold over each other and grow again: at 5 blades its center is
        # already empty at -3, and at -4 its spikes reach about 9 pixels
        # out at the radius 10 (ours 5) and its center is negative (down to
        # -0.0041) where ours is brightest. Here 109 of the 1024 compared
        # pixels differ, by up to 0.032. The twin only bounds the deviation
        # (a black render would pass it): the rendertest "CImgDefocus
        # bladed, Roundness -4" holds our value.
        ("ZDefocus2 bladed, roundness -4 (ZDefocusCImg Roundness)",
         twin(120, 0.035)),
        # Inner Size 1, Inner Feather 1 and Inner Brightness 0, all within the
        # sliders: a reference defect, not copied. The inner polygon fills the
        # edge, so the filter is Inner Brightness everywhere inside it;
        # normalized, any other brightness gives the uniform polygon, in both
        # (the reference's renders at 0.3 and -0.5 are the same within 4e-10).
        # The reference renders NaN on every pixel of the image at Inner
        # Brightness 0 (also at Inner Feather 0.99), on an impulse at the
        # radii 20 and 10 (this case). ZDefocusCImg renders the limit of the
        # other brightnesses at 0 too, the uniform polygon (an earlier version
        # had a filter of no area there, which left the image sharp). Every
        # compared pixel fails (NaN), so there is no twin: the rendertest
        # "CImgDefocus bladed, Inner Size
        # 1, Feather 1, Brightness 0" holds our value, and the case at
        # brightness 0.3 there shows that it is the same.
        ("ZDefocus2 bladed, inner size 1, feather 1, brightness 0 "
         "(ZDefocusCImg Inner Brightness)", None)],
}

# The compatibility mode (see the module's docstring). The differences that
# come only from the Disc's edge or from the Blur Inside kernel pass in that
# build (ZDefocus-compat.md, sections 2.1 and 2.2), at their tolerances;
# the others stay, within their twins (measured 2026-12-20 with that build).
_COMPAT_FIXED = [
    "ZDefocus2 blur inside, in focus (ZDefocusCImg Blur Inside)",
    "ZDefocus2 bloom threshold 0.5, gain 4, maximum 20 "
    "(ZDefocusCImg Bloom Threshold, Bloom Gain)",
    "ZDefocus2 depth 2, focus 1, size 20, ramp (ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 10, ramp (ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 10, impulse (ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 8, ramp (ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 8, impulse (ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 9, maximum 7.3, ramp "
    "(ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 9, maximum 7.3, impulse "
    "(ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 14, maximum 60, ramp "
    "(ZDefocusCImg disc)",
    "ZDefocus2 depth 2, focus 1, size 14, maximum 60, impulse "
    "(ZDefocusCImg disc)",
    "ZDefocus2 10 layers, curve -1 (ZDefocusCImg Layer Curve)",
    "ZDefocus2 aspect 2 (ZDefocusCImg Aspect Ratio)",
    "ZDefocus2 aspect 0.5 (ZDefocusCImg Aspect Ratio)",
    "ZDefocus2 gamma correction (ZDefocusCImg Gamma Correction)",
    "ZDefocus2 depth of field 0.4 (ZDefocusCImg Depth of Field)",
    "ZDefocus2 mix 0.5 (ZDefocusCImg Mix)",
    "ZDefocus2 mask (ZDefocusCImg Mask)",
    "ZDefocus2 channels rgb (ZDefocusCImg Process A off)",
    "ZDefocus2 aspect -0.5 (ZDefocusCImg Aspect Ratio)",
]
# The twins of that build: with the reference's Blur Inside kernel, the 9
# pixels that the reference leaves sharp around the impulse differ by up to
# 0.442 (its center weight is 0.557552 instead of 0.5625).
_COMPAT_TWINS = {
    "ZDefocus2 blur inside, level 0 (ZDefocusCImg Blur Inside)":
        twin(11, 0.45),
}
if COMPAT:
    KNOWN = {_issue: [(_n, _COMPAT_TWINS.get(_n, _t)) for _n, _t in _entries
                      if _n not in _COMPAT_FIXED]
             for _issue, _entries in KNOWN.items()}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "depthChannel": "z_channel", "depthType": "math",
    "focusPoint": "focal_point", "focus": "center",
    "depthOfFocus": "dof", "blurInside": "blur_dof",
    "filterShape": "shape", "aspectRatio": "aspect"}
