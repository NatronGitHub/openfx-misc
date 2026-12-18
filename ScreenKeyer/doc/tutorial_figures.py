#!/usr/bin/env python3
# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
# (C) 2018-2026 The Natron Developers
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
"""Makes the figures of ScreenKeyer-tutorial.md, in ScreenKeyer/doc/tutorial (or --out).

Each figure is rendered headless: ScreenKeyer runs in openfx's hostDemo on a Tears of Steel plate and writes a float
PFM image, and OpenImageIO's oiiotool crops and scales the renders, encodes them in sRGB, places them side by side
on a grey canvas and writes the figure: a JPEG (quality 88) for the photographic figures, a true-colour PNG for the
mattes and the Status views. No figure is larger than 960 by 540 pixels.

Requirements: Python 3.9 or later (standard library only), oiiotool, GNU timeout (gtimeout from MacPorts'
coreutils on macOS, whose own /usr/bin/timeout also works), and a hostDemo built with openfx-misc
(-DOFX_BUILD_HOSTDEMO=ON):

    python3 -I ScreenKeyer/doc/tutorial_figures.py --plates DIR --hostdemo HOSTDEMO --plugins DIR \\
        --work DIR [--out DIR] [--only NAME,...]

--plates is a directory of the EXR plates as <shot>/<shot>_00010.exr, downloaded from
https://media.xiph.org/tearsofsteel/tearsofsteel-footage-exr/<shot>/linear_hd/<shot>_00010.exr for the shots
02_3a, 02_3c, 04_2a and 04_5a (Tears of Steel, (CC) Blender Foundation | mango.blender.org, CC BY 3.0).
--hostdemo is the hostDemo executable, or a wrapper that runs it; --plugins the directory that holds
Misc.ofx.bundle; --work a scratch directory (about 1 GB); --out the directory of the figures (default:
ScreenKeyer/doc/tutorial, next to this script).
"""

from __future__ import annotations

import argparse
import array
import os
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple, Union

PLUGIN = "net.sf.openfx.ScreenKeyer"
WIDTH, HEIGHT = 1920, 1012  # the size of the plates
FRAME = "00010"
MAX_WIDTH, MAX_HEIGHT = 960, 540  # the largest figure
GAP = 8  # the grey gap between the panels of a figure, in pixels
JPEG_QUALITY = 88
TIMEOUT = "600"  # seconds for each hostDemo or oiiotool run; timeout then sends SIGTERM
TIMEOUT_COMMAND = shutil.which("gtimeout") or "timeout"  # GNU timeout is gtimeout in MacPorts

# The View choice: its option indices.
VIEW = {
    "source": 0,
    "sourcealpha": 1,
    "screenmatte": 2,
    "insidemask": 3,
    "outsidemask": 4,
    "combinedmatte": 5,
    "status": 6,
    "intermediate": 7,
    "final": 8,
    "composite": 9,
}

Params = Dict[str, str]

# The walk-through on 02_3c, one step after the other: each step adds to the previous ones. The screen colour is the
# median of a patch of the screen above the actors (x 250 to 1450, y 20 to 170 from the top).
PICK: Params = {"screenColor": "0.027,0.25,0.056"}
GAIN: Params = {**PICK, "screenGain": "1.1"}
CLIP: Params = {**GAIN, "screenClipMin": "0.1", "screenClipMax": "0.85"}
HARD_CLIP: Params = {**GAIN, "screenClipMin": "0.3", "screenClipMax": "0.6"}
PREBLUR: Params = {**CLIP, "screenPreBlur": "1.5"}
FINAL = PREBLUR
GROW: Params = {**FINAL, "screenDilate": "1.5"}

# The other shots. Each screen colour is the median of a patch of the screen.
SCREEN_02_3A: Params = {"screenColor": "0.128,0.245,0.080"}  # x 1750 to 1900, y 100 to 500
KEY_04_2A: Params = {
    "screenColor": "0.0071,0.1824,0.0139",  # x 560 to 960, y 100 to 300
    "screenClipMin": "0.1",
    "screenClipMax": "0.9",
}
DESPOT_04_2A: Params = {**KEY_04_2A, "screenDespotWhite": "20"}
INSIDE_04_2A: Params = {**DESPOT_04_2A, "insideComponent": "1"}  # InM Component: Luminance
KEY_04_5A: Params = {
    "screenColor": "0.149,0.274,0.0875",  # x 800 to 930, y 50 to 170
    "screenClipMin": "0.15",
    "screenClipMax": "0.9",
    "screenPreBlur": "1.5",
}

# Crops, as oiiotool --cut WxH+X+Y (pixels, from the top left of the plate).
HAIR = "400x300+840+120"
HAIR_WIDE = "480x320+820+120"
CURLS = "238x160+1060+200"  # shown at twice its size
BALANCE = "720x480+300+400"
SPECKLE = "480x320+360+200"
WINDOW = "960x1012+300+0"
CURTAIN = "300x500+420+512"
HAND = "360x240+780+110"
BOTTLE = "480x320+260+500"

# The curtain of 04_2a, which belongs to the screen: the polygon of the inside mask of the tutorial's exercise, which
# keeps the curtain as if it were a green object of the foreground, drawn a few pixels inside the curtain's edge, as a
# roto shape would be; (x, y) in pixels from the top left of the plate. As in doc/tutorial/make_project.py.
CURTAIN_POLYGON = [(488.0, 536.0), (497.0, 540.0), (619.0, 1012.0), (488.0, 1012.0)]

# The background of the composites: a vertical dusk gradient (linear values).
SKY_TOP = "0.05,0.09,0.22"
SKY_BOTTOM = "0.55,0.30,0.16"

# Panel widths that fit MAX_WIDTH with their gaps.
W1 = MAX_WIDTH
W2 = (MAX_WIDTH - GAP) // 2
W3 = (MAX_WIDTH - 2 * GAP) // 3
W4 = (MAX_WIDTH - 3 * GAP) // 4


@dataclass(frozen=True)
class Render:
    """A render of ScreenKeyer.

    Attributes:
        shot: The shot whose plate is the Source input.
        params: The parameter values, by script name.
        view: The View, a key of VIEW.
        bg: Whether the background is connected to the Bg input.
        inm: Whether the curtain mask is connected to the InM input.
        despill: False for the source colour with the final matte, over the background: the Intermediate Result
            view, composited by oiiotool, which is a key without its despill.
    """

    shot: str
    params: Params
    view: str
    bg: bool = False
    inm: bool = False
    despill: bool = True


@dataclass(frozen=True)
class Plate:
    """The plate of a shot, unprocessed.

    Attributes:
        shot: The shot.
    """

    shot: str


@dataclass(frozen=True)
class Panel:
    """One panel of a figure.

    Attributes:
        image: What the panel shows.
        crop: The part of the image that it shows, as oiiotool --cut WxH+X+Y, or None for the whole image.
        width: The width of the panel in the figure, in pixels.
    """

    image: Union[Render, Plate]
    crop: Optional[str]
    width: int


@dataclass(frozen=True)
class Figure:
    """A figure of the tutorial.

    Attributes:
        name: The file name, without its extension.
        photo: True for a JPEG (photographic figures), False for a PNG (mattes and Status views).
        panels: The panels, from left to right.
    """

    name: str
    photo: bool
    panels: List[Panel] = field(default_factory=lambda: [])


def figures() -> List[Figure]:
    """Lists the figures, in the order of the tutorial.

    Returns:
        The figures.
    """
    c = "02_3c"
    return [
        Figure("02_3c-plate", True, [Panel(Plate(c), None, W1)]),
        # 800 pixels wide, so that the noisy Status view stays below 280 KB
        Figure("02_3c-status-picked", False, [Panel(Render(c, PICK, "status"), None, 800)]),
        Figure("02_3c-balance", True, [
            Panel(Plate(c), BALANCE, W3),
            Panel(Render(c, {**PICK, "screenBalance": "0"}, "screenmatte"), BALANCE, W3),
            Panel(Render(c, {**PICK, "screenBalance": "1"}, "screenmatte"), BALANCE, W3),
        ]),
        Figure("02_3c-gain-clip", False, [
            Panel(Render(c, GAIN, "status"), None, W2),
            Panel(Render(c, CLIP, "status"), None, W2),
        ]),
        Figure("02_3c-hair-clip", False, [
            Panel(Render(c, CLIP, "screenmatte"), HAIR, W3),
            Panel(Render(c, HARD_CLIP, "screenmatte"), HAIR, W3),
            Panel(Render(c, {**HARD_CLIP, "screenClipRollback": "3"}, "screenmatte"), HAIR, W3),
        ]),
        Figure("02_3c-preblur", False, [
            Panel(Render(c, CLIP, "status"), SPECKLE, W2),
            Panel(Render(c, PREBLUR, "status"), SPECKLE, W2),
        ]),
        Figure("02_3c-dilate", False, [
            Panel(Render(c, {**FINAL, "screenDilate": "-1.5"}, "screenmatte"), HAIR, W3),
            Panel(Render(c, FINAL, "screenmatte"), HAIR, W3),
            Panel(Render(c, {**FINAL, "screenSoftness": "3"}, "screenmatte"), HAIR, W3),
        ]),
        Figure("02_3c-despill", True, [
            Panel(Render(c, FINAL, "intermediate", bg=True, despill=False), HAIR_WIDE, W2),
            Panel(Render(c, FINAL, "composite", bg=True), HAIR_WIDE, W2),
        ]),
        Figure("02_3c-replace", True, [
            Panel(Render(c, {**GROW, "screenReplace": "0"}, "composite", bg=True), CURLS, W2),
            Panel(Render(c, GROW, "composite", bg=True), CURLS, W2),
        ]),
        Figure("02_3c-composite", True, [Panel(Render(c, FINAL, "composite", bg=True), None, W1)]),
        Figure("02_3a-uneven", False, [
            Panel(Render("02_3a", SCREEN_02_3A, "status"), None, W3),
            Panel(Render("02_3a", {**SCREEN_02_3A, "screenGain": "1.3"}, "status"), None, W3),
            Panel(Render("02_3a", {**SCREEN_02_3A, "shadowGain": "1.5"}, "status"), None, W3),
        ]),
        Figure("04_2a-markers", True, [
            Panel(Plate("04_2a"), WINDOW, W3),
            Panel(Render("04_2a", KEY_04_2A, "screenmatte"), WINDOW, W3),
            Panel(Render("04_2a", DESPOT_04_2A, "screenmatte"), WINDOW, W3),
        ]),
        Figure("04_2a-curtain", True, [
            Panel(Render("04_2a", DESPOT_04_2A, "composite", bg=True), CURTAIN, W4),
            Panel(Render("04_2a", INSIDE_04_2A, "status", inm=True), CURTAIN, W4),
            Panel(Render("04_2a", INSIDE_04_2A, "composite", bg=True, inm=True), CURTAIN, W4),
            Panel(Render("04_2a", {**INSIDE_04_2A, "insideReplace": "1"}, "composite", bg=True, inm=True),
                  CURTAIN, W4),
        ]),
        Figure("04_5a-motion", True, [
            Panel(Plate("04_5a"), HAND, W3),
            Panel(Render("04_5a", KEY_04_5A, "screenmatte"), HAND, W3),
            Panel(Render("04_5a", KEY_04_5A, "composite", bg=True), HAND, W3),
        ]),
        Figure("04_5a-spill", True, [
            Panel(Render("04_5a", KEY_04_5A, "intermediate", bg=True, despill=False), BOTTLE, W2),
            Panel(Render("04_5a", KEY_04_5A, "composite", bg=True), BOTTLE, W2),
        ]),
    ]


def run(cmd: List[str], env: Optional[Dict[str, str]] = None) -> None:
    """Runs a command under timeout, which stops it with SIGTERM, and exits with its output if it fails.

    Args:
        cmd: The command and its arguments.
        env: The environment, or None for this process's.
    """
    result = subprocess.run([TIMEOUT_COMMAND, "-s", "TERM", TIMEOUT, *cmd], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, env=env, check=False)
    if result.returncode != 0:
        sys.stderr.write(result.stdout)
        raise SystemExit("failed (%d): %s" % (result.returncode, " ".join(cmd)))


def crop_size(crop: Optional[str]) -> Tuple[int, int]:
    """Returns the size of a crop.

    Args:
        crop: A crop as WxH+X+Y, or None for the whole plate.

    Returns:
        The width and the height.
    """
    if crop is None:
        return WIDTH, HEIGHT
    w, h = crop.split("+")[0].split("x")
    return int(w), int(h)


def hash_text(text: str) -> int:
    """Returns a stable 32-bit FNV-1a hash of a text (Python's hash() changes from run to run).

    Args:
        text: The text.

    Returns:
        The hash.
    """
    h = 2166136261
    for b in text.encode():
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def write_pfm_grey(path: str, values: Dict[Tuple[int, int], float]) -> None:
    """Writes a plate-sized RGB PFM image, black but for some grey pixels.

    Args:
        path: The file to write.
        values: The grey level of the pixels that are not black, by (x, y) from the top left.
    """
    data = array.array("f", bytes(4 * 3 * WIDTH * HEIGHT))
    for (x, y), v in values.items():
        i = 3 * ((HEIGHT - 1 - y) * WIDTH + x)  # PFM rows are stored bottom first
        data[i] = data[i + 1] = data[i + 2] = v
    if sys.byteorder == "big":
        data.byteswap()
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1.0\n" % (WIDTH, HEIGHT))
        f.write(data.tobytes())


def polygon_coverage(polygon: List[Tuple[float, float]], n: int = 4) -> Dict[Tuple[int, int], float]:
    """Rasterises a polygon by n x n supersampling, over its bounding box only.

    Args:
        polygon: The vertices, (x, y) from the top left.
        n: The number of samples per pixel along each axis.

    Returns:
        The coverage of each pixel that the polygon touches, by (x, y).
    """
    xs = [p[0] for p in polygon]
    ys = [p[1] for p in polygon]
    edges = [(polygon[i], polygon[(i + 1) % len(polygon)]) for i in range(len(polygon))]
    coverage: Dict[Tuple[int, int], float] = {}
    for y in range(int(min(ys)), min(int(max(ys)) + 1, HEIGHT)):
        rows: List[List[float]] = []
        for j in range(n):
            sy = y + (j + 0.5) / n
            # the x where each edge crosses this row of samples (even-odd rule)
            rows.append([x1 + (sy - y1) * (x2 - x1) / (y2 - y1)
                         for (x1, y1), (x2, y2) in edges if min(y1, y2) <= sy < max(y1, y2)])
        for x in range(int(min(xs)), min(int(max(xs)) + 1, WIDTH)):
            hits = 0
            for crossings in rows:
                for i in range(n):
                    sx = x + (i + 0.5) / n
                    hits += sum(1 for cx in crossings if sx < cx) % 2
            if hits:
                coverage[(x, y)] = hits / (n * n)
    return coverage


class Maker:
    """Renders the panels and writes the figures.

    Attributes:
        plates: The directory of the EXR plates.
        hostdemo: The hostDemo executable, or a wrapper that runs it.
        plugins: The directory that holds Misc.ofx.bundle.
        work: The scratch directory, absolute.
        out: The directory of the figures, absolute.
    """

    def __init__(self, plates: str, hostdemo: str, plugins: str, work: str, out: str) -> None:
        """Creates the directories.

        Args:
            plates: The directory of the EXR plates.
            hostdemo: The hostDemo executable, or a wrapper that runs it.
            plugins: The directory that holds Misc.ofx.bundle.
            work: The scratch directory.
            out: The directory of the figures.
        """
        self.plates = plates
        self.hostdemo = hostdemo
        self.plugins = plugins
        self.work = os.path.abspath(work)
        self.out = os.path.abspath(out)
        for d in ("in", "r"):
            os.makedirs(os.path.join(self.work, d), exist_ok=True)
        os.makedirs(self.out, exist_ok=True)

    def plate(self, shot: str) -> str:
        """Converts a plate to a float PFM (RGB, linear), once.

        Args:
            shot: The shot.

        Returns:
            The PFM file.
        """
        pfm = os.path.join(self.work, "in", "%s_%s.pfm" % (shot, FRAME))
        if not os.path.exists(pfm):
            exr = os.path.join(self.plates, shot, "%s_%s.exr" % (shot, FRAME))
            run(["oiiotool", exr, "--ch", "R,G,B", "-d", "float", "-o", pfm])
        return pfm

    def background(self) -> str:
        """Makes the background of the composites, once.

        Returns:
            The PFM file.
        """
        pfm = os.path.join(self.work, "in", "bg.pfm")
        if not os.path.exists(pfm):
            run(["oiiotool", "--pattern", "fill:top=%s:bottom=%s" % (SKY_TOP, SKY_BOTTOM),
                 "%dx%d" % (WIDTH, HEIGHT), "3", "-d", "float", "-o", pfm])
        return pfm

    def curtain_mask(self) -> str:
        """Makes the inside mask of the curtain of 04_2a, once.

        Returns:
            The PFM file.
        """
        pfm = os.path.join(self.work, "in", "curtain.pfm")
        if not os.path.exists(pfm):
            write_pfm_grey(pfm, polygon_coverage(CURTAIN_POLYGON))
        return pfm

    def render(self, spec: Render) -> str:
        """Renders a view of ScreenKeyer at full resolution, once per spec.

        Args:
            spec: The render.

        Returns:
            The RGB PFM file of the render (its alpha is in the .alpha.pfm file next to it), or of the composite
            without despill.
        """
        key = "%s %s %s %d %d %s" % (spec.shot, spec.view, spec.despill, spec.bg, spec.inm,
                                     " ".join("%s=%s" % kv for kv in sorted(spec.params.items())))
        base = os.path.join(self.work, "r", "%08x" % hash_text(key))
        rgb = base + ".0main.pfm"
        if not os.path.exists(rgb):
            cmd = [self.hostdemo, "--no-std-paths", "--no-cache", "--quiet", "-p", PLUGIN, "-c", "general",
                   "-d", "float", "--format", "pfm", "-o", base, "--views=main",
                   "-i", "Source=file:" + self.plate(spec.shot),
                   "-i", "InM=" + ("file:" + self.curtain_mask() if spec.inm else "none"),
                   "-i", "OutM=none",
                   "-i", "Bg=" + ("file:" + self.background() if spec.bg else "none"),
                   "--frames", "0", "--window", "0,0,%d,%d" % (WIDTH, HEIGHT)]
            for k, v in spec.params.items():
                cmd += ["-s", "%s=%s" % (k, v)]
            cmd += ["-s", "show=%d" % VIEW[spec.view]]
            run(cmd, env=dict(os.environ, OFX_PLUGIN_PATH=self.plugins))
        if spec.despill:
            return rgb
        over = base + ".over.pfm"
        if not os.path.exists(over):
            run(["oiiotool", rgb, base + ".0main.alpha.pfm", "--chappend", "--chnames", "R,G,B,A", "--premult",
                 self.background(), "--ch", "R,G,B,A=1.0", "--over", "--ch", "R,G,B", "-d", "float", "-o", over])
        return over

    def make(self, fig: Figure) -> str:
        """Writes a figure: its panels side by side on a grey canvas, in 8-bit sRGB.

        Args:
            fig: The figure.

        Returns:
            The file written.
        """
        sizes: List[Tuple[int, int]] = []
        for p in fig.panels:
            w, h = crop_size(p.crop)
            sizes.append((p.width, round(h * p.width / w)))
        width = sum(w for w, _ in sizes) + GAP * (len(sizes) - 1)
        height = max(h for _, h in sizes)
        if width > MAX_WIDTH or height > MAX_HEIGHT:
            raise SystemExit("%s: %dx%d is larger than %dx%d" % (fig.name, width, height, MAX_WIDTH, MAX_HEIGHT))
        cmd = ["oiiotool"]
        x = 0
        for i, (p, (w, h)) in enumerate(zip(fig.panels, sizes)):
            image = self.plate(p.image.shot) if isinstance(p.image, Plate) else self.render(p.image)
            cmd.append(image)
            if p.crop:
                cmd += ["--cut", p.crop]
            cmd += ["--resize", "%dx%d" % (w, h), "--colorconvert", "linear", "sRGB"]
            if i == 0:  # the canvas, already sRGB-encoded, goes on top of the first panel
                cmd += ["--pattern", "constant:color=0.5,0.5,0.5", "%dx%d" % (width, height), "3"]
            else:  # the canvas back on top
                cmd.append("--swap")
            cmd += ["--paste", "+%d+0" % x]  # pastes the panel (below) onto the canvas (on top)
            x += w + GAP
        path = os.path.join(self.out, fig.name + (".jpg" if fig.photo else ".png"))
        if fig.photo:
            cmd += ["--compression", "jpeg:%d" % JPEG_QUALITY]
        else:
            cmd += ["--attrib", "png:compressionLevel", "9"]
        run([*cmd, "-d", "uint8", "-o", path])
        return path


def main() -> None:
    """Parses the command line and makes the figures."""
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--plates", required=True, help="the directory of the EXR plates")
    parser.add_argument("--hostdemo", required=True, help="hostDemo, or a wrapper that runs it")
    parser.add_argument("--plugins", required=True, help="the directory that holds Misc.ofx.bundle")
    parser.add_argument("--work", required=True, help="a scratch directory")
    parser.add_argument("--out", default=os.path.join(here, "tutorial"), help="the directory of the figures")
    parser.add_argument("--only", default="", help="comma-separated figure names (default: all)")
    args = parser.parse_args()
    maker = Maker(str(args.plates), str(args.hostdemo), str(args.plugins), str(args.work), str(args.out))
    every = {f.name: f for f in figures()}
    names = [n for n in str(args.only).split(",") if n] or list(every)
    for name in names:
        if name not in every:
            raise SystemExit("unknown figure %s; the figures are %s" % (name, ", ".join(every)))
        print(maker.make(every[name]))


if __name__ == "__main__":
    main()
