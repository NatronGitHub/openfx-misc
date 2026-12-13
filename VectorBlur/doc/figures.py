#!/usr/bin/env python3
"""Draw the figures of VectorBlur.md as PNG files.

Run from anywhere: python3 VectorBlur/doc/figures.py
writes taps.svg, soft-lines.svg and scatter-1d.svg next to this script, the
sources, and the PNG of each, which VectorBlur.md shows: rendered at twice its
size by rsvg-convert (librsvg, e.g. from MacPorts), then saved with no metadata
chunk and maximum compression.
For the cases drawn, the weights are computed as VectorBlur.cpp computes them
(VectorBlurSettings::tapsFrom, linearTaps and the 3 by 3 spread of Soft Lines), in one dimension
for the scatter figure; the gaussian of no width and the cut at the edges of the format are left out.
"""

import math
import os
import struct
import subprocess
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
CELL = 34  # the size of a pixel in the grid figures


def segment(u, v, start, reach=1e5):
    """The segment of the vector (u, v): its main axis, m0..m1 along it, and its slope."""
    along_x = not abs(u) < abs(v)
    along = u if along_x else v
    e0, e1 = start * along, (start + 1.) * along
    m0 = max(min(e0, e1), -reach)
    m1 = min(max(e0, e1), reach)
    slope = ((v if along_x else u) / along) if along != 0. else 0.
    return along_x, m0, m1, slope


def covered(along_x, m0, m1, slope):
    """The pixels the segment crosses, (dx, dy, length of the segment in the pixel times its share)."""
    for k in range(int(math.floor(m0 + .5)), int(math.ceil(m1 - .5)) + 1):
        cover = min(m1, k + .5) - max(m0, k - .5)
        if not cover > 0.:
            continue
        other = slope * k
        j0 = math.floor(other)
        f = other - j0
        for i in (0, 1):
            j = int(j0) + i
            yield (k, j) if along_x else (j, k), cover * ((1. - f) if i == 0 else f)


def taps(u, v, start=-.5, gaussian=False, falloff=.33):
    """Uniform or Gaussian taps {(dx, dy): w}, the weights summing to 1."""
    along_x, m0, m1, slope = segment(u, v, start)
    length = m1 - m0
    out = {}
    if length > 1e-9:
        for p, w in covered(along_x, m0, m1, slope):
            if w > 0.:
                out[p] = out.get(p, 0.) + w
        if gaussian:
            sigma = falloff * .5 * length * math.sqrt(1. + slope * slope)
            c = .5 * (m0 + m1)
            c_other = slope * c
            g = -.5 / (sigma * sigma)

            def exponent(p):
                k, j = (p[0], p[1]) if along_x else (p[1], p[0])
                return g * ((k - c) ** 2 + (j - c_other) ** 2)
            top = max(exponent(p) for p in out)
            out = {p: w * math.exp(exponent(p) - top) for p, w in out.items()}
    total = sum(out.values())
    if not total > 0.:
        return {(0, 0): 1.}
    return {p: w / total for p, w in out.items()}


def linear_taps(u, v, start=-.5):
    """Blur UV Linear: the weights fall from 1 at the pixel to 0 at the far end of the segment."""
    along_x, m0, m1, slope = segment(u, v, start)
    if m1 - m0 < 1.:
        m0, m1 = -.5, .5
    reach_end = max(abs(start), abs(start + 1.)) * math.hypot(u, v)
    if not reach_end > 1e-9:
        return {(0, 0): 1.}
    out = {}
    for (dx, dy), w in covered(along_x, m0, m1, slope):
        w *= 1. - math.hypot(dx, dy) / reach_end
        if w > 0.:
            out[(dx, dy)] = out.get((dx, dy), 0.) + w
    return out


def soft(t):
    """Soft Lines: each tap spread over the 3 by 3 pixels around it, a ninth of its weight each."""
    out = {}
    for (dx, dy), w in t.items():
        for oy in (-1, 0, 1):
            for ox in (-1, 0, 1):
                p = (dx + ox, dy + oy)
                out[p] = out.get(p, 0.) + w / 9.
    return out


def svg(width, height, body):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" '
            'font-family="sans-serif" font-size="12">\n<rect width="100%%" height="100%%" fill="white"/>\n%s</svg>\n'
            % (width, height, width, height, body))


def grid_panel(x0, y0, t, u, v, start, title, xs=range(-4, 5), ys=range(-2, 3)):
    """One grid of pixels, shaded by weight (relative to the largest), with the segment drawn on it."""
    top = max(t.values())
    nx, ny = len(xs), len(ys)
    parts = ['<text x="%d" y="%d" font-weight="bold">%s</text>' % (x0, y0 - 8, title)]
    for iy, y in enumerate(reversed(list(ys))):
        for ix, x in enumerate(xs):
            w = t.get((x, y), 0.)
            level = int(round(255 * (1. - w / top))) if w > 0. else 255
            parts.append('<rect x="%d" y="%d" width="%d" height="%d" fill="rgb(%d,%d,255)" stroke="#999"/>'
                         % (x0 + ix * CELL, y0 + iy * CELL, CELL, CELL, level, level))
            if w >= .005:
                parts.append('<text x="%d" y="%d" text-anchor="middle" font-size="9" fill="%s">%.2f</text>'
                             % (x0 + ix * CELL + CELL / 2, y0 + iy * CELL + CELL / 2 + 3,
                                'white' if w / top > .6 else 'black', w))
    # the pixel itself
    ox = x0 + (list(xs).index(0)) * CELL
    oy = y0 + (len(ys) - 1 - list(ys).index(0)) * CELL
    parts.append('<rect x="%d" y="%d" width="%d" height="%d" fill="none" stroke="red" stroke-width="2"/>'
                 % (ox, oy, CELL, CELL))

    def to_svg(px, py):
        return (x0 + (px - xs[0] + .5) * CELL, y0 + (ys[-1] - py + .5) * CELL)
    (ax, ay), (bx, by) = to_svg(start * u, start * v), to_svg((start + 1) * u, (start + 1) * v)
    parts.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="orange" stroke-width="2"/>'
                 % (ax, ay, bx, by))
    parts.append('<circle cx="%.1f" cy="%.1f" r="3" fill="orange"/>' % (bx, by))
    return '\n'.join(parts) + '\n', nx * CELL, ny * CELL


def figure_taps():
    u, v = 5.2, 2.0
    panels = [(taps(u, v), "Uniform"), (taps(u, v, gaussian=True), "Gaussian, Motion Falloff 0.33"),
              (linear_taps(u, v), "Blur UV Linear (not normalized)")]
    body, x = '', 10
    for t, title in panels:
        part, w, h = grid_panel(x, 30, t, u, v, -.5, title)
        body += part
        x += w + 30
    return svg(x - 20, 30 + h + 10, body)


def figure_soft_lines():
    u, v = 5.2, 2.0
    t = taps(u, v)
    body = ''
    part, w, h = grid_panel(10, 30, t, u, v, -.5, "Soft Lines off", ys=range(-3, 4), xs=range(-5, 6))
    body += part
    part, w2, _ = grid_panel(10 + w + 30, 30, soft(t), u, v, -.5, "Soft Lines on", ys=range(-3, 4), xs=range(-5, 6))
    body += part
    return svg(10 + w + 30 + w2 + 10, 30 + h + 10, body)


def scatter_1d(colour, vectors, start=-.5, gaussian=False, falloff=.33):
    """One row of pixels: each pixel spreads its colour along its vector; the sums received per pixel."""
    n = len(colour)
    acc, weight = [0.] * n, [0.] * n
    for x in range(n):
        for (dx, _), w in taps(vectors[x], 0., start, gaussian, falloff).items():
            if gaussian and w < 1e-7:
                continue  # the far tails of the gaussian weigh nothing
            if 0 <= x + dx < n:
                acc[x + dx] += w * colour[x]
                weight[x + dx] += w
    normalized = [acc[i] / weight[i] if weight[i] > 0. else colour[i] for i in range(n)]
    return acc, weight, normalized


def bars(x0, y0, values, title, colour, scale=60., hole=None):
    parts = ['<text x="%d" y="%d">%s</text>' % (x0, y0 - 6, title)]
    bw = 18
    parts.append('<line x1="%d" y1="%d" x2="%d" y2="%d" stroke="#999"/>' % (x0, y0 + scale, x0 + bw * len(values), y0 + scale))
    for i, val in enumerate(values):
        h = max(0., min(val, 1.6)) * scale / 1.6
        fill = 'orange' if hole and hole[i] else colour
        parts.append('<rect x="%d" y="%.1f" width="%d" height="%.1f" fill="%s" stroke="white"/>'
                     % (x0 + i * bw, y0 + scale - h, bw, h, fill))
    return '\n'.join(parts) + '\n'


def figure_scatter_1d():
    n = 16
    # (a) an object (pixels 4 to 7, value 1) moving 4 pixels right over a still background of 0.2
    colour = [1. if 4 <= x <= 7 else .2 for x in range(n)]
    vectors = [4. if 4 <= x <= 7 else 0. for x in range(n)]
    acc, weight, normalized = scatter_1d(colour, vectors)
    body = '<text x="10" y="18" font-weight="bold">(a) a moving object over a still background</text>\n'
    body += bars(10, 40, colour, "Source", '#4a7')
    body += bars(10, 130, weight, "weight received", '#888')
    body += bars(10, 220, normalized, "Normalize on", '#47c')
    body += bars(10, 310, acc, "Normalize off", '#c74')
    # (b) the left half moves 4 pixels left, the right half 4 pixels right, with segments that leave their
    # own pixel (Shutter Offset 0, a narrow Gaussian): a hole in the middle
    colour_b = [.3 + .04 * x for x in range(n)]
    vectors_b = [-4. if x < n // 2 else 4. for x in range(n)]
    acc_b, weight_b, normalized_b = scatter_1d(colour_b, vectors_b, 0., True, .08)
    holes = [not w > 0. for w in weight_b]
    xb = 10 + 18 * n + 40
    body += '<text x="%d" y="18" font-weight="bold">(b) vectors that point apart: a hole</text>\n' % xb
    body += bars(xb, 40, colour_b, "Source", '#4a7')
    body += bars(xb, 130, weight_b, "weight received", '#888', hole=holes)
    body += bars(xb, 220, normalized_b, "Normalize on (holes keep the Source)", '#47c', hole=holes)
    body += bars(xb, 310, acc_b, "Normalize off", '#c74', hole=holes)
    return svg(xb + 18 * n + 10, 390, body)


def png(svg_text, zoom=2):
    """The PNG of an SVG drawing, rendered by rsvg-convert, with only its critical chunks (no metadata)
    and its image data recompressed at the highest level."""
    data = subprocess.run(["rsvg-convert", "--zoom", str(zoom), "--format", "png"],
                          input=svg_text.encode(), stdout=subprocess.PIPE, check=True).stdout
    signature, pos, chunks, idat = data[:8], 8, [], b""
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IDAT":
            idat += body
        elif kind in (b"IHDR", b"PLTE", b"IEND"):
            chunks.append((kind, body))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    out = signature + chunk(*chunks[0])
    out += b"".join(chunk(k, b) for k, b in chunks[1:-1])
    out += chunk(b"IDAT", zlib.compress(zlib.decompress(idat), 9)) + chunk(*chunks[-1])
    return out


def main():
    for name, make in (("taps", figure_taps), ("soft-lines", figure_soft_lines),
                       ("scatter-1d", figure_scatter_1d)):
        drawing = make()
        with open(os.path.join(HERE, name + ".svg"), "w") as f:
            f.write(drawing)
        with open(os.path.join(HERE, name + ".png"), "wb") as f:
            f.write(png(drawing))


if __name__ == "__main__":
    main()
