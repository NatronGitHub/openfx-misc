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
"""Makes the figures of ScreenKeyer.md, the PNG files next to this script.

Python 3 standard library plus rsvg-convert (librsvg): each figure is drawn
as an SVG document in memory, which rsvg-convert renders to a PNG file at
twice its size:

    python3 ScreenKeyer/doc/figures.py

The figures are computed from the formulas of ScreenKeyer.cpp, written again
here: the weights and the visiting order of the grow operator (growKernel),
and the profile of the softness blur, three passes of a box of real radius
size / 3 (boxPass, blurPlane). They illustrate the method; they are not a
test of the plug-in.
"""

import math
import os
import struct
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
COLORS = ("#d62728", "#2ca02c", "#1f77b4", "#9467bd")
SVG = ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
       'font-family="sans-serif">')
WHITE = '<rect width="100%" height="100%" fill="white"/>'
TEXT = '<text x="%s" y="%s" font-size="%d" text-anchor="%s">%s</text>'
LINE = ('<line x1="%s" y1="%s" x2="%s" y2="%s" stroke="%s"%s/>')
THICK = ' stroke-width="3"'


def png_without_metadata(data):
    """The PNG data with only its critical chunks (IHDR, PLTE, IDAT, IEND),
    so that the file holds no metadata."""
    out, pos = [data[:8]], 8
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        end = pos + 12 + length
        if data[pos + 4:pos + 8] in (b"IHDR", b"PLTE", b"IDAT", b"IEND"):
            out.append(data[pos:end])
        pos = end
    return b"".join(out)


def save(name, svg):
    """Renders the SVG document svg at twice its size to the PNG file name
    next to this script."""
    png = subprocess.run(["rsvg-convert", "--zoom", "2", "--format", "png"],
                         input=svg.encode("utf-8"), stdout=subprocess.PIPE,
                         check=True).stdout
    with open(os.path.join(HERE, name), "wb") as f:
        f.write(png_without_metadata(png))


def grow_order(radius):
    """The offsets of the grow operator of size radius, in visiting order,
    with their weights (as growKernel: the core rectangle first from sqrt(2) up,
    then the others in raster order, dy then dx ascending)."""
    reach = int(math.ceil(radius + 1.))
    core = math.floor(radius / math.sqrt(2.)) >= 1
    hy = int(math.floor(radius / math.sqrt(2.))) if core else -1
    hx = int(math.floor(math.sqrt(radius * radius - hy * hy))) if core else -1

    def weight(dx, dy):
        if dx == 0 and dy == 0:
            return 1.
        return min(max(radius + 1. - math.hypot(dx, dy), 0.), 1.)

    first, rest = [], []
    for dy in range(-reach, reach + 1):
        for dx in range(-reach, reach + 1):
            w = weight(dx, dy)
            if w <= 0.:
                continue
            in_core = core and abs(dy) <= hy and abs(dx) <= hx
            (first if in_core else rest).append((dx, dy, w))
    return first + rest, (hx, hy)


def grow_kernel_figure(radius):
    """The kernel of a grow of size radius: each offset shaded by its weight
    and numbered in the order the chain visits it, the core rectangle
    outlined."""
    order, (hx, hy) = grow_order(radius)
    reach = int(math.ceil(radius + 1.))
    cell, margin = 40, 30
    n = 2 * reach + 1
    size = n * cell + 2 * margin
    out = [SVG % (size, size + 24), WHITE]
    rank = {(dx, dy): (i + 1, w) for i, (dx, dy, w) in enumerate(order)}
    for dy in range(-reach, reach + 1):
        for dx in range(-reach, reach + 1):
            x = margin + (dx + reach) * cell
            y = margin + (reach - dy) * cell  # dy up
            r, w = rank.get((dx, dy), (None, 0.))
            g = int(round(255 - 175 * w))
            out.append('<rect x="%d" y="%d" width="%d" height="%d" '
                       'fill="rgb(%d,%d,255)" stroke="#888"/>'
                       % (x, y, cell, cell, g, g))
            if r is not None:
                out.append(TEXT % ("%d" % (x + cell // 2),
                                   "%d" % (y + cell // 2 + 2), 13, "middle",
                                   "%d" % r))
                out.append(TEXT % ("%d" % (x + cell // 2),
                                   "%d" % (y + cell - 5), 9, "middle",
                                   "%.2f" % w))
    if hx >= 0:
        out.append('<rect x="%d" y="%d" width="%d" height="%d" fill="none" '
                   'stroke="#d62728" stroke-width="3"/>'
                   % (margin + (reach - hx) * cell,
                      margin + (reach - hy) * cell, (2 * hx + 1) * cell,
                      (2 * hy + 1) * cell))
    out.append(TEXT % ("%d" % (size // 2), "%d" % (size + 6), 13, "middle",
                       "grow of %g: visiting order and weight (dy up)"
                       % radius))
    out.append("</svg>")
    return "\n".join(out) + "\n"


def softness_profile(size):
    """The 1-D profile of the softness blur of size size: three passes of the
    box of real radius rho = size / 3 (weight 1 on |i| <= floor(rho),
    rho - floor(rho) on the next offset, normalised)."""
    rho = size / 3.
    n, f = int(math.floor(rho)), rho - math.floor(rho)
    box = {i: 1. for i in range(-n, n + 1)}
    if f > 0.:
        box[-n - 1] = box[n + 1] = f
    total = sum(box.values())
    box = {i: v / total for i, v in box.items()}
    prof = {0: 1.}
    for _ in range(3):
        nxt = {}
        for i, a in prof.items():
            for j, b in box.items():
                nxt[i + j] = nxt.get(i + j, 0.) + a * b
        prof = nxt
    return prof


def softness_figure(sizes):
    """The softness profiles of the sizes, as stems of each offset's
    weight."""
    w, h, ml, mr, mt, mb = 640, 300, 50, 20, 20, 44
    xmax, ymax = 6, 0.6

    def px(x):
        return ml + (x + xmax) / (2. * xmax) * (w - ml - mr)

    def py(y):
        return h - mb - y / ymax * (h - mt - mb)

    out = [SVG % (w, h), WHITE,
           LINE % (ml, "%.1f" % py(0), w - mr, "%.1f" % py(0), "black", ""),
           LINE % (ml, mt, ml, h - mb, "black", "")]
    for x in range(-xmax, xmax + 1):
        out.append(TEXT % ("%.1f" % px(x), "%.1f" % (py(0) + 14), 10,
                           "middle", "%d" % x))
    for y in (0.1, 0.2, 0.3, 0.4, 0.5, 0.6):
        out.append(LINE % (ml, "%.1f" % py(y), w - mr, "%.1f" % py(y),
                           "#ddd", ""))
        out.append(TEXT % (ml - 4, "%.1f" % (py(y) + 3), 10, "end",
                           "%g" % y))
    out.append(TEXT % ((ml + w - mr) // 2, h - 8, 11, "middle",
                       "pixel offset"))
    for k, s in enumerate(sizes):
        prof = softness_profile(s)
        dx = (k - (len(sizes) - 1) / 2.) * 0.12
        for i, v in sorted(prof.items()):
            if abs(i) <= xmax:
                out.append(LINE % ("%.1f" % px(i + dx), "%.1f" % py(0),
                                   "%.1f" % px(i + dx), "%.1f" % py(v),
                                   COLORS[k], THICK))
        ly = mt + 10 + 15 * k
        out.append(LINE % (w - mr - 150, ly, w - mr - 130, ly, COLORS[k],
                           THICK))
        out.append('<text x="%d" y="%d" font-size="11">Screen Softness %g'
                   '</text>' % (w - mr - 125, ly + 4, s))
    out.append("</svg>")
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    save("grow-kernel.png", grow_kernel_figure(2.5))
    save("softness-kernel.png", softness_figure((0.5, 1., 2., 5.)))
