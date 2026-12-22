#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
# (C) 2026 The Natron Developers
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
"""A NumPy reference of MatchGrade's Match Different Clip (Pitié) (MatchGrade.md, section 12).

The iterative distribution transfer and the regraining of F. Pitié, A. Kokaram
and R. Dahyot: "N-dimensional probability density function transfer and its
application to color transfer" (ICCV 2005, doi:10.1109/ICCV.2005.166),
"Towards automated colour grading" (CVMP 2005) and "Automated colour grading
using colour distribution transfer" (CVIU 107, 2007,
doi:10.1016/j.cviu.2006.11.011). The authors' MATLAB implementation,
https://github.com/frcs/colour-transfer, is the origin of the method. This is a
clean-room implementation, written from a specification of the task, as a
second reading of it beside the C++ (MatchGradeIDT.cpp, MatchGradeRegrain.cpp);
no code is derived from the MATLAB implementation.

It also holds the tools of the Optimised rotations (section 12.3):

    python3 idt_reference.py table --from FILE [--out MatchGradeIDTAxes.cpp]

writes MatchGradeIDTAxes.cpp from FILE, 450 numbers (50 bases of nine, axes as
rows), whitespace- or comma-separated; and

    python3 idt_reference.py generate [--out FILE]

runs the procedure of section 12.3 offline and writes such a file (about 9 s).

Float64 throughout, NumPy and the standard library only.
"""

from __future__ import annotations

import argparse
import math
import sys
import typing

import numpy as np
import numpy.typing as npt

FloatArray = npt.NDArray[np.float64]
Float32Array = npt.NDArray[np.float32]

EPS = 2.0 ** -52                 # the range margin and the regraining's guard
DAMPING = 1e-6                   # added to every histogram count
SUBSET = 2 ** 18                 # the kept samples per clip
SOURCE_STATE, TARGET_STATE = 0, 1
OPTIMISED_BASES = 50
MASK64 = (1 << 64) - 1

# ---------------------------------------------------------------------------
# The generator (section 12.1)


class SplitMix64:
    """SplitMix64 (Steele, Lea and Flood, OOPSLA 2014), from a 64-bit state."""

    def __init__(self, state: int) -> None:
        self.state = state & MASK64

    def next(self) -> int:
        """The next 64-bit output."""
        self.state = (self.state + 0x9E3779B97F4A7C15) & MASK64
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK64
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK64
        return z ^ (z >> 31)

    def closed_open(self) -> float:
        """U[0, 1): the top 53 bits times 2^-53."""
        return (self.next() >> 11) * 2.0 ** -53

    def open_closed(self) -> float:
        """U(0, 1]: the top 53 bits plus one, times 2^-53."""
        return ((self.next() >> 11) + 1) * 2.0 ** -53


def subset_indices(count: int, state: int) -> npt.NDArray[np.int64]:
    """The kept indices of count colours (section 12.1), in shuffle order."""
    idx = np.arange(count, dtype=np.int64)
    if count <= SUBSET:
        return idx
    g = SplitMix64(state)
    for m in range(SUBSET):
        j = m + int(math.floor(g.closed_open() * float(count - m)))
        idx[m], idx[j] = idx[j], idx[m]
    return idx[:SUBSET].copy()


# ---------------------------------------------------------------------------
# The working space (section 12.4) and the Cineon pre-LUT (section 3)


def acescct_encode(x: FloatArray) -> FloatArray:
    """ACEScct (Academy S-2016-001), defined for every real value."""
    x = np.asarray(x, dtype=np.float64)
    with np.errstate(divide="ignore", invalid="ignore"):
        log = (np.log2(np.where(x > 2.0 ** -7, x, 1.0)) + 9.72) / 17.52
    return np.where(x <= 2.0 ** -7, 10.5402377416545 * x + 0.0729055341958355, log)


def acescct_decode(y: FloatArray) -> FloatArray:
    """The inverse of acescct_encode, capped at 65504."""
    y = np.asarray(y, dtype=np.float64)
    with np.errstate(over="ignore"):
        up = np.minimum(np.exp2(y * 17.52 - 9.72), 65504.0)
    return np.where(y <= 0.155251141552511, (y - 0.0729055341958355) / 10.5402377416545, up)


_DENSITY = 0.002 / 0.6
_BETA = 10.0 ** ((95.0 - 685.0) * _DENSITY)


def cineon_lin(v: FloatArray) -> FloatArray:
    """The Cineon code value v (code / 1023) to linear (MatchGrade.md, section 3)."""
    v = np.asarray(v, dtype=np.float64)
    return (10.0 ** ((1023.0 * v - 685.0) * _DENSITY) - _BETA) / (1.0 - _BETA)


def cineon_code(x: FloatArray) -> FloatArray:
    """The inverse of cineon_lin, the argument of the logarithm clamped at 1e-6."""
    x = np.asarray(x, dtype=np.float64)
    return (685.0 + np.log10(np.maximum(x * (1.0 - _BETA) + _BETA, 1e-6)) / _DENSITY) / 1023.0


# ---------------------------------------------------------------------------
# The 1D transfer (section 12.2)


class AxisMap(typing.NamedTuple):
    """The map of one axis: its range and its N_b values in bin coordinates."""

    d0: float
    d1: float
    f: FloatArray

    @property
    def centres(self) -> FloatArray:
        """The N_b bin centres u_k on [d0, d1]."""
        n = len(self.f)
        return (np.arange(n) / (n - 1)) * (self.d1 - self.d0) + self.d0


def transfer_axis(s: FloatArray, t: FloatArray, bins: int) -> AxisMap:
    """The 1D map that takes the Source projections s to the Target projections t."""
    d0 = min(s.min(), t.min()) - EPS
    d1 = max(s.max(), t.max()) + EPS
    u = (np.arange(bins) / (bins - 1)) * (d1 - d0) + d0
    edges = u[:-1] + (u[1:] - u[:-1]) / 2
    # a projection's bin is the number of edges strictly below it (MATLAB's hist with centres)
    hs = np.bincount(np.searchsorted(edges, s, side="left"), minlength=bins)
    ht = np.bincount(np.searchsorted(edges, t, side="left"), minlength=bins)
    cs = np.cumsum(hs + DAMPING)
    ct = np.cumsum(ht + DAMPING)
    fs, ft = cs / cs[-1], ct / ct[-1]
    j = np.clip(np.searchsorted(ft, fs, side="right") - 1, 0, bins - 2)
    inner = (1.0 / (ft[j + 1] - ft[j])) * (fs - ft[j]) + j
    f = np.where(~(fs > ft[0]), 0.0, np.where(fs >= ft[-1], float(bins - 1), inner))
    return AxisMap(float(d0), float(d1), f)


def apply_axis(m: AxisMap, v: FloatArray) -> FloatArray:
    """The map g of section 12.2 at the projections v, extended by a translation."""
    n = len(m.f)
    u = m.centres
    vbar = np.minimum(np.maximum(v, m.d0), m.d1)
    j = np.clip(np.searchsorted(u, vbar, side="right") - 1, 0, n - 2)
    with np.errstate(divide="ignore", invalid="ignore"):
        inner = (m.f[j + 1] - m.f[j]) / (u[j + 1] - u[j]) * (vbar - u[j]) + m.f[j]
    ft = np.where(~(vbar > u[0]), m.f[0], np.where(vbar >= u[-1], m.f[-1], inner))
    return ((ft / (n - 1)) * (m.d1 - m.d0) + m.d0) + (v - vbar)


# ---------------------------------------------------------------------------
# One iteration (section 12.3)


class Pass(typing.NamedTuple):
    """One iteration of the transport: its axes (rows), relaxation and maps."""

    axes: FloatArray
    relaxation: float
    maps: list[AxisMap]


def least_squares_inverse(r: FloatArray) -> FloatArray:
    """(R^T R)^-1 R^T, 3 x K; ValueError if R^T R is singular."""
    g = r.T @ r
    det = np.linalg.det(g)
    if det == 0 or not np.isfinite(det):
        raise ValueError("singular axes")
    return np.linalg.solve(g, r.T)


def move(p: Pass, x: FloatArray) -> FloatArray:
    """The colours x (N x 3, working space) moved by one iteration."""
    v = x @ p.axes.T
    m = np.stack([apply_axis(mp, v[:, k]) - v[:, k] for k, mp in enumerate(p.maps)], 1)
    delta = m @ least_squares_inverse(p.axes).T
    return p.relaxation * delta + x


# ---------------------------------------------------------------------------
# The axes (section 12.3)

B6 = np.array([[2, 2, -1], [2, -1, 2], [-1, 2, 2]], dtype=np.float64) / 3.0


def random_axes(count: int, seed: int) -> list[FloatArray]:
    """The Random rotations: [I; B_6], then [I; B_6] Q with Q drawn from seed."""
    r1 = np.vstack([np.eye(3), B6])
    g = SplitMix64(max(seed, 0))
    out = []
    for it in range(count):
        if it == 0:
            out.append(r1.copy())
            continue
        q = np.empty((3, 3))
        for a in range(3):
            for b in range(3):
                u1 = g.open_closed()
                u2 = g.open_closed()
                q[a, b] = math.sqrt(-2.0 * math.log(u1)) * math.cos(2.0 * math.pi * u2)
        for j in range(3):
            for k in range(j):
                q[j] = q[j] - np.dot(q[j], q[k]) * q[k]
            q[j] = q[j] / math.sqrt(np.dot(q[j], q[j]))
        out.append(r1 @ q)
    return out


def angles_to_basis(theta: FloatArray) -> FloatArray:
    """Six angles (alpha, beta per axis) to three orthonormal rows, by Gram-Schmidt."""
    a = theta[0::2]
    b = theta[1::2]
    v = np.stack([np.cos(a), np.sin(a) * np.cos(b), np.sin(a) * np.sin(b)], 1)
    o = v.copy()
    for j in range(3):
        # modified Gram-Schmidt, one pass: the coefficient uses the vector as reduced so far
        for k in range(j):
            o[j] = o[j] - (np.dot(o[j], o[k]) / np.dot(o[k], o[k])) * o[k]
    return o / np.linalg.norm(o, axis=1, keepdims=True)


def potential(e: FloatArray, previous: FloatArray) -> float:
    """The repulsion potential of the axes e (rows) against the previous axes (rows)."""
    dm = ((previous[None, :, :] - e[:, None, :]) ** 2).sum(2)
    dp = ((previous[None, :, :] + e[:, None, :]) ** 2).sum(2)
    return float((1.0 / (1.0 + dm) + 1.0 / (1.0 + dp)).sum())


def nelder_mead(fun: typing.Callable[[FloatArray], float], x0: FloatArray) -> FloatArray:
    """The Nelder-Mead search as MATLAB's fminsearch documents it, with its default options."""
    n = len(x0)
    tolf, tolx, maxit, maxev = 1e-4, 1e-10, 200 * n, 200 * n
    v = [x0.copy()]
    for j in range(n):
        y = x0.copy()
        y[j] = 1.05 * y[j] if y[j] != 0 else 0.00025
        v.append(y)
    fv = [fun(p) for p in v]
    evals, its = n + 1, 0
    while evals < maxev and its < maxit:
        order = sorted(range(n + 1), key=lambda i: fv[i])  # stable: ties keep their order
        v = [v[i] for i in order]
        fv = [fv[i] for i in order]
        size = max(float(np.max(np.abs(p - v[0]))) for p in v[1:])
        spread = max(abs(f - fv[0]) for f in fv[1:])
        if (spread <= max(tolf, 10 * np.spacing(abs(fv[0])))
                and size <= max(tolx, 10 * np.spacing(float(np.max(np.abs(v[0])))))):
            break
        its += 1
        m = sum(v[:n]) / n
        w = v[n]
        xr = 2 * m - w
        fr = fun(xr)
        evals += 1
        shrink = False
        if fr < fv[0]:
            xe = 3 * m - 2 * w
            fe = fun(xe)
            evals += 1
            v[n], fv[n] = (xe, fe) if fe < fr else (xr, fr)
        elif fr < fv[n - 1]:
            v[n], fv[n] = xr, fr
        elif fr < fv[n]:
            xc = 1.5 * m - 0.5 * w
            fc = fun(xc)
            evals += 1
            if fc <= fr:
                v[n], fv[n] = xc, fc
            else:
                shrink = True
        else:
            xcc = 0.5 * m + 0.5 * w
            fcc = fun(xcc)
            evals += 1
            if fcc < fv[n]:
                v[n], fv[n] = xcc, fcc
            else:
                shrink = True
        if shrink:
            for i in range(1, n + 1):
                v[i] = v[0] + 0.5 * (v[i] - v[0])
                fv[i] = fun(v[i])
            evals += n
    return v[int(np.argmin(fv))]  # the lowest value, the first one on a tie


def generate_optimised(count: int = OPTIMISED_BASES, starts: int = 10) -> list[FloatArray]:
    """The Optimised rotations (section 12.3): count bases, the identity first."""
    bases = [np.eye(3)]
    g = SplitMix64(0)
    for _ in range(1, count):
        previous = np.vstack(bases)
        draws = [np.array([math.pi * g.open_closed() - math.pi / 2 for _ in range(6)]) for _ in range(starts)]
        best: FloatArray | None = None
        best_phi = math.inf
        for x0 in draws:
            theta = nelder_mead(lambda t: potential(angles_to_basis(t), previous), x0)
            phi = potential(angles_to_basis(theta), previous)
            if phi < best_phi:
                best, best_phi = theta, phi
        assert best is not None  # every potential is finite
        bases.append(angles_to_basis(best))
    return bases


def potential_sequence(bases: list[FloatArray]) -> FloatArray:
    """Phi_k of each basis k >= 1 against all the previous ones."""
    return np.array([potential(bases[k], np.vstack(bases[:k])) for k in range(1, len(bases))])


def optimised_axes(count: int, table: list[FloatArray]) -> list[FloatArray]:
    """The axes of the first count Optimised iterations, from table."""
    if count > len(table):
        raise ValueError("more iterations than bases")
    return [table[k] for k in range(count)]


# ---------------------------------------------------------------------------
# The fit (sections 12.1 to 12.3)


def fit(source: FloatArray, target: FloatArray, axes: list[FloatArray], relaxation: float = 1.0,
        bins: int = 300) -> tuple[FloatArray, list[Pass]]:
    """The transfer of the working-space colours source (N x 3) to target; returns (moved, passes)."""
    x = np.array(source, dtype=np.float64)
    passes: list[Pass] = []
    if len(x) == 0 or len(target) == 0:
        return x, passes  # no transfer, and the parameters are not checked
    if bins < 2 or bins > 2 ** 20 or not math.isfinite(relaxation) or relaxation < 0:
        raise ValueError("invalid parameters")
    for r in axes:
        least_squares_inverse(r)
        vs, vt = x @ r.T, target @ r.T
        maps = [transfer_axis(vs[:, k], vt[:, k], bins) for k in range(len(r))]
        p = Pass(r, relaxation, maps)
        x = move(p, x)
        passes.append(p)
    return x, passes


def transport(passes: list[Pass], acescct: bool, colours: FloatArray) -> FloatArray:
    """The stored transport applied to linear colours (N x 3); NaN rows for non-finite input."""
    colours = np.asarray(colours, dtype=np.float64)
    bad = ~np.isfinite(colours).all(1)
    x = np.where(bad[:, None], 0.0, colours)
    w = acescct_encode(x) if acescct else x
    for p in passes:
        w = move(p, w)
    y = acescct_decode(w) if acescct else w
    y[bad] = np.nan
    return y


def bake(passes: list[Pass], acescct: bool, n: int, log: bool, lo: FloatArray, hi: FloatArray) -> Float32Array:
    """The n^3 stored node values (section 12.5), red fastest, as float32 (N x 3)."""
    t = np.arange(n) / (n - 1)
    v = np.asarray(lo)[:, None] + t[None, :] * (np.asarray(hi) - np.asarray(lo))[:, None]
    lin = cineon_lin(v) if log else v
    b, g, r = np.meshgrid(lin[2], lin[1], lin[0], indexing="ij")
    nodes = np.stack([r.ravel(), g.ravel(), b.ravel()], 1)
    y = transport(passes, acescct, nodes)
    return (cineon_code(y) if log else y).astype(np.float32)


def analyze(source: FloatArray, target: FloatArray, axes: list[FloatArray], relaxation: float, bins: int,
            acescct: bool) -> tuple[FloatArray, list[Pass]]:
    """The subset and encoding of section 12.1, then the fit; source and target linear float32."""
    s = np.asarray(source, dtype=np.float32)[subset_indices(len(source), SOURCE_STATE)].astype(np.float64)
    t = np.asarray(target, dtype=np.float32)[subset_indices(len(target), TARGET_STATE)].astype(np.float64)
    if acescct:
        s, t = acescct_encode(s), acescct_encode(t)
    return fit(s, t, axes, relaxation, bins)


# ---------------------------------------------------------------------------
# The regraining (section 12.7)

ITERATIONS = (4, 16, 32, 64, 64, 64)


def srgb_encode(v: npt.ArrayLike) -> Float32Array:
    """Non-finite to 0, clamp to [0, 1], sRGB-encode (IEC 61966-2-1), round to float."""
    v = np.asarray(v, dtype=np.float64)
    v = np.where(np.isfinite(v), np.clip(v, 0.0, 1.0), 0.0)
    e = np.where(v <= 0.0031308, 12.92 * v, 1.055 * np.power(v, 1.0 / 2.4) - 0.055)
    return e.astype(np.float32)


def srgb_decode(d: npt.ArrayLike) -> Float32Array:
    """The sRGB decoding of float values, in double, rounded to float."""
    d = np.asarray(d, dtype=np.float32).astype(np.float64)
    with np.errstate(invalid="ignore"):
        x = np.where(d <= 0.04045, d / 12.92, np.power((d + 0.055) / 1.055, 2.4))
    return x.astype(np.float32)


def resize_matrix(n: int, n2: int) -> FloatArray:
    """The n2 x n weights of a bilinear resize along one axis (MATLAB's imresize, antialiased)."""
    s = n2 / n
    width = 2.0 / s if s < 1 else 2.0
    taps = int(math.ceil(width)) + 2
    m = np.zeros((n2, n))
    for o in range(1, n2 + 1):
        mu = o / s + 0.5 * (1 - 1 / s)
        left = math.floor(mu - width / 2)
        q = left + np.arange(taps)
        z = mu - q
        w = s * np.maximum(0.0, 1 - np.abs(s * z)) if s < 1 else np.maximum(0.0, 1 - np.abs(z))
        w = w / w.sum()
        k = np.mod(q - 1, 2 * n)
        k = np.where(k < n, k, 2 * n - 1 - k)
        for kk, ww in zip(k, w):
            m[o - 1, kk] += ww
    return m


def resize(img: FloatArray, w2: int, h2: int) -> FloatArray:
    """An h x w x 3 image resized to h2 x w2 x 3, vertically first."""
    mv = resize_matrix(img.shape[0], h2)
    mh = resize_matrix(img.shape[1], w2)
    mid = np.einsum("ij,jkc->ikc", mv, img)
    return np.einsum("ij,kjc->kic", mh, mid)


def _neighbours(a: FloatArray) -> tuple[FloatArray, FloatArray, FloatArray, FloatArray]:
    """The right, down, left and up neighbours of every pixel, edge pixels repeated."""
    p = np.pad(a, [(1, 1), (1, 1)] + [(0, 0)] * (a.ndim - 2), mode="edge")
    return p[1:-1, 2:], p[2:, 1:-1], p[1:-1, :-2], p[:-2, 1:-1]


def _level(i0: FloatArray, ir: FloatArray, j: FloatArray, level: int, smoothness: float) -> FloatArray:
    """The Jacobi iterations of one pyramid level, from the starting value j.

    The weights psi and phi come from the gradient of the Source i0; ir is the graded frame.
    Returns the level's solution J.
    """
    right, down, left, up = _neighbours(i0)
    gx, gy = right - left, down - up
    g = np.sqrt((gx * gx + gy * gy).sum(2))
    psi = np.minimum(256 * g / 5, 1.0)
    phi = (30 / (1 + 10 * g / max(smoothness, EPS))) * 2.0 ** -level
    phib = [(q + phi) / 2 for q in _neighbours(phi)]
    i0n = _neighbours(i0)
    den = psi + phib[0] + phib[1] + phib[2] + phib[3] + EPS
    for _ in range(ITERATIONS[level]):
        jn = _neighbours(j)
        num = psi[:, :, None] * ir
        for k in range(4):
            num = num + phib[k][:, :, None] * ((jn[k] - i0n[k]) + i0)
        j = (num / den[:, :, None]) * (1 - 0.2) + 0.2 * j
    return j


def _solve(i0: FloatArray, ir: FloatArray, j: FloatArray, level: int, smoothness: float) -> FloatArray:
    """The solution at this level: the coarser levels first, resized up to replace j, then this one."""
    h, w = i0.shape[:2]
    w2, h2 = (w + 1) // 2, (h + 1) // 2
    if level < 5 and w2 > 20 and h2 > 20:
        jc = _solve(resize(i0, w2, h2), resize(ir, w2, h2), resize(j, w2, h2), level + 1, smoothness)
        j = resize(jc, w, h)
    return _level(i0, ir, j, level, smoothness)


def regrain(source: npt.ArrayLike, graded: npt.ArrayLike, smoothness: float) -> Float32Array:
    """The regrained frame (h x w x 3 float32, rows from the top) of section 12.7."""
    graded = np.asarray(graded, dtype=np.float32)
    if not smoothness > 0:
        return graded.copy()
    i0 = srgb_encode(source).astype(np.float64)
    ir = srgb_encode(graded).astype(np.float64)
    j = _solve(i0, ir, i0.copy(), 0, smoothness)
    inside = (graded >= 0) & (graded <= 1)
    return np.where(inside, srgb_decode(j.astype(np.float32)), graded).astype(np.float32)


# ---------------------------------------------------------------------------
# The table tool

_CPP_HEAD = """\
/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2026 The Natron Developers
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * MatchGrade's Match Different Clip (Pitié): the table of the Optimised rotations (MatchGrade.md,
 * section 12.3), 50 orthonormal bases, axes as rows. Data, not code: written by
 * MatchGrade/tests/idt_reference.py (table --from FILE); do not edit by hand.
%s */

#include "MatchGradeIDTAxes.h"

namespace MatchGrade {

const double kIdtOptimisedAxes[kIdtOptimisedBases][9] = {
"""

_SHIPPED_NOTE = """\
 *
 * The 50 bases are the previous implementation's table: the output of a single run of the
 * procedure of MatchGrade.md, section 12.3 (each basis minimises the repulsion potential against
 * the previous ones, the best of ten Nelder-Mead searches), kept as data by the maintainer's
 * decision so that analyses keep their results. The search is chaotic: the generator of
 * idt_reference.py gives other numbers, with the same potentials to about 1e-6. The tests check
 * that each basis is orthonormal and a local minimum of the potential, and that the first is the
 * identity.
 *
 * The procedure is the "optimised rotations" of F. Pitié, A. Kokaram and R. Dahyot (CVIU 2007,
 * doi:10.1016/j.cviu.2006.11.011, section 3.4). The paper's Table A.2 is cited for comparison
 * only: its bases 1 to 7 equal these under one signed permutation of the coordinates. The
 * authors' MATLAB implementation, https://github.com/frcs/colour-transfer, is the origin of the
 * method. The code that uses the table is a clean-room implementation, written from a
 * specification; no code is derived from the MATLAB implementation.
"""


def write_table(bases: list[FloatArray], path: str) -> None:
    """Writes MatchGradeIDTAxes.cpp with the given bases."""
    with open(path, "w", encoding="utf-8") as f:
        f.write(_CPP_HEAD % _SHIPPED_NOTE)
        for k, b in enumerate(bases):
            v = [float(x) for x in np.asarray(b).ravel()]
            f.write("    { // basis %d\n" % k)
            for p in range(3):
                f.write("        %s,\n" % ", ".join(repr(x) for x in v[3 * p:3 * p + 3]))
            f.write("    },\n")
        f.write("};\n\n} // namespace MatchGrade\n")


def read_table(path: str) -> list[FloatArray]:
    """50 bases of nine numbers from a text file (whitespace or commas)."""
    with open(path, encoding="utf-8") as f:
        nums = [float(x) for x in f.read().replace(",", " ").split()]
    if len(nums) != 9 * OPTIMISED_BASES:
        raise SystemExit("%s: %d numbers, not %d" % (path, len(nums), 9 * OPTIMISED_BASES))
    return [np.array(nums[9 * k:9 * k + 9]).reshape(3, 3) for k in range(OPTIMISED_BASES)]


def main(argv: list[str]) -> int:
    """The table tool."""
    ap = argparse.ArgumentParser(description=(__doc__ or "").split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("table", help="write MatchGradeIDTAxes.cpp")
    t.add_argument("--from", dest="source", required=True, help="the 450 numbers of the shipped table")
    t.add_argument("--out", default="MatchGradeIDTAxes.cpp")
    g = sub.add_parser("generate", help="run the procedure of section 12.3, write 450 numbers")
    g.add_argument("--out", default="optimised-axes.txt")
    args = ap.parse_args(argv)
    if args.cmd == "table":
        bases = read_table(args.source)
        write_table(bases, args.out)
    else:
        bases = generate_optimised()
        with open(args.out, "w", encoding="utf-8") as f:
            for b in bases:
                for row in np.asarray(b):
                    f.write(" ".join(repr(float(x)) for x in row) + "\n")
    phi = potential_sequence(bases)
    print("%s: %d bases, potentials %.6g .. %.6g" % (args.out, len(bases), phi.min(), phi.max()))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
