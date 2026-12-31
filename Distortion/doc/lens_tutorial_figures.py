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
"""Makes the figures of LensDistortion-tutorial.md, in doc/lens-tutorial.

The figures are the photographs and renders of the tutorial's own project,
cropped, scaled and placed side by side on a grey canvas, with the lines of
doc/lens-tutorial/make_project.py drawn over some of them in the plug-in's
colours, as the viewer shows them: where they are on the plate, or, on a
corrected image, where the correction takes them. The figures are JPEG images,
no larger than 960 by 540 pixels.

viewer.jpg is the exception: it is a screenshot of Natron's viewer, showing the
node LensUndistort of the project with the pointer over the lowest line, cut to
its upper left part (1480 by 770 pixels) and scaled.

The script reads the folder of the project after the tutorial's steps: the
photographs that download-footage.py fetched, and the images that
NatronRenderer wrote with the command of the section "The project":

    python3 -I doc/lens_tutorial_figures.py --project DIR [--out DIR]

It needs Python 3.9 or later with NumPy and OpenImageIO's Python bindings.
"""

from __future__ import annotations

import argparse
import os
import runpy
import sys
from collections.abc import Sequence

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
# The drawing helpers of the GridWarp tutorial's figures, next to this script,
# and those that all the tutorials share, at the top of openfx-misc.
sys.path[:0] = [HERE, os.path.join(HERE, *[os.pardir] * 2, "doc")]
sys.dont_write_bytecode = True
import tutorial_figures as base  # noqa: E402
import tutorial_figures_common as figures  # noqa: E402

# The colours of the plug-in's overlay.
WHITE, GREEN, RED = (1.0, 1.0, 1.0), (0.2, 1.0, 0.2), (1.0, 0.2, 0.2)
STRAIGHT = (1.0, 0.85, 0.0)  # the straight lines drawn for comparison
W1, W2 = base.MAX_WIDTH, base.W2

# Crops: left, bottom, right, top, in pixels from the bottom left.
Rect = tuple[int, int, int, int]
FRAME: Rect = (0, 0, 1920, 1280)
SILLS: Rect = (0, 130, 1920, 380)
MIDDLE: Rect = (560, 90, 1360, 390)
CORNER: Rect = (0, 0, 400, 210)
DETAIL: Rect = (760, 650, 1060, 810)

Points = Sequence[tuple[float, float]]
Drawn = tuple[Points, tuple[float, float, float]]


def undistort(points: np.ndarray, lens: Sequence[float]) -> np.ndarray:
    """Returns the corrected positions of points of the plate.

    This is the spherical lens of LensDistortion's default model
    (DistortionModelNuke in DistortionModel.cpp).

    Args:
        points: The points, in pixels from the bottom left.
        lens: K1, K2 and Center (x, y).

    Returns:
        Their positions on the corrected image.
    """
    k1, k2, cx, cy = lens
    unit = FRAME[2] / 2
    center = np.array([unit * (1 + cx), FRAME[3] / 2 + unit * cy])
    d = points - center
    r2 = ((d / unit) ** 2).sum(axis=1, keepdims=True)
    return center + d / (1 + k1 * r2 + k2 * r2**2)


def squares(
    out: np.ndarray, points: np.ndarray, color: tuple[float, float, float]
) -> None:
    """Draws the points of a line as the viewer does, as squares.

    Args:
        out: The image, changed in place.
        points: The points, in pixels from the top left.
        color: The colour of the squares, which get a black edge.
    """
    for x, y in np.floor(points).astype(int):
        for half, value in ((3, (0.0, 0.0, 0.0)), (2, color)):
            out[
                max(y - half, 0) : max(y + half + 1, 0),
                max(x - half, 0) : max(x + half + 1, 0),
            ] = value


def panel(
    image: np.ndarray,
    crop: Rect,
    width: int,
    lines: Sequence[Drawn] = (),
    lens: Sequence[float] = (0, 0, 0, 0),
    dots: bool = True,
) -> np.ndarray:
    """Crops and scales an image, and draws lines over it.

    Args:
        image: The image, of the size of the plate, in sRGB.
        crop: The part that is shown.
        width: The width of the panel.
        lines: The lines to draw, each with its colour.
        lens: The correction of the image: the lines are drawn where it takes
            them.
        dots: Whether to draw the points of the lines.

    Returns:
        The panel.
    """
    x1, y1, x2, y2 = crop
    top = FRAME[3]
    scale = width / (x2 - x1)
    part = np.ascontiguousarray(image[top - y2 : top - y1, x1:x2])
    out = figures.resize(part, width, round((y2 - y1) * scale))
    for points, color in lines:
        ends = np.array(points, float)
        t = np.linspace(0, 1, 400)[:, None]
        path = np.concatenate(
            [(1 - t) * a + t * b for a, b in zip(ends, ends[1:])]
        )
        where = (undistort(path, lens) - (x1, y2)) * (scale, -scale)
        base.stamp(out, where, 1.5, (0.0, 0.0, 0.0))
        base.stamp(out, where, 0.6, color)
        if dots:
            squares(
                out, (undistort(ends, lens) - (x1, y2)) * (scale, -scale), color
            )
    return np.clip(out, 0, 1)


def main() -> None:
    """Makes the figures."""
    parser = argparse.ArgumentParser(description="Makes the figures.")
    parser.add_argument("--project", required=True)
    parser.add_argument("--out", default=os.path.join(HERE, "lens-tutorial"))
    args = parser.parse_args()
    os.environ["LENSDISTORTION_DOCDIR"] = os.path.join(HERE, "lens-tutorial")
    project = runpy.run_path(
        os.path.join(HERE, "lens-tutorial", "make_project.py")
    )

    def photograph(frame: int) -> np.ndarray:
        image = figures.read_rgb(
            "%s/footage/sprinkenhof_%d.jpg" % (args.project, frame)
        )
        return figures.resize(image, FRAME[2], FRAME[3])

    def render(name: str) -> np.ndarray:
        return figures.read_rgb("%s/renders/%s_1.png" % (args.project, name))

    def save(name: str, rows: list[list[np.ndarray]]) -> None:
        base.write(os.path.join(args.out, name + ".jpg"), rows)

    first, second = photograph(1), photograph(2)
    corrected = render("undistorted")
    lens = project["SOLVED_ONE"][:4]
    six = project["SIX_LINES"]
    save("footage", [[panel(x, FRAME, W2) for x in (first, second)]])

    # the ends of the lowest row of windows, joined by a straight line
    ends = np.array([project["BOTTOM"][0], project["BOTTOM"][-1]], float)
    save(
        "bow",
        [
            [panel(image, SILLS, W1, [(line, STRAIGHT)], dots=False)]
            for image, line in (
                (first, ends),
                (corrected, undistort(ends, lens)),
            )
        ],
    )

    save("lines", [[panel(first, FRAME, 800, [(x, WHITE) for x in six])]])
    slipped = project["SOLVED_SLIPPED"][:4]
    save(
        "solve",
        [
            [
                panel(
                    render("slipped"),
                    FRAME,
                    W2,
                    [(x, GREEN) for x in six] + [(project["SLIPPED"], RED)],
                    slipped,
                ),
                panel(corrected, FRAME, W2, [(x, GREEN) for x in six], lens),
            ]
        ],
    )

    save("sign", [[panel(render(x), FRAME, W2) for x in ("check", "final")]])
    save(
        "pinned", [[panel(render(x), MIDDLE, W2) for x in ("direct", "final")]]
    )
    save(
        "twice",
        [
            [panel(render(x), crop, W2) for x in ("final", "twice")]
            for crop in (DETAIL, CORNER)
        ],
    )
    save(
        "second",
        [
            [
                panel(
                    second,
                    FRAME,
                    800,
                    [(x, WHITE) for x in project["SECOND_LINES"]],
                )
            ]
        ],
    )


if __name__ == "__main__":
    main()
