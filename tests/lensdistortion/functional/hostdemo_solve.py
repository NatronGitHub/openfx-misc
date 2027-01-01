# SPDX-License-Identifier: GPL-2.0-or-later
"""LensDistortion's Solve on hostDemo: from the lines of a render to the lens that made it.

Usage: hostdemo_solve.py HOSTDEMO PLUGIN_PATH WORKDIR

The source is hostDemo's PAL project, 720 x 576 pixels with a pixel aspect ratio of 16/15.

1. LensDistortion with a known lens renders its STMap for Undistort: at each pixel of the corrected image, the position
   that it shows in the original one. Read along straight lines, it gives the curves that things straight in the scene
   follow in the original image, as a user would draw them.
2. A new instance gets them in analysisLines, in canonical coordinates, and Solve is pressed (-s analysisSolve). It
   must give the known lens back, for each model, and its STMap must be the first one's: the render uses the coefficients
   that Solve sets.

So a mistake in the units (the pixel aspect ratio, the half pixel of the pixel centers, the format) or in the direction of
the map between the overlay's lines, the solver and the render fails here. Needs only the Python standard library.
HOSTDEMO is openfx's hostDemo; PLUGIN_PATH holds the bundle of LensDistortion. Exits 1 if a check fails.
"""

import json
import os
import struct
import subprocess
import sys
import typing

PLUGIN = "net.sf.openfx.LensDistortion"
W, H = 720, 576
PAR = 16. / 15.
POINTS = 9  # of each line
# the ends of the lines, in the corrected image, as fractions of its bounds
LINES = ((0.05, 0.06, 0.95, 0.06), (0.05, 0.94, 0.95, 0.9), (0.05, 0.05, 0.08, 0.95), (0.95, 0.05, 0.93, 0.95),
         (0.05, 0.3, 0.7, 0.95), (0.3, 0.05, 0.95, 0.7), (0.05, 0.7, 0.7, 0.05), (0.3, 0.95, 0.95, 0.3),
         (0.05, 0.3, 0.95, 0.35), (0.05, 0.7, 0.95, 0.65), (0.3, 0.05, 0.32, 0.95), (0.7, 0.05, 0.65, 0.95))
# the largest error of a coefficient: the text of the lines has 3 decimals, and the STMap is float
TOLERANCE = 1e-3
# the largest difference of the STMaps, in pixels
MAP_TOLERANCE = 0.05


class Case(typing.NamedTuple):
    """A lens: the option of Model, the parameters that Solve must find, and those that the user sets before."""
    model: int
    coefficients: dict[str, list[float]]
    known: dict[str, list[float]] = {}


OFFSETS = {"tde4_lens_center_offset_x_cm": [0.02], "tde4_lens_center_offset_y_cm": [-0.015]}
CAMERA = {"tde4_focal_length_cm": [1.2], "tde4_filmback_width_cm": [0.9]}
ANAMORPHIC4 = {"tde4_Cx02_Degree_2": [0.05], "tde4_Cy02_Degree_2": [0.03], "tde4_Cx22_Degree_2": [0.01],
               "tde4_Cy22_Degree_2": [-0.01], "tde4_Cx04_Degree_4": [0.01], "tde4_Cy04_Degree_4": [0.01],
               "tde4_Cx24_Degree_4": [0.005], "tde4_Cy24_Degree_4": [-0.004], "tde4_Cx44_Degree_4": [0.003],
               "tde4_Cy44_Degree_4": [0.002]}
CASES = {
    "spherical": Case(0, {"k1": [0.07], "k2": [0.02], "center": [0.03, -0.02]}, {"lens": [0]}),
    "anamorphic": Case(0, {"k1": [0.06], "k2": [0.02], "asymmetricDistortion": [0.02, -0.01], "center": [0.03, 0.02]},
                       {"lens": [1], "anamorphicSqueeze": [1.5], "anamorphicTwist": [3.]}),
    "pfbarrel": Case(1, {"pfC3": [0.06], "pfC5": [0.01], "pfP": [0.52, 0.47]}, {"pfSqueeze": [1.2]}),
    "classic": Case(2, {"tde4_Distortion": [0.05], "tde4_Curvature_X": [0.01], "tde4_Curvature_Y": [-0.01],
                        "tde4_Quartic_Distortion": [0.02], **OFFSETS}, CAMERA),
    "anamorphic6": Case(3, {**ANAMORPHIC4, "tde4_Cx06_Degree_6": [0.003], "tde4_Cy66_Degree_6": [0.002], **OFFSETS}, CAMERA),
    "fisheye": Case(4, {"tde4_Distortion_Degree_2": [-0.03], "tde4_Quartic_Distortion_Degree_4": [0.01], **OFFSETS}, CAMERA),
    "standard": Case(5, {"tde4_Distortion_Degree_2": [0.05], "tde4_U_Degree_2": [0.01], "tde4_V_Degree_2": [-0.008],
                         "tde4_Quartic_Distortion_Degree_4": [0.02], "tde4_U_Degree_4": [0.004], "tde4_V_Degree_4": [0.003]},
                     CAMERA),
    "anamorphic4": Case(6, {**ANAMORPHIC4, **OFFSETS}, {**CAMERA, "tde4_Lens_Rotation": [2.]}),
    "panotools": Case(7, {"pt_a": [0.005], "pt_b": [-0.03], "pt_c": [0.005], "pt_d": [12.], "pt_e": [-8.]}),
}


def hostdemo(exe: str, path: str, work: str, name: str, args: list[str]) -> dict[str, typing.Any]:
    """Renders the STMap of LensDistortion at the frame 0 with args; returns the report."""
    out = os.path.join(work, name)
    cmd = [exe, "--no-std-paths", "--no-cache", "-p", PLUGIN, "-c", "general", "-d", "float", "--format", "pfm", "-o", out,
           "--report", out + ".json", "--frames", "0", "-i", "Source=ramp", "-i", "Mask=none",
           "-s", "outputMode=STMap"] + args
    with open(out + ".log", "w", encoding="utf-8") as log:
        status = subprocess.run(cmd, env=dict(os.environ, OFX_PLUGIN_PATH=path), stdin=subprocess.DEVNULL, stdout=log,
                                stderr=subprocess.STDOUT, timeout=300, check=False).returncode
    if status != 0:
        raise RuntimeError("%s: hostDemo exited %d (see %s.log)" % (name, status, out))
    with open(out + ".json", encoding="utf-8") as f:
        return json.load(f)


class Map(typing.NamedTuple):
    """An STMap: the position in the source of each pixel of bounds (x1, y1, x2, y2), in pixels, bottom row first."""
    bounds: list[int]
    positions: list[tuple[float, float]]


def read_map(report: dict[str, typing.Any]) -> Map:
    """The STMap of a render."""
    output = report["renders"][0]["output"]
    x1, y1, x2, y2 = output["bounds"]
    with open(output["files"][0], "rb") as f:
        header = [f.readline().split() for _ in range(3)]
        if header[:2] != [[b"PF"], [b"%d" % (x2 - x1), b"%d" % (y2 - y1)]]:
            raise RuntimeError("%s: unexpected image %r" % (output["files"][0], header))
        data = struct.unpack("<%df" % (3 * (x2 - x1) * (y2 - y1)), f.read())
    return Map(output["bounds"], [(data[i] * W, data[i + 1] * H) for i in range(0, len(data), 3)])


def lines_text(stmap: Map) -> str:
    """The lines on the frame 0, in the form of analysisLines."""
    left, bottom, right, top = stmap.bounds
    width, height = right - left, top - bottom
    text = "1 F 0"
    for x1, y1, x2, y2 in LINES:
        text += " H %d" % POINTS
        for i in range(POINTS):
            t = i / (POINTS - 1.)
            # between the four pixel centers around the point
            x, y = width * (x1 + t * (x2 - x1)) - 0.5, height * (y1 + t * (y2 - y1)) - 0.5
            c, r = int(x), int(y)
            p = [0., 0.]
            for dc, dr in ((0, 0), (1, 0), (0, 1), (1, 1)):
                weight = (x - c if dc else c + 1 - x) * (y - r if dr else r + 1 - y)
                for k in (0, 1):
                    p[k] += weight * stmap.positions[(r + dr) * width + c + dc][k]
            text += " %.3f %.3f" % (p[0] * PAR, p[1])
    return text


def settings(values: dict[str, list[float]]) -> list[str]:
    """The arguments that set parameters."""
    return [a for name, v in values.items() for a in ("-s", name + "=" + ",".join(map(repr, v)))]


def main(argv: list[str]) -> int:
    """Runs the cases; returns the exit status (1 if one fails)."""
    exe, path, work = argv[1:4]
    os.makedirs(work, exist_ok=True)
    failures = 0
    for name, case in CASES.items():
        known = ["-s", "model=%d" % case.model] + settings(case.known)
        stmap = read_map(hostdemo(exe, path, work, name, known + settings(case.coefficients)))
        report = hostdemo(exe, path, work, name + "-solved", known + ["-s", "analysisLines=" + lines_text(stmap), "-s", "analysisSolve"])
        params = {n: v["value"] for n, v in report["params"].items()}
        print("%s: %s; messages %r" % (name, params["analysisResult"], [m["text"] for m in report["messages"] if m["kind"] == "message"]))
        for n, expected in case.coefficients.items():
            values = params[n] if isinstance(params[n], list) else [params[n]]
            error = max(abs(a - b) for a, b in zip(values, expected))
            print("%s: %s %r, expected %r" % (name, n, values, expected))
            if not error <= TOLERANCE * max(1., *map(abs, expected)):  # relative for a center in pixels
                print("FAIL %s: %s is off by %g" % (name, n, error))
                failures += 1
        solved = read_map(report)
        difference = max(max(abs(a[0] - b[0]), abs(a[1] - b[1])) for a, b in zip(stmap.positions, solved.positions)
                         if 0. < a[0] < W and 0. < a[1] < H)  # not where the map has no position, beyond its fold
        print("%s: the maps differ by at most %.4f pixels" % (name, difference))
        if solved.bounds != stmap.bounds or not difference <= MAP_TOLERANCE:
            print("FAIL %s: the solved lens renders another map" % name)
            failures += 1
    print("functional_lensdistortion_hostdemo: %d failed" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
