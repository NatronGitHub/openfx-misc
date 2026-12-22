"""The compatibility cases of MatchGrade (net.sf.openfx.MatchGrade).

The reference is the reference host's MatchGrade node (NukeX: harness.nuke_command runs it with
--nukex), whose inputs are Source (0) and Target (1), as MatchGrade's clips. Both sides analyse at
frame 0: the reference presses its buttons from Python (nuke_post), hostDemo with -s (a param of
value None), in the same order, after the same knob values. The renders are then compared on the
Source's pixels, one render thread on the reference side (with several, its node weights vary from
run to run, MatchGrade.md section 13, "The accumulation").

The images are pseudo-random colours of 23 to 31 levels per channel (common._HASH), the size of
the project (720x576), so that the table's nodes hold enough samples for the trust threshold
(MatchGrade.md section 5.4) at the resolutions of the cases; one pixel in 8x8 is compared. A Source with
"probe" in its name also holds colours that the analysis does not see (its alpha is 0 there, and
the cases analyse through the Alpha mask but grade every pixel), so that the table's fill and
extension are compared too.

The compatibility mode, for a MatchGrade built with -DMATCHGRADE_NX_COMPAT (MatchGrade-compat.md):
run the suite with MATCHGRADE_NX_COMPAT=1 in the environment. The fixed reference glitches that
this build reproduces are then expected to pass (_COMPAT_FIXED), and the cases that only it fails
are listed in _COMPAT_KNOWN.
"""

import os
import typing

from cases.common import DOCUMENTED, IMAGES, PROJECT, _HASH, case, twin, value_twin

CASES = []

NODE = "MatchGrade"
PLUGIN = "net.sf.openfx.MatchGrade"
COMPAT = os.environ.get("MATCHGRADE_NX_COMPAT") == "1"

# MatchGrade's tracking issue, for the differences that come from a rule of the plug-in's own
# (MatchGrade.md section 13, the NOT-REFERENCE-MATCH markers)
ISSUE_MATCHGRADE = 758
ISSUES = {ISSUE_MATCHGRADE: "MatchGrade: known differences from the reference host"}

# The reference's knobs that MatchGrade names otherwise, or doesn't have (None).
PARAM_NAMES = {}
# The options of the choice knobs, in the order of both sides.
_OPTIONS = {
    "matchGradeTask": ["Match Graded Source", "Match Different Clip"],
    "analysisType": ["Analyze Reference Frames", "Auto-analyze Per Frame"],
    "mask": ["None", "Alpha", "Inverted Alpha"],
    "output": ["Matched", "Source", "Target"],
    "transform": ["3D LUT", "CDL"],
    "prelut": ["Auto Detect", "Linear", "Logarithmic"],
    "colorspace": ["RGB", "YUV", "LAB"],
}
_BUTTONS = {"addSourceRefFrame", "addTargetRefFrame", "analyzeRefFrames", "calculateCDL"}


Value = typing.Any  # a knob's value: a number, a bool, a choice's label, a tuple, or None for a button
Pixel = typing.Callable[[int, int, int], float]  # (x, y, channel) -> value


def _ofx_value(knob: str, value: Value) -> Value:
    """The OFX parameter value of a knob's value: a choice's index, an int for a bool."""
    if knob in _OPTIONS:
        return _OPTIONS[knob].index(value)
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, (tuple, list)):
        return list(value)
    return value


def _nuke_step(knob: str, value: Value) -> str:
    """The reference's Python line that sets the knob or presses the button."""
    if knob in _BUTTONS:
        return "nuke.frame(0)\nn[%r].execute()" % knob
    if isinstance(value, (tuple, list)):
        value = list(value)
    return "n[%r].setValue(%r)" % (knob, value)


ANALYZE_GRADED = [("addSourceRefFrame", None), ("analyzeRefFrames", None)]
ANALYZE_DIFFERENT = [("addSourceRefFrame", None), ("addTargetRefFrame", None), ("analyzeRefFrames", None)]


def mg(name: str, source: str, target: str, steps: list[tuple[str, Value]],
       knobs: typing.Optional[dict[str, Value]] = None, **kwargs: typing.Any) -> dict[str, typing.Any]:
    """A case: the same knob settings and button presses, in order, on both sides.

    steps: (knob, value) pairs, a value of None pressing the button knob; knobs: a dict of the
    values set first (the reference node's knobs, which test_param_ranges.py's probes change).
    """
    knobs = dict(knobs or {})
    params = {k: _ofx_value(k, v) for k, v in knobs.items()}
    for knob, value in steps:
        if knob in params:
            raise ValueError("%s: %s set twice" % (name, knob))
        params[knob] = None if knob in _BUTTONS else _ofx_value(knob, value)
    post = "\n".join(_nuke_step(k, v) for k, v in steps)
    args = dict(nuke_inputs=[source, target], clips={"Source": source, "Target": target},
                channels="rgb", tolerance=1e-4, context="general", nuke_par=1., nuke_threads=1,
                project_format=True, region="project", nuke_post=post)
    args.update(kwargs)
    nuke_knobs = {k: (list(v) if isinstance(v, tuple) else v) for k, v in knobs.items()}
    return case(name, (NODE, nuke_knobs), (PLUGIN, params), **args)


# Images
_HASHX = ["(fmod(%d * x * x + %d * y + %d * x * y, %d) / %d)" % (a, b, c, m, m) for a, b, c, m in _HASH]


def _h(x: int, y: int, c: int) -> float:
    """The hash of common.py's _HASH at (x, y) in channel c, in [0, 1)."""
    a, b, k, m = _HASH[c]
    return ((a * x * x + b * y + k * x * y) % m) / float(m)


def _image(nuke_rgb: list[str], py_rgb: Pixel, nuke_alpha: str = "1",
           py_alpha: typing.Callable[[int, int], float] = lambda x, y: 1.) -> dict[str, typing.Any]:
    """An image the size of the project: enough samples for the trust threshold of section 5.4."""
    return {"nuke": tuple(nuke_rgb) + (nuke_alpha,),
            "py": lambda x, y: tuple(py_rgb(x, y, c) for c in range(3)) + (py_alpha(x, y),),
            "box": (0, 0) + PROJECT}


_GAIN = (1.5, 1., .7)
IMAGES["mg_src"] = _image(["(0.05 + 0.9 * %s)" % h for h in _HASHX],
                          lambda x, y, c: 0.05 + 0.9 * _h(x, y, c))
IMAGES["mg_gain"] = _image(["(%r * (0.05 + 0.9 * %s))" % (g, h) for g, h in zip(_GAIN, _HASHX)],
                           lambda x, y, c: _GAIN[c] * (0.05 + 0.9 * _h(x, y, c)))
IMAGES["mg_pow"] = _image(["(1.1 * pow(0.05 + 0.9 * %s, 1.2))" % h for h in _HASHX],
                          lambda x, y, c: 1.1 * (0.05 + 0.9 * _h(x, y, c)) ** 1.2)
# another clip: the hash at other coordinates, squared
IMAGES["mg_other"] = _image(["(0.02 + 0.9 * pow(%s, 2))" % h.replace("x", "(x + 7)").replace("y", "(y + 3)")
                             for h in _HASHX],
                            lambda x, y, c: 0.02 + 0.9 * _h(x + 7, y + 3, c) ** 2)

# The probe Source: on the pixels where x + y is even, mg_src's colours (alpha 1, analysed through
# the Alpha mask); on the others, colours over [-0.2, 1.4] (alpha 0), which only the render sees.
_EVEN = "(fmod(x + y, 2) < 1)"
_PROBEX = ["(-0.2 + 1.6 * %s)" % h.replace("x", "(x + 11)").replace("y", "(y + 5)") for h in _HASHX]


def _probe(x: int, y: int, c: int) -> float:
    """The probe Source's value (see IMAGES["mg_probe"])."""
    return 0.05 + 0.9 * _h(x, y, c) if (x + y) % 2 == 0 else -0.2 + 1.6 * _h(x + 11, y + 5, c)


IMAGES["mg_probe"] = _image(["(%s ? (0.05 + 0.9 * %s) : %s)" % (_EVEN, h, p) for h, p in zip(_HASHX, _PROBEX)],
                            _probe, "(%s ? 1 : 0)" % _EVEN, lambda x, y: 1. if (x + y) % 2 == 0 else 0.)
IMAGES["mg_probe_gain"] = _image(["(%r * (%s ? (0.05 + 0.9 * %s) : %s))" % (g, _EVEN, h, p)
                                  for g, h, p in zip(_GAIN, _HASHX, _PROBEX)],
                                 lambda x, y, c: _GAIN[c] * _probe(x, y, c))
# a Source whose alpha selects one pixel in four (x even and y even): the Alpha and Inverted Alpha
# masks, with and without Apply Grade to Masked Region
_QUARTER = "(fmod(x, 2) < 1 && fmod(y, 2) < 1)"
IMAGES["mg_quarter"] = _image(["(0.05 + 0.9 * %s)" % h for h in _HASHX],
                              lambda x, y, c: 0.05 + 0.9 * _h(x, y, c), "(%s ? 1 : 0)" % _QUARTER,
                              lambda x, y: 1. if x % 2 == 0 and y % 2 == 0 else 0.)

# a soft matte: alpha 0, 0.5 and 1 (x + y modulo 3): Inverted Alpha selects alpha 0 only (MatchGrade.md 4.3)
IMAGES["mg_soft"] = _image(["(0.05 + 0.9 * %s)" % h for h in _HASHX],
                           lambda x, y, c: 0.05 + 0.9 * _h(x, y, c), "(fmod(x + y, 3) / 2)",
                           lambda x, y: ((x + y) % 3) / 2.)
IMAGES["mg_gamma"] = _image(["pow(0.05 + 0.9 * %s, 2.2)" % h for h in _HASHX],
                            lambda x, y, c: (0.05 + 0.9 * _h(x, y, c)) ** 2.2)

LINEAR = [("lutres", 9), ("prelut", "Linear")]
LOG = [("lutres", 9), ("prelut", "Logarithmic")]
DIFFERENT = [("matchGradeTask", "Match Different Clip")]
CDL = [("transform", "CDL")]


def _locked_cdl(slope: list[float], offset: list[float],
                power: list[float]) -> list[tuple[str, Value]]:
    """Locks a CDL and recalculates: the render of that CDL, after an analysis."""
    return [("lockSlope", True), ("lockOffset", True), ("lockPower", True), ("lockSaturation", True),
            ("slope", slope), ("offset", offset), ("power", power), ("calculateCDL", None)]


CASES += [
    # before any analysis, and the inputs
    mg("MatchGrade before analysis", "mg_src", "mg_gain", []),
    mg("MatchGrade output Source", "mg_src", "mg_gain", [("output", "Source")]),
    mg("MatchGrade output Target", "mg_src", "mg_gain", [("output", "Target")]),
    # Match Graded Source: the defaults (LUT Resolution 32, Auto Detect), then each knob
    mg("MatchGrade graded gain, defaults", "mg_src", "mg_gain", ANALYZE_GRADED),
    mg("MatchGrade graded gain, 3D LUT", "mg_src", "mg_gain", LINEAR + ANALYZE_GRADED),
    mg("MatchGrade graded gain, output alpha", "mg_src", "mg_gain", LINEAR + ANALYZE_GRADED, channels="a"),
    mg("MatchGrade graded power, 3D LUT", "mg_src", "mg_pow", LINEAR + ANALYZE_GRADED),
    mg("MatchGrade graded power, log pre-LUT", "mg_src", "mg_pow", LOG + ANALYZE_GRADED),
    mg("MatchGrade graded power, LUT Resolution 17", "mg_src", "mg_pow",
       [("lutres", 17), ("prelut", "Linear")] + ANALYZE_GRADED),
    mg("MatchGrade graded gain, probes", "mg_probe", "mg_probe_gain",
       LINEAR + [("mask", "Alpha"), ("applyToMask", False)] + ANALYZE_GRADED),
    mg("MatchGrade graded gain, probes, log pre-LUT", "mg_probe", "mg_probe_gain",
       LOG + [("mask", "Alpha"), ("applyToMask", False)] + ANALYZE_GRADED),
    mg("MatchGrade graded gain, Alpha mask", "mg_quarter", "mg_gain",
       LINEAR + [("mask", "Alpha")] + ANALYZE_GRADED),
    mg("MatchGrade graded gain, Inverted Alpha mask", "mg_quarter", "mg_gain",
       LINEAR + [("mask", "Inverted Alpha")] + ANALYZE_GRADED),
    mg("MatchGrade graded gain, Inverted Alpha soft mask", "mg_soft", "mg_gain",
       LINEAR + [("mask", "Inverted Alpha")] + ANALYZE_GRADED),
    mg("MatchGrade graded gain, per frame", "mg_src", "mg_gain",
       LINEAR + [("analysisType", "Auto-analyze Per Frame")]),
    # the CDL: the fit, and the render of locked values (the clamp of section 4.5)
    mg("MatchGrade graded gain, CDL", "mg_src", "mg_gain", LINEAR + CDL + ANALYZE_GRADED),
    mg("MatchGrade graded power, CDL", "mg_src", "mg_pow", LINEAR + CDL + ANALYZE_GRADED),
    mg("MatchGrade graded gamma 2.2, CDL", "mg_src", "mg_gamma", LINEAR + CDL + ANALYZE_GRADED),
    mg("MatchGrade graded gamma 2.2, CDL power only", "mg_src", "mg_gamma",
       LINEAR + CDL + [("lockSlope", True), ("lockOffset", True), ("lockSaturation", True), ("slope", [1., 1., 1.]),
                       ("offset", [0., 0., 0.]), ("saturation", 1.)] + ANALYZE_GRADED),
    # the probe case of the CDL's knobs (test_param_ranges.py): every term locked before the
    # analysis, so that the fit keeps them
    mg("MatchGrade CDL render, locked", "mg_src", "mg_gain", LINEAR + CDL + ANALYZE_GRADED,
       knobs=dict(lockSlope=True, lockOffset=True, lockPower=True, lockSaturation=True,
                  slope=[1.2, 0.9, 1.1], offset=[0.05, 0.02, 0.1], power=[0.9, 1.3, 0.8], saturation=0.8)),
    mg("MatchGrade CDL render, powers 1", "mg_src", "mg_gain",
       LINEAR + CDL + ANALYZE_GRADED + _locked_cdl([1.2, 0.9, 1.1], [-0.2, 0.05, -0.1], [1., 1., 1.])),
    mg("MatchGrade CDL render, mixed powers", "mg_src", "mg_gain",
       LINEAR + CDL + ANALYZE_GRADED + _locked_cdl([1.2, 0.9, 1.1], [-0.2, 0.05, -0.1], [1., 1.3, 0.8])),
    mg("MatchGrade CDL render, no power 1", "mg_src", "mg_gain",
       LINEAR + CDL + ANALYZE_GRADED + _locked_cdl([1.2, 0.9, 1.1], [-0.2, 0.05, -0.1], [0.9, 1.3, 0.8])),
    # Match Different Clip
    mg("MatchGrade different clip, 3D LUT", "mg_src", "mg_other",
       LINEAR + DIFFERENT + [("iterations", 1)] + ANALYZE_DIFFERENT),
    mg("MatchGrade different clip, 2 iterations", "mg_src", "mg_other",
       LINEAR + DIFFERENT + [("iterations", 2)] + ANALYZE_DIFFERENT),
    mg("MatchGrade different clip, defaults", "mg_src", "mg_other", DIFFERENT + ANALYZE_DIFFERENT),
    mg("MatchGrade different clip, log pre-LUT", "mg_src", "mg_other",
       LOG + DIFFERENT + [("iterations", 1)] + ANALYZE_DIFFERENT),
    mg("MatchGrade different clip, YUV", "mg_src", "mg_other",
       LINEAR + DIFFERENT + [("colorspace", "YUV"), ("iterations", 1)] + ANALYZE_DIFFERENT),
    mg("MatchGrade different clip, LAB", "mg_src", "mg_other",
       LINEAR + DIFFERENT + [("colorspace", "LAB"), ("iterations", 1)] + ANALYZE_DIFFERENT),
    mg("MatchGrade different clip, CDL", "mg_src", "mg_other",
       LINEAR + DIFFERENT + [("iterations", 1)] + CDL + ANALYZE_DIFFERENT),
    mg("MatchGrade different clip, LAB CDL", "mg_src", "mg_other",
       LINEAR + DIFFERENT + [("colorspace", "LAB"), ("iterations", 1)] + CDL + ANALYZE_DIFFERENT),
    # Inverted Alpha on two opaque clips: neither selection has a sample (MatchGrade.md section 6.6)
    mg("MatchGrade different clip, empty selection", "mg_src", "mg_other",
       LINEAR + DIFFERENT + [("mask", "Inverted Alpha"), ("iterations", 1)] + ANALYZE_DIFFERENT),
]

KNOWN = {
    DOCUMENTED: [
        # The reference's glitches that the default build fixes and the compatibility build
        # reproduces (MatchGrade-compat.md, section 2).
        # 2.2: transparent black before any analysis, where ours passes the Source through (the
        # identity grade, the Source's alpha), as a failed analysis does; all 6480 pixels differ,
        # by the Source
        ("MatchGrade before analysis", None),
        # 2.4: alpha 0 on the pixels that the 3D LUT grades, where ours outputs the Source's alpha
        # (1 here): an alpha of 0 on the graded pixels breaks any compositing that follows the
        # grade; all 6480 pixels, by 1
        ("MatchGrade graded gain, output alpha", None),
        # 2.16: a channel of power exactly 1 next to one that isn't keeps its negative values in
        # the reference, ours clamps them (1245 pixels, up to 0.140, where s x + o < 0 in red)
        ("MatchGrade CDL render, mixed powers", twin(1258, .15)),
        # 2.9: the reference's renders match a LAB inverse that switches branch at f = 216/24389
        # instead of 6/29, whose round trip is wrong for f between the two; ours is the standard
        # CIE inverse (177 dark pixels, up to 0.00385)
        ("MatchGrade different clip, LAB", twin(179, .004)),
        # 2.8: with both selections empty, the reference stores no table and renders transparent
        # black, ours stores the identity and renders the Source (#758 lists MatchGrade's
        # differences); all 6480 pixels differ, by the Source, so there is no twin
        ("MatchGrade different clip, empty selection", None),
    ],
    ISSUE_MATCHGRADE: [
        # MatchGrade.md section 13, "The CDL fit": the plug-in's fit converges, the reference's
        # stops early; every pixel differs, by up to the bound (2.9e-3, 4.1e-3, 0.0185, 0.0198 and,
        # in LAB, where on this pair the reference's fit does not diverge, 0.026)
        ("MatchGrade graded gain, CDL", value_twin(.003)),
        ("MatchGrade graded power, CDL", value_twin(.0042)),
        ("MatchGrade graded gamma 2.2, CDL", value_twin(.019)),
        ("MatchGrade different clip, CDL", value_twin(.02)),
        ("MatchGrade different clip, LAB CDL", value_twin(.027)),
        # MatchGrade.md section 13, "Match Different Clip in YUV and LAB" and "on real footage":
        # after 6 iterations (the defaults, LUT Resolution 32), the bases, known to 0.02 degrees,
        # compound; 1757 pixels (1760 in the compatibility build), up to 0.0244. After 1 and 2
        # iterations, both builds match.
        ("MatchGrade different clip, defaults", twin(1778, .025)),
    ],
}

# The compatibility mode (see the module's docstring): the differences of KNOWN[DOCUMENTED] are
# the ones that build reproduces, so they pass there; the others stay (measured 2026-12-18 with
# that build: the same figures).
_COMPAT_FIXED = [_name for _name, _twin in KNOWN[DOCUMENTED]]
# The differences of that build only.
_COMPAT_KNOWN = {
    ISSUE_MATCHGRADE: [
        # MatchGrade-compat.md 2.15: the one-term stop of that build, on data that no CDL fits
        # exactly (cdlError 0.01), is power 2.2004 in red where the default build's converged
        # 2.1998 matches the reference's render; 5553 pixels, up to 1.49e-4
        ("MatchGrade graded gamma 2.2, CDL power only", twin(5609, 1.6e-4)),
    ],
}
if COMPAT:
    KNOWN = {_issue: [(_n, _t) for _n, _t in _entries if _n not in _COMPAT_FIXED]
             for _issue, _entries in KNOWN.items()}
    for _issue, _entries in _COMPAT_KNOWN.items():
        KNOWN.setdefault(_issue, []).extend(_entries)
    KNOWN = {_issue: _entries for _issue, _entries in KNOWN.items() if _entries}

# The panel states (MatchGrade.md section 1.1, MatchGrade-compat.md section 2.17), for
# test_matchgrade_panel.py: the knobs compared (MatchGrade's params but the export controls, which
# the reference's non-commercial mode keeps disabled at every step), and the reference's (enabled,
# visible) states of a node made from its menu, after its panel was opened, recorded on the
# reference host's interface (run gui1 of the MatchGrade study, 2026-12-16: its fresh node, and
# that node set to Match Different Clip with the panel's widget). A node made by a script, with no
# panel opened, has every compared knob enabled and visible; the test measures that state live.
PANEL_KNOBS = [
    "matchGradeTask", "analysisType", "mask", "applyToMask", "output", "alignTargetToSource", "autoCrop",
    "sourceRefFrames", "addSourceRefFrame", "deleteSourceRefFrame", "targetRefFrames", "addTargetRefFrame",
    "deleteTargetRefFrame", "transform", "prelut", "lutres", "colorspace", "iterations", "analyzeRefFrames",
    "slope", "lockSlope", "offset", "lockOffset", "power", "lockPower", "saturation", "lockSaturation",
    "cdlError", "calculateCDL"]
_ON, _OFF, _HIDDEN = (True, True), (False, True), (False, False)
_PANEL_FRESH = dict(
    {k: _ON for k in PANEL_KNOBS[:13]},
    applyToMask=(True, False), targetRefFrames=(True, False), addTargetRefFrame=(True, False),
    deleteTargetRefFrame=(True, False), transform=_OFF, prelut=_OFF, lutres=_OFF, colorspace=_HIDDEN,
    iterations=_HIDDEN, analyzeRefFrames=_OFF,
    **{k: _HIDDEN for k in PANEL_KNOBS[19:]})
PANEL_OPENED = {
    "fresh": ({}, _PANEL_FRESH),
    "different clip": ({"matchGradeTask": "Match Different Clip"}, dict(
        _PANEL_FRESH, analysisType=_OFF, alignTargetToSource=(True, False), autoCrop=(True, False),
        targetRefFrames=_ON, addTargetRefFrame=_ON, deleteTargetRefFrame=_ON, colorspace=_OFF,
        iterations=_OFF)),
}
