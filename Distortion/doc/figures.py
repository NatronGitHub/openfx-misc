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
"""Makes the figures of Distortion.md (the SVG sources and the PNG files next to this script).

Python 3 standard library, deterministic, plus rsvg-convert (librsvg), which renders each SVG to the PNG
that the .md shows, at twice its size, without metadata:

    python3 Distortion/doc/figures.py

The illustrations reimplement the formulas of Distortion.cpp and DistortionModel.cpp in one or two dimensions (the
radial part of the default lens model, the edge samples of the region of definition, the UV derivatives, the
stretched kernel): they show the method, they are not tests of the plug-ins.
"""

import math
import os
import struct
import subprocess
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
COLORS = ("#1f77b4", "#d62728", "#2ca02c", "#9467bd")


class Plot:
    """A minimal SVG line plot: axes, ticks, polylines, stems and a legend."""

    def __init__(self, width, height, xr, yr, title, xlabel="", ylabel=""):
        self.w, self.h = width, height
        self.x0, self.x1 = xr
        self.y0, self.y1 = yr
        self.ml, self.mr, self.mt, self.mb = 50, 15, 30, 40
        self.items = []
        self.legend = []
        self.title, self.xlabel, self.ylabel = title, xlabel, ylabel
        self.legend_x = None  # the left of the legend, in pixels (default: at the left of the plot)

    def px(self, x):
        return self.ml + (x - self.x0) / (self.x1 - self.x0) * (self.w - self.ml - self.mr)

    def py(self, y):
        return self.h - self.mb - (y - self.y0) / (self.y1 - self.y0) * (self.h - self.mt - self.mb)

    def line(self, xs, ys, color, label=None, dash=None, width=1.5):
        pts = " ".join("%.1f,%.1f" % (self.px(x), self.py(y)) for x, y in zip(xs, ys))
        d = ' stroke-dasharray="%s"' % dash if dash else ""
        self.items.append('<polyline fill="none" stroke="%s" stroke-width="%s"%s points="%s"/>'
                          % (color, width, d, pts))
        if label:
            self.legend.append((label, color, dash))

    def stems(self, xs, ys, color, label=None, hollow=()):
        for x, y in zip(xs, ys):
            self.items.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="%s"/>'
                              % (self.px(x), self.py(0), self.px(x), self.py(y), color))
            fill = "white" if x in hollow else color
            self.items.append('<circle cx="%.1f" cy="%.1f" r="3" fill="%s" stroke="%s"/>'
                              % (self.px(x), self.py(y), fill, color))
        if label:
            self.legend.append((label, color, None))

    def text(self, x, y, s, anchor="middle", size=11):
        self.items.append('<text x="%.1f" y="%.1f" font-size="%d" text-anchor="%s">%s</text>'
                          % (self.px(x), self.py(y), size, anchor, s))

    def svg(self, xticks, yticks):
        out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
               'font-family="sans-serif">' % (self.w, self.h),
               '<rect width="100%" height="100%" fill="white"/>',
               '<text x="%d" y="18" font-size="13" text-anchor="middle">%s</text>'
               % (self.w // 2, self.title)]
        for x in xticks:
            out.append('<line x1="%.1f" y1="%d" x2="%.1f" y2="%d" stroke="#ddd"/>'
                       % (self.px(x), self.mt, self.px(x), self.h - self.mb))
            out.append('<text x="%.1f" y="%d" font-size="10" text-anchor="middle">%g</text>'
                       % (self.px(x), self.h - self.mb + 14, x))
        for y in yticks:
            out.append('<line x1="%d" y1="%.1f" x2="%d" y2="%.1f" stroke="#ddd"/>'
                       % (self.ml, self.py(y), self.w - self.mr, self.py(y)))
            out.append('<text x="%d" y="%.1f" font-size="10" text-anchor="end">%g</text>'
                       % (self.ml - 4, self.py(y) + 3, y))
        out.append('<text x="%d" y="%d" font-size="11" text-anchor="middle">%s</text>'
                   % ((self.ml + self.w - self.mr) // 2, self.h - 6, self.xlabel))
        out.append('<text x="12" y="%d" font-size="11" text-anchor="middle" '
                   'transform="rotate(-90 12 %d)">%s</text>'
                   % (self.h // 2, self.h // 2, self.ylabel))
        out += self.items
        lx = self.ml + 8 if self.legend_x is None else self.legend_x
        for i, (label, color, dash) in enumerate(self.legend):
            y = self.mt + 8 + 15 * i
            d = ' stroke-dasharray="%s"' % dash if dash else ""
            out.append('<line x1="%d" y1="%d" x2="%d" y2="%d" stroke="%s" stroke-width="2"%s/>'
                       % (lx, y, lx + 20, y, color, d))
            out.append('<text x="%d" y="%d" font-size="11">%s</text>' % (lx + 24, y + 4, label))
        out.append("</svg>")
        return "\n".join(out) + "\n"


def save(name, text):
    """Writes the SVG text to HERE/name.svg, and renders it to HERE/name.png at twice its size, keeping only
    the image chunks of the PNG (no metadata), recompressed."""
    with open(os.path.join(HERE, name + ".svg"), "w") as f:
        f.write(text)
    png = subprocess.run(["rsvg-convert", "--zoom", "2", "--format", "png"], input=text.encode(),
                         stdout=subprocess.PIPE, check=True).stdout
    assert png[:8] == b"\x89PNG\r\n\x1a\n"
    chunks, idat, pos = [], b"", 8
    while pos < len(png):
        (length,) = struct.unpack(">I", png[pos:pos + 4])
        kind, data = png[pos + 4:pos + 8], png[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IDAT":
            idat += data
        elif kind in (b"IHDR", b"PLTE", b"tRNS"):
            chunks.append((kind, data))
    chunks.append((b"IDAT", zlib.compress(zlib.decompress(idat), 9)))
    chunks.append((b"IEND", b""))
    with open(os.path.join(HERE, name + ".png"), "wb") as f:
        f.write(png[:8])
        for kind, data in chunks:
            f.write(struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data)))


def undistort_radial(r, k1, k2):
    """The radial part of the default model: the undistorted radius of the distorted radius r."""
    return r / (1. + k1 * r * r + k2 * r ** 4)


def radial():
    """undistort(r) for three sets of coefficients; distort is its inverse, solved numerically."""
    p = Plot(600, 300, (0, 2), (0, 2), "Radial part of the default model: undistorted radius of the distorted one",
             "distorted radius r_d (half the largest format dimension = 1)", "undistorted radius r_u")
    rs = [i / 200. for i in range(401)]
    p.line(rs, rs, "#999", "identity", dash="3,3", width=1)
    for i, (k1, k2) in enumerate(((0.1, 0.), (-0.1, 0.), (0.1, 0.02))):
        p.line(rs, [undistort_radial(r, k1, k2) for r in rs], COLORS[i], "k1 = %g, k2 = %g" % (k1, k2))
    # the fold of k1 = 0.1, k2 = 0.02: the maximum of r_u
    best = max(rs, key=lambda r: undistort_radial(r, 0.1, 0.02))
    p.items.append('<circle cx="%.1f" cy="%.1f" r="4" fill="none" stroke="%s"/>'
                   % (p.px(best), p.py(undistort_radial(best, 0.1, 0.02)), COLORS[2]))
    p.text(best, undistort_radial(best, 0.1, 0.02) - 0.15, "fold", size=10)
    save("radial", p.svg([0, 0.5, 1, 1.5, 2], [0, 0.5, 1, 1.5, 2]))


def distort_radial(ru, k1, k2):
    """The inverse of undistort_radial on its increasing branch (by bisection; the model uses Newton)."""
    lo, hi = 0., ru
    while undistort_radial(hi, k1, k2) < ru:
        hi *= 2.
    for _ in range(60):
        mid = 0.5 * (lo + hi)
        if undistort_radial(mid, k1, k2) < ru:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def distort_point(x, y, k1, k2):
    r = math.hypot(x, y)
    if r == 0.:
        return x, y
    rd = distort_radial(r, k1, k2)
    return x * rd / r, y * rd / r


def rod_edges():
    """The region of definition of a Distort: the edges of a 16:9 source mapped by distort, 10 intervals per edge."""
    k1, k2 = -0.2, 0.
    w, h = 1., 9. / 16.
    p = Plot(600, 420, (-1.4, 1.4), (-0.7, 1.15), "Region of definition: the source edges through distort (k1 = -0.2)",
             "x (normalised)", "y")
    p.ml = 50
    edge = []
    n = 200
    for i in range(n + 1):
        edge.append((-w + 2 * w * i / n, -h))
    for i in range(n + 1):
        edge.append((w, -h + 2 * h * i / n))
    for i in range(n + 1):
        edge.append((w - 2 * w * i / n, h))
    for i in range(n + 1):
        edge.append((-w, h - 2 * h * i / n))
    src = [(x, y) for x, y in edge]
    p.line([x for x, _ in src], [y for _, y in src], "#999", "source region of definition", dash="3,3", width=1)
    img = [distort_point(x, y, k1, k2) for x, y in edge]
    p.line([x for x, _ in img], [y for _, y in img], COLORS[0], "its image through distort")
    samples = []
    for i in range(11):
        for y in (-h, h):
            samples.append(distort_point(-w + 2 * w * i / 10, y, k1, k2))
    for j in range(1, 10):
        for x in (-w, w):
            samples.append(distort_point(x, -h + 2 * h * j / 10, k1, k2))
    for x, y in samples:
        p.items.append('<circle cx="%.1f" cy="%.1f" r="2.5" fill="%s"/>' % (p.px(x), p.py(y), COLORS[1]))
    p.legend.append(("the samples", COLORS[1], None))
    x1, x2 = min(x for x, _ in samples), max(x for x, _ in samples)
    y1, y2 = min(y for _, y in samples), max(y for _, y in samples)
    p.line([x1, x2, x2, x1, x1], [y1, y1, y2, y2, y1], COLORS[2], "their bounding box", dash="6,3")
    save("rod-edges", p.svg([-1, -0.5, 0, 0.5, 1], [-0.5, 0, 0.5]))


def uv_footprint():
    """An STMap row: u = x / 32 on an object that ends at x = 20, over a transparent background (u = 0, alpha 0),
    premultiplied. The footprint width along x is |du/dx| times the 32 pixels of the source format."""
    size, width = 32, 32.
    u = [x / width if x < 20 else 0. for x in range(size)]
    alpha = [1. if x < 20 else 0. for x in range(size)]

    def v2(x):  # central differences, a missing neighbour is the pixel itself
        un = u[x + 1] if x + 1 < size else u[x]
        up = u[x - 1] if x > 0 else u[x]
        return (un - up) / 2.

    def v3(x):  # central where both neighbours have a UV, one-sided where one has, else 0
        okn = x + 1 < size and alpha[x + 1] != 0.
        okp = x > 0 and alpha[x - 1] != 0.
        if okn and okp:
            return (u[x + 1] - u[x - 1]) / 2.
        if okn:
            return u[x + 1] - u[x]
        if okp:
            return u[x] - u[x - 1]
        return 0.
    xs = [x for x in range(size) if alpha[x] != 0.]
    p = Plot(600, 280, (0, 22), (0, 10.5), "Footprint width of an STMap row at the edge of an object",
             "x (pixels; the object ends at x = 20)", "width (source pixels)")
    p.legend_x = 90
    p.stems([x + 0.4 for x in xs], [max(1., abs(v2(x)) * width) for x in xs], COLORS[1],
            "version 2: central differences")
    p.stems([x + 0.6 for x in xs], [max(1., abs(v3(x)) * width) for x in xs], COLORS[0],
            "version 3: one-sided at the edge")
    save("uv-footprint", p.svg(range(0, 23, 2), [0, 1, 5, 10]))


def keys(t):
    t = abs(t)
    a = -0.5
    if t < 1.:
        return ((a + 2.) * t - (a + 3.)) * t * t + 1.
    if t < 2.:
        return (((t - 5.) * t + 8.) * t - 4.) * a
    return 0.


def kernel_stretch():
    """The separable kernel at the sample position c: Keys, of width 1 and stretched to 3 source pixels."""
    c = 10.3
    p = Plot(600, 280, (3.5, 17.5), (-0.12, 1.02), "Keys kernel at x = 10.3: width 1 (magnified) and 3 (minified)",
             "x (pixel centers at i + 0.5)", "weight")
    p.legend_x = 430
    for k, w in enumerate((1., 3.)):
        r = 2. * w
        idx = [i for i in range(math.floor(c - r) - 1, math.ceil(c + r) + 1) if abs(i + 0.5 - c) < r]
        ks = [keys((i + 0.5 - c) / w) for i in idx]
        s = sum(ks)
        p.stems([i + 0.5 for i in idx], [v / s for v in ks], COLORS[k], "width %g" % w)
        xs = [c - r + 2. * r * j / 200. for j in range(201)]
        p.line(xs, [keys((x - c) / w) / s for x in xs], COLORS[k], dash="2,2", width=1)
    save("kernel-stretch", p.svg(range(4, 18, 2), [0, 0.25, 0.5, 0.75, 1]))


if __name__ == "__main__":
    radial()
    rod_edges()
    uv_footprint()
    kernel_stretch()
