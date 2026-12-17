"""The compatibility cases of Merge (net.sf.openfx.MergePlugin)."""

from cases.common import MASKED, case, ofx_id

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

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    _side + "Channels" + _c: _knob
    for _side, _knob in (("A", "Achannels"), ("B", "Bchannels"),
                         ("Output", "output"))
    for _c in ("", "R", "G", "B", "A")}
