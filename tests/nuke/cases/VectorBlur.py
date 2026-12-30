"""The compatibility cases of VectorBlur (net.sf.openfx.VectorBlur)."""

from cases.common import (DOCUMENTED, HEIGHT, IMAGES, MASKED, WIDTH, case,
    ofx_id, twin, value_twin)

CASES = []

# VectorBlur (#542) is the reference's VectorBlur2 (labelled VectorBlur in
# its menu). The vectors are R and G of an image, copied to the forward
# layer in the reference.
#
# Rules of the legacy node, as measured. The reference's legacy VectorBlur node
# (method backward, "Gather", and method forward) was matched by the plug-in
# from "VectorBlur: a new plug-in that blurs each pixel along its motion
# vector" to "VectorBlur: Gather mirrors about the outer edges on all four
# sides"; Gather was removed in "VectorBlur: Scatter only, the Gather method
# removed" with its cases (27, "VectorBlur ..."), so its rules are kept here:
# - Gather: each pixel is the sum of the Source along its own segment, the
#   weights summing to 1 (no normalize). A segment shorter than one pixel
#   is read as one pixel long, about its middle. When the segment is on two
#   pixels of the axis it follows most, or on three with more of it in the
#   first one than in the last one, the first pixel weighs as a whole one
#   (cover 1 instead of its length in the pixel).
# - The alpha of the legacy node (the plug-in's Gather): at 0.01 or below,
#   the pixel does not move; between 0.01 and 1, the vectors are divided by
#   it; at 1 or above, they are used as they are (not divided). Vectors divided by
#   an alpha near 0.01 differed by up to 5e-4 between single and double
#   precision.
# - Outside the Source, Gather reads the Source's nearest pixel. Beyond the
#   bounding box of the Source and the format, the reference mirrors the
#   picture below the bottom edge about the middle of the first row (the edge
#   row is not repeated) and above the top edge about the outer edge of the
#   last row (it is repeated); the plug-in mirrored about the outer edges on
#   all four sides ("VectorBlur: Gather mirrors about the outer edges on all
#   four sides"), which differed by up to 0.24 in rows 1 to 3 (with the earlier
#   mirror about the middle of the first row, the whole-frame case matched
#   within 1e-5).
# - The plug-in's Black Outside (taps outside the Source left out, not
#   renormalised) and Lock Border (the outermost columns and rows of the
#   output's region of definition blurred only along themselves: u = 0 at
#   x1 and x2 - 1, v = 0 at y1 and y2 - 1) are not in the reference.
# - The region of definition of a side beyond the format grew (Gather), and
#   a Source entirely outside the format gave the column of the format next
#   to it, or the Source where the mix lets it through (as VectorBlur2 does,
#   DOCUMENTED below).
VECTORBLUR = ofx_id("VectorBlur")

_VB_BLOCK = {"nuke_inputs": ["uvblock"],
             "clips": {"Source": "uvblock", "UV": "uvblock"},
             "channels": "rgb", "tolerance": 1e-4}

_VB_PREMULT = {"nuke_inputs": ["uvblock_premult"],
               "clips": {"Source": "uvblock_premult",
                         "UV": "uvblock_premult"},
               "channels": "rgb", "tolerance": 1e-4}

# Scatter on a picture of pseudo-random vectors and alphas, compared 6 pixels
# away from the edges: the reference weighs the segments that cross them
# differently
_VB_RAND_INSIDE = dict(_VB_PREMULT, nuke_inputs=["vb_rand"],
                       clips={"Source": "vb_rand", "UV": "vb_rand"},
                       region=(6, 6, WIDTH - 6, HEIGHT - 6))

# the regions of definition
_VB_ROD = {"compare": "rod", "channels": "rgba", "tolerance": 1e-6}


def _vb_forward(image):
    """The nuke_post that copies R and G of image to the forward layer."""
    return ("m = nuke.nodes.Expression(inputs=[images[%r]],"
            " expr0='r', expr1='g')\n"
            "m['channel0'].fromScript('forward.u')\n"
            "m['channel1'].fromScript('forward.v')\n"
            "n.setInput(0, m)\n"
            "n['uv'].setValue('forward')" % image)


def _vb_forward_expr(image, u, v):
    """The nuke_post that sets the forward layer of image to the expressions
    u and v (the OFX UV clip is an image with these in R and G)."""
    return ("m = nuke.nodes.Expression(inputs=[images[%r]],"
            " expr0=%r, expr1=%r)\n"
            "m['channel0'].fromScript('forward.u')\n"
            "m['channel1'].fromScript('forward.v')\n"
            "n.setInput(0, m)\n"
            "n['uv'].setValue('forward')" % (image, u, v))


CASES += [
    # the defaults (Motion Amount 0): the Source
    case("VectorBlur2 defaults", ("VectorBlur2", {}), (VECTORBLUR, {}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, uniform",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, gaussian, falloff 0.5, scale 2",
         ("VectorBlur2", {"scale": 2, "motion_falloff": .5}),
         (VECTORBLUR, {"motionFalloff": .5, "motionAmount": [2, 2]}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, gaussian, falloff 0.08",
         ("VectorBlur2", {"scale": 1, "motion_falloff": .08}),
         (VECTORBLUR, {"motionAmount": [1, 1], "motionFalloff": .08}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, offset 0, not normalized",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform",
                          "offset": 0, "normalize": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "shutterOffset": 0, "normalize": 0}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    # invert_uv changes nothing without blur_uv
    case("VectorBlur2 uv = forward, invert_uv, offset 0",
         ("VectorBlur2", {"scale": 1, "invert_uv": True, "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    # output uvs: (u + uv_offset) / alpha in red and green, 0 in blue and
    # alpha, whatever the motion amount
    case("VectorBlur2 output uvs",
         ("VectorBlur2", {"scale": 2, "output": "uvs",
                          "uv_offset": [.5, -.25]}),
         (VECTORBLUR, {"motionAmount": [2, 2], "output": "UVs",
                       "uvOffset": [.5, -.25]}),
         nuke_post=_vb_forward("uvblock"),
         **dict(_VB_BLOCK, channels="rgba")),
    case("VectorBlur2 output uvs, alpha",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "alpha": "rgba.alpha",
                          "uv_offset": [.5, -.25]}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs", "alpha": 3,
                       "uvOffset": [.5, -.25]}),
         nuke_post=_vb_forward("uvblock_premult"),
         **dict(_VB_PREMULT, channels="rgba")),
    # on the three bottom rows, the reference weighs the segments that cross
    # the bottom edge asymmetrically; the plug-in treats the four edges alike
    # and does not copy it (the maintainer's decision, 2026-12-10), so those
    # rows are not compared
    case("VectorBlur2 uv = forward, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(6, 6, WIDTH - 6, HEIGHT - 6))),
    # V Channel: vectors along x only (V Channel 0; in the reference, a
    # forward.v of 0)
    case("VectorBlur2 uv = forward, vectors along x, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "channelV": 4}),
         nuke_post=_vb_forward_expr("vb_rand", "r", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(6, 6, WIDTH - 6, HEIGHT - 6))),
    # V Channel from another channel of the UV input: B (vb_rand's blue, in
    # [0, 1]; in the reference, a forward.v of b)
    case("VectorBlur2 uv = forward, V Channel blue, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "channelV": 2}),
         nuke_post=_vb_forward_expr("vb_rand", "r", "b"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(6, 6, WIDTH - 6, HEIGHT - 6))),
] + [
    # the alpha (uv alpha): every pixel of alpha above 0 moves along its
    # vector (plus uv_offset) divided by its alpha, above 1 too, and a pixel
    # of alpha 0 does not move; the reference also weighs the colours by the
    # alpha, the plug-in does not (DOCUMENTED below)
    case("VectorBlur2 alpha, uvblock_premult",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3}),
         nuke_post=_vb_forward("uvblock_premult"), **_VB_PREMULT),
    case("VectorBlur2 alpha, uniform, vb_rand",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha",
                          "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3,
                       "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # (on vb_sparse, whose alphas are 0 or at least 0.5: a small alpha
    # divides uv_offset into a segment that crosses the edges)
    case("VectorBlur2 alpha, uv_offset 1 -0.5, vb_sparse",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha",
                          "uv_offset": [1, -.5]}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3,
                       "uvOffset": [1, -.5]}),
         nuke_post=_vb_forward("vb_sparse"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_sparse"],
                clips={"Source": "vb_sparse", "UV": "vb_sparse"})),
    case("VectorBlur2 alpha, not normalized, vb_sparse",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha",
                          "normalize": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3, "normalize": 0}),
         nuke_post=_vb_forward("vb_sparse"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_sparse"],
                clips={"Source": "vb_sparse", "UV": "vb_sparse"})),
    # with no motion, the reference multiplies the pixels by their alpha,
    # the plug-in gives the Source back (DOCUMENTED below)
    case("VectorBlur2 alpha, scale 0, vb_rand",
         ("VectorBlur2", {"alpha": "rgba.alpha"}),
         (VECTORBLUR, {"alpha": 3}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
] +     [
    # the shutter offset and the motion falloff
    case("VectorBlur2 offset %g, falloff %g, scale %g, vb_rand"
         % (_off, _fall, _scale),
         ("VectorBlur2", {"scale": _scale, "offset": _off,
                          "motion_falloff": _fall}),
         (VECTORBLUR, {"motionAmount": [_scale, _scale],
                       "shutterOffset": _off, "motionFalloff": _fall}),
         nuke_post=_vb_forward("vb_rand"),
         # (a pixel that receives only far tails of gaussians, e.g. (20, 15)
         # at offset -1 with weights 3.6e-3 and 1.5e-6, differs by up to
         # 1.1e-4: the reference's tail weights are rounded to 1e-7 and are
         # not those of the gaussian there, which is not decoded)
         **dict(_VB_RAND_INSIDE, tolerance=2e-4))
    for _off, _fall, _scale in ((0, .33, 1), (-1, .33, 1), (-.25, .33, 1.5),
                                (-.5, 1, 1), (-.5, .08, 2))
] +     [
    # Source inside the format, at an odd origin
    case("VectorBlur2 alpha, %s" % _image,
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3}),
         nuke_post=_vb_forward(_image),
         **dict(_VB_RAND_INSIDE, nuke_inputs=[_image],
                clips={"Source": _image, "UV": _image},
                region=(10, 10, 22, 22)))
    for _image in ("vb_rand_box", "vb_rand_box5")
] + [
    # values beyond the slider ranges: a negative motion amount
    case("VectorBlur2 scale -1 2, vb_rand",
         ("VectorBlur2", {"scale": [-1, 2]}),
         (VECTORBLUR, {"motionAmount": [-1, 2]}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # a shutter offset beyond -1 and 0: the segment moves past the pixel
    # (both differ, DOCUMENTED below: where a pixel receives only far tails
    # of gaussians, less than 1e-3 of weight in all, the reference weighs
    # them differently, which is not decoded, and the holes differ)
    case("VectorBlur2 offset 0.5, vb_rand",
         ("VectorBlur2", {"scale": 1, "offset": .5}),
         (VECTORBLUR, {"motionAmount": [1, 1], "shutterOffset": .5}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 offset -1.5, uv_offset 2 -1.5, vb_rand",
         ("VectorBlur2", {"scale": 1, "offset": -1.5,
                          "uv_offset": [2, -1.5]}),
         (VECTORBLUR, {"motionAmount": [1, 1], "shutterOffset": -1.5,
                       "uvOffset": [2, -1.5]}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # blur_uv: the vectors spread along themselves first (seen in the uvs
    # output, then in the result)
    case("VectorBlur2 blur_uv uniform, output uvs, vb_rand",
         ("VectorBlur2", {"scale": 2, "output": "uvs", "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "output": "UVs",
                       "blurUV": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, channels="rgba")),
    # the same with vectors along y only (U Channel 0; in the reference, a
    # forward.u of 0): the pixel aspect ratio changes only U, so both sides
    # spread the vectors alike and the UVs output is compared (the cases
    # above are DOCUMENTED at the tests' aspect ratio)
    case("VectorBlur2 blur_uv uniform, output uvs, vectors along y, vb_rand",
         ("VectorBlur2", {"scale": 2, "output": "uvs", "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "output": "UVs",
                       "blurUV": "Uniform", "channelU": 4}),
         nuke_post=_vb_forward_expr("vb_rand", "0", "g"),
         **dict(_VB_RAND_INSIDE, channels="rgba")),
    # (Linear on vb_rand_opaque: vb_rand's small alphas make vectors shorter
    # than a pixel, a DOCUMENTED difference of Linear)
    case("VectorBlur2 blur_uv linear, output uvs, vectors along y, "
         "vb_rand_opaque",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear", "channelU": 4}),
         nuke_post=_vb_forward_expr("vb_rand_opaque", "0", "g"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_rand_opaque"],
                clips={"Source": "vb_rand_opaque", "UV": "vb_rand_opaque"},
                channels="rgba", tolerance=6e-3)),
    # (linear, on whole vectors: the end pixels of the segments weigh up to 3%
    # differently in the reference, which is not decoded: up to 5.5e-3 on
    # vectors up to 4, within the tolerance; the known difference of this
    # case is that of the UVs output's pixel aspect, see KNOWN)
    case("VectorBlur2 blur_uv linear, output uvs, vb_rand_opaque",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear"}),
         nuke_post=_vb_forward("vb_rand_opaque"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_rand_opaque"],
                clips={"Source": "vb_rand_opaque", "UV": "vb_rand_opaque"},
                channels="rgba", tolerance=6e-3)),
    # (in the result, the vectors spread in square pixels, but in pixels in
    # the uvs output; two pixels differ by up to 1.8e-4, not decoded)
    case("VectorBlur2 blur_uv uniform, uniform, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "uniform",
                          "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, tolerance=2e-4)),
    # soft_lines: each pixel's segment over 3 by 3 pixels, still pixels too,
    # so it blurs at Motion Amount 0 as well
    case("VectorBlur2 soft_lines, scale 0, vb_rand",
         ("VectorBlur2", {"soft_lines": True}),
         (VECTORBLUR, {"softLines": 1}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, scale 0, uv_offset 2 1, vb_rand",
         ("VectorBlur2", {"soft_lines": True, "uv_offset": [2, 1]}),
         (VECTORBLUR, {"softLines": 1, "uvOffset": [2, 1]}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, vb_rand",
         ("VectorBlur2", {"scale": 1, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, uniform, alpha, vb_rand",
         ("VectorBlur2", {"scale": 1, "soft_lines": True,
                          "blur_type": "uniform", "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1,
                       "blurType": "Uniform", "alpha": 3}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # blur_inside changes nothing without soft_lines
    case("VectorBlur2 blur_inside off, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # blur_inside off with soft_lines: the still pixels are not spread, the
    # moving ones are
    case("VectorBlur2 soft_lines, blur_inside off, scale 0, vb_rand",
         ("VectorBlur2", {"soft_lines": True, "blur_inside": False}),
         (VECTORBLUR, {"softLines": 1, "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, blur_inside off, vb_rand",
         ("VectorBlur2", {"scale": 1, "soft_lines": True,
                          "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1,
                       "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 uv = forward, soft_lines, blur_inside off",
         ("VectorBlur2", {"scale": 1, "soft_lines": True,
                          "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1,
                       "blurInside": 0}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    # blur_uv with soft_lines and blur_inside off: blur_inside applies to the
    # colours only, the still pixels' vectors are spread
    case("VectorBlur2 blur_uv uniform, soft_lines, blur_inside off, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "uniform",
                          "soft_lines": True, "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "softLines": 1, "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # invert_uv with blur_uv: at the default offset, the segments are centred
    # on their pixels, so spreading them the other way changes nothing
    case("VectorBlur2 invert_uv, blur_uv uniform, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "blurUV": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 blur_uv uniform, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "uniform", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 blur_uv linear, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "linear", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Linear",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # (the reference with invert_uv blurs along the vectors, as the plug-in
    # does with and without it: see the DOCUMENTED note on Blur UV's
    # direction; each vector is spread over the shutter's part of it. The
    # strict case is DOCUMENTED: up to 0.063 next to the region's right
    # edge, 9.1e-4 inside, not decoded)
    case("VectorBlur2 blur_uv uniform, offset 0, vb_rand, against invert_uv",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "uniform", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 blur_uv linear, offset 0, vb_rand, against invert_uv",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "linear", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Linear",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 invert_uv, blur_uv uniform, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "uniform", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "blurUV": "Uniform", "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 invert_uv, blur_uv linear, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "linear", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "blurUV": "Linear", "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 invert_uv, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True, "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # the edges: a segment is cut at them, and its weights sum to 1 over
    # what is left; the reference weighs the segments that cross
    # the left and bottom edges asymmetrically, and the plug-in treats the
    # four edges alike and does not copy it (the maintainer's decision,
    # 2026-12-10), so the default is compared 5 pixels away from those two
    # edges
    case("VectorBlur2 uniform, vb_edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    # (at Motion Amount 2, the segments go beyond the right and top edges,
    # and those of the left edge reach x = 8)
    case("VectorBlur2 uniform, scale 2, vb_edges",
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 5, WIDTH, HEIGHT))),
    # (at Motion Amount 1.3 the reference's asymmetric bottom band reaches
    # row 5, so this case is compared from row 6; the reference's defect is
    # documented, not copied)
    case("VectorBlur2 uniform, scale 1.3, vb_edges",
         ("VectorBlur2", {"scale": 1.3, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 6, WIDTH, HEIGHT))),
    # Impulses on and near the left and right edges, vectors (12, 0): a
    # segment that goes beyond an edge is cut there, its weights summing to 1
    # over what is left
    # (from x = 12: at the left edge the reference differs, and the plug-in
    # does not copy it: the maintainer's decision, 2026-12-10)
    case("VectorBlur2 uniform, impulses at the edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward_expr("vb_impulses", "12", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_impulses"],
                clips={"Source": "vb_impulses", "UV": "vb_u12"},
                region=(12, 0, WIDTH, HEIGHT))),
    # a block of 1 in a black surround of alpha 0 and no vector, within the
    # Source: the segments that leave it land on pixels that bring their
    # weight but no colour (a guard of that rule, which passes without the
    # still pixels outside the Source: here there are none)
    case("VectorBlur2 uniform, vb_box_one",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward_expr("vb_box_one", "12*r", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_box_one"],
                clips={"Source": "vb_box_one", "UV": "vb_box_one_u12"},
                channels="rgba")),
    # the gaussian (the default) at the edges: cut at them as the uniform
    # weights are, each tap weighing by its part within the cut
    # (from 5 and 9 pixels: along the left and bottom edges the reference
    # differs, and the plug-in does not copy it: the maintainer's decision,
    # 2026-12-10)
    case("VectorBlur2 vb_edges",
         ("VectorBlur2", {"scale": 1}),
         (VECTORBLUR, {"motionAmount": [1, 1]}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    case("VectorBlur2 scale 2, vb_edges",
         ("VectorBlur2", {"scale": 2}),
         (VECTORBLUR, {"motionAmount": [2, 2]}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 9, WIDTH, HEIGHT))),
    # (a fractional Motion Amount puts the ends of the segments between the
    # whole and half pixels at the right and top edges)
    case("VectorBlur2 scale 1.3, vb_edges",
         ("VectorBlur2", {"scale": 1.3}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3]}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 9, WIDTH, HEIGHT))),
    case("VectorBlur2 soft_lines, vb_edges",
         ("VectorBlur2", {"scale": 1, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    # (Soft Lines at a fractional Motion Amount differs from the reference
    # by up to 1.05e-3 at the top rows and up to 1.5e-4 inside, which is not
    # decoded: accepted and documented, hence the 1.2e-3 tolerance)
    case("VectorBlur2 soft_lines, scale 1.3, vb_edges",
         ("VectorBlur2", {"scale": 1.3, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3], "softLines": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT), tolerance=1.2e-3)),
    # Blur UV on premultiplied, anti-aliased edges (with and without UV Alpha)
    case("VectorBlur2 blur_uv uniform, output uvs, alpha, vb_aa_block",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "uniform",
                          "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Uniform", "alpha": 3}),
         nuke_post=_vb_forward("vb_aa_block"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_aa_block"],
                clips={"Source": "vb_aa_block", "UV": "vb_aa_block"},
                channels="rgba")),
    case("VectorBlur2 blur_uv uniform, output uvs, vb_aa_block",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Uniform"}),
         nuke_post=_vb_forward("vb_aa_block"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_aa_block"],
                clips={"Source": "vb_aa_block", "UV": "vb_aa_block"},
                channels="rgba")),
    case("VectorBlur2 blur_uv linear, output uvs, vb_aa_block",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear"}),
         nuke_post=_vb_forward("vb_aa_block"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_aa_block"],
                clips={"Source": "vb_aa_block", "UV": "vb_aa_block"},
                channels="rgba", tolerance=6e-3)),
    # (vectors shorter than a pixel, from small alphas: DOCUMENTED)
    case("VectorBlur2 blur_uv linear, output uvs, vb_rand",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, channels="rgba", tolerance=6e-3)),
    # a negative grow_bbox shrinks the region of definition
    case("VectorBlur2 grow_bbox -3, RoD",
         ("VectorBlur2", {"scale": 1, "grow_bbox": -3}),
         (VECTORBLUR, {"motionAmount": [1, 1], "growBbox": [-3, -3]}),
         **dict(_VB_ROD, input=None, nuke_inputs=["uvblock"],
                clips={"Source": "uvblock", "UV": "uvblock"},
                nuke_post=_vb_forward("uvblock"))),
]

# VectorBlur2 with one vector for every pixel (uv none, UV Offset with no
# UV input), at Motion Amount 1: the region of definition (grown by half
# the vector on each side, moved by Shutter Offset, and by grow_bbox; a side
# on the edge of the format does not grow beyond it; the output stays within
# the format unless the mix lets the Source through).
_VB_CONST = ({"uv": "none", "uv_offset": [3, 1], "scale": 1},
             {"uvOffset": [3, 1], "motionAmount": [1, 1]})


def _vb_const(label, nuke=None, ofx=None, **kwargs):
    """A VectorBlur2 case with the vector (3, 1) for every pixel."""
    return case("VectorBlur2 uv_offset 3 1" + label,
                ("VectorBlur2", dict(_VB_CONST[0], **(nuke or {}))),
                (VECTORBLUR, dict(_VB_CONST[1], **(ofx or {}))), **kwargs)


CASES += [
    _vb_const(", RoD", **dict(_VB_ROD, input="vb_box")),
    _vb_const(", offset 0, grow_bbox 2.4 1, RoD",
              {"offset": 0, "grow_bbox": [2.4, 1]},
              {"shutterOffset": 0, "growBbox": [2.4, 1]},
              **dict(_VB_ROD, input="vb_box")),
    _vb_const(", grow_bbox 2.4, RoD", {"grow_bbox": 2.4},
              {"growBbox": [2.4, 2.4]}, **dict(_VB_ROD, input="vb_box")),
    _vb_const(", Source on the left edge, RoD",
              **dict(_VB_ROD, input="vb_box_left")),
    _vb_const(", grow_bbox 2.4, Source beyond the left edge, RoD",
              {"grow_bbox": 2.4}, {"growBbox": [2.4, 2.4]},
              **dict(_VB_ROD, input="vb_box_beyond")),
    _vb_const(", grow_bbox 2.4, mix 0.5, Source beyond the left edge, RoD",
              {"grow_bbox": 2.4, "mix": .5}, {"growBbox": [2.4, 2.4], "mix": .5},
              **dict(_VB_ROD, input="vb_box_beyond")),
    _vb_const(", grow_bbox 2.4, Source outside the format, RoD",
              {"grow_bbox": 2.4}, {"growBbox": [2.4, 2.4]},
              **dict(_VB_ROD, input="vb_box_outside")),
    _vb_const(", grow_bbox 2.4, mix 0.5, Source outside the format, RoD",
              {"grow_bbox": 2.4, "mix": .5}, {"growBbox": [2.4, 2.4], "mix": .5},
              **dict(_VB_ROD, input="vb_box_outside")),
    # a Source that is the format does not grow
    _vb_const(", grow_bbox 3, on the format, RoD", {"grow_bbox": 3},
              {"growBbox": [3, 3]}, **dict(_VB_ROD, input="hash")),
]

# The same vector from a forward layer (the reference renders black with uv
# none): the mask and the mix, and the channels (alpha not processed),
# compared 4 pixels away from the edges, where the reference keeps the edge
# pixels in place.
IMAGES["vb_const_3_1"] = {"nuke": ("3", "1", "0", "1"),
                          "py": lambda x, y: (3., 1., 0., 1.)}

CASES += [
    case("VectorBlur2 constant 3 1, masked, mix 0.5",
         ("VectorBlur2", dict(MASKED, scale=1, mix=.5)),
         (VECTORBLUR, {"motionAmount": [1, 1], "mix": .5}),
         nuke_inputs=["hash", "mask"],
         nuke_post=_vb_forward_expr("hash", "3", "1"),
         clips={"Source": "hash", "UV": "vb_const_3_1", "Mask": "mask"},
         region=(4, 4, WIDTH - 4, HEIGHT - 4)),
    case("VectorBlur2 constant 3 1, channels rgb",
         ("VectorBlur2", {"scale": 1, "channels": "rgb"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "NatronOfxParamProcessA": 0}),
         nuke_inputs=["Aa"], nuke_post=_vb_forward_expr("Aa", "3", "1"),
         clips={"Source": "Aa", "UV": "vb_const_3_1"}, channels="rgba",
         region=(4, 4, WIDTH - 4, HEIGHT - 4)),
]

# VectorBlur2, one vector for the whole frame (as a camera move gives), on
# vb_rand: diagonal vectors at the edges. These cases compare the edges, where
# the reference keeps the edge pixels of the Source in place and cuts the
# segments 1.5 pixels beyond the format, and the plug-in moves every pixel
# and cuts them at the format's edges: they are strict DOCUMENTED expected
# failures (see their note), each with its bound twin. Their "inside"
# variants compare the pixels away from the bands that those rules change
# (the largest region where both sides match, measured) at the strict
# tolerance, and pass; the cut itself is checked by rendertest.
for _n, _uv in (("5_3", (5., 3.)), ("m5_m3", (-5., -3.)), ("12_6", (12., 6.)),
                ("5_0", (5., 0.)), ("0_3", (0., 3.))):
    IMAGES["vb_const_" + _n] = {
        "nuke": ("%g" % _uv[0], "%g" % _uv[1], "0", "1"),
        "py": (lambda u, v: (lambda x, y: (u, v, 0., 1.)))(*_uv)}

CASES +=          [
    case("VectorBlur2 %s, constant %s, vb_rand" % (_label, _n.replace("_", " ").replace("m", "-")),
         ("VectorBlur2", _nk), (VECTORBLUR, _ofx),
         nuke_post=_vb_forward_expr("vb_rand", *("%g" % _c for _c in _uv)),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_const_" + _n},
                region=_region))
    for _n, _uv, _label, _nk, _ofx, _region in (
        # segments that start at their pixel and go up and right
        ("5_3", (5, 3), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         None),
        # the same segments, from a vector of the other sign
        ("m5_m3", (-5, -3), "uniform, offset -1",
         {"scale": 1, "blur_type": "uniform", "offset": -1},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": -1},
         None),
        # the default offset and weights (from 4 pixels of the left and
        # bottom edges)
        ("5_3", (5, 3), "gaussian", {"scale": 1}, {"motionAmount": [1, 1]},
         (4, 4, WIDTH, HEIGHT)),
        # beyond the top edge, along the other axis (up to x = 28)
        ("12_6", (12, 6), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         (0, 0, 28, HEIGHT)),
        ("12_6", (12, 6), "gaussian, scale 2", {"scale": 2},
         {"motionAmount": [2, 2]}, (22, 12, WIDTH, HEIGHT)),
        # a vertical vector: beyond the top edge along its own axis
        ("0_3", (0, 3), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, None),
        # a horizontal one, with and without the last three columns
        ("5_0", (5, 0), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, None),
        ("5_0", (5, 0), "gaussian, scale 2, offset 0, before x = 29",
         {"scale": 2, "offset": 0}, {"motionAmount": [2, 2], "shutterOffset": 0},
         (0, 0, 29, HEIGHT)))
] +     [
    case("VectorBlur2 %s, constant %s, vb_rand, inside"
         % (_label, _n.replace("_", " ").replace("m", "-")),
         ("VectorBlur2", _nk), (VECTORBLUR, _ofx),
         nuke_post=_vb_forward_expr("vb_rand", *("%g" % _c for _c in _uv)),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_const_" + _n},
                region=_region))
    for _n, _uv, _label, _nk, _ofx, _region in (
        ("5_3", (5, 3), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         (6, 5, 27, 29)),
        ("m5_m3", (-5, -3), "uniform, offset -1",
         {"scale": 1, "blur_type": "uniform", "offset": -1},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": -1},
         (6, 5, 27, 29)),
        ("5_3", (5, 3), "gaussian", {"scale": 1}, {"motionAmount": [1, 1]},
         (4, 4, 28, 29)),
        ("12_6", (12, 6), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         (12, 7, 21, 26)),
        ("0_3", (0, 3), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, (0, 7, WIDTH, 27)),
        ("5_0", (5, 0), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, (10, 0, 24, HEIGHT)))
]

# VectorBlur2's mv_presets, as the reference's panel applies them (a new
# node shows the first preset but keeps the defaults): each sets blur_uv,
# uv_offset (the reference: both values while they are equal, as on a new
# node, else the second; the plug-in: both), soft_lines and normalize, and
# turns blur_inside on. The plug-in's MV Presets sets the same params when
# it is changed.
_VB_PRESETS = [
    # (option, blur_uv, v offset, soft_lines, normalize)
    ("Scanline Renderer", "none", 0., True, False),
    ("PRMan", "uniform", 0., True, True),
    ("V-Ray Velocity Clamped", "uniform", -.5, True, True),
    ("V-Ray Velocity", "none", -.5, True, False),
    ("Arnold", "uniform", 0., False, False),
    ("Modo", "none", 0., True, False),
    ("Modo Remap", "uniform", -.5, True, False),
    ("MentalRay", "none", 0., True, False),
]

CASES +=          [
    case("VectorBlur2 mv_presets %s, vb_rand" % _option,
         ("VectorBlur2", {"scale": 1, "blur_uv": _blur_uv,
                          "uv_offset": _v, "soft_lines": _soft,
                          "normalize": _normalize, "blur_inside": True}),
         (VECTORBLUR, {"mvPresets": _option, "motionAmount": [1, 1]}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, tolerance=2e-4))
    for _option, _blur_uv, _v, _soft, _normalize in _VB_PRESETS
] +     [
    # from unequal offsets: the reference keeps the first one, the plug-in
    # sets both (DOCUMENTED)
    case("VectorBlur2 mv_presets %s, uv_offset 0.3 -0.2, vb_rand" % _option,
         ("VectorBlur2", {"scale": 1, "blur_uv": _blur_uv,
                          "uv_offset": [.3, _v], "soft_lines": _soft,
                          "normalize": _normalize, "blur_inside": True}),
         (VECTORBLUR, {"uvOffset": [.3, -.2], "mvPresets": _option,
                       "motionAmount": [1, 1]}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, tolerance=2e-4))
    for _option, _blur_uv, _v, _soft, _normalize in _VB_PRESETS
    if _option in ("V-Ray Velocity", "Arnold")
]

CASES += [
    # a mask outside [0, 1] (#557)
    case("VectorBlur2 constant 3 1, mask -0.5 to 1.5",
         ("VectorBlur2", dict(MASKED, scale=1)),
         (VECTORBLUR, {"motionAmount": [1, 1]}),
         nuke_inputs=["hash", "mask_beyond"],
         nuke_post=_vb_forward_expr("hash", "3", "1"),
         clips={"Source": "hash", "UV": "vb_const_3_1",
                "Mask": "mask_beyond"},
         region=(4, 4, WIDTH - 4, HEIGHT - 4)),
    # Fringe, and with Invert Mask on the raw mask (see cases/Grade.py)
    case("VectorBlur2 constant 3 1, fringe on a mask",
         ("VectorBlur2", dict(MASKED, scale=1, fringe=True)),
         (VECTORBLUR, {"motionAmount": [1, 1], "maskFringe": 1}),
         nuke_inputs=["hash", "mask"],
         nuke_post=_vb_forward_expr("hash", "3", "1"),
         clips={"Source": "hash", "UV": "vb_const_3_1", "Mask": "mask"},
         region=(4, 4, WIDTH - 4, HEIGHT - 4)),
    case("VectorBlur2 constant 3 1, fringe on an inverted mask, mix 0.5, "
         "mask -0.5 to 1.5 in the middle",
         ("VectorBlur2", dict(MASKED, scale=1, fringe=True, invert_mask=True,
                              mix=.5)),
         (VECTORBLUR, {"motionAmount": [1, 1], "maskFringe": 1,
                       "maskInvert": 1, "mix": .5}),
         nuke_inputs=["hash", "mask_beyond_middle"],
         nuke_post=_vb_forward_expr("hash", "3", "1"),
         clips={"Source": "hash", "UV": "vb_const_3_1",
                "Mask": "mask_beyond_middle"},
         region=(4, 4, WIDTH - 4, HEIGHT - 4)),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # VectorBlur2: the reference's rules that the plug-in does not copy
        # (the maintainer's decisions on #542, 2026-12-11, and on #577,
        # 2026-12-09). Each note gives the rule found on the reference, the
        # plug-in's commits that had it, and the largest deviation measured
        # with --runxfail. Each case has a passing twin ("<name>, bound"),
        # from that run: where most pixels differ by more than the strict
        # tolerance, the twin also takes a looser tolerance (a power of ten,
        # or just above 1 where many pixels differ by 1), so that the count
        # of pixels past it stays small; the count and bound then follow the
        # rule above. Where all its compared pixels differ, only a value twin
        # with a tight bound, or none, which its note says. The plug-in's own
        # rules are in the VectorBlur description and hints.
        #
        # Holes (with normalize): the reference gives 0 to a pixel that
        # receives no weight; the plug-in keeps the Source there ("VectorBlur:
        # move the edge pixels of the Source like the others; fill holes with
        # the Source"). Shutter offsets beyond the slider, where a pixel
        # receives only far tails of gaussians (under 1e-3 of weight in all),
        # are also weighed differently, by no rule found: up to 4, at the hole
        # pixels, for offset 0.5, and up to 1 for -1.5 (0.138 and 0.105 off the
        # holes). A hole is a pixel that no vector reaches, so it keeps the
        # Source, where the reference's 0 leaves a black hole in the image (a
        # defect, not copied). Their twins allow 22 and 6 pixels past 1e-3,
        # up to 4.1 and 1.1.
        ("VectorBlur2 offset 0.5, vb_rand",
         dict(twin(22, 4.1), tolerance=0.001)),
        ("VectorBlur2 offset -1.5, uv_offset 2 -1.5, vb_rand",
         dict(twin(6, 1.1), tolerance=0.001)),
        # The cut at the edges of the format. The reference cuts a segment 1.5
        # pixels beyond each edge of the format, along both axes, and its
        # weights sum to 1 over what is left; past the right or top edge, when
        # more of a segment lies beyond the cut than within, its weights within
        # the cut sum to within / beyond (less than 1), and the left and bottom
        # edges are weighed asymmetrically, not decoded. The plug-in had the
        # 1.5-pixel cut, alike at the four edges (kEdgeCut = 1.5, from
        # "VectorBlur: Blur UV, Soft Lines, Blur Inside, the edge cut and Edge
        # Defects", removed in "VectorBlur: cut the segments at the edges of
        # the format"); it now cuts at the edges themselves and renormalises.
        # Here up to 3.68 at x = 1, which receives the segment of the left edge
        # column now that it moves (see the edges below; 0.21 in the last three
        # columns before). A defect of the reference: the result depends on
        # where the format's edge is, and differs from one edge to the other
        # for the same motion; ours treats the four edges alike.
        ("VectorBlur2 gaussian, scale 2, offset 0, constant 5 0, vb_rand",
         dict(twin(69, 3.7), tolerance=1.01)),
        # Blur UV Linear: the reference adds 1 to the weight of a pixel's own
        # tap (dx = dy = 0) when its vector's segment is shorter than one pixel
        # (m1 - m0 < 1), so the weight jumps by 1 when the length crosses 1
        # pixel (the plug-in's "w += 1.", from "VectorBlur: Blur UV Linear
        # weighs short vectors as the reference does", removed in "VectorBlur:
        # Blur UV Linear without the extra weight of short vectors"). The
        # plug-in reads a vector shorter than one pixel as one pixel long,
        # weight 1 on its own pixel, continuous from a still pixel to a moving
        # one. vb_rand's small alphas make many short vectors: 0.42 in the UVs
        # output.
        ("VectorBlur2 blur_uv linear, output uvs, vb_rand",
         dict(twin(58, 0.43), tolerance=0.1)),
        # The region of definition: the reference rounds the move ((offset +
        # 0.5) * UV Offset * Motion Amount) to the nearest integer, halves to
        # even, and ceils the growth (half the length of UV Offset times Motion
        # Amount, plus grow_bbox) separately (the plug-in's nearbyint and ceil,
        # from "VectorBlur: the parameters, defaults and region of definition
        # of the reference", removed in "VectorBlur: round the region of
        # definition outwards; grow it for Soft Lines"). The plug-in rounds the
        # exact sides outwards, the low ones down and the high ones up: at
        # offset 0, the move of 0.5 rounds to 0 and the reference's y1 is 8 -
        # ceil(0.5 + 1) = 6, the plug-in's floor(8 + 0.5 - 1.5) = 7 (the blur
        # still within). Ours holds every pixel that the blur fills and no
        # more, where the reference's rounding can cut a row the blur reaches
        # or add one: an accepted difference. A RoD case compares one value,
        # the region of definition, and it differs; off by 1 here, its value
        # twin allows 1.1.
        ("VectorBlur2 uv_offset 3 1, offset 0, grow_bbox 2.4 1, RoD",
         value_twin(1.1)),
        # A Source entirely outside the format: only the pixels within the
        # format move, so nothing is drawn, and OFX defines the region of
        # definition as the area the effect can fill (ofxImageEffect.h,
        # kOfxImageEffectActionGetRegionOfDefinition): the plug-in's is empty,
        # or the Source where the mix lets it through (-12, 8, -4, 24). The
        # reference's, along the axis where the Source is outside, is the
        # column or row of the format next to it (x 0 to 1) without the mix and
        # the Source's span (x -12 to -4) with it, grown along the other axis
        # as usual: (0, 5, 1, 27) and (-12, 5, -4, 27) (the plug-in's
        # outsideAxis, from "VectorBlur: Scatter's region of definition for a
        # Source outside the format", removed in "VectorBlur: a Source outside
        # the format has an empty region of definition"). The one compared
        # value differs: by 27 without the mix (no twin), by 3 with it (y1 and
        # y2, in a 32-pixel format: its value twin allows 3.1).
        ("VectorBlur2 uv_offset 3 1, grow_bbox 2.4, Source outside the format, RoD",
         None),
        ("VectorBlur2 uv_offset 3 1, grow_bbox 2.4, mix 0.5, Source outside the format, RoD",
         value_twin(3.1)),
        # Blur UV with the UVs output: the vectors are in square pixels (U is
        # divided by the pixel aspect ratio to move pixels), and the plug-in
        # spreads each one along the pixels it moves across, for the result and
        # the UVs output alike. The reference spreads them in square pixels for
        # the result, but in pixels for its UVs output (the plug-in's "geomX =
        # outputUVs ? renderScale.x : renderScale.x / par", from "VectorBlur:
        # Blur UV, Soft Lines, Blur Inside, the edge cut and Edge Defects",
        # removed in "VectorBlur: Blur UV spreads the vectors in square pixels
        # for the UVs output too"), so at the tests' aspect ratio of 1.0667 its
        # UVs output is not the field its blur uses: 0.332, 0.27, 0.0445,
        # 0.0254 and 0.0424 here. The result with Blur UV still matches
        # ("blur_uv uniform, uniform, vb_rand").
        ("VectorBlur2 blur_uv uniform, output uvs, vb_rand",
         dict(twin(50, 0.34), tolerance=0.102)),
        ("VectorBlur2 blur_uv linear, output uvs, vb_rand_opaque",
         dict(twin(136, 0.28), tolerance=0.101)),
        ("VectorBlur2 blur_uv uniform, output uvs, alpha, vb_aa_block",
         twin(66, 0.045)),
        ("VectorBlur2 blur_uv uniform, output uvs, vb_aa_block",
         twin(150, 0.026)),
        ("VectorBlur2 blur_uv linear, output uvs, vb_aa_block",
         dict(twin(78, 0.049), tolerance=0.01)),
        # MV Presets from unequal UV Offset values: a renderer's convention
        # applies to U and V alike, so the plug-in's presets set both values.
        # The reference sets both only while they are equal, and only the
        # second otherwise (the plug-in's "setValue((offset.x == offset.y) ?
        # p.offsetV : offset.x, p.offsetV)", from "VectorBlur: MV Presets set
        # the params to a renderer's conventions", removed in "VectorBlur: MV
        # Presets set both values of the UV Offset"), so from (0.3, -0.2) its U
        # stays 0.3: 0.0927 (V-Ray Velocity: all 400 pixels differ, its value
        # twin allows 0.093) and 0.522 (Arnold).
        ("VectorBlur2 mv_presets V-Ray Velocity, uv_offset 0.3 -0.2, vb_rand",
         value_twin(0.093)),
        ("VectorBlur2 mv_presets Arnold, uv_offset 0.3 -0.2, vb_rand",
         dict(twin(57, 0.53), tolerance=0.1)),
        # The edges of the Source: the reference keeps the outermost columns of
        # the Source within the format in place along x (u = 0 at x1 and x2 -
        # 1) and the outermost rows along y (v = 0 at y1 and y2 - 1), in the
        # blur and in Blur UV (the plug-in's rule, from "VectorBlur: Scatter
        # keeps the edges of the Source in place (#559)", removed in
        # "VectorBlur: move the edge pixels of the Source like the others; fill
        # holes with the Source"), which fills the band that inward vectors
        # leave empty but draws a sharp line along the edges while the inside
        # blurs. The plug-in moves every pixel alike, and a pixel that receives
        # nothing keeps the Source. Its segments are also cut at the edges of
        # the format, not 1.5 pixels beyond (see the cut above). These cases
        # put vectors on or across the edges: 6.25, 3.23, 3.47, 0.444, 1.59,
        # 4.1, 2.03, 0.232 and 0.312 on vb_edges and the impulses; 2.51, 2.51,
        # 1.01, 3.17, 1.3, 4.33 and 3.68 on vb_rand with one vector (their
        # "inside" variants also compare the pixels away from the edge bands at
        # the strict tolerance; in "gaussian, scale 2, constant 12 6", all 200
        # pixels differ, by up to 1.3 on vectors of 12 and 6: no twin).
        ("VectorBlur2 uniform, vb_edges", twin(67, 6.3)),
        ("VectorBlur2 uniform, scale 2, vb_edges", twin(168, 3.3)),
        ("VectorBlur2 uniform, scale 1.3, vb_edges", twin(96, 3.5)),
        ("VectorBlur2 uniform, impulses at the edges", twin(17, 0.45)),
        ("VectorBlur2 vb_edges", dict(twin(55, 1.6), tolerance=0.001)),
        ("VectorBlur2 scale 2, vb_edges",
         dict(twin(110, 4.2), tolerance=0.001)),
        ("VectorBlur2 scale 1.3, vb_edges", twin(80, 2.1)),
        ("VectorBlur2 soft_lines, vb_edges",
         dict(twin(114, 0.24), tolerance=0.001)),
        ("VectorBlur2 soft_lines, scale 1.3, vb_edges",
         dict(twin(114, 0.32), tolerance=0.01)),
        ("VectorBlur2 uniform, offset 0, constant 5 3, vb_rand",
         dict(twin(59, 2.6), tolerance=1.02)),
        ("VectorBlur2 uniform, offset -1, constant -5 -3, vb_rand",
         dict(twin(59, 2.6), tolerance=1.02)),
        ("VectorBlur2 gaussian, constant 5 3, vb_rand",
         dict(twin(166, 1.1), tolerance=0.001)),
        ("VectorBlur2 uniform, offset 0, constant 12 6, vb_rand",
         dict(twin(46, 3.2), tolerance=1)),
        ("VectorBlur2 gaussian, scale 2, constant 12 6, vb_rand", None),
        ("VectorBlur2 gaussian, scale 2, offset 0, constant 0 3, vb_rand",
         dict(twin(308, 4.4), tolerance=0.001)),
        ("VectorBlur2 gaussian, scale 2, offset 0, before x = 29, constant 5 0, vb_rand",
         dict(twin(396, 3.7), tolerance=0.001)),
        # The alpha (uv alpha, #559): the docs describe it as the channel the
        # vectors are premultiplied by. The reference also weighs each pixel's
        # colour by it: each tap adds w * alpha * colour to the colour and w to
        # the normalize divisor, so the result is multiplied by the alpha even
        # at Motion Amount 0, a pixel of alpha 0 or below brings its weight but
        # no colour, and the constant 0 gives black (the plug-in's rule, from
        # "VectorBlur: Scatter uses the alpha as the reference's current node
        # does", with isIdentity's "dropsPixels" from "VectorBlur: Scatter with
        # an Alpha channel drops the pixels of alpha 0 at Scale 0 too": no
        # identity at Motion Amount 0 with an alpha other than the constant 1;
        # both removed in "VectorBlur: UV Alpha only unpremultiplies the
        # vectors"). The plug-in only divides the vectors by it: 2.25, 1.23, 2,
        # 1.85, 2, 1.67, 1.67 and 0.556 (in "soft_lines, uniform, alpha", all
        # 400 pixels differ: no twin).
        ("VectorBlur2 alpha, uvblock_premult",
         dict(twin(44, 2.3), tolerance=1)),
        ("VectorBlur2 alpha, uniform, vb_rand",
         dict(twin(4, 1.3), tolerance=1.01)),
        ("VectorBlur2 alpha, uv_offset 1 -0.5, vb_sparse",
         dict(twin(24, 2.1), tolerance=1.01)),
        ("VectorBlur2 alpha, not normalized, vb_sparse",
         dict(twin(24, 1.9), tolerance=1.01)),
        ("VectorBlur2 alpha, scale 0, vb_rand",
         dict(twin(14, 2.1), tolerance=1.01)),
        ("VectorBlur2 alpha, vb_rand_box", dict(twin(5, 1.7), tolerance=1.01)),
        ("VectorBlur2 alpha, vb_rand_box5",
         dict(twin(5, 1.7), tolerance=1.01)),
        ("VectorBlur2 soft_lines, uniform, alpha, vb_rand", None),
        # Blur UV at a Shutter Offset other than -0.5: the reference spreads
        # each vector (Uniform) over the shutter's part of it, v * [offset,
        # offset + 1], then blurs the colours along the opposite of the blurred
        # vectors, so the blur goes the other way (at -0.5 the segments are
        # centred and the direction does not show); with invert_uv, it blurs
        # along them. The plug-in always blurs along the blurred vectors, and
        # Invert UV only makes Blur UV spread each vector the other way, over
        # -v * [offset, offset + 1], the vector keeping its value. That reading
        # leaves the blur's direction the same whatever Blur UV is; inverting
        # the vectors themselves before Blur UV ("VectorBlur: implement Invert
        # UV and Blur Inside") differed more (7.38 and 6.92 for the two
        # invert_uv cases, against 5.93 and 5.42 now). Uniform: 6.82 without
        # invert_uv, 5.93 with both; the plug-in's Uniform result matches the
        # reference's invert_uv result within 0.0627, next to the right edge of
        # the compared region, and 9.1e-4 inside, not decoded (its twin allows
        # 6 pixels past 1e-3, up to 0.063). Linear spreads over the same part
        # of the vector as Uniform, with a weight falling from the pixel to the
        # far end; the reference's Linear at offset 0 was not decoded, and
        # differs more than its Uniform does: 6.04, 6.19 against invert_uv,
        # 5.42 with both (centred on the pixel, as at -0.5, before "VectorBlur:
        # Blur UV Linear follows Shutter Offset too": 5.65, 5.39 and 7.27).
        # Most pixels differ by more than 1 here, so the twins of the five
        # cases other than "blur_uv uniform, ..., against invert_uv" (tolerance
        # 1, 167 to 240 pixels past it, up to 5.5 to 6.9, on vectors within -4
        # to 4) catch only gross failures: a NaN, an infinite value or a
        # blow-up. The twin of "blur_uv uniform, ..., against invert_uv" is the
        # close one: Blur UV ignored there differs by 6.25. rendertest's
        # "Invert UV, Shutter Offset 0" row checks Invert UV with Uniform.
        ("VectorBlur2 blur_uv uniform, offset 0, vb_rand",
         dict(twin(190, 6.9), tolerance=1)),
        ("VectorBlur2 blur_uv linear, offset 0, vb_rand",
         dict(twin(240, 6.1), tolerance=1)),
        ("VectorBlur2 blur_uv uniform, offset 0, vb_rand, against invert_uv",
         dict(twin(6, 0.063), tolerance=0.001)),
        ("VectorBlur2 blur_uv linear, offset 0, vb_rand, against invert_uv",
         dict(twin(194, 6.2), tolerance=1)),
        ("VectorBlur2 invert_uv, blur_uv uniform, offset 0, vb_rand",
         dict(twin(167, 6), tolerance=1)),
        ("VectorBlur2 invert_uv, blur_uv linear, offset 0, vb_rand",
         dict(twin(224, 5.5), tolerance=1))],
}

# Parameter order (test_param_order.py).
    # VectorBlur2's knobs (the reference's menu node)
PARAM_NAMES = {
    "channelU": "uv", "channelV": "uv", "motionAmount": "scale",
    "shutterOffset": "offset"}
