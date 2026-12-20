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
"""Prints the expected values of the SectorStar cases of SectorStar.sh.

The values come from SupportExt's tools/sectorstar.py, the Python twin of
ofxsSectorStar.h, with the footprints that the plug-in uses: the canonical box
of an output pixel (hostDemo's project: 768x576 canonical, PAR 768/720) mapped
through the inverse of the Transform (ofxsMatInverseTransformCanonical) is a
parallelogram, and the pixel's color is
Color 1 * w1 + Color 0 * (win - w1) + Background * (1 - win), with w1 the mean
of (1 + s) / 2 inside the star (1/2 in the center disc) and win the fraction
of the pixel inside Radius. Radius is a fraction of the project height: its
default, 0.4, gives 0.4 * 576 = 230.4 canonical units at any PAR.

Usage, from the top of the source tree:
    python3 -I .github/tools/rendertest.d/SectorStar-expected.py
"""

import math
import os
import sys

_TOP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
sys.path.insert(0, os.path.join(_TOP, "SupportExt", "tools"))
sys.dont_write_bytecode = True
import sectorstar  # noqa: E402  (SupportExt/tools, after the path is set)

PROJECT_SIZE = (768.0, 576.0)
PROJECT_PAR = 768.0 / 720.0
CENTER = (0.5 * PROJECT_SIZE[0], 0.5 * PROJECT_SIZE[1])
RADIUS = 0.4 * PROJECT_SIZE[1]  # the default Radius, 0.4 of the project height


def _matmul(a, b):
    """Returns the product of the 3x3 matrices a and b (lists of rows)."""
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)]
            for i in range(3)]


def _translation(x, y):
    return [[1.0, 0.0, x], [0.0, 1.0, y], [0.0, 0.0, 1.0]]


def _scale(x, y):
    return [[x, 0.0, 0.0], [0.0, y, 0.0], [0.0, 0.0, 1.0]]


def _skew(skew_x, skew_y, order_yx):
    d = 1.0 + skew_x * skew_y
    return [[1.0 if order_yx else d, skew_x, 0.0],
            [skew_y, d if order_yx else 1.0, 0.0],
            [0.0, 0.0, 1.0]]


def _rotation(rads):
    s, c = math.sin(rads), math.cos(rads)
    return [[c, s, 0.0], [-s, c, 0.0], [0.0, 0.0, 1.0]]


def inverse_transform(translate=(0.0, 0.0), rotate=0.0, scale=(1.0, 1.0),
                      skew=(0.0, 0.0), skew_order_yx=False, center=CENTER):
    """Returns the canonical-to-chart matrix (ofxsMatInverseTransformCanonical).

    Args:
        translate: Translate, canonical.
        rotate: Rotate, in degrees.
        scale: Scale (x, y).
        skew: Skew X and Skew Y.
        skew_order_yx: Skew Order YX.
        center: Center, canonical.

    Returns:
        The 3x3 matrix, as a list of rows.
    """
    m = _translation(*center)
    for f in (_scale(1.0 / scale[0], 1.0 / scale[1]),
              _skew(-skew[0], -skew[1], not skew_order_yx),
              _rotation(math.radians(rotate)),
              _translation(-translate[0], -translate[1]),
              _translation(-center[0], -center[1])):
        m = _matmul(m, f)
    return m


def chart(cycles=144, radius=RADIUS, center_radius=0.05, center=CENTER,
          binary=False):
    """Returns the twin's parameters of the weights w1 and win.

    Args:
        cycles: Cycles.
        radius: Radius, canonical.
        center_radius: Center Radius.
        center: Center, canonical (the star's center).
        binary: Waveform Square.

    Returns:
        (the Params of w1, the Params of win).
    """
    r_min = center_radius * radius
    w1 = sectorstar.Params(cycles=cycles, mean=0.5, amplitude=0.5, r_min=r_min,
                           r_max=radius, inner=0.5, outer=0.0, binary=binary,
                           cx=center[0], cy=center[1])
    win = sectorstar.Params(cycles=1, mean=1.0, amplitude=0.0, r_min=r_min,
                            r_max=radius, inner=1.0, outer=0.0,
                            cx=center[0], cy=center[1])
    return w1, win


def pixel_weights(x, y, params, transform=None, render_scale=1.0,
                  par=PROJECT_PAR):
    """Returns (w1, win) of the output pixel (x, y).

    Args:
        x: The pixel's column, at the render scale.
        y: The pixel's row, at the render scale.
        params: The pair that chart() returns.
        transform: The keyword arguments of inverse_transform(), or None.
        render_scale: The render scale (the same along x and y).
        par: The pixel aspect ratio (hostDemo --par; the canonical project
            size stays 768x576).

    Returns:
        The weights of Color 1 and of the star in the pixel.
    """
    m = inverse_transform(**(transform or {}))
    m = _matmul(m, _scale(par / render_scale, 1.0 / render_scale))
    xc, yc = x + 0.5, y + 0.5
    cx = m[0][0] * xc + m[0][1] * yc + m[0][2]
    cy = m[1][0] * xc + m[1][1] * yc + m[1][2]
    e1 = (m[0][0], m[1][0])
    e2 = (m[0][1], m[1][1])
    return tuple(sectorstar.mean_over_parallelogram(p, cx, cy, e1, e2)
                 for p in params)


def color(weights, c0=0.0, c1=1.0, bg=0.18):
    """Returns a channel of the pixel color from its weights (w1, win)."""
    w1, win = weights
    return c1 * w1 + c0 * (win - w1) + bg * (1.0 - win)


def window_mean(x0, y0, x1, y1, params, **kwargs):
    """Returns the mean (w1, win) of the pixels of the window [x0, x1) x [y0, y1)."""
    ws = [pixel_weights(x, y, params, **kwargs)
          for y in range(y0, y1) for x in range(x0, x1)]
    n = float(len(ws))
    return sum(w[0] for w in ws) / n, sum(w[1] for w in ws) / n


def box_mean(x0, y0, x1, y1, params):
    """Returns the exact mean (w1, win) over a canonical box (no Transform)."""
    pts = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    return tuple(sectorstar.mean_over_polygon(p, pts) for p in params)


def main():
    """Prints each case's label and expected value."""
    star = chart()
    cases = [
        ("far pixel 500,400", pixel_weights(500, 400, star)),
        ("pixel across Radius 359,518", pixel_weights(359, 518, star)),
        ("PAR 2, pixel across Radius 191,518",
         pixel_weights(191, 518, star, par=2.0)),
        ("center pixel 359,287, Center Radius 0",
         pixel_weights(359, 287, chart(center_radius=0.0))),
        ("7 cycles 380,290", pixel_weights(380, 290, chart(cycles=7, center_radius=0.0))),
        ("square 500,400", pixel_weights(500, 400, chart(binary=True))),
        ("square light sector 515,287", pixel_weights(515, 287, chart(binary=True))),
        ("rotate 1.25 500,400", pixel_weights(500, 400, star, {"rotate": 1.25})),
        ("rotate 2.5 500,400", pixel_weights(500, 400, star, {"rotate": 2.5})),
        ("rotate 0.6 500,320", pixel_weights(500, 320, star, {"rotate": 0.6})),
        ("rotate -0.6 500,320 (a wrong direction)",
         pixel_weights(500, 320, star, {"rotate": -0.6})),
        ("rotate 0.625 500,400", pixel_weights(500, 400, star, {"rotate": 0.625})),
        ("scale 2,1 500,400", pixel_weights(500, 400, star, {"scale": (2.0, 1.0)})),
        ("scale 2,2 359,518", pixel_weights(359, 518, star, {"scale": (2.0, 2.0)})),
        ("translate 10,0 500,400",
         pixel_weights(500, 400, star, {"translate": (10.0, 0.0)})),
        ("skew 0.3,0.2 XY 500,400",
         pixel_weights(500, 400, star, {"skew": (0.3, 0.2)})),
        ("skew 0.3,0.2 YX 500,400",
         pixel_weights(500, 400, star, {"skew": (0.3, 0.2), "skew_order_yx": True})),
        ("center 400,300 rotate 0.6 500,400",
         pixel_weights(500, 400, chart(center=(400.0, 300.0)),
                       {"center": (400.0, 300.0), "rotate": 0.6})),
        ("box 384,300,480,340", box_mean(384.0, 300.0, 480.0, 340.0, star)),
        ("scale 0.5 pixel 200,150",
         pixel_weights(200, 150, star, render_scale=0.5)),
        ("full-scale window 400,300,402,302", window_mean(400, 300, 402, 302, star)),
    ]
    for label, weights in cases:
        print("%-45s %.9f" % (label, color(weights)))
    # the colors case: Color 0 (0.2, 0.4, 0.6, 0.8), Color 1 (1, 0.5, 0, 1), Background 0
    weights = pixel_weights(359, 518, star)
    print("%-45s %s" % ("colors 359,518", ",".join(
        "%.9f" % color(weights, c0, c1, 0.0)
        for c0, c1 in zip((0.2, 0.4, 0.6, 0.8), (1.0, 0.5, 0.0, 1.0)))))


if __name__ == "__main__":
    main()
