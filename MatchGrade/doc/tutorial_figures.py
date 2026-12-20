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
"""Makes the figures of MatchGrade-tutorial.md, in doc/tutorial (or --out).

The figures are renders of the tutorial's own project. The script makes
matchgrade-tutorial.ntp in the scratch folder with doc/tutorial/make_project.py,
next to a link to the footage, then NatronRenderer runs
doc/tutorial/render_panels.py on it: in each MatchGrade node of the project, it
sets the parameters of a figure, presses the buttons that the tutorial presses
(Analyze Reference Frames, Align Target to Source) and renders a frame to a
scene-linear OpenEXR file. This script then crops and scales the renders and the
footage, encodes them in sRGB as a viewer shows them, places them side by side
on a grey canvas and writes the figure: a JPEG (quality 88) for the pictures, a
true-colour PNG for the error maps. No figure is larger than 960 by 540 pixels.
It also prints the numbers that the tutorial quotes (Status, Pre LUT Used, mean
errors), from the renders.

Requirements: Python 3.9 or later with NumPy and OpenImageIO's Python bindings,
GNU timeout (gtimeout from MacPorts' coreutils on macOS, whose own
/usr/bin/timeout also works), NatronRenderer 2.6, and the plug-ins of
openfx-misc (MatchGrade, Grade, ColorCorrect, Transform, Crop, Merge) and
openfx-io (Read, Write) in OFX_PLUGIN_PATH, with an OpenColorIO configuration
(OCIO, Natron's default "blender" configuration for the figures):

    python3 -I doc/tutorial_figures.py --footage DIR \
        --natron NATRONRENDERER --work DIR [--out DIR] [--only NAME,...]

--footage is the footage folder that doc/tutorial/download-footage.py fills
(Tears of Steel, (CC) Blender Foundation | mango.blender.org, CC BY 3.0);
--natron is NatronRenderer, or a wrapper that runs it with the same arguments;
--work a scratch folder (about 200 MB); --out the folder of the figures
(default: doc/tutorial, next to this script).
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from dataclasses import dataclass
from typing import Any

import numpy as np
import OpenImageIO as oiio

MAX_WIDTH, MAX_HEIGHT = 960, 540  # the largest figure
GAP = 8  # the grey gap between the panels of a figure, in pixels
GREY = 0.5  # the canvas, in sRGB code values
JPEG_QUALITY = 88
# The error maps show 10 times the mean absolute error of the sRGB-encoded
# values.
ERROR_GAIN = 10.0
# The time limit of a NatronRenderer run, in seconds; timeout then sends
# SIGTERM.
TIMEOUT = "1800"
# GNU timeout is gtimeout in MacPorts.
TIMEOUT_COMMAND = shutil.which("gtimeout") or "timeout"
W2 = (MAX_WIDTH - GAP) // 2
W3 = (MAX_WIDTH - 2 * GAP) // 3

# MatchGrade's choice options, by index (MatchGrade.cpp).
PRELUT_AUTO, PRELUT_LINEAR, PRELUT_LOG = 0, 1, 2
APPLY_LUT, APPLY_EXACT = 0, 1

# The renders, in the order in which render_panels.py makes them (the parameters
# of a node stay set for the next job on it). Each is (name, node, parameters,
# buttons, frame at which the buttons are pressed, frame rendered).
Job = tuple[str, str, dict[str, Any], list[str], int, int]
JOBS: list[Job] = [
    # walk-through 1: the analysis on the three reference frames, rendered on
    # frame 3855, which is not one of them
    ("wt1-matched-3855", "MatchGrade1", {}, ["analyzeRefFrames"], 3850, 3855),
    ("wt1-cdl-3855", "MatchGrade1", {"transform": 1}, [], 3855, 3855),
    # walk-through 2: the alignment, on frame 100, then the two pre-LUTs and
    # Auto Detect, rendered on frame 300
    (
        "wt2-aligned-100",
        "MatchGrade2",
        {"showAlignedTarget": True},
        ["alignTargetToSource"],
        100,
        100,
    ),
    (
        "wt2-linear-300",
        "MatchGrade2",
        {"showAlignedTarget": False, "prelut": PRELUT_LINEAR},
        ["analyzeRefFrames"],
        100,
        300,
    ),
    (
        "wt2-log-300",
        "MatchGrade2",
        {"prelut": PRELUT_LOG},
        ["analyzeRefFrames"],
        100,
        300,
    ),
    (
        "wt2-auto-300",
        "MatchGrade2",
        {"prelut": PRELUT_AUTO},
        ["analyzeRefFrames"],
        100,
        300,
    ),
    ("wt2-truth-300", "ColorCorrect2", {}, [], 300, 300),
    ("wt2-target-300", "Crop2", {}, [], 300, 300),
    # walk-through 3: frame 3850 of 2012 matched to frame 4000 of 2013
    ("wt3-mdc-3850", "MatchGrade3", {}, ["analyzeRefFrames"], 3850, 3850),
    (
        "wt3-pitie-lut-3850",
        "MatchGrade3Pitie",
        {},
        ["analyzeRefFrames"],
        3850,
        3850,
    ),
    (
        "wt3-pitie-exact-3850",
        "MatchGrade3Pitie",
        {"pitieApply": APPLY_EXACT},
        [],
        3850,
        3850,
    ),
]

# The footage, by name: (file relative to the footage folder, whether it is
# scene-linear).
FOOTAGE = {
    "2012-3850": ("2012/graded_edit_final_03850.png", False),
    "2012-3855": ("2012/graded_edit_final_03855.png", False),
    "2013-3850": ("2013/03850.png", False),
    "2013-3855": ("2013/03855.png", False),
    "2013-4000": ("2013/04000.png", False),
    "plate-100": ("01_2a/01_2a_00100.exr", True),
}

# Crops, as (width, height, x, y) in pixels from the top left of the frame.
# The old man's legs, the rope and the floor of frames 3850 and 3855.
CHURCH = (960, 800, 600, 0)
# The two actors on the bridge, shot 01_2a.
PLATE = (1200, 1000, 360, 6)
# The dark railings and the shadows of the bridge, at the bottom left of shot
# 01_2a.
SHADOWS = (800, 400, 0, 612)


@dataclass(frozen=True)
class Panel:
    """One panel of a figure.

    Attributes:
        image: A key of FOOTAGE or the name of a job; for an error map, "a-b"
            with a and b such names joined by "|".
        crop: The part of the frame that it shows, (width, height, x, y), or
            None for the whole frame.
        width: The width of the panel in the figure, in pixels.
    """

    image: str
    crop: tuple[int, int, int, int] | None
    width: int


@dataclass(frozen=True)
class Figure:
    """A figure of the tutorial.

    Attributes:
        name: The file name, without its extension.
        photo: True for a JPEG, False for a PNG (the error maps).
        rows: The panels, row by row, from left to right.
    """

    name: str
    photo: bool
    rows: list[list[Panel]]


FIGURES = [
    Figure(
        "footage",
        True,
        [
            [
                Panel("2012-3850", CHURCH, W3),
                Panel("2013-3850", CHURCH, W3),
                Panel("plate-100", PLATE, W3),
            ]
        ],
    ),
    Figure(
        "regrade",
        True,
        [
            [
                Panel("2012-3855", CHURCH, W3),
                Panel("wt1-matched-3855", CHURCH, W3),
                Panel("2013-3855", CHURCH, W3),
            ]
        ],
    ),
    Figure(
        "aligned-target",
        True,
        [[Panel("wipe:plate-100|wt2-aligned-100", None, MAX_WIDTH)]],
    ),
    Figure(
        "prelut-error",
        False,
        [
            [
                Panel("error:wt2-linear-300|wt2-truth-300", SHADOWS, W2),
                Panel("error:wt2-log-300|wt2-truth-300", SHADOWS, W2),
            ]
        ],
    ),
    Figure(
        "different-clip",
        True,
        [
            [Panel("2012-3850", None, W2), Panel("2013-4000", None, W2)],
            [Panel("wt3-mdc-3850", None, W2), Panel("2013-3850", None, W2)],
        ],
    ),
    Figure(
        "pitie",
        True,
        [
            [
                Panel("wt3-mdc-3850", CHURCH, W3),
                Panel("wt3-pitie-lut-3850", CHURCH, W3),
                Panel("2013-3850", CHURCH, W3),
            ]
        ],
    ),
]


def srgb(linear: np.ndarray) -> np.ndarray:
    """Encodes linear values in sRGB, clipped to [0, 1].

    This is what the viewer's default display transform does.

    Args:
        linear: The linear values.

    Returns:
        The sRGB code values in [0, 1].
    """
    x = np.clip(linear, 0.0, 1.0)
    return np.where(
        x <= 0.0031308, 12.92 * x, 1.055 * np.power(x, 1.0 / 2.4) - 0.055
    )


def read_rgb(path: str) -> np.ndarray:
    """Reads the RGB channels of an image.

    Args:
        path: The file.

    Returns:
        A float32 array of shape (height, width, 3), rows from the top.

    Raises:
        SystemExit: The file cannot be read.
    """
    buf = oiio.ImageBuf(path)
    if buf.has_error:
        raise SystemExit("%s: %s" % (path, buf.geterror()))
    return np.asarray(buf.get_pixels(oiio.FLOAT))[:, :, :3]


def resize(image: np.ndarray, width: int, height: int) -> np.ndarray:
    """Resizes an image with OpenImageIO's default filter.

    That filter is a Lanczos filter when shrinking.

    Args:
        image: The image, (height, width, channels).
        width: The new width.
        height: The new height.

    Returns:
        The resized image.
    """
    src = oiio.ImageBuf(np.ascontiguousarray(image, dtype=np.float32))
    dst = oiio.ImageBufAlgo.resize(
        src, roi=oiio.ROI(0, width, 0, height, 0, 1, 0, image.shape[2])
    )
    return np.asarray(dst.get_pixels(oiio.FLOAT))


class Maker:
    """Renders the jobs and writes the figures.

    Attributes:
        footage: The footage folder.
        natron: NatronRenderer, or a wrapper that runs it.
        work: The scratch folder, absolute.
        out: The folder of the figures, absolute.
        here: The folder of this script.
    """

    def __init__(self, footage: str, natron: str, work: str, out: str) -> None:
        """Creates the folders.

        Args:
            footage: The footage folder.
            natron: NatronRenderer, or a wrapper that runs it.
            work: The scratch folder.
            out: The folder of the figures.
        """
        self.footage = os.path.abspath(footage)
        self.natron = natron
        self.work = os.path.abspath(work)
        self.out = os.path.abspath(out)
        self.here = os.path.dirname(os.path.abspath(__file__))
        os.makedirs(os.path.join(self.work, "renders"), exist_ok=True)
        os.makedirs(self.out, exist_ok=True)

    def natron_run(self, script: str, env: dict[str, str]) -> None:
        """Runs a script in NatronRenderer, headless.

        Args:
            script: The script, in doc/tutorial.
            env: The environment variables to add.

        Raises:
            SystemExit: The script fails; its output is written to stderr.
        """
        cmd = [
            TIMEOUT_COMMAND,
            "-s",
            "TERM",
            TIMEOUT,
            self.natron,
            "-t",
            os.path.join(self.here, "tutorial", script),
        ]
        result = subprocess.run(
            cmd,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            env=dict(os.environ, **env),
            check=False,
        )
        if result.returncode != 0 or "Traceback" in result.stdout:
            sys.stderr.write(result.stdout)
            raise SystemExit(
                "failed (%d): %s" % (result.returncode, " ".join(cmd))
            )

    def render(self) -> None:
        """Makes the project next to a link to the footage and renders the jobs.

        The jobs are not rendered again when all their renders exist.

        The renders are kept in the scratch folder: delete its renders folder
        after a change of JOBS or of the plug-ins, so that they are made again.
        """
        project = os.path.join(self.work, "project")
        os.makedirs(project, exist_ok=True)
        link = os.path.join(project, "footage")
        if not os.path.islink(link):
            os.symlink(self.footage, link)
        ntp = os.path.join(project, "matchgrade-tutorial.ntp")
        self.natron_run(
            "make_project.py",
            {
                "MATCHGRADE_OUTDIR": project,
                "MATCHGRADE_DOCDIR": os.path.join(self.here, "tutorial"),
            },
        )
        if all(os.path.exists(self.render_path(job[0])) for job in JOBS):
            return
        jobs = [
            {
                "node": node,
                "set": values,
                "press": buttons,
                "at": at,
                "frame": frame,
                "out": self.render_path(name),
            }
            for name, node, values, buttons, at, frame in JOBS
        ]
        path = os.path.join(self.work, "jobs.json")
        with open(path, "w") as f:
            json.dump(jobs, f, indent=1)
        self.natron_run(
            "render_panels.py",
            {"MATCHGRADE_PROJECT": ntp, "MATCHGRADE_JOBS": path},
        )

    def render_path(self, name: str) -> str:
        """Returns the file of a render.

        Args:
            name: The name of the job.

        Returns:
            The OpenEXR file.
        """
        return os.path.join(self.work, "renders", name + ".exr")

    def display(self, name: str) -> np.ndarray:
        """Returns a footage frame or a render in sRGB code values.

        Those are the values that a viewer shows.

        Args:
            name: A key of FOOTAGE or the name of a job.

        Returns:
            The image, (height, width, 3).
        """
        if name in FOOTAGE:
            path, linear = FOOTAGE[name]
            image = read_rgb(os.path.join(self.footage, path))
            return srgb(image) if linear else image
        return srgb(read_rgb(self.render_path(name)))

    def image(self, spec: str) -> np.ndarray:
        """Returns the picture of a panel, before its crop.

        Args:
            spec: Panel.image.

        Returns:
            The image in sRGB code values, (height, width, 3).

        Raises:
            SystemExit: The spec is of an unknown kind.
        """
        kind, _, rest = spec.partition(":")
        if not rest:
            return self.display(spec)
        a, b = (self.display(name) for name in rest.split("|"))
        if kind == "error":
            grey = np.clip(ERROR_GAIN * np.abs(a - b).mean(axis=2), 0.0, 1.0)
            return np.repeat(grey[:, :, None], 3, axis=2)
        if kind == "wipe":
            # a on the left half, b on the right half, a white line between
            # them
            half = a.shape[1] // 2
            image = np.concatenate([a[:, :half], b[:, half:]], axis=1)
            # 4 pixels here, 2 once the figure is scaled by 1/2.
            image[:, half - 2 : half + 2] = 1.0
            return image
        raise SystemExit("unknown panel %s" % spec)

    def make(self, fig: Figure) -> str:
        """Writes a figure: its panels, row by row, on a grey canvas.

        The figure is in 8-bit sRGB.

        Args:
            fig: The figure.

        Returns:
            The file written.

        Raises:
            SystemExit: The figure is larger than MAX_WIDTH by MAX_HEIGHT, or
                cannot be written.
        """
        rows: list[list[np.ndarray]] = []
        for row in fig.rows:
            panels = []
            for p in row:
                image = self.image(p.image)
                if p.crop is not None:
                    w, h, x, y = p.crop
                    image = image[y : y + h, x : x + w]
                height = round(image.shape[0] * p.width / image.shape[1])
                panels.append(np.clip(resize(image, p.width, height), 0.0, 1.0))
            rows.append(panels)
        width = max(
            sum(p.shape[1] for p in row) + GAP * (len(row) - 1) for row in rows
        )
        heights = [max(p.shape[0] for p in row) for row in rows]
        height = sum(heights) + GAP * (len(rows) - 1)
        if width > MAX_WIDTH or height > MAX_HEIGHT:
            raise SystemExit(
                "%s: %dx%d is larger than %dx%d"
                % (fig.name, width, height, MAX_WIDTH, MAX_HEIGHT)
            )
        canvas = np.full((height, width, 3), GREY, dtype=np.float32)
        y = 0
        for row, row_height in zip(rows, heights):
            x = 0
            for p in row:
                canvas[y : y + p.shape[0], x : x + p.shape[1]] = p
                x += p.shape[1] + GAP
            y += row_height + GAP
        path = os.path.join(
            self.out, fig.name + (".jpg" if fig.photo else ".png")
        )
        out = oiio.ImageBuf(np.ascontiguousarray(canvas))
        if fig.photo:
            out.specmod().attribute("Compression", "jpeg:%d" % JPEG_QUALITY)
        else:
            out.specmod().attribute("png:compressionLevel", 9)
        if not out.write(path, oiio.UINT8):
            raise SystemExit("%s: %s" % (path, out.geterror()))
        return path

    def numbers(self) -> None:
        """Prints what the plug-in reported for each render and the mean errors.

        Those are the numbers that the tutorial quotes.
        """
        for name, node, _, _, _, _ in JOBS:
            with open(self.render_path(name) + ".json") as f:
                reported = json.load(f)
            if reported:
                print("%s (%s): %s" % (name, node, json.dumps(reported)))
        pairs = [
            ("2012-3855", "2013-3855"),
            ("wt1-matched-3855", "2013-3855"),
            ("wt1-cdl-3855", "2013-3855"),
            ("wt2-target-300", "wt2-truth-300"),
            ("wt2-linear-300", "wt2-truth-300"),
            ("wt2-log-300", "wt2-truth-300"),
            ("wt2-auto-300", "wt2-truth-300"),
            ("2012-3850", "2013-3850"),
            ("wt3-mdc-3850", "2013-3850"),
            ("wt3-pitie-lut-3850", "2013-3850"),
            ("wt3-pitie-exact-3850", "2013-3850"),
            ("wt3-pitie-lut-3850", "wt3-pitie-exact-3850"),
            ("wt3-mdc-3850", "wt3-pitie-lut-3850"),
        ]
        for a, b in pairs:
            ia, ib = self.display(a), self.display(b)
            if ia.shape != ib.shape:
                continue
            e = np.abs(ia - ib).mean(axis=2)
            line = "mean |%s - %s| in sRGB: %.4f (%.1f 8-bit code values)" % (
                a,
                b,
                e.mean(),
                255 * e.mean(),
            )
            # The plate: also the error in the crop of the prelut-error figure.
            if a.startswith("wt2"):
                w, h, x, y = SHADOWS
                line += (
                    "; in the SHADOWS crop: %.4f"
                    % e[y : y + h, x : x + w].mean()
                )
            print(line)


def main() -> None:
    """Parses the command line, renders the jobs and makes the figures.

    Raises:
        SystemExit: --only names an unknown figure.
    """
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--footage",
        required=True,
        help="the footage folder of download-footage.py",
    )
    parser.add_argument(
        "--natron",
        required=True,
        help="NatronRenderer, or a wrapper that runs it",
    )
    parser.add_argument("--work", required=True, help="a scratch folder")
    parser.add_argument(
        "--out",
        default=os.path.join(here, "tutorial"),
        help="the folder of the figures",
    )
    parser.add_argument(
        "--only", default="", help="comma-separated figure names (default: all)"
    )
    args = parser.parse_args()
    maker = Maker(
        str(args.footage), str(args.natron), str(args.work), str(args.out)
    )
    maker.render()
    every = {f.name: f for f in FIGURES}
    names = [n for n in str(args.only).split(",") if n] or list(every)
    for name in names:
        if name not in every:
            raise SystemExit(
                "unknown figure %s; the figures are %s"
                % (name, ", ".join(every))
            )
        print(maker.make(every[name]))
    maker.numbers()


if __name__ == "__main__":
    main()
