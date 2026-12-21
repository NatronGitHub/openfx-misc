# SPDX-License-Identifier: GPL-2.0-or-later
# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
# (C) 2026 The Natron Developers
#
# openfx-misc is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# openfx-misc is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****
"""Grain's Analyze Sample button on hostDemo: the round trip of its own grain.

Usage: hostdemo_analyze.py HOSTDEMO PLUGIN_PATH [WORKDIR]

Each case renders GrainOFX with known sizes, intensities and blacks on a
source without detail, a vertical ramp from 0.15 to 0.6 (256 x 576 pixels, at
hostDemo's PAL pixel aspect ratio of 16/15: a box mean gives it back, but at
its top and bottom edges), then connects that render to the
Sample input of a new instance, presses Analyze Sample (hostDemo's -s button:
instanceChanged, user edited, at render scale 1) and reads the params that it
set from hostDemo's --report:

- with the clean source on SampleClean, the sizes (canonical along x, as
  rendered; red's not square), the intensities and the blacks come back within
  TOLERANCES, Presets becomes Other, the signs of a mirrored size (-1,-1) are
  kept, and the message gives the frames measured (Frame Range 1-2);
- sizes below 2 pixels, which render() draws with one octave, and sizes near 2
  pixels (1.9, 1.95: one octave; 2.1: two): the fit with the model that
  render() draws gives them back;
- in the general context, an RGB Source with an RGBA Sample: the Output is RGB,
  as the Source, and renders; an unpremultiplied Source with a premultiplied
  Sample: the Output is unpremultiplied, as the Source;
- without SampleClean, the local mean gives them back within the looser
  TOLERANCES_LOCAL_MEAN, and the message says that the fit is approximate;
- on a red ramp whose green is 0 (no signal), with green's grain only from
  Black, and no grain in blue, whose clean plate is 0 or the ramp: red comes
  back within TOLERANCES, green gets Intensity 0 and Black its grain's
  amplitude, blue Intensity and Black 0 and its Size kept, and the message
  says so;
- with red's grain stronger in the shadows (a negative Intensity, its
  amplitude above 0 over the levels): red comes back within TOLERANCES too,
  and the message says nothing about it;
- without Sample, with a rectangle smaller than 16 pixels or outside the
  Sample's image, and with a sample without grain (the ramp itself), an error
  message, and nothing is set;
- with a clean plate that doesn't match the sample (red at 0.3, its green and
  blue at 0), the ramp counts as grain, the sizes come out at the coarse end of
  the lookup: a warning, and nothing is set.

What hostDemo can't test: a file input is the same image at every frame (so
the two frames measured have the same grain), its buttons are pressed at
render scale 1, it always fetches other frames (temporal clip access), and it
supports neither multiple clip pixel aspect ratios nor multiple clip depths.

The tolerances sit just above the largest errors measured with Apple clang on
arm64 (printed for each case), with the default seed: the grain is one
realization, and with other seeds the intensities measured on these samples
vary by up to 4 %. HOSTDEMO is openfx's hostDemo; PLUGIN_PATH holds
Misc.ofx.bundle. Exits 1 if a check fails. Needs only the Python standard
library.
"""

import json
import os
import struct
import subprocess
import sys
import tempfile
import typing

PLUGIN = "net.sf.openfx.GrainPlugin"
W, H = 256, 576  # within hostDemo's PAL project, which crops the render
LEVELS = (0.15, 0.6)  # the source's levels at the bottom and the top
PRESET_OTHER = 6
CLEAN = "clean"  # analyze(): the ramp on SampleClean

# the largest relative errors of the sizes and the intensities, the largest absolute error of the blacks
TOLERANCES = (0.025, 0.03, 0.002)
TOLERANCES_LOCAL_MEAN = (0.1, 0.03, 0.003)

# "size": (x, y) of red, green, blue; "intensity", "black": red, green, blue
Grain = dict[str, tuple]


def write_source(path: str, gain: tuple[float, float, float] = (1., 1., 1.)) -> None:
    """The vertical ramp times gain, as a little-endian colour PFM (stored bottom row first)."""
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1\n" % (W, H))
        for y in range(H):
            v = LEVELS[0] + (LEVELS[1] - LEVELS[0]) * (y + 0.5) / H
            f.write(struct.pack("<%df" % (3 * W), *([v * c for c in gain] * W)))


def hostdemo(exe: str, path: str, work: str, name: str, args: list[str]) -> dict[str, typing.Any]:
    """Runs hostDemo on Grain with args (and --report; the filter context unless args has -c); returns the report."""
    out = os.path.join(work, name)
    context = [] if "-c" in args else ["-c", "filter"]
    cmd = [exe, "--no-std-paths", "--no-cache", "-p", PLUGIN] + context + ["-d", "float", "--format", "pfm",
                                                                          "-o", out, "--report", out + ".json"] + args
    env = dict(os.environ, OFX_PLUGIN_PATH=path)
    with open(out + ".log", "w", encoding="utf-8") as log:
        status = subprocess.run(cmd, env=env, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                timeout=600, check=False).returncode
    if status != 0:
        raise RuntimeError("%s: hostDemo exited %d (see %s.log)" % (name, status, out))
    with open(out + ".json", encoding="utf-8") as f:
        return json.load(f)


def grain_args(g: Grain) -> list[str]:
    """The -s assignments of g."""
    args = []
    for k, c in enumerate(("red", "green", "blue")):
        args += ["-s", "%sSize=%r,%r" % ((c,) + tuple(g["size"][k])), "-s", "%sIntensity=%r" % (c, g["intensity"][k])]
    return args + ["-s", "black=%r,%r,%r" % g["black"]]


def render_sample(exe: str, path: str, work: str, name: str, g: Grain, source: str = "source.pfm",
                  args: typing.Optional[list[str]] = None) -> str:
    """Renders frame 1 of Grain with g (and args) on the ramp source; returns the RGB file of its left view."""
    source = os.path.join(work, source)
    hostdemo(exe, path, work, name, ["-i", "Source=file:" + source, "--frames", "1"] + grain_args(g) + (args or []))
    return os.path.join(work, name + ".1l.pfm")


def analyze(exe: str, path: str, work: str, name: str, sample: typing.Optional[str], clean: typing.Optional[str],
            args: list[str]) -> dict[str, typing.Any]:
    """Presses Analyze Sample after args, with the file sample (frames 1 to 3) on Sample and the -i spec clean
    (CLEAN: the ramp; a file name in work: that file) on SampleClean, none if None; returns the report (no render:
    --query)."""
    source = os.path.join(work, "source.pfm")
    if clean == CLEAN:
        clean = "file:%s~1,3" % source
    elif clean and os.path.exists(os.path.join(work, clean)):
        clean = "file:%s~1,3" % os.path.join(work, clean)
    inputs = ["-i", "Source=file:" + source]  # (hostDemo connects the optional inputs not given to its pattern)
    inputs += ["-i", ("Sample=file:%s~1,3" % sample) if sample else "Sample=none"]
    inputs += ["-i", "SampleClean=" + (clean if clean else "none")]
    return hostdemo(exe, path, work, name, ["--query", "--frames", "1"] + inputs + args + ["-s", "analyzeSample"])


def messages(report: dict[str, typing.Any]) -> list[tuple[str, str]]:
    """The (type, text) of the plug-in's messages."""
    return [(m["type"], m["text"]) for m in report["messages"]]


def check_fit(report: dict[str, typing.Any], g: Grain, tolerances: tuple[float, float, float], sign: tuple[int, int, int],
              failures: list[str], case: str) -> None:
    """The params that the fit set are g's within tolerances (red's size times sign)."""
    p = {n: v["value"] for n, v in report["params"].items()}
    errors = [0., 0., 0.]
    for k, c in enumerate(("red", "green", "blue")):
        size = p[c + "Size"]
        s = sign[k]
        errors[0] = max(errors[0], abs(size[0] / (s * g["size"][k][0]) - 1.), abs(size[1] / (s * g["size"][k][1]) - 1.))
        errors[1] = max(errors[1], abs(p[c + "Intensity"] / g["intensity"][k] - 1.))
        errors[2] = max(errors[2], abs(p["black"][k] - g["black"][k]))
    print("%s: size %.4f, intensity %.4f (relative), black %.5f; tolerances %s" % (case, errors[0], errors[1], errors[2],
                                                                                  tolerances))
    for what, e, t in zip(("size", "intensity", "black"), errors, tolerances):
        if not e <= t:
            failures.append("%s: %s error %.4g > %g" % (case, what, e, t))
    if p["presets"] != PRESET_OTHER:
        failures.append("%s: Presets is %r, not Other" % (case, p["presets"]))


def check_message(report: dict[str, typing.Any], kind: str, texts: list[str], failures: list[str], case: str) -> None:
    """The plug-in sent one message, of kind, that contains each of texts."""
    m = messages(report)
    print("%s: %s" % (case, m))
    if len(m) != 1 or m[0][0] != kind or not all(t in m[0][1] for t in texts):
        failures.append("%s: messages %r, expected one %s with %r" % (case, m, kind, texts))


def main(argv: list[str]) -> int:
    """Runs the cases; returns the exit status (1 if one fails)."""
    exe, path = argv[1], argv[2]
    work = argv[3] if len(argv) > 3 else tempfile.mkdtemp(prefix="grain_analyze.")
    os.makedirs(work, exist_ok=True)
    write_source(os.path.join(work, "source.pfm"))
    failures: list[str] = []
    rect = ["-s", "bottomLeft=0,0", "-s", "size=1000,1000"]  # the whole image (analyzeSample() crops)

    g = {"size": ((4., 5.), (5., 5.), (6., 6.)), "intensity": (0.3, 0.35, 0.4), "black": (0.02, 0.01, 0.)}
    sample = render_sample(exe, path, work, "sample", g)
    r = analyze(exe, path, work, "clean", sample, CLEAN, rect + ["-s", "redSize=-1,-1", "-s", "sampleFrameRange=1,2"])
    check_fit(r, g, TOLERANCES, (-1, 1, 1), failures, "clean source")
    check_message(r, "OfxMessageMessage", ["Analyze Sample measured ", " pixels in 2 frames (frames 1 to 2), at ",
                                               "and set the sizes, the intensities and Black."], failures, "clean source")

    r = analyze(exe, path, work, "localmean", sample, None, rect + ["-s", "sampleFrameRange=1,1"])
    check_fit(r, g, TOLERANCES_LOCAL_MEAN, (1, 1, 1), failures, "local mean")
    check_message(r, "OfxMessageMessage",
                  ["in 1 frame (frame 1)", "Without Sample Clean, the levels are estimated by a local mean"],
                  failures, "local mean")

    # one octave, then near the limit: the grain is square in canonical units, so its size along y, in pixels,
    # decides (2 pixels or less: one octave); 1.9 and 1.95 are drawn with one octave, 2.1 with two
    for case, sizes in (("one octave", (1.5, 1.6, 1.8)), ("sizes near 2 pixels", (1.9, 1.95, 2.1))):
        fine = {"size": tuple((v, v) for v in sizes), "intensity": (0.3, 0.35, 0.4), "black": (0.02, 0.01, 0.)}
        sample = render_sample(exe, path, work, "sample-" + case.replace(" ", "-"), fine)
        r = analyze(exe, path, work, case.replace(" ", "-"), sample, CLEAN, rect + ["-s", "sampleFrameRange=1,1"])
        check_fit(r, fine, TOLERANCES, (1, 1, 1), failures, case)

    # an RGB Source with an RGBA Sample (general context): the Output stays RGB, as the Source
    r = hostdemo(exe, path, work, "rgb-source", ["-c", "general", "--frames", "1", "-i",
                                                 "Source=file:%s#rgb" % os.path.join(work, "source.pfm"),
                                                 "-i", "Sample=file:%s" % sample, "-i", "SampleClean=none",
                                                 "-s", "maskGrain=0"])
    out = r["clipPreferences"]["clips"]["Output"]["components"]
    print("RGB Source, RGBA Sample: Output %s" % out)
    if out != "OfxImageComponentRGB" or not r["ok"]:
        failures.append("RGB Source, RGBA Sample: Output %s, ok %r" % (out, r["ok"]))

    # an unpremultiplied Source with a premultiplied Sample: the Output is unpremultiplied, as the Source
    r = hostdemo(exe, path, work, "premult", ["-c", "general", "--query", "--frames", "1", "-i",
                                              "Source=file:%s#unpremult#rgba" % os.path.join(work, "source.pfm"),
                                              "-i", "Sample=file:%s#premult#rgba" % sample, "-i", "SampleClean=none"])
    out = r["clipPreferences"]["outputPremultiplication"]
    print("unpremultiplied Source, premultiplied Sample: Output %s" % out)
    if out != "OfxImageAlphaUnPremultiplied":
        failures.append("unpremultiplied Source, premultiplied Sample: Output %s" % out)

    # green without signal: its grain is its Black alone; blue has no grain, without signal (its clean plate is 0) or
    # with it (a ramp); Minimum is below the grain, so that nothing is clamped. Blue's Size is kept.
    low = ["-s", "minimum=-1,-1,-1"]
    for case, blue_gain, blue in (("no signal", 0., (0.4, 0.)), ("no grain with signal", 1., (0., 0.))):
        name = case.replace(" ", "-")
        write_source(os.path.join(work, name + ".pfm"), (1., 0., blue_gain))
        g = {"size": ((4., 5.), (5., 5.), (6., 6.)), "intensity": (0.3, 0.35, blue[0]), "black": (0.02, 0.01, blue[1])}
        s = render_sample(exe, path, work, "sample-" + name, g, name + ".pfm", low)
        r = analyze(exe, path, work, name, s, name + ".pfm",
                    rect + low + ["-s", "blueSize=7,7", "-s", "sampleFrameRange=1,1"])
        p = {n: v["value"] for n, v in r["params"].items()}
        errors = (max(abs(p["redSize"][i] / g["size"][0][i] - 1.) for i in range(2)),
                  abs(p["redIntensity"] / g["intensity"][0] - 1.), abs(p["black"][0] - g["black"][0]))
        print("%s: red size %.4f, intensity %.4f, black %.5f; green %r, %r; blue %r, %r, %r" % (
            (case,) + errors + (p["greenIntensity"], p["black"][1], p["blueIntensity"], p["black"][2], p["blueSize"])))
        if not all(e <= t for e, t in zip(errors, TOLERANCES)):
            failures.append("%s: red errors %r > %r" % (case, errors, TOLERANCES))
        # green's Black: measured within 1e-4 of 0.01
        if p["greenIntensity"] != 0. or not abs(p["black"][1] - g["black"][1]) <= 0.0005:
            failures.append("%s: green Intensity %r, Black %r" % (case, p["greenIntensity"], p["black"][1]))
        if p["blueIntensity"] != 0. or p["black"][2] != 0. or p["blueSize"] != [7., 7.]:
            failures.append("%s: blue Intensity %r, Black %r, Size %r" % (case, p["blueIntensity"], p["black"][2],
                                                                         p["blueSize"]))
        check_message(r, "OfxMessageMessage", ["The sample is black (no signal) in green",
                                               "The sample has no grain in blue: Intensity and Black are set to 0"],
                      failures, case)
        for text in ("finer than the sample can resolve", "single brightness level"):
            if any(text in t for _, t in messages(r)):
                failures.append("%s: blue's kept Size is reported as %r" % (case, text))

    # red's grain stronger in the shadows (a negative Intensity), its amplitude c Intensity + Black still above 0
    # over the levels: the fit has no sign constraint there (nonNegativeAmplitude), so red comes back too, and the
    # message has no sentence about it. (The bound itself, and its sentence, are SupportExt's, tested there: the
    # grain of a plate measures an amplitude of at least 0 at every level, whose free line is rarely below 0.)
    g = {"size": ((4., 4.), (5., 5.), (6., 6.)), "intensity": (-0.1, 0.35, 0.4), "black": (0.08, 0.01, 0.)}
    s = render_sample(exe, path, work, "sample-shadows", g)
    r = analyze(exe, path, work, "shadows", s, CLEAN, rect + ["-s", "sampleFrameRange=1,1"])
    p = {n: v["value"] for n, v in r["params"].items()}
    print("shadows: red Intensity %r, Black %r" % (p["redIntensity"], p["black"][0]))
    for k, c in enumerate(("red", "green", "blue")):
        if not (abs(p[c + "Intensity"] / g["intensity"][k] - 1.) <= TOLERANCES[1] and
                abs(p["black"][k] - g["black"][k]) <= TOLERANCES[2]):
            failures.append("shadows: %s Intensity %r, Black %r" % (c, p[c + "Intensity"], p["black"][k]))
    check_message(r, "OfxMessageMessage", ["and set the sizes, the intensities and Black."], failures, "shadows")
    for text in ("doesn't get stronger", "amplitude"):
        if any(text in t for _, t in messages(r)):
            failures.append("shadows: the message has %r" % text)

    # the errors and the warning set nothing
    source = os.path.join(work, "source.pfm")
    for case, s, clean, args, kind, text in (
            ("no Sample", None, CLEAN, rect, "OfxMessageError", "connect the Sample input"),
            ("too small", sample, CLEAN, ["-s", "bottomLeft=0,0", "-s", "size=8,8"], "OfxMessageError", "too small"),
            # checked before the model is built (checkSampleRequest())
            ("outside the image", sample, CLEAN, ["-s", "bottomLeft=2000,2000", "-s", "size=64,64"], "OfxMessageError",
             "the sample rectangle is outside the Sample input's image"),
            ("no grain", source, CLEAN, rect + ["-s", "sampleFrameRange=1,1"], "OfxMessageError",
             "the sample has no grain"),
            # a clean plate that doesn't match the sample: the ramp counts as grain, at the coarse end of the lookup
            ("mismatched clean plate", sample, "solid:0.3,0,0,1~1,3", rect + ["-s", "sampleFrameRange=1,1"],
             "OfxMessageWarning", "coarser than any real grain")):
        r = analyze(exe, path, work, case.replace(" ", "-"), s, clean, args)
        check_message(r, kind, ["Analyze Sample: ", text], failures, case)
        if r["params"]["presets"]["value"] != 0 or r["params"]["redIntensity"]["value"] != 0.416:
            failures.append("%s: params set" % case)

    if failures:
        print("FAILED: " + "; ".join(failures))
        return 1
    print("all checks pass")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
