#!/usr/bin/env python3
"""Checks that a parameter change clears the error of a failed render.

A render that fails on an unknown option or on invalid settings posts a
persistent error (ofxsChoiceToEnumForRender and ofxsRenderFailsUnless, in
SupportExt's ofxsParamHelpers.h). A host may not render again after an error,
so the next good render can't clear it: the plug-in clears it in changedParam
(the convention written there). This test sets one parameter of each plug-in
below with hostDemo's -s, which sends kOfxActionInstanceChanged after
createInstance, in --query mode (no render, so only changedParam can clear),
and checks that the --report's messages get one more clearPersistentMessage
than without the -s. The parameter is the plug-in's first visible, enabled
Double, Integer or Boolean parameter (else Choice), set to its default.

The plug-ins of RENDER_CLEARS also clear the message at the start of their
render (their error is set again there if it still holds, and it may be fixed
by connecting an input, which changes no parameter): one render of each,
without -s, must clear it at least once.

PLUGINS lists the plug-ins of each source file that uses those helpers, and of
the files whose render posts another error that a parameter fixes; the test
fails if a source file uses the helpers and isn't listed.

Usage: .github/tools/clearmessage-test.py PREFIX (a CMake install prefix: the
*.ofx.bundle under PREFIX/OFX/Plugins; hostDemo is $HOSTDEMO, else
PREFIX/bin/hostDemo).
"""

import json
import os
import re
import subprocess
import sys
import tempfile

# source file: [(plug-in identifier, major version or None for the highest)]
PLUGINS = {
    "ChromaKeyer/ChromaKeyer.cpp": [("net.sf.openfx.ChromaKeyerPlugin", None)],
    "CImg/Blur/CImgBlur.cpp": [("net.sf.cimg.CImgBlur", None),
                               ("eu.cimg.EdgeDetect", None)],
    "CImg/ErodeSmooth/CImgErodeSmooth.cpp": [
        ("net.sf.cimg.CImgErodeSmooth", None)],
    # Copy clears when its settings become valid (Copy::changedParam), not on
    # every parameter change
    "Copy/Copy.cpp": [],
    "Crop/Crop.cpp": [("net.sf.openfx.CropPlugin", None)],
    "Despill/Despill.cpp": [("net.sf.openfx.Despill", None)],
    "Distortion/Distortion.cpp": [("net.sf.openfx.IDistort", None),
                                  ("net.sf.openfx.STMap", None),
                                  ("net.sf.openfx.LensDistortion", None)],
    "Distortion/GridWarp.cpp": [("net.sf.openfx.GridWarp", None)],
    "FrameBlend/FrameBlend.cpp": [("net.sf.openfx.FrameBlend", None)],
    "GodRays/GodRays.cpp": [("net.sf.openfx.GodRays", None)],
    "Keyer/Keyer.cpp": [("net.sf.openfx.KeyerPlugin", None)],
    "Log2Lin/Log2Lin.cpp": [("net.sf.openfx.Log2Lin", None)],
    "Merge/Merge.cpp": [("net.sf.openfx.MergePlugin", None)],
    "PLogLin/PLogLin.cpp": [("net.sf.openfx.PLogLin", None)],
    "Ramp/Ramp.cpp": [("net.sf.openfx.Ramp", None)],
    "Reformat/Reformat.cpp": [("net.sf.openfx.Reformat", None)],
    "Retime/Retime.cpp": [("net.sf.openfx.Retime", None)],
    "Saturation/Saturation.cpp": [("net.sf.openfx.SaturationPlugin", None)],
    "Shuffle/Shuffle.cpp": [("net.sf.openfx.ShufflePlugin", None)],
    "Shuffle/ShuffleClassic.cpp": [("net.sf.openfx.ShufflePlugin", 1)],
    "SlitScan/SlitScan.cpp": [("net.sf.openfx.SlitScan", None)],
    "VectorToColor/VectorToColor.cpp": [
        ("net.sf.openfx.VectorToColorPlugin", None)],
    # other errors that a parameter fixes (a missing channel, a non-invertible
    # matrix, a required input, a size too large for the image)
    "Premult/Premult.cpp": [("net.sf.openfx.Premult", None),
                            ("net.sf.openfx.Unpremult", None)],
    "VectorBlur/VectorBlur.cpp": [("net.sf.openfx.VectorBlur", None)],
    "HueShift/HueShift.cpp": [("net.sf.openfx.HueShift", None)],
    "ColorMatrix/ColorMatrix.cpp": [("net.sf.openfx.ColorMatrixPlugin", None)],
    "PIK/PIK.cpp": [("net.sf.openfx.PIK", None)],
    "ScreenKeyer/ScreenKeyer.cpp": [("net.sf.openfx.ScreenKeyer", None)],
    # the CImg filters' shared changedParam (CImgFilterPluginHelperBase) and
    # the plug-ins that override it
    "CImg/CImgFilter.cpp": [("net.sf.cimg.CImgMedian", None),
                            ("net.sf.cimg.CImgExpression", None),
                            ("eu.cimg.CImgMatrix3x3", None),
                            ("net.sf.cimg.CImgSmooth", None)],
}

# the plug-ins whose render clears the message before it checks its channels
RENDER_CLEARS = ("net.sf.openfx.Premult", "net.sf.openfx.Unpremult",
                 "net.sf.openfx.VectorBlur", "net.sf.openfx.HueShift",
                 "net.sf.openfx.ShufflePlugin", "net.sf.openfx.IDistort",
                 "net.sf.openfx.STMap")

HELPERS = re.compile(
    r"\b(ofxsChoiceToEnumForRender|ofxsRenderFailsUnless)\b")
# in order of preference (a Choice, set to its default index, only when there
# is none of the others)
SETTABLE = ("OfxParamTypeDouble", "OfxParamTypeInteger",
            "OfxParamTypeBoolean", "OfxParamTypeChoice")
CONTEXT_ARG = {"OfxImageEffectContextGeneral": "general",
               "OfxImageEffectContextFilter": "filter",
               "OfxImageEffectContextGenerator": "generator"}
CONTEXTS = tuple(CONTEXT_ARG)  # the most general first
HOSTDEMO_ARGS = ["--no-std-paths", "--no-cache", "--quiet"]
TIMEOUT = 120  # seconds per hostDemo run


def unlisted_sources(root):
    """The source files that use the render-failure helpers, not in PLUGINS."""
    out = []
    for d, dirs, files in os.walk(root):
        rel = os.path.relpath(d, root)
        if rel.split(os.sep)[0] in ("openfx", "SupportExt", ".git", "build"):
            dirs[:] = []
            continue
        for f in files:
            if f.endswith((".cpp", ".h")):
                p = os.path.join(d, f)
                with open(p, errors="replace") as fh:
                    if HELPERS.search(fh.read()):
                        r = os.path.relpath(p, root).replace(os.sep, "/")
                        if r not in PLUGINS:
                            out.append(r)
    return sorted(out)


def run(hd, env, args, work):
    """Runs hostDemo with args in work; False if it timed out or can't run."""
    try:
        subprocess.run([hd] + HOSTDEMO_ARGS + args, env=env, cwd=work,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return False
    except OSError as e:
        print("FAIL  can't run hostDemo %s: %s" % (hd, e))
        return False
    return True


def read_json(path):
    """The JSON file at path, or None."""
    try:
        with open(path) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def hostdemo(hd, env, args, work, name):
    """Runs hostDemo with args and a --report; returns the report, or None."""
    report = os.path.join(work, name)
    if os.path.exists(report):
        os.remove(report)
    if not run(hd, env, args + ["--report", report], work):
        return None
    return read_json(report)


def describe(hd, env, base, work):
    """The (context, params) of a plug-in's most general context, or None."""
    path = os.path.join(work, "describe.json")
    if os.path.exists(path):
        os.remove(path)
    if not run(hd, env, base + ["--describe", path], work):
        return None
    contexts = (read_json(path) or {}).get("contexts") or {}
    for c in CONTEXTS:
        if (contexts.get(c) or {}).get("ok"):
            return c, contexts[c].get("params") or []
    return None


def first_settable(params):
    """-s name=value for the first visible, enabled 1D parameter.

    Args:
        params: the "params" of a hostDemo --describe context.

    Returns:
        "name=default" for the first such parameter of the first type of
        SETTABLE that has one, or None.
    """
    for t in SETTABLE:
        for p in params:
            if (p.get("type") == t and p.get("dimension") == 1
                    and not p.get("secret") and p.get("enabled", True)
                    and p.get("default") is not None):
                v = p["default"]
                if t == "OfxParamTypeBoolean":
                    v = int(bool(v))
                return "%s=%s" % (p["name"], v)
    return None


def clears(report):
    """The number of clearPersistentMessage calls in a hostDemo report."""
    return sum(1 for m in report.get("messages") or []
               if m.get("kind") == "clearPersistentMessage")


def check(hd, env, ident, major, work):
    """Checks one plug-in; returns the list of its failures."""
    label = ident + ("" if major is None else " %d" % major)
    base = ["-p", ident] + ([] if major is None else ["-m", str(major)])
    d = describe(hd, env, base, work)
    s = first_settable(d[1]) if d is not None else None
    if d is None or s is None:
        return ["%s: no context or no settable parameter" % label]
    context = CONTEXT_ARG[d[0]]
    errors = []
    q = base + ["-c", context, "--query"]
    r0 = hostdemo(hd, env, q, work, "r0.json")
    r1 = hostdemo(hd, env, q + ["-s", s], work, "r1.json")
    if r0 is None or r1 is None or not r1.get("ok"):
        errors.append("%s: hostDemo failed (-s %s)" % (label, s))
    elif clears(r1) <= clears(r0):
        errors.append("%s: -s %s does not clear the persistent message"
                      " (%d clears, %d without it)"
                      % (label, s, clears(r1), clears(r0)))
    if ident in RENDER_CLEARS and major is None:
        r = base + ["-c", context, "--frames", "0",
                    "-o", os.path.join(work, "out")]
        rr = hostdemo(hd, env, r, work, "render.json")
        if rr is None or not rr.get("ok"):
            errors.append("%s: the render failed" % label)
        elif clears(rr) < 1:
            errors.append("%s: the render does not clear the persistent"
                          " message" % label)
    if not errors:
        print("ok    %s: -s %s%s" % (label, s, ", render"
                                     if ident in RENDER_CLEARS and major is None
                                     else ""))
    return errors


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 2
    prefix = os.path.abspath(argv[1])
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(os.path.dirname(here))
    hd = os.environ.get("HOSTDEMO") or os.path.join(prefix, "bin", "hostDemo")
    env = dict(os.environ,
               OFX_PLUGIN_PATH=os.path.join(prefix, "OFX", "Plugins"))
    failed = 0
    for src in unlisted_sources(root):
        print("FAIL  %s uses ofxsChoiceToEnumForRender or"
              " ofxsRenderFailsUnless: add it to PLUGINS" % src)
        failed += 1
    n = 0
    with tempfile.TemporaryDirectory() as work:
        for src, plugins in sorted(PLUGINS.items()):
            for ident, major in plugins:
                n += 1
                errors = check(hd, env, ident, major, work)
                for e in errors:
                    print("FAIL  %s (%s)" % (e, src))
                failed += bool(errors)
    print("clearmessage-test: %d plug-ins, %d failed" % (n, failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
