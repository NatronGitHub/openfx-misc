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
"""Figure 1 of MatchGrade.md (section 5.5): the pull-push fill, redrawn from a table of the plug-in.

The script makes a synthetic graded pair (a clustered random Source of 384 x 384 pixels and a smooth
cubic grade of it as Target, from a fixed seed), has hostDemo run MatchGrade's Match Graded Source
analysis on it with the Logarithmic pre-LUT at LUT Resolution 13, and writes the analysis to a .csp
file (Write). From the file's METADATA block (domain, threshold, node weights) and its cube, it
takes the trusted nodes, fills the others again with its own copy of the pull-push pyramid of
section 5.5, and draws the red offset L - P on the middle blue slice: the plug-in's table, this
fill, and their difference at twice the scale.

    python3 MatchGrade/doc/figures.py --hostdemo <hostDemo> --plugin-path <dir with Misc.ofx.bundle>
    python3 MatchGrade/doc/figures.py --csp <a .csp written by MatchGrade>   # no hostDemo run

It writes fig1-fill.png next to this file. Needs NumPy, OpenImageIO's Python module, and
../tests/idt_reference.py (the Cineon curve of section 4.2).
"""

import argparse
import base64
import os
import subprocess
import sys
import tempfile
import typing

import numpy as np
import numpy.typing as npt
import OpenImageIO as oiio

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tests"))
import idt_reference  # noqa: E402  (after the path to MatchGrade/tests)

FloatArray = npt.NDArray[np.float64]
BoolArray = npt.NDArray[np.bool_]
ScalarT = typing.TypeVar("ScalarT", bound=np.generic)

SCALE, DIFF_GAIN, CELL = 0.2, 2.0, 24
SIZE, LUTRES, CASE, SEED = 384, 13, 8, 777


def graded_pair() -> tuple[FloatArray, FloatArray]:
    """The pair: case CASE of a sequence of random clustered Sources and smooth cubic grades.

    Returns:
        The Source and the Target, SIZE x SIZE x 3 each.
    """
    rng = np.random.default_rng(SEED)
    src = tgt = np.zeros((SIZE * SIZE, 3))
    for _ in range(CASE + 1):
        k = int(rng.integers(3, 8))
        cen = rng.uniform(0.05, 0.95, (k, 3))
        sd = rng.uniform(0.03, 0.15, k)
        lab = rng.integers(0, k, SIZE * SIZE)
        src = np.abs(cen[lab] + rng.normal(0, 1, (SIZE * SIZE, 3)) * sd[lab, None])
        a = np.eye(3) + rng.normal(0, 0.15, (3, 3))
        b = rng.normal(0, 0.1, (3, 3))
        c = rng.normal(0, 0.05, 3)
        tgt = src @ a.T + (src ** 2) @ b.T + c + 0.1 * (src[:, [1, 2, 0]] * src[:, [2, 0, 1]])
        rng.integers(8, 17)  # the draws of the sequence's other settings, kept for the same pair
        rng.choice(["linear", "log"])
    return src.reshape(SIZE, SIZE, 3), (np.abs(tgt) + 1e-3).reshape(SIZE, SIZE, 3)


def write_pfm(path: str, rgb: FloatArray) -> None:
    """Writes an RGB image (rows from the top) as a little-endian colour PFM, bottom row first."""
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1\n" % (rgb.shape[1], rgb.shape[0]))
        f.write(np.ascontiguousarray(rgb[::-1], "<f4").tobytes())


def export_csp(hostdemo: str, plugin_path: str, work: str) -> str:
    """Runs the analysis on hostDemo and writes it to a .csp file in work.

    Args:
        hostdemo: the hostDemo executable.
        plugin_path: the directory of Misc.ofx.bundle (OFX_PLUGIN_PATH).
        work: a scratch directory.

    Returns:
        The path of the .csp file.
    """
    src, tgt = graded_pair()
    write_pfm(os.path.join(work, "src.pfm"), src)
    write_pfm(os.path.join(work, "tgt.pfm"), tgt)
    csp = os.path.join(work, "fig1.csp")
    cmd = [hostdemo, "-p", "net.sf.openfx.MatchGrade", "-c", "general", "-d", "float", "--format", "pfm",
           "--frames", "0", "-i", "Source=file:" + os.path.join(work, "src.pfm"),
           "-i", "Target=file:" + os.path.join(work, "tgt.pfm"), "-o", os.path.join(work, "out"),
           "prelut=2", "lutres=%d" % LUTRES, "-s", "addSourceRefFrame", "-s", "analyzeRefFrames",
           "outfile=" + csp, "-s", "writelut"]
    subprocess.run(cmd, env=dict(os.environ, OFX_PLUGIN_PATH=plugin_path), stdin=subprocess.DEVNULL,
                   check=True, timeout=600)
    return csp


def read_csp(path: str) -> tuple[FloatArray, FloatArray, FloatArray, float]:
    """The table of a MatchGrade .csp with the Logarithmic pre-LUT.

    Args:
        path: the .csp file.

    Returns:
        The nodes (n, n, n, 4): their values in log code (r, g, b), red index first, and their
        weights; the domain's minimum and maximum in code; the trust threshold.
    """
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    meta: dict[str, str] = {}
    b64: list[str] = []
    i = lines.index("BEGIN METADATA") + 1
    while lines[i] != "END METADATA":
        if lines[i] == "MatchGrade.weights.begin":
            i += 1
            while lines[i] != "MatchGrade.weights.end":
                b64.append(lines[i])
                i += 1
        elif ": " in lines[i]:
            key, value = lines[i].split(": ", 1)
            meta[key] = value
        i += 1
    if meta.get("MatchGrade.lut.prelut") != "log":
        raise SystemExit("%s: not a table with the Logarithmic pre-LUT" % path)
    n = int(meta["MatchGrade.lut.size"].split()[0])
    w = np.frombuffer(base64.b64decode("".join(b64)), "<f4").astype(float)
    rest = [line for line in lines[i + 1:] if line.strip()]
    start = rest.index("%d %d %d" % (n, n, n)) + 1
    cube = np.array([[float(v) for v in line.split()] for line in rest[start:start + n ** 3]])
    rgbw = np.concatenate([idt_reference.cineon_code(cube), w[:, None]], 1)
    table = rgbw.reshape(n, n, n, 4).transpose(2, 1, 0, 3)  # the file is red fastest
    lo = np.array([float(v) for v in meta["MatchGrade.domain.min"].split()])
    hi = np.array([float(v) for v in meta["MatchGrade.domain.max"].split()])
    return table, lo, hi, float(meta["MatchGrade.threshold"])


def restrict_matrix(m: int) -> FloatArray:
    """The pull, per axis: coarse node c takes the fine nodes 2c - 1 .. 2c + 2 with taps 1/3, 1, 1, 1/3."""
    restrict = np.zeros((m // 2, m))
    for coarse in range(m // 2):
        for i, t in zip(range(2 * coarse - 1, 2 * coarse + 3), (1 / 3, 1.0, 1.0, 1 / 3)):
            if 0 <= i < m:
                restrict[coarse, i] = t
    return restrict


def prolong_matrix(m: int, mc: int) -> FloatArray:
    """The push, per axis: fine node i at the coarse position (i + 0.5) / 2 - 0.5, linear taps,
    the taps outside the coarse grid dropped."""
    prolong = np.zeros((m, mc))
    for i in range(m):
        c = (i + 0.5) / 2 - 0.5
        j = int(np.floor(c))
        f = c - j
        for jj, t in ((j, 1 - f), (j + 1, f)):
            if 0 <= jj < mc:
                prolong[i, jj] += t
    return prolong


def separable(a: FloatArray, matrix: FloatArray) -> FloatArray:
    """Applies matrix along each of the three grid axes of a."""
    for ax in range(3):
        a = np.moveaxis(np.tensordot(matrix, np.moveaxis(a, ax, 0), axes=(1, 0)), 0, ax)
    return a


def pull_push(v: FloatArray, w: FloatArray) -> tuple[FloatArray, FloatArray]:
    """One level of the pyramid of section 5.5, and the coarser ones by recursion.

    Args:
        v: the node offsets (m, m, m, 3), meaningful where w > 0.
        w: the node weights (m, m, m).

    Returns:
        The filled offsets and their accumulated weights K.
    """
    m = w.shape[0]
    wk = np.minimum(w, 1.0)
    if m <= 3:
        return v, wk
    restrict = restrict_matrix(m)
    wc = separable(wk, restrict)
    with np.errstate(invalid="ignore", divide="ignore"):
        vc = separable(v * wk[..., None], restrict) / np.where(wc > 0, wc, 1.0)[..., None]
    vc, kc = pull_push(np.where(wc[..., None] > 0, vc, 0.0), wc)
    prolong = prolong_matrix(m, restrict.shape[0])
    den = separable(kc, prolong)
    with np.errstate(invalid="ignore", divide="ignore"):
        vu = separable(vc * kc[..., None], prolong) / np.where(den > 0, den, 1.0)[..., None]
    vu = np.where(den[..., None] > 0, vu, 0.0)
    out = wk[..., None] * np.where(w[..., None] > 0, v, 0.0) + (1.0 - wk[..., None]) * vu
    return out, wk + (1.0 - wk) * den


def fill(values: FloatArray, trusted: BoolArray, ident: FloatArray) -> FloatArray:
    """Section 5.5: pull-push on the offsets of the trusted nodes; unreached nodes keep the identity."""
    off = np.where(trusted[..., None], values - ident, 0.0)
    v, k = pull_push(off, trusted.astype(float))
    v = np.where(k[..., None] > 0, v, 0.0)
    v = np.where(trusted[..., None], off, v)
    return ident + v


def colour(x: FloatArray) -> FloatArray:
    """Diverging map: grey at 0, red for +1, blue for -1 (clipped)."""
    xc = np.clip(x, -1, 1)[..., None]
    grey, red, blue = np.array([.5, .5, .5]), np.array([.85, .15, .1]), np.array([.1, .3, .85])
    return np.where(xc >= 0, grey + xc * (red - grey), grey - xc * (blue - grey))


def panel(img: FloatArray, trusted: BoolArray) -> FloatArray:
    """One panel: each node a CELL x CELL square, a dark dot on the trusted ones."""
    big = np.repeat(np.repeat(img, CELL, 0), CELL, 1)
    yy, xx = np.mgrid[0:CELL, 0:CELL]
    dot = (yy - CELL / 2 + .5) ** 2 + (xx - CELL / 2 + .5) ** 2 <= 9
    for i, j in zip(*np.nonzero(trusted)):
        big[i * CELL:(i + 1) * CELL, j * CELL:(j + 1) * CELL][dot] = 0.1
    return big


def blue_slice(a: npt.NDArray[ScalarT], k: int) -> npt.NDArray[ScalarT]:
    """The slice at blue index k, rows = green (top = high), columns = red."""
    return a[:, :, k].T[::-1]


def main() -> None:
    """Draws fig1-fill.png and prints how far the fill is from the plug-in's table."""
    ap = argparse.ArgumentParser(description="Figure 1 of MatchGrade.md (section 5.5).")
    ap.add_argument("--hostdemo", default=os.environ.get("HOSTDEMO"))
    ap.add_argument("--plugin-path", default=os.environ.get("OFX_PLUGIN_PATH"))
    ap.add_argument("--csp")
    args = ap.parse_args()
    if args.csp:
        q, lo, hi, threshold = read_csp(args.csp)
    else:
        if not (args.hostdemo and args.plugin_path):
            ap.error("give --csp, or --hostdemo and --plugin-path")
        with tempfile.TemporaryDirectory() as work:
            q, lo, hi, threshold = read_csp(export_csp(args.hostdemo, args.plugin_path, work))
    n = q.shape[0]
    g = np.linspace(0, 1, n)
    positions = lo + np.stack(np.meshgrid(g, g, g, indexing="ij"), -1) * (hi - lo)
    trusted = q[..., 3] > threshold
    filled = fill(q[..., :3], trusted, positions)
    rec_off = q[..., 0] - positions[..., 0]
    fill_off = filled[..., 0] - positions[..., 0]
    k = n // 2
    tr = blue_slice(trusted, k)
    gap = np.ones((n * CELL, 8, 3))
    out = np.concatenate([panel(colour(blue_slice(rec_off, k) / SCALE), tr), gap,
                          panel(colour(blue_slice(fill_off, k) / SCALE), tr), gap,
                          panel(colour(blue_slice(rec_off - fill_off, k) * DIFF_GAIN / SCALE), tr)], 1)
    path = os.path.join(HERE, "fig1-fill.png")
    o = oiio.ImageOutput.create(path)
    o.open(path, oiio.ImageSpec(out.shape[1], out.shape[0], 3, oiio.UINT8))
    o.write_image(np.round(np.clip(out, 0, 1) * 255).astype(np.uint8))
    o.close()
    un = ~trusted
    print(path, "n", n, "trusted", int(trusted.sum()),
          "untrusted |table - fill| median %.2g max %.2g" % (np.median(np.abs(rec_off - fill_off)[un]),
                                                            np.abs(rec_off - fill_off)[un].max()))


if __name__ == "__main__":
    main()
