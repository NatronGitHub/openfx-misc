"""The compatibility cases of STMap (net.sf.openfx.STMap)."""

from cases.common import (DOCUMENTED, HEIGHT, MASKED, WIDTH, case, ofx_id,
    twin)

CASES = []


def _stmap_inputs(source, uv, ofx_uv=None):
    """Returns the STMap inputs of a case, with RGBA compared.

    Args:
      source: the Source image, of both nodes.
      uv: the UV image of the reference node, and of ours unless ofx_uv.
      ofx_uv: another UV image for ours.

    Returns:
      The "nuke_inputs", "clips" and "channels" entries of the case.
    """
    return {"nuke_inputs": [source, uv],
            "clips": {"Source": source, "UV": ofx_uv or uv},
            "channels": "rgba"}


CASES += [
    case("STMap uv = rgb", ("STMap", {"uv": "rgb"}),
         (ofx_id("STMap"), {}),
         **_stmap_inputs("ramp", "stmap"), tolerance=2e-3),
    # Impulse takes the pixel that contains the position (plus a 1e-4 pixel
    # tie-break for float UV maps aimed at pixel edges, #467). x is 0.005
    # pixel before an edge, y 0.005 after one; then 0.0098 and 0.0102 pixel
    # before an edge. The reference takes the pixel at the position plus
    # 0.01 pixel (DOCUMENTED)
    case("STMap shift 0.495,0.505, impulse, checker",
         ("STMap", {"uv": "rgb", "filter": "impulse"}),
         (ofx_id("STMap"), {"filter": "Impulse"}),
         **_stmap_inputs("checker", "stmap_edge"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    case("STMap shift 0.4902,0.4898, impulse, checker",
         ("STMap", {"uv": "rgb", "filter": "impulse"}),
         (ofx_id("STMap"), {"filter": "Impulse"}),
         **_stmap_inputs("checker", "stmap_edge2"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    # Box where the map magnifies: the shift by 0.3,0.7 and the positions
    # near pixel edges above, on the checker (the reference renders Box as
    # Cubic there: DOCUMENTED)
    case("STMap shift 0.3,0.7, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap_subpixel"), region=(0, 0, 30, 30),
         tolerance=2e-3),
    case("STMap shift 0.4902,0.4898, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap_edge2"), region=(0, 0, 30, 30),
         tolerance=2e-3),
    # the zoom by 2 with a twist (magnifies); then IDistort's uvwarp with UV
    # Scale 2 (minifies), and its shear (a footprint of 1.0078 pixel, within
    # the 1 + 1/127 that counts as one pixel, so it magnifies). Box is the mean over the footprint (the
    # reference's Box is Cubic without a blur: DOCUMENTED)
    case("STMap uv = rgb, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap"), tolerance=2e-3),
    # where the map minifies (footprints of 1.5 and 3 pixels), the kernel
    # is stretched over the footprint (#302); the columns whose footprint
    # stays inside the image
    case("STMap minify 1.5, bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_minify15"), region=(7, 0, 25, 31),
         tolerance=2e-2),
    case("STMap minify 1.5, checker",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("checker", "stmap_minify15"), region=(7, 0, 25, 31),
         tolerance=2e-2),
    case("STMap minify 3, bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_minify3"), region=(12, 0, 21, 31),
         tolerance=2e-2),
    case("STMap minify 3, checker",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("checker", "stmap_minify3"), region=(12, 0, 21, 31),
         tolerance=2e-2),
    case("STMap uv = rgb, premultiplied, alpha 0.5",
         ("STMap", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("STMap"), {"unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap_a"), tolerance=2e-3),
    case("STMap uv = rgb, premultiplied, alpha 0 on the left",
         ("STMap", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("STMap"), {"unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap_a0"), tolerance=2e-3),
    # Outside the source, STMap 3 repeats the edge pixels (Black Outside is
    # off by default), as the reference renders do: positions up to 8 pixels
    # outside, and U = V = 0 (the corner of the source), where black outside
    # took a quarter of the corner pixel.
    case("STMap uv = rgb, outside the source",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("ramp", "stmap_wide"), tolerance=2e-3),
    # Not compared: the last alpha-0 column (x = 7), where U and V jump to
    # the next column's; the reference renders there are not blurred along x,
    # and ours is (over 8.6 pixels).
    case("STMap uv = rgb, alpha 0 on the left",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("ramp", "stmap_a0"), region=(0, 0, 7, HEIGHT),
         tolerance=2e-3),
    case("STMap uv = rgb, blur = blue, alpha ramp from 0",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue"}),
         (ofx_id("STMap"), {"channelBlur": 2}),
         **_stmap_inputs("ramp", "stmap_pa"), region=(8, 0, WIDTH, HEIGHT),
         tolerance=4e-3),
    case("STMap uv = rgb, blur = blue, premultiplied, alpha ramp from 0",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "premultiplied": True}),
         (ofx_id("STMap"), {"channelBlur": 2, "unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap_pa"), region=(8, 0, WIDTH, HEIGHT),
         tolerance=2e-3),
    case("STMap premultiplied, alpha 0 on the right and top",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {"unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap", ofx_uv="stmap_prt"),
         region=(0, 0, 24, 24), tolerance=2e-3),
    # V flipped, on the checker: dv/dY is negative (a flipped footprint), and
    # the kernel near the first UV row reads a source that is not linear
    # in y. The reference sets du/dY to 0 on that row, and its derivatives
    # are forward differences, 0 on the last row and column: DOCUMENTED
    # (the note is in cases/IDistort.py)
    case("STMap uv = rgb, V flipped, blur = blue (1), blur scale 3, checker",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 3}),
         (ofx_id("STMap"), {"channelBlur": 2, "blurScale": 3}),
         **_stmap_inputs("checker", "stmap_flip"), tolerance=2e-2),
    case("STMap uv = rgb, blur = blue (1), blur scale 3",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 3}),
         (ofx_id("STMap"), {"channelBlur": 2, "blurScale": 3}),
         **_stmap_inputs("ramp", "stmap"), tolerance=4e-3),
    # The same at the default Blur Scale (1), the probe case of Blur Scale
    # in test_param_ranges.py. The image's border pixels are left out: on
    # its last column and row, the reference's UV derivatives are forward
    # differences, 0 there (the V-flipped case's difference, above), which
    # shows at this smaller blur (57 pixels past the tolerance, up to 0.017).
    case("STMap uv = rgb, blur = blue (1), inside the border",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue"}),
         (ofx_id("STMap"), {"channelBlur": 2}),
         **_stmap_inputs("ramp", "stmap"), region=(1, 1, WIDTH - 1, HEIGHT - 1),
         tolerance=4e-3),
]

CASES += [
    # a mask outside [0, 1] (#557)
    case("STMap uv = rgb, mask -0.5 to 1.5",
         ("STMap", dict(MASKED, uv="rgb")),
         (ofx_id("STMap"), {}),
         nuke_inputs=["ramp", "stmap", "mask_beyond"],
         clips={"Source": "ramp", "UV": "stmap", "Mask": "mask_beyond"},
         channels="rgba", tolerance=2e-3),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Premultiplied: the reference's renders show no effect from its
        # knob, ours divides the UV by the UV alpha; the note, which also
        # says why the two cases with no twin have none (all their pixels
        # differ), is in cases/IDistort.py
        ("STMap uv = rgb, premultiplied, alpha 0.5", None),
        ("STMap uv = rgb, premultiplied, alpha 0 on the left",
         twin(259, 1.5)),
        ("STMap uv = rgb, blur = blue, premultiplied, alpha ramp from 0",
         None),
        # Without a Blur Channel, the reference's IDistort and STMap render
        # Filter = Box exactly as Cubic; with a Blur Channel, Box is the mean
        # over the footprint (#467, where IDistort and STMap 3 first copied
        # it). We render Box as the footprint mean in both cases, as
        # Transform's Box does. This is a defect of the reference: two menu
        # options give the same render, and Box means something else once a
        # blur is set. Measured, the largest difference (red): "STMap shift
        # 0.3,0.7, box, checker" 0.154 (x = 16, y = 11: the reference 1.129,
        # ours 0.975); "STMap shift 0.4902,0.4898, box, checker" 0.024 (3,
        # 9: 0.584, 0.608); "STMap uv = rgb, box, checker" 0.334 (5, 15:
        # 0.084, -0.25; 0.632 at the last column with forward differences);
        # "IDistort uv = rgb, uv scale 2, box (minifies)" 0.0155 (15, 3:
        # -1.630, -1.646); "IDistort uv = rgb, box" 0.0142 (19, 8:
        # -0.989, -0.974). Pixels beyond 2e-3: 371, 322, 360, 949 and 989
        # (of 900, 900, 1024, 1024 and 1024), which their twins allow.
        # Evidence: with the copy, these cases matched the
        # reference within 1e-4 (the two shifts) and 1e-3 (the others).
        ("STMap shift 0.3,0.7, box, checker", twin(375, 0.16)),
        ("STMap shift 0.4902,0.4898, box, checker", twin(326, 0.026)),
        ("STMap uv = rgb, box, checker", twin(364, 0.34)),
        # The reference's footprints match forward-difference UV
        # derivatives, 0 on the last column and row, with du/dY 0 on the
        # first row; ours are central differences: the note, with these two
        # cases' values, is in cases/IDistort.py
        ("STMap uv = rgb, blur = blue, alpha ramp from 0", twin(152, 0.022)),
        ("STMap uv = rgb, V flipped, blur = blue (1), blur scale 3, checker",
         twin(49, 0.16)),
        # With Filter = Impulse, the reference's IDistort and STMap take the
        # pixel that contains the sample position plus 0.01 pixel along x
        # and y (#467, where IDistort and STMap 3 first copied it): measured
        # on a checker, a sample 0.0098 pixel before a pixel edge takes the
        # next pixel and one 0.0102 pixel before takes the same pixel, so
        # the threshold is between 0.0098 and 0.0102. Version 3 takes the
        # pixel that contains the position, with a tie-break of 1e-4 pixel
        # for float UV maps aimed at pixel edges. This is a defect of the
        # reference: a constant offset that shifts the image by up to a
        # pixel near the pixel edges. Measured: the full contrast of the
        # checker, 1.75 (x = 3, y = 0, red: the reference 1.5, ours -0.25),
        # in both cases, on 210 of the 900 pixels (the columns x = 3, 7, ...
        # 27), which their twins allow. Evidence: these cases passed at
        # 1e-4 with the 0.01 offset.
        ("STMap shift 0.495,0.505, impulse, checker", twin(212, 1.8)),
        ("STMap shift 0.4902,0.4898, impulse, checker", twin(212, 1.8))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"channelU": "uv", "channelV": "uv",
                        "unpremultUV": "premultiplied"}
