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
"""Makes the figures of GridWarp-tutorial.md, in doc/tutorial (or --out).

The figures are frames of the footage and renders of the tutorial's own
project, cropped, scaled and placed side by side on a grey canvas, with the
grids drawn over some of them in the plug-in's default colours, as the viewer
shows them. The grids are those of doc/tutorial/make_project.py. The figures
are JPEG images (quality 88), no larger than 960 by 540 pixels.

The script reads the folder of the project after the tutorial's steps: the
footage that download-footage.py fetched, and the frames that NatronRenderer
wrote with the two commands of the section "The project":

    python3 -I doc/tutorial_figures.py --project DIR [--out DIR]

It needs Python 3.9 or later with NumPy and OpenImageIO's Python bindings.

viewer.jpg is not made here: it is a screenshot of Natron's viewer
(app.saveScreenshot) on frame 7 of the animated warp, cropped and scaled.
"""

from __future__ import annotations

import argparse
import os
import runpy
import sys
from typing import Any

import numpy as np
import OpenImageIO as oiio

HERE = os.path.dirname(os.path.abspath(__file__))
# The image helpers that the tutorials' figure scripts share,
# doc/tutorial_figures_common.py at the top of openfx-misc.
sys.path.insert(0, os.path.join(HERE, *[os.pardir] * 2, "doc"))
sys.dont_write_bytecode = True
import tutorial_figures_common as figures  # noqa: E402

GAP = 8  # the grey gap between the panels of a figure, in pixels
GREY = 0.5  # the canvas, in sRGB code values
MAX_WIDTH, MAX_HEIGHT = 960, 540  # the largest figure
JPEG_QUALITY = 88
W2 = (MAX_WIDTH - GAP) // 2
W3 = (MAX_WIDTH - 2 * GAP) // 3
W4 = (MAX_WIDTH - 3 * GAP) // 4
MARK = (1.0, 0.85, 0.0)  # the lines where a mask starts and ends to fade
# The default colours of the source and destination grids, in sRGB.
COLORS = ((1.0, 0.667, 0.667), (0.667, 0.667, 1.0))

# Crops: left, bottom, right, top, in pixels from the bottom left.
Rect = tuple[int, int, int, int]
FRAME: Rect = (0, 0, 640, 360)
MUZZLE: Rect = (200, 128, 440, 258)
TURN: Rect = (240, 105, 490, 262)
MOUTH: Rect = (250, 172, 390, 244)
CORNER: Rect = (245, 178, 335, 230)
HEADS: tuple[Rect, Rect] = ((190, 60, 390, 280), (90, 5, 330, 269))


def panel(
    image: np.ndarray,
    crop: Rect,
    width: int,
    grids: tuple[tuple[int, Any], ...] = (),
) -> np.ndarray:
    """Crops and scales an image, and draws grids over it.

    Args:
        image: The image, 640 x 360, in sRGB.
        crop: The part that is shown.
        width: The width of the panel.
        grids: The grids to draw, each with the index of its colour.

    Returns:
        The panel.
    """
    x1, y1, x2, y2 = crop
    scale = width / (x2 - x1)
    part = np.ascontiguousarray(image[360 - y2 : 360 - y1, x1:x2])
    out = figures.resize(part, width, round((y2 - y1) * scale))
    for color, grid in grids:
        draw_grid(out, grid, COLORS[color], (x1, y2), scale)
    return np.clip(out, 0, 1)


def draw_grid(
    image: np.ndarray,
    grid: Any,
    color: tuple[float, float, float],
    origin: tuple[int, int],
    scale: float,
) -> None:
    """Draws the lines and the points of a grid, with a dark outline.

    Args:
        image: The panel to draw on.
        grid: The grid, of make_project.py's class Grid.
        color: The colour of the lines.
        origin: The image position of the panel's top left corner.
        scale: The size of an image pixel in the panel.
    """
    n = grid.size
    t = np.linspace(0, 1, 2000)[:, None]
    lines: list[np.ndarray] = []
    for k, point in enumerate(grid.points):
        p = np.array(point[0])
        # to the east neighbour, then to the north one
        for step, out, back, last in (
            (1, 3, 4, k % n == n - 1),
            (n, 1, 2, k // n == n - 1),
        ):
            if last:
                continue
            q = np.array(grid.points[k + step][0])
            a = p + np.array(point[out])
            b = q + np.array(grid.points[k + step][back])
            lines.append(
                (1 - t) ** 3 * p
                + 3 * (1 - t) ** 2 * t * a
                + 3 * (1 - t) * t**2 * b
                + t**3 * q
            )
    dots = np.array([point[0] for point in grid.points])
    for radius, dot, value in ((1.6, 4.0, (0.0, 0.0, 0.0)), (0.7, 2.8, color)):
        for at, r in ((np.concatenate(lines), radius), (dots, dot)):
            stamp(image, (at - origin) * (scale, -scale), r, value)


def stamp(
    image: np.ndarray,
    at: np.ndarray,
    radius: float,
    color: tuple[float, float, float],
) -> None:
    """Draws antialiased discs.

    Args:
        image: The panel to draw on.
        at: The centres, in pixels from the top left corner.
        radius: The radius of the discs.
        color: Their colour.
    """
    height, width = image.shape[:2]
    cover = np.zeros((height, width))
    base = np.floor(at).astype(int)
    reach = int(radius) + 2
    for dy in range(-reach, reach + 1):
        for dx in range(-reach, reach + 1):
            x, y = base[:, 0] + dx, base[:, 1] + dy
            inside = (x >= 0) & (x < width) & (y >= 0) & (y < height)
            distance = np.hypot(x + 0.5 - at[:, 0], y + 0.5 - at[:, 1])
            value = np.clip(radius + 0.5 - distance, 0, 1)
            np.maximum.at(cover, (y[inside], x[inside]), value[inside])
    image += cover[:, :, None] * (np.array(color) - image)


def write(path: str, rows: list[list[np.ndarray]]) -> None:
    """Places panels on a grey canvas and writes the figure.

    Args:
        path: The JPEG file.
        rows: The panels of each row, of the same height.

    Raises:
        SystemExit: The figure is too large or cannot be written.
    """
    width = max(sum(p.shape[1] + GAP for p in row) - GAP for row in rows)
    height = sum(row[0].shape[0] + GAP for row in rows) - GAP
    if width > MAX_WIDTH or height > MAX_HEIGHT:
        raise SystemExit("%s: %d x %d is too large" % (path, width, height))
    canvas = np.full((height, width, 3), GREY, np.float32)
    y = 0
    for row in rows:
        x = 0
        for p in row:
            canvas[y : y + p.shape[0], x : x + p.shape[1]] = p
            x += p.shape[1] + GAP
        y += row[0].shape[0] + GAP
    spec = oiio.ImageSpec(width, height, 3, oiio.UINT8)
    spec.attribute("compression", "jpeg:%d" % JPEG_QUALITY)
    buf = oiio.ImageBuf(spec)
    buf.set_pixels(oiio.ROI(), canvas)
    if not buf.write(path):
        raise SystemExit("cannot write %s: %s" % (path, buf.geterror()))
    print("%s: %d x %d" % (path, width, height))


def dissolve(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Returns the average of two images, computed on linear values."""
    linear = [
        np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4)
        for x in (a, b)
    ]
    return figures.srgb((linear[0] + linear[1]) / 2)


def main() -> None:
    """Makes the figures."""
    parser = argparse.ArgumentParser(description="Makes the figures.")
    parser.add_argument("--project", required=True)
    parser.add_argument("--out", default=os.path.join(HERE, "tutorial"))
    args = parser.parse_args()
    os.environ["GRIDWARP_DOCDIR"] = os.path.join(HERE, "tutorial")
    project = runpy.run_path(os.path.join(HERE, "tutorial", "make_project.py"))

    def shot(name: str, frame: int) -> np.ndarray:
        number = project["SHOTS"][name] + frame - 1
        return figures.read_rgb(
            "%s/footage/%s/big_buck_bunny_%05d.png"
            % (args.project, name, number)
        )

    def render(name: str, frame: int = project["FRAMES"]) -> np.ndarray:
        return figures.read_rgb(
            "%s/renders/%s_%02d.png" % (args.project, name, frame)
        )

    def save(name: str, rows: list[list[np.ndarray]]) -> None:
        write(os.path.join(args.out, name + ".jpg"), rows)

    turn, glare, squirrel = (
        shot("turn", 25),
        shot("glare", 11),
        shot("squirrel", 11),
    )
    save("footage", [[panel(x, FRAME, W3) for x in (turn, glare, squirrel)]])

    source, destination = project["smile_grids"]()
    smile = render("smile")
    save(
        "still",
        [
            [
                panel(turn, MUZZLE, W2),
                panel(turn, MUZZLE, W2, ((0, source),)),
            ],
            [
                panel(smile, MUZZLE, W2),
                panel(smile, MUZZLE, W2, ((1, destination),)),
            ],
        ],
    )

    keys = project["follow_grids"]()
    frames = (1, 7, 13, 19)
    shots = [shot("turn", f) for f in frames]
    save(
        "follow",
        [
            [panel(x, TURN, W4) for x in shots],
            [
                panel(x, TURN, W4, ((0, keys[f][0]),))
                for x, f in zip(shots, frames)
            ],
            [panel(render("follow", f), TURN, W4) for f in frames],
        ],
    )

    head, heads = project["morph_grids"]()
    save(
        "morph-grids",
        [
            [
                panel(shot("glare", 5), HEADS[0], W2, ((0, head),)),
                panel(shot("squirrel", 17), HEADS[1], W2, ((1, heads[17]),)),
            ]
        ],
    )
    save(
        "morph",
        [
            [
                panel(render("morph", 11), FRAME, W2),
                panel(dissolve(glare, squirrel), FRAME, W2),
            ],
            [panel(render("morph", f), FRAME, W4) for f in (5, 8, 14, 17)],
        ],
    )

    lines = project["lines_grids"]()[1]
    save(
        "lines",
        [
            [
                panel(turn, MOUTH, W3, ((1, lines),)),
                panel(render("lines"), MOUTH, W3),
                panel(smile, MOUTH, W3),
            ]
        ],
    )
    masked = [panel(smile, CORNER, W3)]
    for name, fade in project["MASKS"].items():
        masked.append(panel(render("mask" + name), CORNER, W3))
        for x in fade:
            at = round((x - CORNER[0]) * W3 / (CORNER[2] - CORNER[0]))
            masked[-1][:, at - 1 : at + 1] = MARK
    save("mask", [masked])


if __name__ == "__main__":
    main()
