#!/usr/bin/env python3
"""Make the figures of ZDefocus.md (SVG sources and the PNGs that the doc shows).

Run from anywhere: python3 figures.py writes disc_coverage, layer_spacing
and bloom_gain, each as .svg and .png, next to this script. The PNG is the SVG
rasterized at twice its size by rsvg-convert (librsvg), keeping only its image
chunks (no metadata), recompressed. The formulas are
those of CImgZDefocus.cpp and CImgAperture.h (KernelLevels, levelBlurRadius(),
discWeight(), bloomFactors()), ported line by line.
"""

import bisect
import math
import os
import struct
import subprocess
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))

# CImgZDefocus.cpp
LEVEL_MIN_RADIUS = 10. / 23.
LEVELS_PER_RADIUS = 2.
MAX_LEVELS = 50.
LEVEL0_MAX_RADIUS = 1.
# CImgAperture.h
DISC_EDGE_INSET = 0.5


class KernelLevels:
    """The kernel levels of CImgZDefocus.cpp."""

    def __init__(self, max_radius, n=None, curve=1.):
        if n is None:  # the automatic spacing
            n = int(min(math.ceil(LEVELS_PER_RADIUS * max(0., max_radius)), MAX_LEVELS))
        self.n = max(1, n)
        self.curve = max(-1., min(curve, 1.))
        self.max_radius = max_radius
        self.range = max_radius - LEVEL_MIN_RADIUS
        self.bounds = [self.position(k / (self.n + 0.5)) for k in range(1, self.n + 1)]

    def count(self):
        return self.n if self.range > 0. else 0

    def level(self, r):
        if not r > 0. or not self.range > 0.:
            return 0
        return bisect.bisect_right(self.bounds, min(r, self.max_radius))

    def radius(self, k):
        if k < 0 or not self.range > 0.:
            return 0.
        if k >= self.n:
            return self.position(1.)
        return 0.5 * (self.position(k / (self.n + 0.5)) + self.position((k + 1) / (self.n + 0.5)))

    def position(self, u):
        s = max(0., u - LEVEL_MIN_RADIUS / self.range)
        c, m = self.curve, self.range
        if c < 0.:
            return (1. + c) * m * u - c * (LEVEL_MIN_RADIUS + m * math.sqrt(s))
        return (1. - c) * m * u + c * (LEVEL_MIN_RADIUS + m * s * s)


def level_blur_radius(levels, k):
    r = levels.radius(abs(k))
    return 0. if (k == 0 and r <= LEVEL0_MAX_RADIUS) else r


def kernel_radius(levels, b):
    """The radius of the kernel of a pixel of blur radius b > 0."""
    return level_blur_radius(levels, levels.level(b))


def disc_quadrant_area(x, y, R):
    x, y = min(x, R), min(y, R)
    if not (x > 0. and y > 0.):
        return 0.
    xc = math.sqrt(max(0., R * R - y * y))
    if x <= xc:
        return x * y

    def primitive(u):
        return 0.5 * (u * math.sqrt(max(0., R * R - u * u)) + R * R * math.asin(min(1., u / R)))
    return xc * y + primitive(x) - primitive(xc)


def disc_corner_area(x, y, R):
    a = disc_quadrant_area(abs(x), abs(y), R)
    return -a if ((x < 0.) != (y < 0.)) else a


def ellipse_coverage(x1, x2, y1, y2, ex, ey):
    s = ey / ex
    return (disc_corner_area(x2 * s, y2, ey) - disc_corner_area(x1 * s, y2, ey)
            - disc_corner_area(x2 * s, y1, ey) + disc_corner_area(x1 * s, y1, ey)) / s


def disc_weight(dx, dy, e):
    return ellipse_coverage(dx - 0.5, dx + 0.5, dy - 0.5, dy + 0.5, e, e)


# The chart style: white surface, recessive grid, 2px lines, a legend for 2 series and more.
SURFACE, INK, INK2, GRID = "#ffffff", "#191919", "#666666", "#e6e6e6"
SERIES = ["#257de0", "#f47230", "#00b894"]
W, H, LEFT, RIGHT, TOP, BOTTOM = 640, 360, 64, 24, 40, 52


class Chart:
    def __init__(self, title, xlabel, ylabel, xmin, xmax, ymin, ymax, xticks, yticks):
        self.parts = []
        self.x0, self.x1, self.y0, self.y1 = xmin, xmax, ymin, ymax
        add = self.parts.append
        add('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" '
            'font-family="Helvetica, Arial, sans-serif" font-size="12">' % (W, H, W, H))
        add('<rect width="%d" height="%d" fill="%s"/>' % (W, H, SURFACE))
        add('<text x="%d" y="22" font-size="14" fill="%s">%s</text>' % (LEFT, INK, title))
        for t in yticks:
            y = self.py(t)
            add('<line x1="%d" x2="%d" y1="%.1f" y2="%.1f" stroke="%s"/>' % (LEFT, W - RIGHT, y, y, GRID))
            add('<text x="%d" y="%.1f" text-anchor="end" fill="%s">%g</text>' % (LEFT - 6, y + 4, INK2, t))
        for t in xticks:
            x = self.px(t)
            add('<text x="%.1f" y="%d" text-anchor="middle" fill="%s">%g</text>' % (x, H - BOTTOM + 18, INK2, t))
        add('<line x1="%d" x2="%d" y1="%.1f" y2="%.1f" stroke="%s"/>'
            % (LEFT, W - RIGHT, self.py(ymin), self.py(ymin), INK2))
        add('<text x="%d" y="%d" text-anchor="middle" fill="%s">%s</text>'
            % ((LEFT + W - RIGHT) // 2, H - 12, INK2, xlabel))
        add('<text transform="translate(16 %d) rotate(-90)" text-anchor="middle" fill="%s">%s</text>'
            % ((TOP + H - BOTTOM) // 2, INK2, ylabel))
        self.legend = []

    def px(self, x):
        return LEFT + (x - self.x0) / (self.x1 - self.x0) * (W - LEFT - RIGHT)

    def py(self, y):
        return H - BOTTOM - (y - self.y0) / (self.y1 - self.y0) * (H - TOP - BOTTOM)

    def line(self, pts, color, label=None, dash=None, markers=False):
        d = " ".join("%.2f,%.2f" % (self.px(x), self.py(y)) for x, y in pts)
        self.parts.append('<polyline points="%s" fill="none" stroke="%s" stroke-width="2"%s '
                          'stroke-linejoin="round"/>' % (d, color, ' stroke-dasharray="%s"' % dash if dash else ""))
        if markers:
            for x, y in pts:
                self.parts.append('<circle cx="%.2f" cy="%.2f" r="4" fill="%s" stroke="%s" stroke-width="2"/>'
                                  % (self.px(x), self.py(y), color, SURFACE))
        if label:
            self.legend.append((label, color, dash))

    def text(self, x, y, s, anchor="start"):
        self.parts.append('<text x="%.1f" y="%.1f" text-anchor="%s" fill="%s">%s</text>'
                          % (self.px(x), self.py(y), anchor, INK2, s))

    def save(self, name):
        x = LEFT + 8
        for i, (label, color, dash) in enumerate(self.legend):
            y = TOP + 8 + 18 * i
            self.parts.append('<line x1="%d" x2="%d" y1="%d" y2="%d" stroke="%s" stroke-width="2"%s/>'
                              % (x, x + 20, y, y, color, ' stroke-dasharray="%s"' % dash if dash else ""))
            self.parts.append('<text x="%d" y="%d" fill="%s">%s</text>' % (x + 26, y + 4, INK, label))
        self.parts.append("</svg>")
        svg = ("\n".join(self.parts) + "\n").encode()
        with open(os.path.join(HERE, name + ".svg"), "wb") as f:
            f.write(svg)
        png = subprocess.run(["rsvg-convert", "--format=png", "--zoom=2"], input=svg,
                             stdout=subprocess.PIPE, check=True).stdout
        with open(os.path.join(HERE, name + ".png"), "wb") as f:
            f.write(strip_png(png))


def strip_png(png):
    """The PNG png with only its image chunks, its image data recompressed at level 9."""
    signature, pos, chunks, data = png[:8], 8, [], b""
    while pos < len(png):
        n, kind = struct.unpack(">I4s", png[pos:pos + 8])
        body = png[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b"IDAT":
            data += body
        elif kind in (b"IHDR", b"PLTE", b"tRNS"):
            chunks.append((kind, body))
    chunks += [(b"IDAT", zlib.compress(zlib.decompress(data), 9)), (b"IEND", b"")]
    out = signature
    for k, b in chunks:
        out += struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))
    return out


def staircase(levels, f, bmax, step=0.005):
    """The points of the function b -> f(level of b), with vertical jumps."""
    pts, prev = [], None
    i = 1
    while i * step <= bmax + 1e-9:
        b = i * step
        v = f(levels.level(b))
        if prev is None:
            pts.append((b, v))
        elif v != prev:
            pts += [(b, prev), (b, v)]  # a step: only its corners
        prev = v
        i += 1
    pts.append((bmax, prev))
    return pts


def disc_figure():
    # the Disc of blur radius 4.3: its edge is the circle of radius 3.8
    r = 4.3
    e = r - DISC_EDGE_INSET
    c = Chart("Disc kernel of blur radius 4.3: the weight of each pixel is its area inside the edge", "dx (pixels)", "weight",
              -5.5, 5.5, 0., 1.3, range(-5, 6), [0, 0.25, 0.5, 0.75, 1])
    for dy, color in ((0, SERIES[0]), (3, SERIES[1])):
        c.line([(dx, disc_weight(dx, dy, e)) for dx in range(-5, 6)], color, "row dy = %d" % dy, markers=True)
    # the edge along row 0: the circle of radius r - 0.5
    c.line([(-5.5, 0), (-e, 0), (-e, 1), (e, 1), (e, 0), (5.5, 0)], INK2, "edge at r - 0.5 (row 0)", dash="4 4")
    c.save("disc_coverage")


def spacing_figure():
    m = 10.
    c = Chart("Kernel radius of a pixel as a function of its blur radius (Maximum Size 10)",
              "blur radius of the pixel (canonical pixels)", "kernel radius", 0., m, 0., m,
              range(0, 11), range(0, 11, 2))
    c.line([(0, 0), (m, m)], GRID, dash="4 4")
    for (levels, label), color in zip(((KernelLevels(m), "automatic: 20 layers, curve 1"),
                                       (KernelLevels(m, 10, 0.), "10 layers, curve 0"),
                                       (KernelLevels(m, 10, -1.), "10 layers, curve -1")), SERIES):
        c.line(staircase(levels, lambda k, lv=levels: level_blur_radius(lv, k), m), color, label)
    c.save("layer_spacing")


def bloom_figure():
    m, gain = 10., 4.
    levels = KernelLevels(m)
    rmax = level_blur_radius(levels, levels.count())
    c = Chart("Bloom boost of a highlight (Maximum Size 10, Bloom Gain 4)",
              "blur radius of the pixel (canonical pixels)", "boost", 0., m, 1., gain,
              range(0, 11), [1, 2, 3, 4])
    c.line(staircase(levels, lambda k: 1. + (gain - 1.) * level_blur_radius(levels, k) / rmax, m), SERIES[0])
    c.text(1.6, 1.12, "level 0: not blurred, no boost")
    c.save("bloom_gain")


if __name__ == "__main__":
    disc_figure()
    spacing_figure()
    bloom_figure()
