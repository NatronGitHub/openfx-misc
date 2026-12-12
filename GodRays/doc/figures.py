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
"""Makes the figures of GodRays.md (the SVG sources and the PNG files next to this script).

Python 3 standard library, deterministic, plus rsvg-convert (librsvg), which renders each SVG to the PNG
that the .md shows, at twice its size, without metadata:

    python3 GodRays/doc/figures.py

The 1D illustrations reimplement the formulas of GodRays.cpp on one row (the colors of the intermediate images, the
taps of the filters, the passes of version 2 against the direct sum of version 1, with linear interpolation): they
show the method, they are not tests of the plug-in.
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


def god_rays_color(c1, c2, g, t):
    """godRaysColor: the color at the amount t, geometric from c1 to c2, each at least 0.001^(1/g)."""
    floor = 0.001 ** (1. / g) if g > 0. else 0.
    c1, c2 = max(c1, floor), max(c2, floor)
    if c1 == c2 or t == 0.:
        return c1
    if c1 <= 0.:
        return 0.
    return c1 * (c2 / c1) ** t


def falloff():
    """The colors of the 2^Steps intermediate images, From Color 1 and To Color 0, for three Gammas."""
    n = 32
    p = Plot(600, 300, (0, 1), (-0.05, 1.05), "Colors of the 32 intermediate images (Steps 5), From 1, To 0",
             "amount k / 32", "color")
    p.legend_x = 400
    for i, g in enumerate((0.5, 1., 2.)):
        ts = [k / n for k in range(n)]
        p.line(ts, [god_rays_color(1., 0., g, t) for t in ts], COLORS[i], "Gamma %g" % g)
        p.stems(ts[::4], [god_rays_color(1., 0., g, t) for t in ts[::4]], COLORS[i])
    save("falloff", p.svg([0, 0.25, 0.5, 0.75, 1], [0, 0.25, 0.5, 0.75, 1]))


def box_taps(f, w):
    """godRaysBoxTaps: pixel i weighted by its overlap with [f - w/2, f + w/2] (w > 0), normalised."""
    lo, hi = f - w / 2., f + w / 2.
    taps = {}
    for i in range(math.floor(lo), math.floor(hi) + 1):
        taps[i] = max(0., min(hi, i + 1.) - max(lo, float(i)))
    s = sum(taps.values())
    return {i: k / s for i, k in taps.items()}


def bilinear_taps(f, w):
    """The Bilinear taps of ofxsFilterPrefilterTaps: the tent of radius max(w, 1) at the pixel centers, normalised."""
    r = max(w, 1.)
    taps = {}
    for i in range(math.floor(f - r) - 1, math.floor(f + r) + 2):
        d = abs(i + 0.5 - f) / r
        if d < 1.:
            taps[i] = 1. - d
    s = sum(taps.values())
    return {i: k / s for i, k in taps.items()}


def impulse_taps(f):
    return {math.floor(f): 1.}


def filter_taps():
    """The taps of Impulse, Bilinear and Box at the same position, magnified (width 0.5) and scaled down (width 2)."""
    f = 10.3  # the sample position, in pixels (pixel i covers [i, i + 1))
    for w, name in ((0.5, "taps-magnified"), (2., "taps-scaled-down")):
        p = Plot(600, 260, (6.5, 14.5), (-0.05, 1.05),
                 "Weights of the pixels at x = %g for a footprint %g pixel%s wide" % (f, w, "" if w == 1 else "s"),
                 "x (pixel i covers [i, i + 1))", "weight")
        p.legend_x = 420
        for k, (label, taps) in enumerate((("Impulse", impulse_taps(f)), ("Bilinear", bilinear_taps(f, w)),
                                           ("Box", box_taps(f, w)))):
            xs = sorted(taps)
            p.stems([x + 0.5 + 0.12 * (k - 1) for x in xs], [taps[x] for x in xs], COLORS[k], label)
        p.items.append('<line x1="%.1f" y1="%d" x2="%.1f" y2="%d" stroke="#888" stroke-dasharray="3,3"/>'
                       % (p.px(f), p.mt, p.px(f), p.h - p.mb))
        p.items.append('<rect x="%.1f" y="%.1f" width="%.1f" height="6" fill="#9467bd" opacity="0.4"/>'
                       % (p.px(f - w / 2.), p.py(0) - 3, p.px(f + w / 2.) - p.px(f - w / 2.)))
        save(name, p.svg(range(7, 15), [0, 0.5, 1]))


def lerp(img, x):
    """Linear interpolation of the row img (pixel i at i + 0.5), black outside."""
    u = x - 0.5
    i = math.floor(u)
    t = u - i

    def at(j):
        return img[j] if 0 <= j < len(img) else 0.
    return (1. - t) * at(i) + t * at(i + 1)


def passes_vs_direct():
    """A light three pixels wide at x = 19 to 22 with the center at x = 4 and Scale 3 (the rays go away from the
    center), Steps 3:
    version 1 averages the 8 images at the amounts k / 8 directly; version 2 composes 3 passes of 1/2, 1/4, 1/8."""
    n, size, c, s, steps = 8, 64, 4., 3., 3
    src = [0.] * size
    src[19] = src[20] = src[21] = 1.
    color = [god_rays_color(1., 0., 1., k / n) for k in range(n)]
    direct = []
    for x in range(size):
        X = x + 0.5
        direct.append(sum(color[k] * lerp(src, c + (X - c) / s ** (k / n)) for k in range(n)) / n)
    img = [color[0] * v for v in src]
    for i in range(steps):
        a = 2. ** -(i + 1)
        ratio = god_rays_color(1., 0., 1., a) / color[0]
        img = [0.5 * (img[x] + ratio * lerp(img, c + (x + 0.5 - c) / s ** a)) for x in range(size)]
    print("passes.png: largest difference %.4f, largest value %.4f"
          % (max(abs(a - b) for a, b in zip(direct, img)), max(direct)))
    p = Plot(600, 280, (14, 64), (-0.01, 0.19), "A light from x = 19 to 22, center 4, Scale 3, Steps 3",
             "x (pixels)", "value")
    p.legend_x = 380
    xs = [x + 0.5 for x in range(size)]
    p.line(xs, direct, COLORS[0], "version 1: 8 samples of the source")
    p.line(xs, img, COLORS[1], "version 2: 3 passes", dash="5,3")
    save("passes", p.svg(range(15, 65, 5), [0, 0.05, 0.1, 0.15]))


if __name__ == "__main__":
    falloff()
    filter_taps()
    passes_vs_direct()
