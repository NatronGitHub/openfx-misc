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
"""Makes the figures of ZDefocus-tutorial.md, in doc/tutorial (or --out).

The figures come from two sources only: the four Spring frames of the
tutorial's plates (CC BY 4.0), and synthetic images that this script draws.
The Hypersim frames of the plates are used by the tutorial's project, never in
a figure. hostDemo, openfx's command-line OFX host, renders ZDefocusCImg and
DefocusCImg on them with the settings of each figure; this script then crops
and scales the renders, encodes them in sRGB as a viewer shows them, places
them side by side on a grey canvas, and writes each figure as a true-colour
PNG no larger than 960 by 540 pixels. It also prints the numbers that the
tutorial quotes, measured on the renders, and writes them to
<work>/numbers.json.

Requirements: Python 3.9 or later with NumPy and OpenImageIO's Python
bindings, GNU timeout (gtimeout from MacPorts' coreutils on macOS, whose own
/usr/bin/timeout also works), and hostDemo (built with -DOFX_BUILD_HOSTDEMO=ON)
with the CImg bundle of openfx-misc in OFX_PLUGIN_PATH:

    python3 -I doc/tutorial_figures.py --footage DIR --hostdemo HOSTDEMO \
        --work DIR [--out DIR] [--only NAME,...]

--footage is the footage folder of zdefocus-plates-v1.zip, which
doc/tutorial/download-footage.sh unzips; --hostdemo is hostDemo, or a wrapper
that runs it with the same arguments; --work a scratch folder (about 600 MB);
--out the folder of the figures (default: doc/tutorial, next to this script).

The renders in --work are reused by their names, whatever the settings or the
plug-in build that made them: after a change to either, give a new, empty
--work, or the figures and the numbers come from the old renders.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
from typing import Any, Callable

import numpy as np
import OpenImageIO as oiio

# The description of --help.
DESCRIPTION = "Makes the figures of ZDefocus-tutorial.md."
MAX_WIDTH, MAX_HEIGHT = 960, 540  # the largest figure
GAP = 8  # the grey gap between the panels of a figure, in pixels
GREY = 0.5  # the canvas, in sRGB code values
W2 = (MAX_WIDTH - GAP) // 2
W3 = (MAX_WIDTH - 2 * GAP) // 3
W4 = (MAX_WIDTH - 3 * GAP) // 4
# The width of a panel of 16:9 images in a figure of two rows of two.
W22 = int((MAX_HEIGHT - GAP) // 2 * 16 / 9)
# The time limit of a hostDemo run, in seconds; timeout then sends SIGTERM.
TIMEOUT = "900"
# GNU timeout is gtimeout in MacPorts.
TIMEOUT_COMMAND = shutil.which("gtimeout") or "timeout"

# ZDefocusCImg's choice options, by index (CImgZDefocus.cpp).
OUTPUT_FOCAL_PLANE, OUTPUT_LAYER, OUTPUT_FILTER_SHAPE = 1, 2, 3
FILTER_BLADED = 1

# The Spring shots of the plates, and the disparity (the R channel of their
# depth files, Far = 0) that the tutorial puts in focus.
CREATURE = "sp_0038_0101_creature"
RIBS = "sp_0021_0103_ribs"
RACK = "sp_0005_0001_rackfocus"
FOCUS = {CREATURE: 6.016, RIBS: 37.03, RACK: 14.64}
# The girl of the creature frame and of the rack focus frame, for the
# highlights and the rack focus.
GIRL_FOCUS = {CREATURE: 21.9, RACK: 95.0}
# The settings of the Spring figures: Size 15, Maximum Size 40.
SPRING = {"size": 15, "maxSize": 40}

# Crops, as (x, y, width, height) in pixels from the top left of the frame.
GIRL_HEAD = (640, 620, 360, 300)  # the girl of the creature frame
RIBS_GIRL = (548, 259, 480, 270)  # the girl of the ribs frame and the rock
STALK_TIPS = (1150, 20, 320, 180)  # the bright stalk tips of the creature
RIBS_ROCK = (399, 190, 320, 180)  # the rock behind the girl of the ribs frame

# The synthetic scene: 960 by 540 pixels, inverse depth (Far = 0) in focus at
# 1, Size 10 and Maximum Size 25: the background (0.25) blurs by 7.5 pixels,
# the bar (3) by 20.
SYNTH_W, SYNTH_H = 960, 540
SYNTH = {"focus": 1, "size": 10, "maxSize": 25}
SQUARE = (300.5, 660.0, 120.0, 420.0)  # x0, x1, y0, y1
BAR = (600.0, 660.0)  # x0, x1, over the whole height
ROWS = slice(200, 340)  # rows well inside the square
# The left edge of the square, magnified in the depth-edge figures.
EDGE_CROP = (284, 224, 32, 32)
MAGNIFY = 7
# Below the square, across the blurred bar: where Fill Foreground acts.
BAR_CROP = (572, 450, 118, 60)
# The top left corner of the square, where the layered blur darkens.
CORNER_CROP = (270, 95, 90, 50)


def srgb(linear: np.ndarray) -> np.ndarray:
    """Encodes linear values in sRGB, clipped to [0, 1].

    This is what the viewer's default display transform does.

    Args:
        linear: The linear values.

    Returns:
        The sRGB code values in [0, 1].
    """
    x = np.clip(np.nan_to_num(linear), 0.0, 1.0)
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


def write_pfm(path: str, image: np.ndarray) -> None:
    """Writes an image as a little-endian PFM file, which hostDemo reads.

    Args:
        path: The file.
        image: The image, rows from the top: (height, width, 3) for RGB, or
            (height, width) for a single channel, such as an alpha.
    """
    grey = image.ndim == 2
    rows = np.ascontiguousarray(
        image[::-1] if grey else image[::-1, :, :3], dtype="<f4"
    )
    with open(path, "wb") as f:
        kind = b"Pf" if grey else b"PF"
        f.write(b"%s\n%d %d\n-1.0\n" % (kind, image.shape[1], image.shape[0]))
        f.write(rows.tobytes())


def read_pfm(path: str) -> np.ndarray:
    """Reads an RGB PFM file that hostDemo wrote.

    Args:
        path: The file.

    Returns:
        The image, (height, width, 3), rows from the top.
    """
    with open(path, "rb") as f:
        kind = f.readline().strip()
        width, height = map(int, f.readline().split())
        scale = float(f.readline())
        data = np.frombuffer(f.read(), "<f4" if scale < 0 else ">f4")
    channels = 3 if kind == b"PF" else 1
    image = data.reshape(height, width, channels)[::-1]
    if channels == 1:
        image = np.repeat(image, 3, axis=2)
    return image.astype(np.float32)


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


def crop(image: np.ndarray, box: tuple[int, int, int, int]) -> np.ndarray:
    """Returns a part of an image.

    Args:
        image: The image, rows from the top.
        box: (x, y, width, height) from the top left.

    Returns:
        The part.
    """
    x, y, w, h = box
    return image[y : y + h, x : x + w]


def magnify(image: np.ndarray, factor: int) -> np.ndarray:
    """Magnifies an image by repeating its pixels, so that they show.

    Args:
        image: The image.
        factor: The number of copies of each pixel along each axis.

    Returns:
        The magnified image.
    """
    return np.repeat(np.repeat(image, factor, axis=0), factor, axis=1)


def panel(image: np.ndarray, width: int) -> np.ndarray:
    """Encodes a linear image in sRGB at a figure width.

    Args:
        image: The linear image.
        width: The width of the panel, in pixels.

    Returns:
        The sRGB panel, scaled to that width with the same aspect ratio.
    """
    height = int(round(image.shape[0] * width / image.shape[1]))
    if image.shape[1] != width:
        image = resize(image, width, height)
    return srgb(image)


def write_figure(path: str, rows: list[list[np.ndarray]]) -> None:
    """Places sRGB panels on a grey canvas and writes the figure.

    Args:
        path: The PNG file.
        rows: The panels, row by row; the panels of a row have the same height.

    Raises:
        SystemExit: The figure is larger than MAX_WIDTH by MAX_HEIGHT.
    """
    heights = [max(p.shape[0] for p in row) for row in rows]
    widths = [
        sum(p.shape[1] for p in row) + GAP * (len(row) - 1) for row in rows
    ]
    height = sum(heights) + GAP * (len(rows) - 1)
    width = max(widths)
    if width > MAX_WIDTH or height > MAX_HEIGHT:
        raise SystemExit("%s: %d x %d is too large" % (path, width, height))
    canvas = np.full((height, width, 3), GREY, np.float32)
    y = 0
    for row, row_height in zip(rows, heights):
        x = 0
        for p in row:
            canvas[y : y + p.shape[0], x : x + p.shape[1]] = p[:, :, :3]
            x += p.shape[1] + GAP
        y += row_height + GAP
    code = np.round(np.clip(canvas, 0, 1) * 255).astype(np.uint8)
    out = oiio.ImageBuf(np.ascontiguousarray(code))
    if not out.write(path, oiio.UINT8):
        raise SystemExit("%s: %s" % (path, out.geterror()))


def cover(
    x: np.ndarray, y: np.ndarray, box: tuple[float, float, float, float]
) -> np.ndarray:
    """Returns the area of each pixel that a rectangle covers.

    Args:
        x: The left of each pixel.
        y: The top of each pixel.
        box: The rectangle, (x0, x1, y0, y1).

    Returns:
        The covered fraction of each pixel [x, x + 1) x [y, y + 1).
    """
    x0, x1, y0, y1 = box
    cx = np.clip(np.minimum(x + 1, x1) - np.maximum(x, x0), 0, 1)
    cy = np.clip(np.minimum(y + 1, y1) - np.maximum(y, y0), 0, 1)
    return cx * cy


def synthetic_scene(
    edge: str, bar: bool = True, hdr: float = 1.0, dark: float = 1.0
) -> tuple[np.ndarray, np.ndarray]:
    """Draws the synthetic scene of the occlusion figures.

    A textured background far behind the focus, an in-focus grey checker
    square, and a red bar in front of the focus over the right part of the
    square.

    Args:
        edge: The depth edge of the square: "matched" (the depth of each pixel
            is that of the colour that covers most of it), "antialiased" (an
            antialiased colour and depth), "dilated" or "eroded" (the square's
            depth 2 pixels wider or narrower than its colour), or "none" (no
            square, the reference of the halo).
        bar: Whether the red bar is there.
        hdr: The factor of the background's brightness.
        dark: The factor of the square's brightness.

    Returns:
        The image and the depth (the inverse depth in all channels).
    """
    y, x = np.mgrid[0:SYNTH_H, 0:SYNTH_W].astype(np.float32)
    background = np.dstack(
        [
            0.05 + 0.10 * (np.sin(x / 3.0) > 0),
            0.25 + 0.20 * (np.sin(y / 4.0 + x / 7.0) > 0),
            0.6 + 0 * x,
        ]
    ) * np.float32(hdr)
    checker = 0.6 + 0.2 * ((np.floor(x / 6) + np.floor(y / 6)) % 2)
    square = np.dstack([checker] * 3) * np.float32(dark)
    if edge == "none":
        colour = depth_cover = np.zeros_like(x)
    else:
        exact = cover(x, y, SQUARE)
        colour = exact if edge == "antialiased" else (exact >= 0.5) * 1.0
        if edge in ("dilated", "eroded"):
            d = 2.0 if edge == "dilated" else -2.0
            x0, x1, y0, y1 = SQUARE
            grown = cover(x, y, (x0 - d, x1, y0 - d, y1 + d))
            depth_cover = (grown >= 0.5) * 1.0
        else:
            depth_cover = colour
    image = background * (1 - colour[..., None]) + square * colour[..., None]
    depth = 0.25 * (1 - depth_cover) + 1.0 * depth_cover
    if bar:
        b = (cover(x, y, (BAR[0], BAR[1], -10.0, SYNTH_H + 10.0)) >= 0.5) * 1.0
        red = np.array([0.9, 0.1, 0.1], np.float32)
        image = image * (1 - b[..., None]) + red * b[..., None]
        depth = depth * (1 - b) + 3.0 * b
    return image.astype(np.float32), np.dstack([depth] * 3).astype(np.float32)


class Maker:
    """Renders with hostDemo, measures, and writes the figures.

    Attributes:
        footage: The footage folder.
        hostdemo: hostDemo, or a wrapper that runs it.
        work: The scratch folder, absolute.
        out: The folder of the figures, absolute.
        numbers: The numbers that the tutorial quotes, by name.
    """

    def __init__(
        self, footage: str, hostdemo: str, work: str, out: str
    ) -> None:
        """Creates the folders.

        Args:
            footage: The footage folder.
            hostdemo: hostDemo, or a wrapper.
            work: The scratch folder.
            out: The folder of the figures.
        """
        self.footage = os.path.abspath(footage)
        self.hostdemo = hostdemo
        self.work = os.path.abspath(work)
        self.out = os.path.abspath(out)
        self.numbers: dict[str, Any] = {}
        os.makedirs(self.work, exist_ok=True)
        os.makedirs(self.out, exist_ok=True)

    def plate(self, shot: str, kind: str) -> str:
        """Converts a plate of the footage to a PFM file for hostDemo.

        Args:
            shot: The shot, such as sp_0038_0101_creature.
            kind: "image" or "depth".

        Returns:
            The PFM file in the scratch folder.
        """
        pfm = os.path.join(self.work, "%s_%s.pfm" % (shot, kind))
        if not os.path.exists(pfm):
            exr = os.path.join(self.footage, shot, "%s_%s.exr" % (shot, kind))
            write_pfm(pfm, read_rgb(exr))
        return pfm

    def image(self, shot: str, kind: str = "image") -> np.ndarray:
        """Reads a plate of the footage.

        Args:
            shot: The shot.
            kind: "image" or "depth".

        Returns:
            The plate, rows from the top.
        """
        return read_pfm(self.plate(shot, kind))

    def synthetic(self, name: str, **scene: Any) -> tuple[str, str]:
        """Writes a synthetic scene for hostDemo.

        Args:
            name: The name of its files.
            **scene: The arguments of synthetic_scene.

        Returns:
            The image and depth PFM files.
        """
        image, depth = synthetic_scene(**scene)
        paths = (
            os.path.join(self.work, "%s_image.pfm" % name),
            os.path.join(self.work, "%s_depth.pfm" % name),
        )
        write_pfm(paths[0], image)
        write_pfm(paths[1], depth)
        return paths

    def render(
        self,
        name: str,
        inputs: dict[str, str],
        params: dict[str, Any],
        size: tuple[int, int],
        plugin: str = "net.sf.cimg.CImgZDefocus",
    ) -> np.ndarray:
        """Renders a plug-in with hostDemo, unless the render is there.

        Args:
            name: The name of the render in the scratch folder.
            inputs: The hostDemo input of each clip (Source, Depth), such as
                "file:<pfm>#opaque#rgb".
            params: The parameters, by script name (a choice by its index).
            size: The width and height of the render, from the bottom left.
            plugin: The plug-in identifier.

        Returns:
            The render, rows from the top.

        Raises:
            SystemExit: hostDemo fails.
        """
        prefix = os.path.join(self.work, name)
        result = prefix + ".0main.pfm"
        if not os.path.exists(result):
            command = [
                TIMEOUT_COMMAND, "-s", "TERM", TIMEOUT, self.hostdemo,
                "--no-cache", "--no-std-paths", "--quiet", "-p", plugin,
                "-d", "float", "--format", "pfm", "--frames", "0",
                "--par=1", "--views=main", "-i", "Mask=none",
                "-i", "Filter=none", "--window", "0,0,%d,%d" % size,
                "-o", prefix,
            ]  # fmt: skip
            for clip, spec in inputs.items():
                command += ["-i", "%s=%s" % (clip, spec)]
            for key, value in params.items():
                command += ["-s", "%s=%s" % (key, value)]
            run = subprocess.run(
                command, capture_output=True, text=True, check=False
            )
            if run.returncode != 0 or not os.path.exists(result):
                raise SystemExit(
                    "hostDemo failed (%d): %s\n%s"
                    % (run.returncode, " ".join(command), run.stdout[-3000:])
                )
        return read_pfm(result)

    def zdefocus(
        self, name: str, shot: str, params: dict[str, Any]
    ) -> np.ndarray:
        """Renders ZDefocusCImg on a Spring shot, with the Spring settings.

        Args:
            name: The name of the render.
            shot: The shot.
            params: The parameters, on top of Size, Maximum Size and the
                shot's focus.

        Returns:
            The render.
        """
        inputs = {
            "Source": "file:%s#opaque#rgb" % self.plate(shot, "image"),
            "Depth": "file:%s#rgb" % self.plate(shot, "depth"),
        }
        values = dict(SPRING, focus=FOCUS[shot])
        values.update(params)
        return self.render(name, inputs, values, (1920, 1080))

    def zdefocus_synthetic(
        self, name: str, params: dict[str, Any], **scene: Any
    ) -> np.ndarray:
        """Renders ZDefocusCImg on a synthetic scene.

        Args:
            name: The name of the render and of the scene's files.
            params: The parameters, on top of SYNTH.
            **scene: The arguments of synthetic_scene.

        Returns:
            The render.
        """
        image, depth = self.synthetic(name, **scene)
        inputs = {
            "Source": "file:%s#opaque#rgb" % image,
            "Depth": "file:%s#rgb" % depth,
        }
        values: dict[str, Any] = dict(SYNTH)
        values.update(params)
        return self.render(name, inputs, values, (SYNTH_W, SYNTH_H))

    def write(self, name: str, rows: list[list[np.ndarray]]) -> None:
        """Writes a figure into the output folder.

        Args:
            name: The file name, without .png.
            rows: The sRGB panels, row by row.
        """
        path = os.path.join(self.out, name + ".png")
        write_figure(path, rows)
        print("wrote %s" % path, flush=True)

    # The figures, in the order of the tutorial.

    def fig_plates(self) -> None:
        """The creature frame and its disparity."""
        image = self.image(CREATURE)
        disparity = self.image(CREATURE, "depth")[:, :, :1]
        grey = np.repeat(np.clip(disparity / 25.0, 0, 1), 3, axis=2)
        # The grey of the panel is the disparity in sRGB code values.
        linear = np.where(
            grey <= 0.04045, grey / 12.92, ((grey + 0.055) / 1.055) ** 2.4
        )
        self.write("plates", [[panel(image, W2), panel(linear, W2)]])
        d = self.image(CREATURE, "depth")
        self.numbers["plates"] = {
            "infinity_fraction": float((d[:, :, 0] == 0).mean()),
            "creature_disparity": FOCUS[CREATURE],
            "creature_depth_m": float(3232.3232323232323 * 0.065 / 6.016),
        }

    def fig_focal_plane(self) -> None:
        """Focal Plane Setup and the Result on the creature frame."""
        setup = self.zdefocus(
            "creature-focalplane", CREATURE, {"output": OUTPUT_FOCAL_PLANE}
        )
        result = self.zdefocus("creature-result", CREATURE, {})
        self.write("focal-plane", [[panel(setup, W2), panel(result, W2)]])
        depth = self.zdefocus(
            "creature-depth-math",
            CREATURE,
            {"depthChannel": 1, "depthType": 1, "focus": 34.92},
        )
        self.numbers["depth_vs_disparity"] = {
            "max_abs": float(np.abs(depth - result).max()),
            "mean_abs": float(np.abs(depth - result).mean()),
        }

    def fig_near_fill(self) -> None:
        """Fill Foreground on and off on the girl in front of the creature."""
        source = self.image(CREATURE)
        on = self.zdefocus("creature-result", CREATURE, {})
        off = self.zdefocus("creature-nofill", CREATURE, {"fillForeground": 0})
        self.write(
            "near-fill",
            [[panel(crop(a, GIRL_HEAD), W3) for a in (source, on, off)]],
        )
        d = self.image(CREATURE, "depth")[:, :, 0]
        s = d / FOCUS[CREATURE] - 1
        focus = np.abs(s) < 1e-3
        diff = np.abs(on - off).max(axis=2)
        self.numbers["near_fill"] = {
            "max_abs_on_off": float(diff.max()),
            "max_abs_on_off_in_focus": float(diff[focus].max()),
        }

    def fig_far_behind(self) -> None:
        """The in-focus girl of the ribs frame in front of the blurred rock."""
        source = self.image(RIBS)
        result = self.zdefocus("ribs-result", RIBS, {})
        no_inside = self.zdefocus("ribs-noinside", RIBS, {"blurInside": 0})
        self.write(
            "far-behind",
            [
                [
                    panel(crop(source, RIBS_GIRL), W2),
                    panel(crop(result, RIBS_GIRL), W2),
                ]
            ],
        )
        # The pixels that the defocus does not blur (a blur radius below
        # 0.4 pixel), within 3 pixels of a pixel behind the focus that is
        # blurred by more than 2 pixels.
        d = self.image(RIBS, "depth")[:, :, 0]
        blur = SPRING["size"] * (d / FOCUS[RIBS] - 1)
        far = blur < -2
        near_far = np.zeros_like(far)
        for dy in range(-3, 4):
            for dx in range(-3, 4):
                near_far |= np.roll(np.roll(far, dy, axis=0), dx, axis=1)
        sharp = (np.abs(blur) < 0.4) & near_far
        diff = np.abs(no_inside - source).max(axis=2)
        self.numbers["far_behind"] = {
            "sharp_next_to_far_pixels": int(sharp.sum()),
            "max_abs_blur_inside_off": float(diff[sharp].max()),
            "p99_abs_blur_inside_off": float(np.percentile(diff[sharp], 99)),
        }

    def fig_synthetic(self) -> None:
        """The synthetic scene, its Focal Plane Setup and its renders."""
        image, _ = synthetic_scene("matched")
        setup = self.zdefocus_synthetic(
            "synth-setup", {"output": OUTPUT_FOCAL_PLANE}, edge="matched"
        )
        result = self.zdefocus_synthetic("synth-result", {}, edge="matched")
        no_fill = self.zdefocus_synthetic(
            "synth-nofill", {"fillForeground": 0}, edge="matched"
        )
        self.write(
            "synthetic",
            [
                [panel(image, W3), panel(setup, W3), panel(result, W3)],
                [
                    panel(magnify(crop(result, BAR_CROP), 4), W2),
                    panel(magnify(crop(no_fill, BAR_CROP), 4), W2),
                ],
            ],
        )
        no_inside = self.zdefocus_synthetic(
            "synth-noinside", {"blurInside": 0}, edge="matched"
        )
        # The red that the blurred bar adds to the square, at 4, 8, 12 and 16
        # pixels to the left of the bar, and how far it reaches.
        red = (result[ROWS, :, 0] - result[ROWS, :, 1]).mean(axis=0) - (
            image[ROWS, :, 0] - image[ROWS, :, 1]
        ).mean(axis=0)
        x_bar = int(BAR[0])
        reach = [x for x in range(x_bar - 40, x_bar) if red[x] > 0.01]
        inside = slice(int(SQUARE[0]) + 1, x_bar - 30)
        self.numbers["synthetic"] = {
            "red_excess": {
                str(k): round(float(red[x_bar - k]), 3) for k in (4, 8, 12, 16)
            },
            "red_reach_px": x_bar - min(reach) if reach else 0,
            "square_max_abs_blur_inside_off": float(
                np.abs(no_inside[ROWS, inside] - image[ROWS, inside]).max()
            ),
            "square_mean_abs_blur_inside_on": float(
                np.abs(result[ROWS, inside] - image[ROWS, inside]).mean()
            ),
            "fill_off_vs_on_max_abs": float(np.abs(no_fill - result).max()),
        }

    def fig_depth_edges(self) -> None:
        """The halo at the square's edge, for four depth edges."""
        reference = self.zdefocus_synthetic(
            "synth-none", {"blurInside": 0}, edge="none", bar=False
        )
        panels = []
        halo = {}
        x_edge = int(SQUARE[0])
        for edge in ("matched", "antialiased", "dilated", "eroded"):
            result = self.zdefocus_synthetic(
                "synth-edge-%s" % edge, {"blurInside": 0}, edge=edge, bar=False
            )
            panels.append(panel(magnify(crop(result, EDGE_CROP), MAGNIFY), W4))
            # The difference with the blurred background alone, on the 15
            # columns just outside the square, averaged over the rows.
            ring = np.abs(
                result[ROWS, x_edge - 15 : x_edge]
                - reference[ROWS, x_edge - 15 : x_edge]
            ).mean(axis=(0, 2))
            halo[edge] = [round(float(v), 3) for v in ring]
        self.write("depth-edges", [panels])
        self.numbers["depth_edges"] = {
            "halo_by_column": halo,
            "halo_max": {k: max(v) for k, v in halo.items()},
        }

    def fig_hdr_edge(self) -> None:
        """Blur Inside on and off at an in-focus edge on a bright background."""
        scene: dict[str, Any] = {"bar": False, "hdr": 8.0, "dark": 0.1}
        image, _ = synthetic_scene("matched", **scene)
        on = self.zdefocus_synthetic(
            "synth-hdr-on", {}, edge="matched", **scene
        )
        off = self.zdefocus_synthetic(
            "synth-hdr-off", {"blurInside": 0}, edge="matched", **scene
        )
        self.write(
            "hdr-edge",
            [
                [
                    panel(magnify(crop(a, EDGE_CROP), MAGNIFY), W3)
                    for a in (image, on, off)
                ]
            ],
        )
        x_edge = int(SQUARE[0])  # the first column of the square
        self.numbers["hdr_edge"] = {
            "background_mean": float(image[ROWS, : x_edge - 20].mean()),
            "edge_column_input": float(image[ROWS, x_edge].mean()),
            "edge_column_blur_inside_on": float(on[ROWS, x_edge].mean()),
            "edge_column_blur_inside_off": float(off[ROWS, x_edge].mean()),
            "second_column_blur_inside_on": float(on[ROWS, x_edge + 1].mean()),
            "outside_column_blur_inside_on": float(on[ROWS, x_edge - 1].mean()),
            "outside_column_blur_inside_off": float(
                off[ROWS, x_edge - 1].mean()
            ),
        }

    def fig_filter_shapes(self) -> None:
        """Filter Shape Setup of four apertures."""
        inputs = {"Source": "solid:0,0,0,1", "Depth": "solid:0,0,0,1"}
        shapes = [
            ("disc", {}),
            ("gaussian", {"filterShape": 0}),
            ("bladed", {"filterType": FILTER_BLADED}),
            (
                "bladed-anamorphic",
                {
                    "filterType": FILTER_BLADED,
                    "blades": 7,
                    "roundness": 0.5,
                    "aspectRatio": 0.6,
                },
            ),
        ]
        panels = []
        for name, params in shapes:
            values = dict(params, output=OUTPUT_FILTER_SHAPE, maxSize=40)
            kernel = self.render("shape-" + name, inputs, values, (255, 255))
            panels.append(panel(kernel, W4))
        self.write("filter-shapes", [panels])

    def fig_highlights(self) -> None:
        """Gamma Correction and Bloom on the creature's bright stalk tips."""
        girl = {"focus": GIRL_FOCUS[CREATURE]}
        disc = self.zdefocus("tips-disc", CREATURE, girl)
        bloom_only = dict(girl, bloom=1, bloomThreshold=0.3, bloomGain=4)
        bloom = dict(bloom_only, bloomGamma=1)
        gamma = self.zdefocus("tips-gamma", CREATURE, dict(girl, bloomGamma=1))
        bloom_alone = self.zdefocus("tips-bloomonly", CREATURE, bloom_only)
        bloomed = self.zdefocus("tips-bloom", CREATURE, bloom)
        source = self.image(CREATURE)
        self.write(
            "highlights",
            [[panel(crop(a, STALK_TIPS), W3) for a in (source, disc, bloomed)]],
        )
        tips = crop(self.image(CREATURE), STALK_TIPS).mean(axis=2) > 0.6
        self.numbers["highlights"] = {
            "tips_mean_" + key: float(
                crop(render, STALK_TIPS).mean(axis=2)[tips].mean()
            )
            for key, render in (
                ("disc", disc),
                ("gamma", gamma),
                ("bloom_alone", bloom_alone),
                ("bloom", bloomed),
            )
        }

    def fig_layers(self) -> None:
        """Layer Setup and banding, with the automatic spacing and 3 layers."""
        few = {"autoLayerSpacing": 0, "layers": 3, "layerCurve": 0}
        source = self.image(RIBS)
        d = self.image(RIBS, "depth")[:, :, 0]
        sharp = np.abs(SPRING["size"] * (d / FOCUS[RIBS] - 1)) < 0.3
        setups, results = [], []
        for name, params in (("auto", {}), ("three", few)):
            setup = self.zdefocus(
                "ribs-layers-" + name, RIBS, dict(params, output=OUTPUT_LAYER)
            )
            result = self.zdefocus("ribs-banding-" + name, RIBS, params)
            setups.append(panel(setup, W22))
            results.append(panel(crop(result, RIBS_ROCK), W22))
            change = np.abs(result - source).max(axis=2)[sharp]
            self.numbers.setdefault("layers", {})[
                "in_focus_mean_change_" + name
            ] = float(change.mean())
        self.write("layers", [setups, results])

    def fig_rack_focus(self) -> None:
        """The rack focus frame, focused on the rock and on the girl."""
        rock = self.zdefocus("rack-rock", RACK, {})
        girl = self.zdefocus("rack-girl", RACK, {"focus": GIRL_FOCUS[RACK]})
        self.write("rack-focus", [[panel(rock, W2), panel(girl, W2)]])

    def fig_layered_defocus(self) -> None:
        """DefocusCImg on three matted layers, merged, against ZDefocusCImg."""
        image, depth = synthetic_scene("matched")
        q = depth[:, :, 0]
        layers = [(q < 0.5, 7.5), ((q >= 0.5) & (q < 2), 0.0), (q >= 2, 20.0)]
        merged = np.zeros(image.shape[:2] + (4,), np.float32)
        for index, (matte, radius) in enumerate(layers):
            alpha = matte.astype(np.float32)
            rgb = image * alpha[..., None]
            if radius > 0:
                base = os.path.join(self.work, "layer%d" % index)
                write_pfm(base + "_rgb.pfm", rgb)
                write_pfm(base + "_alpha.pfm", alpha)
                inputs = {
                    "Source": "file:%s_rgb.pfm+%s_alpha.pfm#premult"
                    % (base, base)
                }
                blurred = self.render(
                    "layer%d-blur" % index,
                    inputs,
                    {"defocus": radius},
                    (SYNTH_W, SYNTH_H),
                    plugin="net.sf.cimg.CImgDefocus",
                )
                alpha_file = os.path.join(
                    self.work, "layer%d-blur.0main.alpha.pfm" % index
                )
                alpha = read_pfm(alpha_file)[:, :, 0]
                rgb = blurred
            # "over": the nearer layer over what is merged so far.
            merged[:, :, :3] = rgb + (1 - alpha[..., None]) * merged[:, :, :3]
            merged[:, :, 3] = alpha + (1 - alpha) * merged[:, :, 3]
        layered = merged[:, :, :3]
        result = self.zdefocus_synthetic("synth-result", {}, edge="matched")
        self.write(
            "layered-defocus",
            [
                [panel(layered, W22), panel(result, W22)],
                [
                    panel(magnify(crop(layered, CORNER_CROP), 5), W22),
                    panel(magnify(crop(result, CORNER_CROP), 5), W22),
                ],
            ],
        )
        x_edge = int(SQUARE[0])
        self.numbers["layered_defocus"] = {
            "ring_min_luma_layered": float(
                layered[ROWS, x_edge - 6 : x_edge].mean(axis=2).min()
            ),
            "ring_min_luma_zdefocus": float(
                result[ROWS, x_edge - 6 : x_edge].mean(axis=2).min()
            ),
            "background_mean_luma": float(
                result[ROWS, x_edge - 60 : x_edge - 30].mean()
            ),
        }


def main() -> None:
    """Makes the figures named on the command line, or all of them."""
    here = os.path.dirname(os.path.abspath(__file__))
    # DESCRIPTION, not __doc__, which is None under python -OO.
    parser = argparse.ArgumentParser(description=DESCRIPTION)
    parser.add_argument("--footage", required=True, help="the footage folder")
    parser.add_argument("--hostdemo", required=True, help="hostDemo")
    parser.add_argument(
        "--work",
        required=True,
        help="a scratch folder, whose renders are reused: empty to re-render",
    )
    parser.add_argument(
        "--out",
        default=os.path.join(here, "tutorial"),
        help="the folder of the figures",
    )
    parser.add_argument(
        "--only", default="", help="the figures to make, separated by commas"
    )
    args = parser.parse_args()
    maker = Maker(args.footage, args.hostdemo, args.work, args.out)
    figures: dict[str, Callable[[], None]] = {
        "plates": maker.fig_plates,
        "focal-plane": maker.fig_focal_plane,
        "near-fill": maker.fig_near_fill,
        "far-behind": maker.fig_far_behind,
        "synthetic": maker.fig_synthetic,
        "depth-edges": maker.fig_depth_edges,
        "hdr-edge": maker.fig_hdr_edge,
        "filter-shapes": maker.fig_filter_shapes,
        "highlights": maker.fig_highlights,
        "layers": maker.fig_layers,
        "layered-defocus": maker.fig_layered_defocus,
        "rack-focus": maker.fig_rack_focus,
    }
    only = [n for n in args.only.split(",") if n]
    unknown = sorted(set(only) - set(figures))
    if unknown:
        raise SystemExit("unknown figures: %s" % ", ".join(unknown))
    for name, make in figures.items():
        if not only or name in only:
            make()
    with open(os.path.join(maker.work, "numbers.json"), "w") as f:
        json.dump(maker.numbers, f, indent=1, sort_keys=True)
    print(json.dumps(maker.numbers, indent=1, sort_keys=True))


if __name__ == "__main__":
    main()
