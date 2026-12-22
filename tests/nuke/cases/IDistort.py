"""The compatibility cases of IDistort (net.sf.openfx.IDistort)."""

from cases.common import DOCUMENTED, IMAGES, MASKED, case, ofx_id, twin

CASES = []


def _uvwarp_b1(x, y):
    return (y - 16.) / 8., (x - 16.) / 16., 1., 1.


# uvwarp with a Blur Channel (B) of 1 everywhere
IMAGES["uvwarp_b1"] = {
    "nuke": ("(y - 16) / 8", "(x - 16) / 16", "1", "1"),
    "py": _uvwarp_b1,
}


def _idistort_inputs(uv, ofx_uv=None):
    """Returns the IDistort inputs of a case, with RGBA compared.

    The reference node reads UV from its only image input (its second input
    is the mask), so the UV image is our Source too.

    Args:
      uv: the image input of the reference node, and our Source and UV
        (unless ofx_uv).
      ofx_uv: another UV image for ours.

    Returns:
      The "nuke_inputs", "clips" and "channels" entries of the case.
    """
    return {"nuke_inputs": [uv],
            "clips": {"Source": uv, "UV": ofx_uv or uv},
            "channels": "rgba"}


CASES += [
    # IDistort and STMap: 2e-3, as the reference rounds the sample positions and the kernel arguments to
    # 1/64 steps, which ours keep exact; one 1/64 step where the Cubic filter is steepest (midway between two
    # pixels: 1.5 times the ramp's 1/16 per pixel) is 3/2048 = 1.46e-3 (no bit-exact parity: maintainer, 2026-12-10).
    # Where a blur or a minification stretches the kernel, the rounding of each tap's argument adds up, and the
    # reference's renders also match kernels 64/m pixels wide for a whole m (a relative width error of up to
    # w/128 for widths up to 64/3, more beyond, with none between 32 and 64; ours keeps the width exact): 3e-3
    # to 8e-3 on the UV ramp (measured: 2.15e-3 to 7.1e-3), and 2e-2 on a checker (measured: 1.81e-2, about
    # 1.5% of its contrast)
    case("IDistort uv = rgb",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv = rgb, uv scale 2, impulse",
         ("IDistort", {"uv": "rgb", "uv_scale": 2, "filter": "impulse"}),
         (ofx_id("IDistort"), {"uvScale": [2, 2], "filter": "Impulse"}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    # values outside the sliders: a large UV offset (most samples far outside the source)
    case("IDistort uv offset -10",
         ("IDistort", {"uv": "rgb", "uv_offset": -10}),
         (ofx_id("IDistort"), {"uvOffset": [-10, -10]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv offset 11",
         ("IDistort", {"uv": "rgb", "uv_offset": 11}),
         (ofx_id("IDistort"), {"uvOffset": [11, 11]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    # extreme minification (a footprint of 62.5 to 137.5 pixels, wider than the source): on column x = 16 and
    # row y = 16, the reference's renders match a kernel 64 pixels wide at both scales, with every second row and
    # column repeated; ours is smooth (documented, below)
    case("IDistort uv scale -1000",
         ("IDistort", {"uv": "rgb", "uv_scale": -1000}),
         (ofx_id("IDistort"), {"uvScale": [-1000, -1000]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv scale 1100",
         ("IDistort", {"uv": "rgb", "uv_scale": 1100}),
         (ofx_id("IDistort"), {"uvScale": [1100, 1100]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort, alpha 0.5",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp_a"), tolerance=2e-3),
    case("IDistort uv = rgb, uv scale 2, box (minifies)",
         ("IDistort", {"uv": "rgb", "uv_scale": 2, "filter": "box"}),
         (ofx_id("IDistort"), {"uvScale": [2, 2], "filter": "Box"}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv = rgb, box",
         ("IDistort", {"uv": "rgb", "filter": "box"}),
         (ofx_id("IDistort"), {"filter": "Box"}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    # UV premultiplied by alpha 0.5 (Premultiplied): the offsets are doubled
    case("IDistort, alpha 0.5, premultiplied",
         ("IDistort", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("IDistort"), {"unpremultUV": 1}),
         **_idistort_inputs("uvwarp_a"), tolerance=2e-3),
    # UV (and, for STMap, a blur) premultiplied by an alpha that is 0 on the
    # 8 left columns, then fractional, with Premultiplied off and on (on: a
    # documented difference, the tests/nuke reference renders show no effect
    # from its premultiplied knob, #470). STMap: the columns where alpha is
    # not 0 (the alpha-0 case above has the others). IDistort, with the
    # checkbox off: a documented difference too (the reference's forward
    # differences, KNOWN below).
    case("IDistort uv = rgb, alpha ramp from 0",
         ("IDistort", {"uv": "rgb"}), (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp_pa"), tolerance=2e-3),
    case("IDistort uv = rgb, premultiplied, alpha ramp from 0",
         ("IDistort", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("IDistort"), {"unpremultUV": 1}),
         **_idistort_inputs("uvwarp_pa"), tolerance=2e-3),
    # Premultiplied on a UV pass whose alpha is 0 on the right and top (an
    # object over a transparent background), against the reference with the
    # same UV map not premultiplied: where alpha is not 0 they match. On the
    # last column and row before alpha 0, a neighbour with a zero alpha has no
    # UV (version 3); taking its UV of 0 gave a footprint as wide as the UV
    # value (a blurred edge).
    case("IDistort premultiplied, alpha 0 on the right and top",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {"unpremultUV": 1}),
         **_idistort_inputs("uvwarp", ofx_uv="uvwarp_prt"),
         region=(0, 0, 24, 24), tolerance=2e-3),
    # Blur channel: B of uvwarp goes from 1.47 (left) to -0.47 (right)
    case("IDistort uv = rgb, blur = blue",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue"}),
         (ofx_id("IDistort"), {"channelBlur": 2}),
         **_idistort_inputs("uvwarp"), tolerance=3e-3),
    case("IDistort uv = rgb, blur = blue, blur scale 4",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4}),
         **_idistort_inputs("uvwarp"), tolerance=8e-3),
    # the whole frame: the blurred rows (B > 0 below y = 24) and the
    # unblurred rows above (the ordinary filter at the exact position)
    case("IDistort uv = rgb, blur = blue, blur scale 4, transposed, full frame",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4}),
         **_idistort_inputs("uvwarp_t"), tolerance=8e-3),
    # a radius-2 filter (Keys), whose kernels are wider: the whole frame,
    # with the blurred columns (x < 24) (#467)
    case("IDistort uv = rgb, blur = blue, blur scale 4, keys, full frame",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4,
                       "filter": "Keys"}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4,
                               "filter": "Keys"}),
         **_idistort_inputs("uvwarp"), tolerance=8e-3),
    # A negative Blur Scale on a Blur Channel of 1: the blur is the product
    # where it is positive, so a negative product does not blur. The
    # reference does not blur from -2 to 0 either, but below -2 it renders
    # as a blur of -2 minus the product (DOCUMENTED, below)
    case("IDistort uv = rgb, blur 1, blur scale -2",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": -2}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": -2}),
         **_idistort_inputs("uvwarp_b1"), tolerance=3e-3),
    # A blur wider than the 32-pixel image, inside the Blur Scale slider: 40 square pixels (37.5 along x), past
    # the source's size, which was the largest blur (a larger Blur Scale rendered the same); documented, below
    case("IDistort uv = rgb, blur 1, blur scale 40",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 40}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 40}),
         **_idistort_inputs("uvwarp_b1"), tolerance=3e-3),
    case("IDistort uv = rgb, blur 1, blur scale -3",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": -3}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": -3}),
         **_idistort_inputs("uvwarp_b1"), tolerance=3e-3),
]

CASES += [
    # a mask outside [0, 1] (#557)
    case("IDistort uv = rgb, mask -0.5 to 1.5",
         ("IDistort", dict(MASKED, uv="rgb")),
         (ofx_id("IDistort"), {}),
         nuke_inputs=["uvwarp", "mask_beyond"],
         clips={"Source": "uvwarp", "UV": "uvwarp", "Mask": "mask_beyond"},
         channels="rgba", tolerance=2e-3),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # IDistort with a UV Scale of -1000 or 1100 (a footprint of 62.5 to
        # 137.5 pixels on the 32-pixel uvwarp): on the column x = 16 (red,
        # which varies along y) and the row y = 16 (green, along x), whose
        # samples stay inside the image, the reference renders the same
        # values at both scales. Its renders there match, on the odd rows
        # and columns, the Cubic kernel 64 pixels wide along both axes at
        # the exact position (with the source's edge repeated), and each
        # even row (column) 2k repeats row (column) 2k - 1, as if its sample
        # position stepped by two pixels: a smooth ramp gets stairs of up to
        # 0.06 (red: rows 1 and 2 are both -0.8620, rows 3 and 4 both
        # -0.7590). At UV Scale -150 and -300, its renders match kernels 16
        # and 32 pixels wide along x, 8 and 16 along y, and repeat nothing.
        # Ours stretches the kernel over the footprint (at most twice the
        # source's size plus one pixel, 65 here) at the exact sample
        # position, so the ramp stays smooth: the stairs are a position error
        # of up to one pixel, a defect of the reference, not copied. Here, 87
        # (-1000) and 67 (1100) of the 1024 pixels differ: column 16 and row
        # 16 by up to 0.067 and 0.062 (the stairs), and, in the kernel's
        # tail, where the widths differ (ours 62.5 or 65, the reference's
        # 64), columns 15 and 17 by up to 0.017 and 0.005 and the rest of
        # row 16 by up to 0.031.
        ("IDistort uv scale -1000", twin(89, 0.069)),
        ("IDistort uv scale 1100", twin(69, 0.064)),
        # A blur of 40 square pixels (37.5 pixels along x) on the 32-pixel
        # uvwarp, inside the Blur Scale slider: the reference's renders match
        # the Cubic kernel 32 pixels wide along both axes (exactly on the
        # column x = 16 and the row y = 16), where ours is the blur plus one
        # pixel, 41 along y and 38.5 along x. All the widths that the
        # reference's renders match here and in the UV Scale cases above (8,
        # 16, 32 and 64 pixels) are 64/m for a whole m, as if the scale of a
        # stretched kernel were a multiple of 1/64 (the documented "Filter
        # precision" difference of Distortion.md): between 32 and 64 pixels,
        # no other width shows. Ours evaluates the kernel
        # at the width that the blur asks for, so that a larger Blur Scale
        # blurs more. Here, 1023 of the 1024 pixels differ, by up to 0.181.
        # (Before the blur could reach twice the source's size, ours was 33
        # pixels wide, the source's size plus one, and differed by up to
        # 0.037.)
        ("IDistort uv = rgb, blur 1, blur scale 40", twin(1023, 0.19)),
        # A Blur Channel times Blur Scale below -2: the reference renders as
        # a blur of -2 minus that product (on a Blur Channel of 1, its Blur
        # Scale -5 renders exactly as 3, and -4, -3 and -2.5 as 2, 1 and 0.5
        # within 0.0032; from -2 to 0, it renders unblurred). A negative
        # blur that grows with its magnitude is a defect of the reference,
        # not copied: ours does not blur a negative product. Here, 885 of
        # 1024 pixels differ, by up to 0.034.
        ("IDistort uv = rgb, blur 1, blur scale -3", twin(894, 0.037)),
        # The reference documents its premultiplied knob, for IDistort and
        # STMap, as "Check this if the UV and blur channels have been
        # premultiplied by the alpha channel, such as when output by a
        # renderer.":
        # https://learn.foundry.com/nuke/content/reference_guide/transform_nodes/idistort.html
        # https://learn.foundry.com/nuke/content/reference_guide/transform_nodes/stmap.html
        # That sentence describes the input. Our Premultiplied divides the UV
        # and blur values by the UV alpha, while the tests/nuke reference
        # renders show no effect from its knob (#352, #470). The reference does
        # not follow its documentation (a reference defect). All 1024 and all
        # 768 compared pixels differ in the two STMap cases with no twin, by
        # 1.67 and 1.71 (more than half the range of the values); in the
        # others, 1018, 256 and 743 of the 1024 do (IDistort, alpha 0.5:
        # its twin allows 1023, every pixel but one, up to 0.13).
        ("IDistort, alpha 0.5, premultiplied", twin(1023, 0.13)),
        ("IDistort uv = rgb, premultiplied, alpha ramp from 0",
         twin(751, 0.33)),
        # Filter = Box without a Blur Channel: the reference renders it as
        # Cubic, ours as the footprint mean; the note is in cases/STMap.py
        ("IDistort uv = rgb, uv scale 2, box (minifies)", twin(959, 0.018)),
        ("IDistort uv = rgb, box", twin(999, 0.017)),
        # The reference's UV derivatives (the footprint of IDistort and
        # STMap) are forward differences, u(x + 1) - u(x), on every pixel,
        # so its footprint is half a pixel off; on the last column (row)
        # the derivative along x (y) is 0, so the footprint there is one
        # pixel even where the map minifies (#352, where IDistort and STMap
        # 3 first copied it); on the first row, du/dY is 0 too (dV/dY, dU/dX
        # and dV/dX keep their values there). Version 3 uses central
        # differences, one-sided on the first and last columns and rows. This
        # is a defect of the reference: the footprint is shifted, and the
        # last column and row alias. Measured, the largest difference:
        # "IDistort uv = rgb, alpha ramp from 0" 0.015 (x = 7, y = 31, the last row, red: the
        # reference 0.0236, ours 0.0087); "STMap uv = rgb, blur = blue,
        # alpha ramp from 0" 0.0175 (8, 0: -0.793, -0.775); "STMap uv =
        # rgb, V flipped, blur = blue (1), blur scale 3, checker" 0.131
        # (31, 31, the last column and row: 1.095, 0.964). Pixels beyond the
        # tolerance: 15 of 1024 (x = 7 and 8, y >= 22), 150 of 768 and 47
        # of 1024 (all on the last column and row), which their twins allow.
        # Evidence: these cases passed (at 2e-3, 4e-3 and 2e-2) with forward differences.
        ("IDistort uv = rgb, alpha ramp from 0", twin(17, 0.017))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"channelU": "uv", "channelV": "uv",
                           "unpremultUV": "premultiplied"}
