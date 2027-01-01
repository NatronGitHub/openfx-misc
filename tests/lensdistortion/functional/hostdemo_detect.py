# SPDX-License-Identifier: GPL-2.0-or-later
"""functional_lensdistortion_detect: Detect, Find Lines and Snap to Edge of LensDistortion, through the plug-in, in hostDemo.

Usage: hostdemo_detect.py HOSTDEMO PLUGIN_DIRECTORY WORK_DIRECTORY

Draws charts and a street with straight edges, in linear light, and lets LensDistortion distort them with a known lens.
The result goes to a new instance as its Source, where Detect then Solve, or Find Lines, must find the lens: its STMap is
compared with that of the known one. Lines along the walls and the roofs of the street, clicked with an error of a pixel,
must give a better lens after Snap to Edge than before. The other cases are the frames that are read, a byte image, the lines that are
replaced or kept, and the errors, which must leave the parameters as they were.

Prints one line per measurement and one per failed check, and exits with 0 if all passed.
"""
import array
import json
import math
import os
import random
import struct
import subprocess
import sys
import typing

PLUGIN = "net.sf.openfx.LensDistortion"
W, H = 720, 576
LENS = {"k1": [-0.1], "k2": [0.02], "center": [0.04, -0.03]}
HAND = " F 0 H 3 10 20.5 30 40 50 60"  # a line drawn by hand on the frame 0, ignored by Solve for its error alone
CHARTS = {"checkerboard": 0, "dots": 1, "lines": 2}
PAR = 768. / W  # the pixel aspect ratio of hostDemo's default format
HORIZON = 190.
# left, right, their heights on the left and on the right above the horizon, the shade
BUILDINGS = ((15., 250., 350., 240., 0.12), (262., 455., 190., 180., 0.45), (470., 708., 230., 345., 0.2))

Image = list[array.array]  # rows of one channel, from the bottom


def chart(kind: str) -> Image:
    """A chart, a little rotated, with a mark every 48 pixels."""
    step, cos, sin = 48., math.cos(0.03), math.sin(0.03)
    rows = []
    for y in range(H):
        row = array.array("f")
        for x in range(W):
            dx, dy = x + 0.5 - W / 2., y + 0.5 - H / 2.
            u, v = (cos * dx + sin * dy) / step, (cos * dy - sin * dx) / step
            if kind == "checkerboard":
                # the distance to the nearest sides, along each axis, with the sign of the square
                a = (abs((u / 2.) % 1. - 0.5) - 0.25) * 2. * step
                b = (abs((v / 2.) % 1. - 0.5) - 0.25) * 2. * step
                ink = 0.5 + 2. * max(-0.5, min(0.5, a)) * max(-0.5, min(0.5, b))
            else:
                a, b = (u % 1. - 0.5) * step, (v % 1. - 0.5) * step
                d = 10. - math.hypot(a, b) if kind == "dots" else 2. - min(abs(a), abs(b))
                ink = max(0., min(1., d + 0.5))
            row.append(0.6 - 0.55 * ink)
        rows.append(row)
    return rows


def on_facade(building: tuple[float, ...], s: float, t: float) -> tuple[float, float]:
    """A position in the street: s goes from 0 on the left of the building to 1 on its right, and t from 0 to 1 at its roof."""
    x1, x2, h1, h2 = building[:4]
    return x1 + s * (x2 - x1), HORIZON + (h1 + s * (h2 - h1)) * (1.4 * t - 0.4)


def street() -> Image:
    """Buildings in perspective with their windows, round trees and clouds, and grain."""
    rows = [array.array("f", [0.3 + 0.5 * y / H] * W) for y in range(H)]
    rng = random.Random(1)

    def blend(x1: float, y1: float, x2: float, y2: float, shade: float, inside: typing.Callable[[float, float], float]) -> None:
        for y in range(max(0, int(y1) - 1), min(H, int(y2) + 2)):
            for x in range(max(0, int(x1) - 1), min(W, int(x2) + 2)):
                c = max(0., min(1., inside(x + 0.5, y + 0.5) + 0.5))
                if c > 0.:
                    rows[y][x] += c * (shade - rows[y][x])

    def quad(p: list[tuple[float, float]], shade: float) -> None:  # counterclockwise
        sides = []
        for (ax, ay), (bx, by) in zip(p, p[1:] + p[:1]):
            n = math.hypot(bx - ax, by - ay)
            sides.append(((ay - by) / n, (bx - ax) / n, (by * ax - bx * ay) / n))
        xs, ys = zip(*p)
        blend(min(xs), min(ys), max(xs), max(ys), shade, lambda x, y: min(a * x + b * y + c for a, b, c in sides))

    def disk(cx: float, cy: float, r: float, shade: float) -> None:
        blend(cx - r, cy - r, cx + r, cy + r, shade, lambda x, y: r - math.hypot(x - cx, y - cy))

    for _ in range(8):
        disk(rng.uniform(0., W), rng.uniform(470., H), rng.uniform(15., 40.), 0.9)
    for building in BUILDINGS:
        shade = building[4]

        def at(s: float, t: float) -> tuple[float, float]:
            return on_facade(building, s, t)
        quad([at(0., 0.), at(1., 0.), at(1., 1.), at(0., 1.)], shade)
        for i in range(4):  # rows of windows, as long as the building
            quad([at(0.06, 0.18 + 0.2 * i), at(0.94, 0.18 + 0.2 * i), at(0.94, 0.29 + 0.2 * i), at(0.06, 0.29 + 0.2 * i)],
                 0.05 if shade > 0.15 else 0.5)
    for _ in range(25):
        disk(rng.uniform(0., W), rng.uniform(0., 90.), rng.uniform(6., 25.), rng.uniform(0.03, 0.2))
    for row in rows:
        for x in range(W):
            row[x] = max(0., row[x] * (1. + rng.gauss(0., 0.01)))
    return rows


def write_pfm(path: str, rows: Image) -> None:
    """Writes a grey RGB image."""
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1.0\n" % (W, H))
        for row in rows:
            rgb = array.array("f", bytes(12 * W))
            for c in range(3):
                rgb[c::3] = row
            f.write(struct.pack("<%df" % len(rgb), *rgb))


def add_letterbox(source: str, target: str, height: int) -> None:
    """Copies an RGB image, with black bars of this height at the bottom and at the top."""
    with open(source, "rb") as f:
        header = b"".join(f.readline() for _ in range(3))
        data = f.read()
    bar = bytes(12 * int(header.split()[1]) * height)
    with open(target, "wb") as f:
        f.write(header + bar + data[len(bar):-len(bar)] + bar)


def settings(values: dict[str, list[float]]) -> list[str]:
    """The arguments that set parameters."""
    return [a for name, v in values.items() for a in ("-s", name + "=" + ",".join(map(repr, v)))]


class Test:
    """Runs hostDemo, and counts the failed checks."""

    def __init__(self, exe: str, path: str, work: str) -> None:
        self.exe, self.path, self.work, self.failures = exe, path, work, 0

    def check(self, ok: bool, what: str) -> None:
        """Counts and prints a failure."""
        if not ok:
            print("FAIL " + what)
            self.failures += 1

    def run(self, name: str, source: str, args: list[str], depth: str = "float") -> dict[str, typing.Any]:
        """Renders the frame 0 of LensDistortion with args; returns the report."""
        out = os.path.join(self.work, name)
        cmd = [self.exe, "--no-std-paths", "--no-cache", "-p", PLUGIN, "-c", "general", "-d", depth, "--format", "pfm", "-o", out,
               "--report", out + ".json", "--frames", "0", "-i", "Source=" + source, "-i", "Mask=none"] + args
        with open(out + ".log", "w", encoding="utf-8") as log:
            status = subprocess.run(cmd, env=dict(os.environ, OFX_PLUGIN_PATH=self.path), stdin=subprocess.DEVNULL, stdout=log,
                                    stderr=subprocess.STDOUT, timeout=600, check=False).returncode
        if status != 0:
            raise RuntimeError("%s: hostDemo exited %d (see %s.log)" % (name, status, out))
        with open(out + ".json", encoding="utf-8") as f:
            return json.load(f)

    def source_positions(self, name: str, lens: dict[str, list[float]]) -> list[tuple[float, float]]:
        """The STMap of a lens: the position in the source, in pixels, of each pixel of the W x H corrected image."""
        report = self.run(name, "ramp", ["-s", "outputMode=STMap"] + settings(lens))
        output = report["renders"][0]["output"]
        x1, y1, x2, y2 = output["bounds"]
        self.check((x1, y1, x2, y2) == (0, 0, W, H), "%s: the bounds of the STMap: %r" % (name, output["bounds"]))
        with open(output["files"][0], "rb") as f:
            for _ in range(3):
                f.readline()
            data = struct.unpack("<%df" % (3 * (x2 - x1) * (y2 - y1)), f.read())
        return [(data[i] * W, data[i + 1] * H) for i in range(0, len(data), 3)]

    def largest_distance(self, name: str, values: dict[str, list[float]]) -> float:
        """The largest distance between the STMaps of a lens and of LENS, in pixels of the source."""
        maps = [self.source_positions(name + suffix, lens) for suffix, lens in (("-true", LENS), ("-found", values))]
        return max(math.hypot(a[0] - b[0], a[1] - b[1]) for a, b in zip(*maps) if 0. < a[0] < W and 0. < a[1] < H)


def values_of(report: dict[str, typing.Any]) -> dict[str, typing.Any]:
    """The final values of the parameters."""
    return {n: v["value"] for n, v in report["params"].items()}


def messages_of(report: dict[str, typing.Any]) -> list[str]:
    """The messages to the user."""
    return [m["text"] for m in report["messages"] if m["kind"] == "message"]


def lens_of(params: dict[str, typing.Any]) -> dict[str, list[float]]:
    """The coefficients of the lens."""
    return {n: params[n] if isinstance(params[n], list) else [params[n]] for n in LENS}


def main(argv: list[str]) -> int:
    """Runs the cases; returns the exit status (1 if one fails)."""
    exe, path, work = argv[1:4]
    os.makedirs(work, exist_ok=True)
    t = Test(exe, path, work)
    sources = {}
    for name in (*CHARTS, "street", "dark"):
        scene = os.path.join(work, name + "-scene.pfm")
        rows = chart(name) if name in CHARTS else street()
        if name == "dark":  # its edges are strong enough in the square root of the image only
            rows = [array.array("f", (0.08 * v for v in row)) for row in rows]
        write_pfm(scene, rows)
        report = t.run(name, "file:" + scene, ["-s", "direction=Distort"] + settings(LENS))
        output = report["renders"][0]["output"]
        # the distorted image is smaller than the scene, and doesn't start at its corner
        sources[name] = "file:%s@%d,%d" % (output["files"][0], *output["bounds"][:2])
        if name == "street":
            path_with_bars = os.path.join(work, "letterbox.pfm")
            add_letterbox(output["files"][0], path_with_bars, 50)
            sources["letterbox"] = "file:%s@%d,%d" % (path_with_bars, *output["bounds"][:2])

    lens_format = ["-s", "extent=Project"]  # of the lens, as for the scene: the default is the source's
    hand = lens_format + ["-s", "analysisLines=1" + HAND]
    cases = {name: (name, "float", ["-s", "analysisChart=%d" % k, "-s", "analysisDetect", "-s", "analysisSolve"], 0.2)
             for name, k in CHARTS.items()}
    cases["byte"] = ("checkerboard", "byte", ["-s", "analysisDetect", "-s", "analysisSolve"], 0.2)
    cases["spacing"] = ("dots", "float", ["-s", "analysisChart=1", "-s", "analysisSpacing=45", "-s", "analysisDetect", "-s", "analysisSolve"], 0.2)
    # The largest distance also counts what lines can't see, such as a small change of perspective, so it is several times
    # the error of the distortion. This bound is for this street: another good set of lines may be over it
    for name in ("street", "dark", "letterbox"):
        cases[name] = (name, "float", ["-s", "analysisFindLines"], 2.)
    for name, (source, depth, args, bound) in cases.items():
        report = t.run(name + "-analysis", sources[source], lens_format + args, depth)
        params = values_of(report)
        error = t.largest_distance(name, lens_of(params))
        lines = params["analysisLines"].count(" D ")
        print("%s: %s; %d lines; K1 %.4f, K2 %.4f, largest distance %.3f px" % (name, params["analysisResult"], lines, params["k1"], params["k2"], error))
        t.check(not messages_of(report), "%s: %r" % (name, messages_of(report)))
        t.check(lines >= 15, "%s: %d lines" % (name, lines))
        t.check(error <= bound, "%s: largest distance" % name)
        progress = report["progress"]
        t.check(len(progress) == 1 and progress[0]["ends"] == 1, "%s: one progress bar, which ends: %r" % (name, progress))

    # Lines along the walls, the roofs and the tops of the windows, as a user clicks them on the distorted image, with an
    # error of a pixel along each axis: Snap to Edge makes the lens that Solve finds better. The walls are clicked above
    # the trees, where they have an edge: a point without one stays, and its error then counts as much as before
    position = t.source_positions("true", LENS)
    rng = random.Random(0)
    clicked = "1 F 0"
    for building in BUILDINGS:
        for ends in (((0., 0.42), (0., 0.97)), ((1., 0.42), (1., 0.97)), ((0.03, 1.), (0.97, 1.)),
                     *(((0.08, 0.29 + 0.2 * i), (0.92, 0.29 + 0.2 * i)) for i in range(4))):
            clicked += " H 7"
            for i in range(7):
                x, y = on_facade(building, *(a + i / 6. * (b - a) for a, b in zip(*ends)))
                dx, dy = position[int(y) * W + int(x)]  # of the center of this pixel, which is at most 0.7 pixel away
                dx, dy = dx + x - int(x) - 0.5, dy + y - int(y) - 0.5
                clicked += " %.3f %.3f" % ((dx + rng.gauss(0., 1.)) * PAR, dy + rng.gauss(0., 1.))
    distances = {}
    for name, args in (("clicked", []), ("snapped", ["-s", "analysisSnap"])):
        report = t.run(name + "-analysis", sources["street"], lens_format + ["-s", "analysisLines=" + clicked] + args + ["-s", "analysisSolve"])
        params = values_of(report)
        distances[name] = t.largest_distance(name, lens_of(params))
        print("%s: %s; K1 %.4f, K2 %.4f, largest distance %.3f px" % (name, params["analysisResult"], params["k1"], params["k2"], distances[name]))
        t.check(not messages_of(report), "%s: %r" % (name, messages_of(report)))
    t.check(distances["snapped"] <= 1.5 and distances["clicked"] > 3., "Snap to Edge makes the lens better")

    # the frames 0, 3 and 6 of a source that ends at 8; their lines replace the detected ones only
    args = hand + ["-s", "analysisFrames=1", "-s", "analysisFrameStep=3", "-s", "analysisDetect"]
    once = values_of(t.run("frames", sources["checkerboard"] + "~0,8", args))
    print("frames: " + once["analysisResult"])
    t.check(once["analysisResult"].endswith(" lines on 3 frames."), "the frames read: " + once["analysisResult"])
    t.check(all(once["analysisLines"].count(" F %d " % f) == 1 for f in (0, 3, 6)), "lines on the frames 0, 3 and 6")
    t.check(once["analysisLines"].startswith("1" + HAND + " "), "the line drawn by hand is kept: " + once["analysisLines"][:60])
    t.check(once["k1"] == 0. and once["analysisError"] == 0., "Detect doesn't solve")
    twice = values_of(t.run("frames-again", sources["checkerboard"] + "~0,8", args + ["-s", "analysisDetect"]))
    t.check(twice["analysisLines"] == once["analysisLines"], "Detect again gives the same lines, once")

    # errors: one message, and nothing changes
    for name, source, args, text in (
            ("no chart", "solid:0.5,0.5,0.5,1", ["-s", "analysisDetect"], "Detect: no chart found"),
            ("wrong spacing", sources["checkerboard"], ["-s", "analysisSpacing=200", "-s", "analysisDetect"], "Detect: no chart found"),
            ("no edges", "ramp", ["-s", "analysisFindLines"], "Find Lines: not enough straight edges found"),
            ("no source", "none", ["-s", "analysisDetect"], "Detect: connect the source"),
            ("no edge to snap to", "ramp", ["-s", "analysisSnap"], "Snap to Edge: no clear edge near the points"),
            ("no source to snap to", "none", ["-s", "analysisSnap"], "Snap to Edge: connect the source"),
            ("no source for the lines", "none", ["-s", "analysisFindLines"], "Find Lines: connect the source"),
            ("empty source", "rod:0,0,0,0", ["-s", "analysisDetect"], "Detect: the source has no image")):
        report = t.run(name.replace(" ", "-"), source, hand + ["-s", "k1=0.01"] + args)
        params, messages = values_of(report), messages_of(report)
        t.check(len(messages) == 1 and messages[0].startswith(text), "%s: the message: %r" % (name, messages))
        t.check(params["analysisLines"] == "1" + HAND and params["k1"] == 0.01 and params["analysisResult"] == "", name + ": nothing changes")
    print("functional_lensdistortion_detect: %d failed" % t.failures)
    return 1 if t.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
