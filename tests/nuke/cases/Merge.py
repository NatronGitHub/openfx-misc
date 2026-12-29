"""The compatibility cases of Merge (net.sf.openfx.MergePlugin)."""

from cases.common import (
    DOCUMENTED, HEIGHT, IMAGES, MASKED, WIDTH, case, ofx_id, table_expr, twin)

CASES = []

MERGE_OPERATORS = [
    "atop", "average", "color-burn", "color-dodge", "conjoint-over", "copy",
    "difference", "disjoint-over", "divide", "exclusion", "from",
    "geometric", "hard-light", "hypot", "in", "mask", "matte", "max", "min",
    "minus", "multiply", "out", "over", "overlay", "plus", "screen",
    "soft-light", "stencil", "under", "xor"]

# Operators that use alpha: compared with alpha outside [0, 1] too.
MERGE_ALPHA_OPERATORS = [
    "atop", "conjoint-over", "disjoint-over", "in", "mask", "matte", "out",
    "over", "stencil", "under", "xor"]

for _op in MERGE_OPERATORS:
    CASES.append(case(
        "Merge %s, opaque" % _op, ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["B", "A"], clips={"Source": "B", "A": "A"},
        channels="rgba", tolerance=1e-4))
    CASES.append(case(
        "Merge %s, alpha" % _op, ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["Ba01", "Aa01"], clips={"Source": "Ba01", "A": "Aa01"},
        channels="rgba", tolerance=1e-4))

for _op in MERGE_ALPHA_OPERATORS:
    CASES.append(case(
        "Merge %s, alpha outside [0, 1]" % _op,
        ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
        channels="rgba", tolerance=1e-4))

# Operators for which Alpha masking applies (MergeImages2D::isMaskable), and over (where it does not).
MERGE_MASKABLE_OPERATORS = [
    "average", "color-burn", "color-dodge", "difference", "divide",
    "exclusion", "from", "geometric", "hard-light", "hypot", "max", "min",
    "minus", "multiply", "overlay", "plus", "soft-light"]

# The other operators, with alpha outside [0, 1] (the alpha is processed as a color).
for _op in MERGE_OPERATORS:
    if _op in MERGE_ALPHA_OPERATORS:
        continue
    CASES.append(case(
        "Merge %s, alpha outside [0, 1]" % _op,
        ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
        channels="rgba", tolerance=1e-4))

for _op in MERGE_MASKABLE_OPERATORS:
    CASES.append(case(
        "Merge %s, alpha masking, alpha outside [0, 1]" % _op,
        ("Merge2", {"operation": _op, "screen_alpha": True}),
        (ofx_id("MergePlugin"), {"operation": _op, "screenAlpha": 1}),
        nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
        channels="rgba", tolerance=1e-4))

for _op in MERGE_MASKABLE_OPERATORS + ["over"]:
    CASES.append(case(
        "Merge %s, alpha masking" % _op,
        ("Merge2", {"operation": _op, "screen_alpha": True}),
        (ofx_id("MergePlugin"), {"operation": _op, "screenAlpha": 1}),
        nuke_inputs=["Ba01", "Aa01"], clips={"Source": "Ba01", "A": "Aa01"},
        channels="rgba", tolerance=1e-4))

# Operators on grids of exact values: A is values[x % 16], B values[y % 16]
# (in R, G and B), and each 16 x 16 quadrant of the image has another pair
# of alphas (GRID_ALPHAS); the "_v" images have alpha = values too, so that
# the operator runs on the alpha. They check the switches of the formulas
# (soft-light: A, B made positive, AB < 1; screen: A and B in [0, 1], else
# max(A, B); divide: A/B if B > 0, A otherwise, signed zeros, tiny values
# and overflows to +-inf) and the output alpha with and without Alpha
# masking.
_GRID = WIDTH // 2  # the grid's period and the quadrants' size
assert WIDTH == HEIGHT == 2 * _GRID
GRID_VALUES = {
    "grid": [-0.5, -0.1, 0., 0.25, 0.3, 0.49, 0.5, 0.7, 0.8, 0.999, 1.,
             1.001, 1.25, 1.5, 2., 3.],
    # the B values of the known difference of divide last (see KNOWN)
    "divgrid": [-3., -1e30, -1e-6, -0., 0., 1e-38, 1e-6, 0.5, 1., 3.,
                -1e-38, -0.5, 1e-45, 1e-40, 1e30, 3e38],
}
GRID_ALPHAS = [(1., 1.), (0.5, 0.5), (1., 0.), (0., 1.)]  # (A's, B's)
_GRID_QUADRANT = "((x < %d ? 0 : 1) + (y < %d ? 0 : 2))" % (_GRID, _GRID)


def _grid_pixel(side, values, alpha_is_value):
    def pixel(x, y):
        v = values[(x, y)[side] % _GRID]
        return (v, v, v, v if alpha_is_value
                else GRID_ALPHAS[(x >= _GRID) + 2 * (y >= _GRID)][side])
    return pixel


for _grid, _values in GRID_VALUES.items():
    assert len(_values) == _GRID
    for _side, _input in enumerate("AB"):
        _expr = table_expr("fmod(%s, %d)" % ("xy"[_side], _GRID), _values)
        IMAGES["%s_%s" % (_input, _grid)] = {
            "nuke": (_expr,) * 3 + (table_expr(
                _GRID_QUADRANT, [_a[_side] for _a in GRID_ALPHAS]),),
            "py": _grid_pixel(_side, _values, False)}
        IMAGES["%s_%s_v" % (_input, _grid)] = {
            "nuke": (_expr,) * 4,
            "py": _grid_pixel(_side, _values, True)}

for _op, _grid in (("soft-light", "grid"), ("screen", "grid"),
                   ("divide", "grid"), ("divide", "divgrid")):
    for _suffix, _masking in (("", False), ("_v", False), ("", True)):
        _knobs = {"operation": _op}
        _params = {"operation": _op}
        if _masking:
            _knobs["screen_alpha"] = True
            _params["screenAlpha"] = 1
        CASES.append(case(
            "Merge %s, exact values%s%s%s" % (
                _op, " with tiny and huge ones" if _grid == "divgrid" else "",
                ", alpha = values" if _suffix else "",
                ", alpha masking" if _masking else ""),
            ("Merge2", _knobs), (ofx_id("MergePlugin"), _params),
            nuke_inputs=["B_%s%s" % (_grid, _suffix),
                         "A_%s%s" % (_grid, _suffix)],
            clips={"Source": "B_%s%s" % (_grid, _suffix),
                   "A": "A_%s%s" % (_grid, _suffix)},
            channels="rgba", relative="rgba"))

# A disconnected (#328): the checked output channels are B's where B's
# checkbox is on, else 0; the unchecked output channels are B's; Mask and
# Mix apply.
_B_NONE = {"BChannelsR": 0, "BChannelsG": 0, "BChannelsB": 0, "BChannelsA": 0}

_OUT_ALPHA = {"OutputChannelsR": 0, "OutputChannelsG": 0, "OutputChannelsB": 0}

CASES += [
    case("Merge over, A disconnected, B channels none",
         ("Merge2", {"Bchannels": "none"}),
         (ofx_id("MergePlugin"), dict(_B_NONE)),
         nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
         channels="rgba"),
    case("Merge over, A disconnected, B channels rgb",
         ("Merge2", {"Bchannels": "rgb"}),
         (ofx_id("MergePlugin"), {"BChannelsA": 0}),
         nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
         channels="rgba"),
    case("Merge over, A disconnected, output alpha, B channels none",
         ("Merge2", {"Bchannels": "none", "output": "alpha"}),
         (ofx_id("MergePlugin"), dict(_B_NONE, **_OUT_ALPHA)),
         nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
         channels="rgba"),
    case("Merge over, A disconnected, B channels rgb, mask and mix 0.5",
         ("Merge2", dict(MASKED, Bchannels="rgb", mix=.5)),
         (ofx_id("MergePlugin"), {"BChannelsA": 0, "mix": .5}),
         nuke_inputs=["Ba01", None, "mask"],
         clips={"Source": "Ba01", "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Merge over, mask and mix 0.5",
         ("Merge2", dict(MASKED, mix=.5)), (ofx_id("MergePlugin"),
                                            {"mix": .5}),
         nuke_inputs=["Ba01", "Aa01", "mask"],
         clips={"Source": "Ba01", "A": "Aa01", "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    # the weight mask x Mix is clamped to [0, 1] (#557): no extrapolation
    # where the mask is outside [0, 1]
    case("Merge over, mask -0.5 to 1.5",
         ("Merge2", dict(MASKED)), (ofx_id("MergePlugin"), {}),
         nuke_inputs=["Ba01", "Aa01", "mask_beyond"],
         clips={"Source": "Ba01", "A": "Aa01", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-4),
    case("Merge plus, mask -1 to 3, mix 0.5",
         ("Merge2", dict(MASKED, operation="plus", mix=.5)),
         (ofx_id("MergePlugin"), {"operation": "plus", "mix": .5}),
         nuke_inputs=["Ba01", "Aa01", "mask_wide"],
         clips={"Source": "Ba01", "A": "Aa01", "Mask": "mask_wide"},
         channels="rgba", tolerance=1e-4),
    case("Merge plus, A channels rgb only (Achannels)",
         ("Merge2", {"operation": "plus", "Achannels": "rgb"}),
         (ofx_id("MergePlugin"), {"operation": "plus", "AChannelsA": 0}),
         nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
         channels="rgba", tolerance=1e-4),
]

# An Alpha A (#627): its colours are 0, whatever the host's conversion of
# Alpha to RGBA (hostDemo's copies the alpha into them).
CASES += [
    case("Merge %s, Alpha A" % _op, ("Merge2", {"operation": _op}),
         (ofx_id("MergePlugin"), {"operation": _op}),
         nuke_inputs=["Ba01", "Aa01_alpha"],
         clips={"Source": "Ba01", "A": "Aa01_alpha"},
         channels="rgba", tolerance=1e-4)
    for _op in ("over", "plus")]
# An Alpha B, in the general context (in the filter context, B is the
# Source, whose components the Output has).
CASES.append(case(
    "Merge over, Alpha B", ("Merge2", {"operation": "over"}),
    (ofx_id("MergePlugin"), {"operation": "over"}),
    nuke_inputs=["Ba01_alpha", "Aa01"],
    clips={"B": "Ba01_alpha", "A": "Aa01"}, context="general",
    channels="rgba", tolerance=1e-4))

# An RGB A or B (#745): its alpha is 1 here (an opaque image), 0 in the
# reference (DOCUMENTED, see KNOWN). The colours and the alpha are separate
# cases: plus, which doesn't use the alpha, gives the same colours.
for _op in ("over", "plus"):
    for _ctx, _bclip in (("filter", "Source"), ("general", "B")):
        for _side, _inputs in (("A", ["Ba01", "A_rgb"]),
                               ("B", ["B_rgb", "Aa01"])):
            for _suffix, _channels in (("", "rgb"), (", alpha", "a")):
                CASES.append(case(
                    "Merge %s, RGB %s, %s%s" % (_op, _side, _ctx, _suffix),
                    ("Merge2", {"operation": _op}),
                    (ofx_id("MergePlugin"), {"operation": _op}),
                    nuke_inputs=_inputs,
                    clips={_bclip: _inputs[0], "A": _inputs[1]},
                    context=_ctx, channels=_channels, tolerance=1e-4))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
# An RGB input has an alpha of 1 here, as an OFX host makes an RGB image
# opaque ("the alpha component in all pixels ... set to the white point",
# kOfxImageOpaque), where the reference gives it 0 (maintainer's decision,
# 2026-12-18, #745: an RGB input keeps alpha 1).
KNOWN = {DOCUMENTED: []}
for _ctx in ("filter", "general"):
    KNOWN[DOCUMENTED] += [
        # over an RGB A: here A covers B (A's colours, alpha 1), in the
        # reference A is added onto B (A + B, B's alpha): 1024 of 1024
        # pixels, by up to 2.94 (no twin: every pixel, no tight bound)
        ("Merge over, RGB A, %s" % _ctx, None),
        # its alpha: 1 here, a + b (1 - a) = b in the reference: 768 of 1024
        # pixels (where B's alpha is under 1), by up to 1
        ("Merge over, RGB A, %s, alpha" % _ctx, twin(776, 1.1)),
        # over an RGB B: the same colours; the alpha is a + 1 (1 - a) = 1 here,
        # A's alpha in the reference: 768 of 1024 pixels, by up to 1
        ("Merge over, RGB B, %s, alpha" % _ctx, twin(776, 1.1))]
    KNOWN[DOCUMENTED] += [
        # plus: the same colours; the alpha is the other one's plus 1 here,
        # plus 0 in the reference: 1024 of 1024 pixels, by 1 (no twin:
        # every pixel, no tight bound)
        ("Merge plus, RGB %s, %s, alpha" % (_side, _ctx), None)
        for _side in "AB"]
# divide with Alpha masking, where B is 1e-45 or 1e-40 (+-1e-38, also
# subnormal, divides as A/B) or huge (1e30, 3e38): the reference gives +-inf
# where A/B is finite (A = 1e-6, B = 1e-40: inf for 1e34; A = B = 1e-45: inf
# for 1), NaN where A is 0, and 0 against huge inputs (A = B = 1e30 with
# a = b = 1: 0 for 1; A = 3e38, B = 1e30: 0 for 3e8), where its divide
# without Alpha masking gives A/B: 61 of 1024 pixels, in the last four rows
# of each quadrant (those B values). No bound is possible for them (16 NaN
# in the reference, 40 +-inf where ours is finite, 5 finite ones off by up
# to 3e8), so the twins leave those rows out and compare the others.
KNOWN[DOCUMENTED].append(
    ("Merge divide, exact values with tiny and huge ones, alpha masking",
     [{"region": (0, 0, WIDTH, _GRID - 4)},
      {"region": (0, _GRID, WIDTH, 2 * _GRID - 4)}]))

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    _side + "Channels" + _c: _knob
    for _side, _knob in (("A", "Achannels"), ("B", "Bchannels"),
                         ("Output", "output"))
    for _c in ("", "R", "G", "B", "A")}
