#!/usr/bin/env python3
"""Draws the figures of DirBlur2.md: where the samples of one pixel fall.

Run from this directory: python3 figures.py. It writes linear.svg, zoom.svg,
radial.svg and quality.svg next to it, with only the standard library, and
the PNG of each, which DirBlur2.md shows: rendered at twice the size by
rsvg-convert (librsvg), then stripped of every chunk but the image data and
recompressed. The sample positions follow DirBlur2.cpp at Quality 1 and
Pixel Aspect 1 (pixel (x, y) is sampled at its index, its centre; a sample
takes the nearest pixel, halves going up).
"""

import math
import struct
import subprocess
import zlib

SIZE = 18  # pixels on each side of the drawn grid (a multiple of 3)
CELL = 24  # SVG units per pixel


def nearest(v):
    """The pixel nearest to the coordinate v (halves go up)."""
    return math.floor(v + 0.5)


def to_svg(x, y):
    """The SVG point of the pixel index (x, y): y up, the pixel's centre."""
    return (x + 0.5) * CELL, (SIZE - 0.5 - y) * CELL


def svg(title, pixel, samples, centre=None, extra="", size=1, read=None):
    """An SVG of the grid, the pixels read, the samples and the pixel.

    Args:
        title: the caption.
        pixel: the lower left full-size pixel of the blurred pixel.
        samples: the sample positions, in full-size pixel indices.
        centre: the centre of Zoom or Radial (a green cross), or None.
        extra: more SVG elements.
        size: the size of a pixel of the blurred image, in full-size pixels.
        read: the pixels of the blurred image that the samples read (their
            lower left corners divided by size), by default the nearest
            pixels of the samples.
    """
    side = size * CELL
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
           'font-family="sans-serif" font-size="12">'
           % (SIZE * CELL, SIZE * CELL + 20)]
    if read is None:
        read = {(nearest(x), nearest(y)) for x, y in samples}
    for (i, j) in read:
        if 0 <= i * size < SIZE and 0 <= j * size < SIZE:
            out.append('<rect x="%g" y="%g" width="%d" height="%d" '
                       'fill="#cde"/>'
                       % (i * side, SIZE * CELL - (j + 1) * side, side,
                          side))
    for k in range(SIZE + 1):
        out.append('<line x1="%d" y1="0" x2="%d" y2="%d" stroke="#bbb"/>'
                   % (k * CELL, k * CELL, SIZE * CELL))
        out.append('<line x1="0" y1="%d" x2="%d" y2="%d" stroke="#bbb"/>'
                   % (k * CELL, SIZE * CELL, k * CELL))
    for x, y in samples:
        sx, sy = to_svg(x, y)
        out.append('<circle cx="%g" cy="%g" r="2.5" fill="#24a"/>' % (sx, sy))
    out.append(extra)
    px, py = to_svg(*pixel)
    out.append('<rect x="%g" y="%g" width="%d" height="%d" fill="none" '
               'stroke="#c20" stroke-width="2"/>'
               % (px - CELL / 2, py + CELL / 2 - side, side, side))
    if centre is not None:
        cx, cy = to_svg(*centre)
        out.append('<path d="M%g %gl8 8m0 -8l-8 8" stroke="#080" '
                   'stroke-width="2"/>' % (cx - 4, cy - 4))
    out.append('<text x="4" y="%d">%s</text>' % (SIZE * CELL + 15, title))
    out.append('</svg>')
    return "\n".join(out) + "\n"


def linear(x, y, length, angle, samples):
    """Linear: ceil(length * samples) samples, 1 / samples apart, back."""
    a = math.radians(angle)
    dx, dy = math.sin(a), math.cos(a)
    n = max(1, math.ceil(length * samples))
    return [(x - k / samples * dx, y - k / samples * dy) for k in range(n)]


def zoom(x, y, cx, cy, length, samples):
    """Zoom: floor(length * samples) samples towards the centre."""
    vx, vy = x - cx, y - cy
    d = math.hypot(vx, vy)
    n = max(1, math.floor(min(d, length) * samples))
    return [(x - k / samples * vx / d, y - k / samples * vy / d)
            for k in range(n)]


def radial(x, y, cx, cy, theta, samples):
    """Radial: counter-clockwise, 1 / samples degree apart.

    Far from the centre, one pixel of arc apart divided by samples instead.
    """
    vx, vy = x - cx, y - cy
    r = math.hypot(vx, vy)
    arc = math.asin(1 / r) if r > 1 else 0.
    if r > 1 and arc < math.radians(1):
        step = arc / samples
        n = math.ceil(math.radians(theta) / step)
    else:
        step = math.radians(1) / samples
        n = math.floor(theta * samples) + 1
    a0 = math.atan2(vy, vx)
    return [(cx + r * math.cos(a0 + k * step), cy + r * math.sin(a0 + k * step))
            for k in range(n)]


def write_png(name):
    """Renders name.svg as name.png: twice its size, no metadata.

    rsvg-convert renders it; the PNG keeps only its header, palette,
    transparency and image data, recompressed at the highest level.
    """
    data = subprocess.run(["rsvg-convert", "--zoom", "2", name + ".svg"],
                          check=True, stdout=subprocess.PIPE).stdout
    chunks, pos, idat = [], 8, b""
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
    with open(name + ".png", "wb") as f:
        f.write(data[:8])
        for kind, body in chunks:
            f.write(struct.pack(">I", len(body)) + kind + body
                    + struct.pack(">I", zlib.crc32(kind + body)))


def main():
    with open("linear.svg", "w") as f:
        f.write(svg("Linear: Length 8, Angle 60, Samples 1 (pixel in red)",
                    (12, 4), linear(12, 4, 8, 60, 1)))
    with open("zoom.svg", "w") as f:
        f.write(svg("Zoom: Length 6, Samples 2, centre: green cross "
                    "(pixel in red)",
                    (13, 12), zoom(13, 12, 4.5, 4.5, 6, 2),
                    centre=(4.5, 4.5)))
    with open("radial.svg", "w") as f:
        f.write(svg("Radial: Length 40 degrees, Samples 1, centre: green "
                    "cross",
                    (14, 7), radial(14, 7, 6.5, 6.5, 40, 1),
                    centre=(6.5, 6.5)))
    # Quality 3: each pixel of the image 3 times smaller is the mean of a box
    # of 3 by 3 pixels; the centre c (from the bottom left corner of pixel
    # (0, 0)) is at the index c / 3 - 0.5 of that image, and its pixel index
    # i stands for the full-size index 3 i + 1, the centre of its box
    q = 3
    c = (5., 5.)  # the full-size centre, at the index (4.5, 4.5)
    small = zoom(4, 4, c[0] / q - 0.5, c[1] / q - 0.5, 9 / q, 2)
    boxes = "".join('<rect x="%d" y="%d" width="%d" height="%d" fill="none" '
                    'stroke="#a60" stroke-width="1.5"/>'
                    % (i * q * CELL, (SIZE - q * (j + 1)) * CELL, q * CELL,
                       q * CELL)
                    for i in range(SIZE // q) for j in range(SIZE // q))
    with open("quality.svg", "w") as f:
        f.write(svg("Quality 3, Zoom, Length 9, Samples 2: 6 samples on 3 "
                    "boxes of 3 x 3",
                    (12, 12), [(q * x + 1, q * y + 1) for x, y in small],
                    centre=(c[0] - 0.5, c[1] - 0.5), extra=boxes, size=q,
                    read={(nearest(x), nearest(y)) for x, y in small}))
    for name in ("linear", "zoom", "radial", "quality"):
        write_png(name)


if __name__ == "__main__":
    main()
