#!/usr/bin/env python3
"""Draws the figures of CImgBlur.md (SVG sources and the PNGs it shows).

Usage: python3 figures.py [OUTDIR]  (default: the directory of this script)

Each figure is drawn as SVG with the standard library (NAME.svg, the
source), then rendered to NAME.png at twice its size by rsvg-convert
(librsvg), on a white background; the PNG keeps only its image chunks,
recompressed (no metadata). CImgBlur.md shows the PNGs.

The formulas are those of CImgBlur.cpp (makeFirKernel, makeSampledKernel,
reducedBlurFactor, reducedBlurAxis, dilationThresholds), rewritten in Python
for one line of pixels, so that the figures show what the plug-in computes.
"""

import math
import os
import struct
import subprocess
import sys
import zlib

# ---------------------------------------------------------------- kernels


def fir_kernel(size):
    """Half kernel of the FIR Gaussian of full width at half maximum size."""
    radius = int(math.floor(1.5 * size)) if 1.5 * size >= 1 else 0
    if radius == 0:
        return [1.0]
    k = [2.0 ** (-(2.0 * i / size) ** 2) for i in range(radius + 1)]
    total = k[0] + 2 * sum(k[1:])
    return [v / total for v in k]


def sampled_radius(kind, size):
    """Radius of the sampled Box, Triangle or Quadratic kernel of the size."""
    if not size > 1:
        return 0
    if kind == "box":
        return int(math.ceil((size - 1) / 2))
    return int(math.ceil((1.0 if kind == "triangle" else 1.5) * size)) - 1


def sampled_kernel(kind, size):
    """Half kernel of the Box, Triangle or Quadratic filter, sampled."""
    if not size > 1:
        return [1.0]
    radius = sampled_radius(kind, size)
    if kind == "box":
        return [max(0.0, min(i + 0.5, size / 2) - max(i - 0.5, -size / 2))
                / size for i in range(radius + 1)]
    k = []
    for i in range(radius + 1):
        t = i / size
        if kind == "triangle":
            k.append(1 - t)
        else:
            k.append(0.75 - t * t if t <= 0.5 else 0.5 * (1.5 - t) ** 2)
    total = k[0] + 2 * sum(k[1:])
    return [v / total for v in k]


def reduced_factor(size, quality):
    """Reduction factor of a blur of the size with the Quality."""
    if quality <= 0 or not size > quality:
        return 1
    return int(math.ceil(size / quality))


def convolve(line, kernel):
    """Full-resolution convolution, the nearest pixel repeated outside."""
    n, r = len(line), len(kernel) - 1
    out = []
    for i in range(n):
        v = kernel[0] * line[i]
        for t in range(1, r + 1):
            v += kernel[t] * (line[max(i - t, 0)] + line[min(i + t, n - 1)])
        out.append(v)
    return out


def reduced_blur(line, size, quality):
    """reducedBlurAxis() on one line starting at pixel 0.

    Returns the factor, the block means and the blurred reduced line (both
    indexed by the reduced pixel k), and the enlarged result.
    """
    n = len(line)
    f = reduced_factor(size, quality)
    kernel = fir_kernel(size / f)
    r = len(kernel) - 1

    def position(i):
        return (i + 0.5) / f - 0.5

    k_out0 = math.floor(position(0))
    k_out1 = math.floor(position(n - 1)) + 1
    low = {}
    for k in range(k_out0 - r, k_out1 + r + 1):
        low[k] = sum(line[min(max(k * f + j, 0), n - 1)]
                     for j in range(f)) / f
    blurred = {}
    for k in range(k_out0, k_out1 + 1):
        v = kernel[0] * low[k]
        for t in range(1, r + 1):
            v += kernel[t] * (low[k - t] + low[k + t])
        blurred[k] = v
    out = []
    for i in range(n):
        u = position(i)
        k0 = math.floor(u)
        frac = u - k0
        out.append((1 - frac) * blurred[k0] + frac * blurred[k0 + 1])
    return f, low, blurred, out


# ----------------------------------------------------------- thresholds

C, K_LOW, K_HIGH = 0.119263, 0.109473, 0.124277
D = 0.25 - C - K_HIGH


def dilation_thresholds(r, blur):
    """Low and high remap thresholds of a dilation of radius r, Blur blur."""
    low = max(0.0, C - K_LOW / r)
    if r <= 1:
        high0 = (1 + r - r * r) / (1 + 3 * r) - D * r * r
        step = r * r / (1 + 3 * r) + D * r * r
    else:
        high0 = C + K_HIGH / r
        step = 0.5 - high0
    return low, min(high0 + blur * step, 1.0)


# ------------------------------------------------------------------ SVG


class Plot:
    """A minimal line and marker plot, written as SVG."""

    W, H, L, R, T, B = 640, 360, 56, 16, 28, 44

    def __init__(self, title, xr, yr, xlabel, ylabel,
                 legend_at_bottom=False):
        self.xr, self.yr = xr, yr
        self.legend_at_bottom = legend_at_bottom
        self.items = []
        self.legend = []
        self.title, self.xlabel, self.ylabel = title, xlabel, ylabel

    def px(self, x):
        """The SVG x coordinate of x."""
        return self.L + ((x - self.xr[0]) / (self.xr[1] - self.xr[0])
                         * (self.W - self.L - self.R))

    def py(self, y):
        """The SVG y coordinate of y."""
        return self.H - self.B - ((y - self.yr[0])
                                  / (self.yr[1] - self.yr[0])
                                  * (self.H - self.T - self.B))

    def line(self, pts, color, label=None, dash=None, width=1.8):
        """A polyline through the points."""
        d = " ".join("%.2f,%.2f" % (self.px(x), self.py(y)) for x, y in pts)
        extra = ' stroke-dasharray="%s"' % dash if dash else ""
        self.items.append('<polyline fill="none" stroke="%s" '
                          'stroke-width="%s"%s points="%s"/>'
                          % (color, width, extra, d))
        if label:
            self.legend.append((label, color, "line", dash))

    def marks(self, pts, color, label=None, radius=3.2):
        """A disc at each point."""
        for x, y in pts:
            self.items.append('<circle cx="%.2f" cy="%.2f" r="%s" fill="%s"/>'
                              % (self.px(x), self.py(y), radius, color))
        if label:
            self.legend.append((label, color, "mark", None))

    def stems(self, pts, color, label=None, offset=0.0):
        """Vertical lines from 0 to each point, shifted by offset along x."""
        for x, y in pts:
            self.items.append('<line x1="%.2f" y1="%.2f" x2="%.2f" y2="%.2f" '
                              'stroke="%s" stroke-width="2"/>'
                              % (self.px(x + offset), self.py(0),
                                 self.px(x + offset), self.py(y), color))
        self.marks([(x + offset, y) for x, y in pts], color, label,
                   radius=2.6)

    def vline(self, x, label):
        """A dashed vertical line at x, labelled at its foot."""
        self.items.append('<line x1="%.2f" y1="%d" x2="%.2f" y2="%d" '
                          'stroke="#888" stroke-dasharray="3 3"/>'
                          % (self.px(x), self.T, self.px(x),
                             self.H - self.B))
        self.items.append('<text x="%.2f" y="%d" font-size="11" '
                          'fill="#555">%s</text>'
                          % (self.px(x) + 4, self.H - self.B - 6, label))

    def ticks(self, axis, values):
        """Tick labels along the axis ("x" or "y"), with grid lines for y."""
        out = []
        for v in values:
            if axis == "x":
                out.append('<text x="%.2f" y="%d" font-size="11" '
                           'text-anchor="middle">%g</text>'
                           % (self.px(v), self.H - self.B + 15, v))
            else:
                out.append('<text x="%d" y="%.2f" font-size="11" '
                           'text-anchor="end">%g</text>'
                           % (self.L - 6, self.py(v) + 4, v))
                out.append('<line x1="%d" y1="%.2f" x2="%d" y2="%.2f" '
                           'stroke="#eee"/>'
                           % (self.L, self.py(v), self.W - self.R,
                              self.py(v)))
        return out

    def svg(self, xticks, yticks):
        """The SVG document of the plot."""
        out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" '
               'height="%d" font-family="sans-serif" viewBox="0 0 %d %d">'
               % (self.W, self.H, self.W, self.H),
               '<rect width="100%" height="100%" fill="white"/>']
        out += self.ticks("y", yticks)
        out += self.ticks("x", xticks)
        out.append('<rect x="%d" y="%d" width="%d" height="%d" fill="none" '
                   'stroke="#333"/>'
                   % (self.L, self.T, self.W - self.L - self.R,
                      self.H - self.T - self.B))
        out += self.items
        out.append('<text x="%d" y="16" font-size="13" '
                   'font-weight="bold">%s</text>' % (self.L, self.title))
        out.append('<text x="%.1f" y="%d" font-size="12" '
                   'text-anchor="middle">%s</text>'
                   % ((self.L + self.W - self.R) / 2, self.H - 8,
                      self.xlabel))
        middle = (self.T + self.H - self.B) / 2
        out.append('<text x="14" y="%.1f" font-size="12" '
                   'text-anchor="middle" transform="rotate(-90 14 %.1f)">'
                   '%s</text>' % (middle, middle, self.ylabel))
        y = self.T + 14
        if self.legend_at_bottom:
            y = self.H - self.B - 8 - 16 * (len(self.legend) - 1)
        for label, color, kind, dash in self.legend:
            x = self.W - self.R - 190
            if kind == "line":
                extra = ' stroke-dasharray="%s"' % dash if dash else ""
                out.append('<line x1="%d" y1="%d" x2="%d" y2="%d" '
                           'stroke="%s" stroke-width="2"%s/>'
                           % (x, y - 4, x + 22, y - 4, color, extra))
            else:
                out.append('<circle cx="%d" cy="%d" r="3.2" fill="%s"/>'
                           % (x + 11, y - 4, color))
            out.append('<text x="%d" y="%d" font-size="11">%s</text>'
                       % (x + 28, y, label))
            y += 16
        out.append("</svg>\n")
        return "\n".join(out)


BLUE, ORANGE, GREEN = "#1f77b4", "#e6550d", "#2ca02c"
PURPLE, GREY = "#7b4fa0", "#777777"


def figure_kernels():
    """The four half kernels at a size that iterated boxes cannot make."""
    size = 3.5
    p = Plot("Half kernels of size 3.5", (-0.5, 5.5), (0, 0.32),
             "offset i (pixels)", "weight w(i)")
    for kind, color, off in (("box", BLUE, -0.15),
                             ("triangle", ORANGE, -0.05),
                             ("quadratic", GREEN, 0.05)):
        p.stems(list(enumerate(sampled_kernel(kind, size))), color,
                "sampled " + kind, offset=off)
    p.stems(list(enumerate(fir_kernel(size))), PURPLE, "FIR Gaussian",
            offset=0.15)
    return p.svg(range(0, 6), [0, 0.1, 0.2, 0.3])


def figure_reduction():
    """A step edge through the reduction, the blur and the enlargement."""
    n = 48
    edge = 22  # not on a block boundary: one block mean is 2/3
    line = [1.0 if i >= edge else 0.0 for i in range(n)]
    size, quality = 12.0, 4
    f, low, blurred, out = reduced_blur(line, size, quality)
    full = convolve(line, fir_kernel(size))
    p = Plot("FIR Gaussian of size 12 with Quality 4 (factor %d)" % f,
             (0, n - 1), (-0.05, 1.05), "pixel X", "value",
             legend_at_bottom=True)

    def centre(k):
        return k * f + (f - 1) / 2

    p.line(list(enumerate(line)), GREY, "source (step)", dash="2 3",
           width=1.2)
    p.marks([(centre(k), low[k]) for k in sorted(low)
             if 0 <= centre(k) <= n - 1], BLUE, "block means (reduced)")
    p.marks([(centre(k), blurred[k]) for k in sorted(blurred)
             if 0 <= centre(k) <= n - 1], ORANGE, "blurred reduced pixels")
    p.line(list(enumerate(out)), ORANGE, "enlarged result")
    p.line(list(enumerate(full)), PURPLE, "full-resolution blur",
           dash="5 3")
    return p.svg(range(0, n, 6), [0, 0.25, 0.5, 0.75, 1])


def figure_thresholds():
    """The dilation thresholds against the radius, at Blur 0 and 1."""
    rs = [0.01 + i * 0.01 for i in range(400)]
    p = Plot("Dilation thresholds against the radius r", (0, 4), (0, 1.0),
             "radius r (pixels)", "threshold")
    p.line([(r, dilation_thresholds(r, 0)[0]) for r in rs], BLUE,
           "low (t0)")
    p.line([(r, dilation_thresholds(r, 0)[1]) for r in rs], ORANGE,
           "high (t1), Blur 0")
    p.line([(r, dilation_thresholds(r, 1)[1]) for r in rs], GREEN,
           "high (t1), Blur 1")
    p.vline(1, "r = 1")
    return p.svg([0, 1, 2, 3, 4], [0, 0.25, 0.5, 0.75, 1])


def clean_png(data):
    """The PNG data with only its image chunks, its IDAT recompressed."""
    signature, pos, chunks, idat = data[:8], 8, [], b""
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IDAT":
            idat += body
        elif kind in (b"IHDR", b"PLTE", b"tRNS"):
            chunks.append((kind, body))
    chunks.append((b"IDAT", zlib.compress(zlib.decompress(idat), 9)))
    chunks.append((b"IEND", b""))
    return signature + b"".join(
        struct.pack(">I", len(body)) + kind + body
        + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)
        for kind, body in chunks)


def write_png(svg_path, path):
    """Renders the SVG file to a PNG file at twice its size."""
    png = subprocess.run(
        ["rsvg-convert", "--zoom", "2", "--background-color", "white",
         svg_path], check=True, stdout=subprocess.PIPE).stdout
    with open(path, "wb") as f:
        f.write(clean_png(png))


def main():
    """Writes the three figures, SVG and PNG."""
    outdir = (sys.argv[1] if len(sys.argv) > 1
              else os.path.dirname(os.path.abspath(__file__)))
    for name, make in (("kernels", figure_kernels),
                       ("reduction", figure_reduction),
                       ("thresholds", figure_thresholds)):
        svg_path = os.path.join(outdir, name + ".svg")
        with open(svg_path, "w") as f:
            f.write(make())
        write_png(svg_path, os.path.join(outdir, name + ".png"))


if __name__ == "__main__":
    main()
