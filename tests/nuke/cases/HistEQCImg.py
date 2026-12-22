"""The compatibility cases of HistEQCImg (net.sf.cimg.CImgHistEQ)."""

from cases.common import (DOCUMENTED, HEIGHT, IMAGES, WIDTH, case,
    channel_as_alpha, const, twin)

CASES = []

# HistEQCImg with Mode Fraction: the brightness max(R, G, B) becomes the
# fraction of the counted pixels at or below its level, the levels covering
# the brightness range of the counted pixels extended to 0; the counted
# pixels are those where the mask is above 0. The reference reads its mask
# from a channel of its input (knob mask), ours from the alpha of the Mask
# input: the same image is given to both. Inputs whose brightness is away
# from the level edges (a nearest-level rounding there would move a few
# pixels by one level). The reference counts the pixels where the mask is
# not 0, negative and NaN values included; ours, where it is above 0.
# Not cases: the reference's own defects, which ours does not copy (a NaN
# or infinite R, G or B makes the whole node fail, where ours leaves those
# pixels out and unchanged; invert_mask has no effect, where our Invert
# inverts the mask; a negative histeqbins hangs, where our NbLevels is at
# least 1).
HISTEQ = "net.sf.cimg.CImgHistEQ"

HISTEQ_FRACTION = {"mode": 1}

HISTEQ_TOLERANCE = 1e-4


def _histeq_halves(alpha_left, alpha_right):
    """An image whose two halves differ, with an alpha for each half."""
    def pixel(x, y):
        del y  # along x
        if x < WIDTH // 2:
            t = (x + .5) / (WIDTH // 2)
            return t * t, t, 0., alpha_left
        return .5 + .5 * (x - WIDTH // 2 + .5) / (WIDTH // 2), .9, 0., \
            alpha_right
    half = WIDTH // 2
    tl = "((x + 0.5) / %d)" % half
    tr = "((x - %d + 0.5) / %d)" % (half, half)
    left = "x < %d ? " % half
    return {"nuke": (left + tl + " * " + tl + " : 0.5 + 0.5 * " + tr,
                     left + tl + " : 0.9", "0",
                     left + repr(float(alpha_left)) + " : "
                     + repr(float(alpha_right))),
            "py": pixel}


for _left, _right in ((1, 0), (0, 1), (.5, 0), (.25, 1), (0, 0)):
    IMAGES["histeq_halves_%g_%g" % (_left, _right)] = _histeq_halves(
        _left, _right)


def _histeq_red(x, y):
    del y  # along x
    t = (x + .5) / WIDTH
    if x < WIDTH // 2:
        return 1., 1. + (x + .5) / (WIDTH // 2), .5 * t, 1.
    return 0., t * t, .5 * t, 1.


_T = "((x + 0.5) / %d)" % WIDTH

# a red that is 1 on the left half and 0 on the right (a binary mask), a
# green that is the brightness (from 1 to 2 on the left, t^2 on the right)
IMAGES["histeq_red"] = {
    "nuke": ("x < %d ? 1 : 0" % (WIDTH // 2),
             "x < %d ? 1 + (x + 0.5) / %d : %s * %s" % (WIDTH // 2,
                                                       WIDTH // 2, _T, _T),
             "0.5 * " + _T, "1"),
    "py": _histeq_red}

# a uniform colour whose brightness is 1.5 (it becomes 1)
IMAGES["histeq_uniform"] = const(.3, .7, 1.5, 1.)


def _histeq_case(name, input_name, knobs=None, params=None, **kwargs):
    """A HistEQ case with Mode Fraction (knobs: the reference's)."""
    return case("HistEQ " + name, ("HistEQ", dict(knobs or {})),
                (HISTEQ, dict(HISTEQ_FRACTION, **(params or {}))),
                input=input_name, tolerance=HISTEQ_TOLERANCE, **kwargs)


def _histeq_masked(name, image, region=None, mask="rgba.alpha", clip=None):
    """A HistEQ case masked by a channel of the image (ours: Mask alpha)."""
    kwargs = {"region": region} if region else {}
    return case("HistEQ " + name, ("HistEQ", {"mask": mask}),
                (HISTEQ, dict(HISTEQ_FRACTION)), nuke_inputs=[image],
                clips={"Source": image, "Mask": clip or image},
                tolerance=HISTEQ_TOLERANCE, **kwargs)


CASES += [
    # Mode Fraction is the default; Mode Input Range has no counterpart in
    # the reference, and rendertest covers it
    case("HistEQ defaults", ("HistEQ", {}), (HISTEQ, {}),
         input="ramp", tolerance=HISTEQ_TOLERANCE),
    _histeq_case("Fraction", "ramp"),
    _histeq_case("Fraction, greys from -0.5 to 1.5", "grey_ramp"),
    _histeq_case("Fraction, hues", "hues"),
    _histeq_case("Fraction, uniform", "histeq_uniform"),
    _histeq_case("Fraction, histeqbins 4", "ramp", {"histeqbins": 4},
                 {"nb_levels": 4}),
    _histeq_case("Fraction, histeqbins 8", "hues", {"histeqbins": 8},
                 {"nb_levels": 8}),
    _histeq_case("Fraction, histeqbins 1", "ramp", {"histeqbins": 1},
                 {"nb_levels": 1}),
    # the range is that of the input's bounding box
    _histeq_case("Fraction, element", "element", region=(2, 4, 12, 20)),
    _histeq_case("Fraction, beyond the format", "rect_beyond"),
    # a brightness of 0 or less: the reference outputs a grey there, ours
    # adds the same amount to R, G and B (DOCUMENTED)
    _histeq_case("Fraction, negative", "negative"),
    # the mask selects the pixels that are equalized and counted
    _histeq_masked("Fraction, mask 1 left, 0 right", "histeq_halves_1_0"),
    _histeq_masked("Fraction, mask 0 left, 1 right", "histeq_halves_0_1"),
    _histeq_masked("Fraction, mask 0", "histeq_halves_0_0"),
    # a mask between 0 and 1 counts the pixel; there, the reference outputs
    # the equalized pixel and ours blends it with the input by the mask
    # (DOCUMENTED); where the mask is 1, the two match
    _histeq_masked("Fraction, mask 0.5 left, 0 right", "histeq_halves_0.5_0"),
    _histeq_masked("Fraction, mask 0.25 left, 1 right, where it is 1",
                   "histeq_halves_0.25_1",
                   region=(WIDTH // 2, 0, WIDTH, HEIGHT)),
    _histeq_masked("Fraction, mask from red", "histeq_red", mask="rgba.red",
                   clip=channel_as_alpha("histeq_red", "red")),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # HistEQCImg, Mode Fraction: a brightness of 0 or less is shifted (the
        # same amount added to R, G and B, as our hint says), where the
        # reference outputs a grey that loses the colour; and a mask between
        # 0 and 1 blends the result with the input by the mask (and Mix),
        # where the reference outputs the equalized pixel wherever the mask
        # is not 0 (the counted pixels are the same). Both are defects of
        # the reference: a grey output throws away the colour that Fraction
        # is meant to keep, and a mask that is not used as a blend weight
        # makes its soft edges hard. Negative: all 1024
        # compared pixels differ, by 0.2 on outputs in (0, 1], so no twin;
        # the mask: 512 of them.
        ("HistEQ Fraction, negative", None),
        ("HistEQ Fraction, mask 0.5 left, 0 right", twin(518, 0.016))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"nb_levels": "histeqbins"}
