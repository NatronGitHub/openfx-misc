"""Parameter ranges: each plug-in against the Nuke node of the same name.

Maintainer rule (2026-12-08): the parity tests also check that the ranges
and the display ranges of the parameters match.

The plug-ins and the param-to-knob names are those of test_param_order.py
(PLUGINS, COMPARED, NAMES, COMMON_NAMES). A Nuke knob has one range
(SetRange: knob.min() and knob.max()) and flags (harness.KNOB_FLAGS):
SLIDER (a slider is shown), LOG_SLIDER, STORE_INTEGER (the value is an
integer) and FORCE_RANGE (the stored value is clamped to the range). An OFX
param has a hard range (kOfxParamPropMin/Max) and a display range
(kOfxParamPropDisplayMin/Max), from hostDemo --describe. For each numeric
param that maps to one numeric knob (a knob that several params map to is
not compared):

- type: an Integer param is a STORE_INTEGER knob, a Double (or colour)
  param is not;
- display range: on a knob with a slider, the display range of every
  dimension is the knob's range, within our hard range (a knob without a
  slider has no visible range: its difference is only reported, see
  findings);
- hard range: on a FORCE_RANGE knob, the hard range of every dimension is
  the knob's range; otherwise it is unbounded (-DBL_MAX..DBL_MAX, or
  INT_MIN..INT_MAX), unless the plug-in computes nothing there
  (COMMON_HARD_RANGE_EXCEPTIONS and HARD_RANGE_EXCEPTIONS, with the
  reason).

LOG_SLIDER has no OFX equivalent: it is only reported.

A known difference is a strict expected failure (KNOWN): a change that the
maintainer has to decide (narrowing the hard range or changing the type of
a param released in Natron 2.5.0 can change saved projects), or a plug-in
that an open pull request fixes. It stays an expected failure only while
the failing params are exactly those recorded, so a new difference fails,
and a fixed one passes (a strict XPASS).
"""

import json
import math
import os
import sys

import pytest

import cases
import harness
import test_param_order as order

# The numeric param types of OFX.
INT_TYPES = ("OfxParamTypeInteger", "OfxParamTypeInteger2D",
             "OfxParamTypeInteger3D")
DOUBLE_TYPES = ("OfxParamTypeDouble", "OfxParamTypeDouble2D",
                "OfxParamTypeDouble3D", "OfxParamTypeRGB",
                "OfxParamTypeRGBA")
# The Nuke knob classes that have a range but are not numbers.
NOT_NUMERIC_KNOBS = ("Boolean_Knob", "Enumeration_Knob", "Radio_Knob",
                     "Pulldown_Knob", "Disable_Knob", "ColorChip_Knob")
# The unbounded hard range of a Double and of an Integer param.
DOUBLE_UNBOUNDED = (-sys.float_info.max, sys.float_info.max)
INT_UNBOUNDED = (-2 ** 31, 2 ** 31 - 1)

# The params whose hard range stays bounded although the knob has no
# FORCE_RANGE, in every plug-in that has them: param -> the reason.
COMMON_HARD_RANGE_EXCEPTIONS = {
    "shutter": "the render samples the shutter interval (every quarter "
               "frame in openfx-supportext's transforms): its cost grows "
               "with the shutter, and a negative one has no meaning",
    "motionBlur": "the number of motion-blur samples grows with it, and a "
                  "negative one has no meaning",
}

# The same, by plug-in: plug-in -> {param: the reason}. Only for values
# where the plug-in computes nothing.
_PIXELS = ("a size in pixels: the render rounds it to an int radius and "
           "pads the input region (an int rectangle) by it, so it stays "
           "bounded")
_CONTACT_SHEET = {
    "resolution": "an output of less than one pixel has no meaning",
    "gap": "a negative gap would overlap the cells, which the layout does "
           "not draw",
}
HARD_RANGE_EXCEPTIONS = {
    "net.sf.openfx.Reformat": {
        "boxPar": "a pixel aspect ratio <= 0 has no meaning"},
    "net.sf.cimg.CImgDilate": {"size": _PIXELS},
    "net.sf.cimg.CImgErode": {"size": _PIXELS},
    "net.sf.cimg.CImgFilterErode": {"size": _PIXELS},
    "net.sf.cimg.CImgMedian": {"size": _PIXELS},
    "net.sf.cimg.CImgZDefocus": {"maxSize": _PIXELS},
    "net.sf.openfx.TimeBlur": {
        "division": "fewer than 1 division divides by 0"},
    "net.sf.openfx.AppendClip": {
        _p: "a negative number of frames has no meaning (and -1 divides "
            "by 0)" for _p in ("fadeIn", "fadeOut", "crossDissolve")},
    "net.sf.openfx.ContactSheetOFX": _CONTACT_SHEET,
    # Nuke's LayerContactSheet doesn't clamp its rows and columns (its
    # ContactSheet does, to 1..4096)
    "net.sf.openfx.LayerContactSheetOFX": dict(
        _CONTACT_SHEET,
        rowsColumns="fewer than one row or column has no meaning"),
    "net.sf.openfx.anaglyphPlugin": {
        "offset": "a shift in pixels, added to int pixel coordinates"},
}

# The reasons of the known differences.
_TYPE = ("%s is %s, %s in Nuke: changing the type of a param released in "
        "Natron 2.5.0 is the maintainer's decision")
_BUMP = "fixed in the GodRays and Distortion version-bump pull request"

# The known differences: plug-in -> (the reason, the params whose checks
# fail, space-separated). See the module docstring.
KNOWN = {
    "net.sf.openfx.TimeBlur": (
        _TYPE % ("Divisions", "an Integer", "a Double"), "division"),
    "net.sf.openfx.IDistort": (_BUMP, "blurScale"),
    "net.sf.openfx.STMap": (_BUMP, "blurScale"),
    "net.sf.openfx.LensDistortion": (
        _BUMP, "anamorphicScale anamorphicSqueeze anamorphicTwist k1 k2"),
    "net.sf.openfx.GodRays": (
        _BUMP, "gamma steps"),
    "net.sf.cimg.CImgBlur": (
        "fixed in #543", "size"),
    "net.sf.cimg.CImgLaplacian": (
        "fixed in #543", "size"),
    "net.sf.cimg.CImgSharpen": (
        "fixed in #543", "size"),
    "net.sf.cimg.CImgSoften": (
        "fixed in #543", "size"),
    "eu.cimg.EdgeDetect": ("fixed in #543", "threshold"),
    "eu.cimg.ErodeBlur": (
        "fixed in #543", "blur quality"),
}


def _dims(value, dimension):
    """A --describe range value as a list of one value per dimension."""
    if isinstance(value, list):
        return value
    return [value] * dimension


def _same(a, b):
    """Two range bounds are equal (Nuke stores some as floats)."""
    return math.isclose(a, b, rel_tol=1e-6, abs_tol=1e-9)


def _same_range(lows, highs, low, high):
    """Every (lows[i], highs[i]) is (low, high)."""
    return all(_same(lo, low) and _same(hi, high)
               for lo, hi in zip(lows, highs))


def _fmt(lows, highs):
    """A per-dimension range, written once if all dimensions agree."""
    pairs = sorted(set(zip(lows, highs)))
    text = ["%s..%s" % (_bound(lo), _bound(hi)) for lo, hi in pairs]
    return " ".join(text)


def _bound(value):
    """A range bound, with the unbounded values written by name."""
    names = {DOUBLE_UNBOUNDED[0]: "-DBL_MAX", DOUBLE_UNBOUNDED[1]: "DBL_MAX",
             INT_UNBOUNDED[0]: "INT_MIN", INT_UNBOUNDED[1]: "INT_MAX"}
    return names.get(value, "%.6g" % value)


def compared(plugin, params, knobs):
    """The numeric params compared with a knob.

    Args:
        plugin: the OFX plug-in identifier.
        params: the plug-in's param dicts (harness.describe_params).
        knobs: the Nuke node's knob dicts (harness.KNOB_SCRIPT).

    Returns:
        (pairs, shared): pairs is a list of (param dict, knob dict); shared
        lists the numeric params left out because another param maps to
        the same knob.
    """
    by_key = {order._key(k["name"]): k for k in knobs}
    mapped = {}
    for param in params:
        if param["type"] not in INT_TYPES + DOUBLE_TYPES:
            continue
        knob = by_key.get(order._key(order._mapped(plugin, param["name"])))
        if (knob and "min" in knob
                and knob["class"] not in NOT_NUMERIC_KNOBS):
            mapped.setdefault(knob["name"], []).append(param)
    pairs, shared = [], []
    for knob_name, ps in mapped.items():
        if len(ps) == 1:
            pairs.append((ps[0], next(k for k in knobs
                                      if k["name"] == knob_name)))
        else:
            shared += [p["name"] for p in ps]
    return pairs, shared


def findings(plugin, params, knobs):
    """The range differences of a plug-in with its Nuke node.

    Args:
        plugin: the OFX plug-in identifier.
        params: the plug-in's param dicts (harness.describe_params).
        knobs: the Nuke node's knob dicts (harness.KNOB_SCRIPT).

    Returns:
        A list of (kind, param, knob, ours, Nuke's) tuples. The kinds
        "type", "display" and "hard" fail the test; "display (no slider)"
        and "log slider" are only reported; "hard (exception)" is a
        difference listed in HARD_RANGE_EXCEPTIONS.
    """
    exceptions = dict(COMMON_HARD_RANGE_EXCEPTIONS,
                      **HARD_RANGE_EXCEPTIONS.get(plugin, {}))
    result = []
    pairs, _ = compared(plugin, params, knobs)
    for param, knob in pairs:
        name = param["name"]
        dimension = max(1, param["dimension"])
        integer = param["type"] in INT_TYPES
        ours_type = "Integer" if integer else "Double"
        if integer != knob["integer"]:
            result.append(("type", name, knob["name"], ours_type,
                           "Integer" if knob["integer"] else "Double"))
        nuke_range = "%s..%s" % (_bound(knob["min"]), _bound(knob["max"]))
        # the display range is the knob's, within our hard range (which
        # may be bounded: HARD_RANGE_EXCEPTIONS)
        hard_lows = _dims(param["min"], dimension)
        hard_highs = _dims(param["max"], dimension)
        lows = _dims(param["displayMin"], dimension)
        highs = _dims(param["displayMax"], dimension)
        if not all(_same(lo, max(knob["min"], hard_lo))
                   and _same(hi, min(knob["max"], hard_hi))
                   for lo, hi, hard_lo, hard_hi
                   in zip(lows, highs, hard_lows, hard_highs)):
            kind = "display" if knob["slider"] else "display (no slider)"
            result.append((kind, name, knob["name"], _fmt(lows, highs),
                           nuke_range))
        lows, highs = hard_lows, hard_highs
        if knob["force_range"]:
            expected, wanted = (knob["min"], knob["max"]), nuke_range
        else:
            expected = INT_UNBOUNDED if integer else DOUBLE_UNBOUNDED
            wanted = "unbounded"
        if not _same_range(lows, highs, *expected):
            kind = "hard (exception)" if name in exceptions else "hard"
            result.append((kind, name, knob["name"], _fmt(lows, highs),
                           wanted))
        if knob["log_slider"]:
            result.append(("log slider", name, knob["name"], "linear",
                           "log"))
    return result


FAILING_KINDS = ("type", "display", "hard")


def test_tables():
    """KNOWN, KNOWN_RENDERS and HARD_RANGE_EXCEPTIONS name compared
    plug-ins (KNOWN_RENDERS: with a probe case)."""
    missing = sorted(set(KNOWN_RENDERS) - set(PROBE_CASES))
    assert not missing, "no probe case: %s" % missing
    for table in (KNOWN, HARD_RANGE_EXCEPTIONS):
        missing = sorted(set(table) - set(order.COMPARED))
        assert not missing, "not a compared plug-in: %s" % missing


def _record(renderer, kind, plugin, data):
    """Writes a test's findings to the work directory (kept with --keep),
    for a report of all the plug-ins."""
    path = os.path.join(renderer.work, "ranges", "%s.%s.json"
                        % (kind, harness.plugin_name(plugin)))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        json.dump({"plugin": plugin, "data": data}, f)


def _param(plugin):
    """The pytest parameter of a plug-in, with its marks."""
    marks = [pytest.mark.nuke]
    if plugin in KNOWN:
        marks.append(pytest.mark.xfail(strict=True, raises=AssertionError,
                                       reason=KNOWN[plugin][0]))
    return pytest.param(plugin, id=harness.plugin_name(plugin),
                        marks=marks)


def ranges(renderer, plugin):
    """The plug-in's param dicts and its Nuke node's knob dicts."""
    node_class, context = order.PLUGINS[plugin]
    batch = next(b for b in order.NUKE_BATCHES if node_class in b)
    return (renderer.params(plugin, context),
            renderer.knobs(node_class, batch))


@pytest.mark.parametrize("plugin", [_param(p) for p in order.COMPARED])
def test_param_ranges(plugin, renderer):
    """The numeric params have the type and ranges of their Nuke knobs.

    Only the range checks raise AssertionError (the xfail of a KNOWN
    difference); the other checks fail with pytest.fail.
    """
    params, knobs = ranges(renderer, plugin)
    node_class = order.PLUGINS[plugin][0]
    found = findings(plugin, params, knobs)
    _record(renderer, "ranges", plugin,
            {"findings": found,
             "shared": compared(plugin, params, knobs)[1]})
    used = set(f[1] for f in found if f[0] == "hard (exception)")
    stale = sorted(set(HARD_RANGE_EXCEPTIONS.get(plugin, {})) - used)
    if stale:
        pytest.fail("HARD_RANGE_EXCEPTIONS entries of %s whose hard range "
                    "is not bounded (or that is not compared): %s"
                    % (plugin, " ".join(stale)))
    failed = [f for f in found if f[0] in FAILING_KINDS]
    names = sorted(set(f[1] for f in failed))
    known = KNOWN.get(plugin, (None, None))[1]
    if failed and known and names != sorted(known.split()):
        pytest.fail("the params with range differences are not the known "
                    "ones (KNOWN)\n  known: %s\n  now:   %s"
                    % (known, " ".join(names)))
    assert not failed, "range differences with %s:\n%s" % (
        node_class, "\n".join(
            "  %s %s (knob %s): ours %s, Nuke %s" % f for f in failed))


@pytest.mark.nuke
def test_common_exceptions_used(renderer):
    """Every COMMON_HARD_RANGE_EXCEPTIONS entry excuses a bounded range."""
    unused = set(COMMON_HARD_RANGE_EXCEPTIONS)
    missing = []
    for plugin in order.COMPARED:
        try:
            params, knobs = ranges(renderer, plugin)
        except pytest.skip.Exception:  # the plug-in is not installed
            missing.append(plugin)
            continue
        unused -= set(f[1] for f in findings(plugin, params, knobs)
                      if f[0] == "hard (exception)")
    if unused and missing:
        pytest.skip("partial install: %s may be used by %s"
                    % (" ".join(sorted(unused)), " ".join(missing)))
    assert not unused, ("COMMON_HARD_RANGE_EXCEPTIONS entries that excuse "
                        "no bounded range: %s" % " ".join(sorted(unused)))


# ------------------------------------------------- renders outside the slider
# Maintainer rule (2026-12-08): a value outside the display range must
# render what it renders in Nuke. For each compared param whose knob has a
# slider (lo..hi), the plug-in's probe case (PROBE_CASES: its first case)
# is rendered on both sides with the param at lo, at hi, at its default and
# at each of probe_values(lo, hi); everything else is as in the case. Our
# side gets each value clamped to the param's hard range, as a host clamps
# it (hostDemo doesn't). Each value outside the slider is classified on
# each side (classify): "used"
# (its render differs from the render at the nearest bound), "clamped" (the
# same as at the nearest bound), "reset" (the same as at the default) or
# "error" (no render). Both sides must have the same class, and, where they
# render the same pixels at both bounds, the same pixels. A param
# whose Nuke renders at lo, hi and the default are the same (the case does
# not depend on it) is skipped.


def _probe_cases():
    """The probe case of each compared plug-in: its first case that
    compares pixels (not its region of definition)."""
    result = {}
    for case in cases.CASES:
        plugin = case["ofx"][0]
        if (plugin in order.COMPARED and plugin not in result
                and case.get("compare") != "rod"):
            result[plugin] = case
    return result


PROBE_CASES = _probe_cases()

# The known render differences outside the slider: plug-in -> (the reason,
# the "param=value" probes that differ, space-separated).
_RENDER_NONFINITE = ("Nuke renders inf or NaN here (an overflow, a gamma of "
                     "0 or below), where ours stays finite: whether to "
                     "follow it is the maintainer's decision")
_RENDER_DECISION = ("outside the slider, these values render differently "
                    "from Nuke, and following it would change saved "
                    "projects (a new major version): the maintainer's "
                    "decision")
_RENDER_COST = ("ours caps the size, which bounds the render time; Nuke "
                "does not: whether to remove the cap is the maintainer's "
                "decision")
_RENDER_UNRELEASED = ("outside the slider, these values render differently "
                      "from Nuke (not released yet): what they should do is "
                      "the maintainer's decision")
KNOWN_RENDERS = {
    "eu.cimg.ErodeBlur": (
        "fixed in #543",
        "blur=-1 blur=-10 size=2100"),
    "net.sf.cimg.CImgBlur": (
        "fixed in #543",
        "size=-1 size=-1000"),
    "net.sf.cimg.CImgFilterErode": (
        _RENDER_COST,
        "size=-101 size=-2100 size=101 size=2100"),
    "net.sf.cimg.CImgLaplacian": (
        "fixed in #543",
        "size=-1"),
    "net.sf.cimg.CImgSharpen": (
        "fixed in #543",
        "size=-1 size=-1000"),
    "net.sf.cimg.CImgSoften": (
        "fixed in #543",
        "size=-1 size=-1000"),
    "net.sf.cimg.CImgZDefocus": (
        _RENDER_UNRELEASED,
        "depthOfFocus=-1 depthOfFocus=-10 focus=11 maxSize=-1 "
        "maxSize=-989 maxSize=0 maxSize=1090 size=-1"),
    "net.sf.openfx.Card3D": (
        "a magnification of 5 or more renders up to 0.02 away from Nuke "
        "(the filter, not the range: the Uniform Scale slider bound of 10 "
        "differs as much), a difference for the maintainer to decide on",
        "lensInHAperture=-10 lensInHAperture=11"),
    "net.sf.openfx.ColorCorrectPlugin": (
        _RENDER_NONFINITE,
        "MasterContrast=44"),
    "net.sf.openfx.ColorWheel": (
        _RENDER_NONFINITE,
        "centerSaturation=-10 centerSaturation=11 centerSaturation=2 "
        "centerValue=-1 centerValue=-10 centerValue=11 "
        "edgeSaturation=11 edgeSaturation=2 edgeValue=-1 edgeValue=-10"),
    "net.sf.openfx.GodRays": (
        _BUMP,
        "fromColor=11 scale=-1 toColor=11"),
    "net.sf.openfx.GradePlugin": (
        _RENDER_NONFINITE,
        "gamma=-0.8 gamma=-1 gamma=-47.8 gamma=0"),
    "net.sf.openfx.HSVToolPlugin": (
        _RENDER_DECISION,
        "hueRangeRolloff=-1 hueRangeRolloff=-1800 hueRangeRolloff=181 "
        "hueRangeRolloff=1980"),
    "net.sf.openfx.IDistort": (
        _BUMP,
        "uvOffset=-10 uvOffset=11 uvScale=-1000 uvScale=1100"),
    "net.sf.openfx.Log2Lin": (
        _RENDER_NONFINITE,
        "white=-10230"),
    "net.sf.openfx.PLogLin": (
        _RENDER_NONFINITE,
        "density=-0.1 density=-1 density=0.11 density=1.01 logRef=-10230"),
    "net.sf.openfx.Quantize": (
        _RENDER_NONFINITE,
        "colors=1"),
}


# The probes that are not rendered, because Nuke takes too long on them or
# crashes: plug-in -> {"param=value": the reason}. They are listed as
# skipped.
UNPROBED = {
    "net.sf.cimg.CImgMedian": {
        "size=100": "a median of radius 100 takes Nuke more than 20 minutes",
        **{_k: "Nuke 17.1 crashes on a negative median size"
           for _k in ("size=-1", "size=-89")}},
    "net.sf.openfx.Reformat": {
        _k: "Nuke renders a black image for a scale above 10 (a Nuke defect)"
        for _k in ("reformatScale=11", "reformatScale=109")},
}

# The probes where Nuke's render is a defect: plug-in -> {"param=value":
# (the value whose Nuke render ours is compared with instead, the reason)}.
REFERENCE_DEFECTS = {
    "net.sf.openfx.HSVToolPlugin": {
        "hueRotation=3780": (180., "a rotation of 21 half turns is a half "
                             "turn, but Nuke renders some pixels black"),
        "hueRotation=-3780": (-180., "a rotation of 21 half turns is a half "
                              "turn, but Nuke renders some pixels black"),
    },
    "net.sf.openfx.CopyRectanglePlugin": {
        _k: (0., "Nuke also copies the row below the rectangle for any "
             "negative softness: it is used as 0")
        for _k in ("softness=-1", "softness=-1000")},
}


def probe_values(lo, hi, integer):
    """The values outside the slider range lo..hi that are probed.

    Just outside each bound, far outside (ten times the range), and 0 and
    -1 when the range is positive.
    """
    span = hi - lo
    values = [lo - 1, hi + 1, lo - 10 * span, hi + 10 * span]
    if lo > 0:
        values += [0., -1.]
    if integer:
        values = [float(round(v)) for v in values]
    result = []
    for v in values:
        if (v < lo or v > hi) and v not in result:
            result.append(v)
    return result


def probed(plugin, params, knobs):
    """The (param dict, knob dict) pairs probed: the knob has a slider."""
    pairs, _ = compared(plugin, params, knobs)
    return [(p, k) for p, k in pairs if k["slider"]]


def _key(param, value):
    """The key of a probe ("default" for None)."""
    return "%s=%s" % (param, "default" if value is None else "%g" % value)


def _same_render(case, a, b):
    """Two probe renders are the same (errors only equal errors).

    The case's tolerance is relative for the values larger than 1 in
    magnitude, in every channel: outside the slider, the values can be
    large (e.g. 36855 for a PLogLin Lin Reference of 11), and the float
    precision of both renders is relative (about 1e-7, a few times more
    after a pow or a log), much less than the tolerance (1e-3 for most
    cases).
    """
    if isinstance(a, str) or isinstance(b, str):
        return isinstance(a, str) and isinstance(b, str)
    return harness.compare(dict(case, relative="rgba"), a, b)[0] <= case["tolerance"]


def classify(case, renders, param, value, lo, hi):
    """The class of a probe value on one side (see the section comment)."""
    render = renders[_key(param, value)]
    if isinstance(render, str):
        return "error"
    nearest = renders[_key(param, lo if value < lo else hi)]
    if not isinstance(nearest, str) and _same_render(case, render, nearest):
        return "clamped"
    default = renders[_key(param, None)]
    if not isinstance(default, str) and _same_render(case, render, default):
        return "reset"
    return "used"


def probe_plan(plugin, params, knobs):
    """The probes: a list of (param dict, knob dict, values), where values
    are those of probe_values, minus the UNPROBED."""
    slow = UNPROBED.get(plugin, {})
    return [(p, k, [v for v in probe_values(k["min"], k["max"],
                                            p["type"] in INT_TYPES)
                    if _key(p["name"], v) not in slow])
            for p, k in probed(plugin, params, knobs)]


def render_findings(plugin, params, knobs, nuke_probes, ofx_probe):
    """The renders outside the slider, on both sides.

    Args:
        plugin: the OFX plug-in identifier.
        params: the plug-in's param dicts.
        knobs: the Nuke node's knob dicts.
        nuke_probes: a function (case, [(key, knob, value)]) -> {key:
            render}, rendering all the probes in one Nuke process.
        ofx_probe: a function (case) -> render (or error message).

    Returns:
        (rows, skipped): rows is a list of (param, value, Nuke's class,
        our class, pixels) where pixels is "same", "differ" or "not
        compared" (the sides differ at a bound of the slider too); skipped
        lists the params that the probe case does not depend on.
    """
    case = PROBE_CASES[plugin]
    plan = probe_plan(plugin, params, knobs)
    defects = REFERENCE_DEFECTS.get(plugin, {})
    nuke_list = []
    for param, knob, values in plan:
        substitutes = [defects[_key(param["name"], v)][0] for v in values
                       if _key(param["name"], v) in defects]
        for value in [None, knob["min"], knob["max"]] + values + substitutes:
            item = (_key(param["name"], value), knob["name"], value)
            if item not in nuke_list:
                nuke_list.append(item)
    nuke_renders = nuke_probes(case, nuke_list) if nuke_list else {}
    for key, (value, _) in defects.items():
        # Nuke's render at the substitute value stands for its defect
        if key in nuke_renders:
            nuke_renders[key] = nuke_renders[_key(key.split("=")[0], value)]
    rows, skipped = [], []
    for param, knob, values in plan:
        name, lo, hi = param["name"], knob["min"], knob["max"]
        ends = [nuke_renders[_key(name, v)] for v in (None, lo, hi)]
        if all(_same_render(case, ends[0], e) for e in ends[1:]):
            skipped.append(name)
            continue
        dimension = max(1, param["dimension"])
        integer = param["type"] in INT_TYPES
        hard = list(zip(_dims(param["min"], dimension),
                        _dims(param["max"], dimension)))
        ours = {}
        for value in [None, lo, hi] + values:
            # a host clamps the value to the hard range (hostDemo doesn't)
            clamped = (None if value is None else
                       [min(max(value, h_lo), h_hi) for h_lo, h_hi in hard])
            ours[_key(name, value)] = ofx_probe(harness.probe_case(
                case, name, clamped, integer))
        bounds_match = all(_same_render(case, nuke_renders[_key(name, v)],
                                        ours[_key(name, v)]) for v in (lo, hi))
        for value in values:
            theirs_class = classify(case, nuke_renders, name, value, lo, hi)
            ours_class = classify(case, ours, name, value, lo, hi)
            if not bounds_match:
                pixels = "not compared"
            elif _same_render(case, nuke_renders[_key(name, value)],
                              ours[_key(name, value)]):
                pixels = "same"
            else:
                pixels = "differ"
            rows.append((name, value, theirs_class, ours_class, pixels))
    skipped += sorted(UNPROBED.get(plugin, {}))
    return rows, skipped


def _render_param(plugin):
    """The pytest parameter of a plug-in's render test, with its marks."""
    marks = [pytest.mark.nuke]
    if plugin in KNOWN_RENDERS:
        marks.append(pytest.mark.xfail(strict=True, raises=AssertionError,
                                       reason=KNOWN_RENDERS[plugin][0]))
    return pytest.param(plugin, id=harness.plugin_name(plugin), marks=marks)


@pytest.mark.parametrize("plugin", [_render_param(p) for p in order.COMPARED
                                    if p in PROBE_CASES])
def test_renders_outside_slider(plugin, renderer):
    """Outside the slider, each probe renders as in Nuke (see above).

    Only the render checks raise AssertionError (the xfail of a
    KNOWN_RENDERS difference); the other checks fail with pytest.fail.
    """
    params, knobs = ranges(renderer, plugin)
    rows, skipped = render_findings(plugin, params, knobs, renderer.probes,
                                    renderer.ofx_probe)
    _record(renderer, "renders", plugin, {"rows": rows, "skipped": skipped})
    failed = [r for r in rows if r[2] != r[3] or r[4] == "differ"]
    names = sorted("%s=%g" % (r[0], r[1]) for r in failed)
    known = KNOWN_RENDERS.get(plugin, (None, None))[1]
    if failed and known and names != sorted(known.split()):
        pytest.fail("the probes that render differently are not the known "
                    "ones (KNOWN_RENDERS)\n  known: %s\n  now:   %s"
                    % (known, " ".join(names)))
    assert not failed, "renders outside the slider differ from %s:\n%s" % (
        order.PLUGINS[plugin][0], "\n".join(
            "  %s=%g: Nuke %s, ours %s, pixels %s" % r for r in failed))
