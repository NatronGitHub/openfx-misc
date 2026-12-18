# SPDX-License-Identifier: GPL-2.0-or-later
# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
# (C) 2026 The Natron Developers
# Port of colour-transfer, https://github.com/frcs/colour-transfer, (c) F. Pitie 2007,
# used under GPL-2.0-or-later with the author's permission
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
"""Pitié et al.'s colour distribution transfer, a readable implementation.

This module is a NumPy implementation of the method of MatchGrade's task "Match
Different Clip (Pitié)", which gives a Source clip the colour distribution of a
Target clip. MatchGrade's C++ header pitie.h is tested against it, and it is
shipped with MatchGrade as a readable description of the method. MatchGrade.md,
section 12, is the specification; this code shows one way to compute it.

The method. The Source and the Target are clouds of colours in R^3, each
sample with a weight. One iteration of the iterative distribution transfer
(IDT) takes P projection axes (P = 3 or 6), the rows of a matrix R; projects
both clouds on each axis; on each axis builds the 1D map that takes the
histogram of the projected Source to that of the projected Target (cumulative
histograms on 300 bins over the joint range, inverted by linear
interpolation); and moves every Source sample by the relaxation times the
least-squares back-projection of the per-axis displacements. Repeating it over
a sequence of rotations makes the Source distribution converge to the
Target's in all three dimensions, not only in its marginals. The rotations are
the authors' optimised sequence (the table that generate_rotations() makes) or
random ones. The optional regraining step then computes, coarse to fine, an
image that keeps the matched colours and the gradients of the original Source
frame (a weighted least-squares problem solved by relaxed Jacobi iterations),
so that the grain and noise that the transfer amplifies are reduced.

What is here and what is only in pitie.h. This module computes every step of
MatchGrade.md, section 12, that defines a number: the subset of section 12.1
(subset_indices), the domain (source_domain), the transfer and its rotations,
the working space, the bake (bake_lut), the per-pixel transport (the apply()
methods) and the regraining (regrain). The stored tail of section 12.5 and the
sRGB encoding, clipping and decoding around the regraining (section 12.7) are
in pitie.h and the plug-in only.

Around the published method, this module adds what a plug-in needs: sample
weights, an extension of each 1D map outside the data range, a seeded
generator, a working space (ACEScct or linear) in which the transfer runs, and
the bake of the transport into a 3D LUT. Each function says which part of the
MATLAB code it follows and where it departs from it.

The published offset. The authors' pdf_transfer.m subtracts 1 from bin
coordinates that are already 0-based, so every projection moves one bin too
low (reported upstream as https://github.com/frcs/colour-transfer/issues/1).
idt() corrects this by default; matlab_offset=True reproduces it, which is used
only to compare with the published code.

Sources:
- F. Pitie, A. Kokaram, R. Dahyot, "N-dimensional probability density function
  transfer and its application to colour transfer", ICCV 2005: the iterative
  distribution transfer (IDT).
- F. Pitie, A. Kokaram, R. Dahyot, "Automated colour grading using colour
  distribution transfer", CVIU 107(1-2), 2007: the choice of rotations, the
  relaxation, and the regraining step.
- The authors' MATLAB code, https://github.com/frcs/colour-transfer (GPL-2.0,
  commit 50397f0, 2015): colour_transfer_IDT.m, pdf_transfer.m (and its
  pdf_transfer1D), generate_rotations.m, regrain.m. The ports are line by line
  where the MATLAB code defines the result.
- Academy of Motion Picture Arts and Sciences, S-2016-001 (ACEScct).

Notation. Short names follow the notation of the MATLAB code and of the
papers, as the Google Python Style Guide allows for mathematical code: R (a
matrix of projection axes), Pinv (its least-squares inverse), PX and PY (the
cumulative histograms of pdf_transfer1D), I0, IR and IRR (regrain.m's
original, graded and regrained images, here i0, ir and irr).

Layout: samples are (N, 3) arrays (one colour per row), where the MATLAB code
uses 3 x N matrices. A rotation is a (P, 3) matrix of P projection axes.

Everything is float64, with NumPy only. The arithmetic of each function is
written in the order that pitie.h uses, so that the two agree to rounding.
"""

import collections.abc
import math
import typing

import numpy as np
import numpy.typing as npt

FloatArray = npt.NDArray[np.float64]
IntArray = npt.NDArray[np.int64]
BoolArray = npt.NDArray[np.bool_]
AbortFn = collections.abc.Callable[[], bool]
Space = typing.Literal["linear", "acescct"]
PreLut = typing.Literal["linear", "log"]

MATLAB_EPS: typing.Final[float] = float(np.finfo(np.float64).eps)
"""MATLAB's eps, used in pdf_transfer.m's range and in regrain.m."""

B6: typing.Final[FloatArray] = (
    np.array([[2.0, 2.0, -1.0], [2.0, -1.0, 2.0], [-1.0, 2.0, 2.0]], dtype=np.float64) / 3.0
)
"""The orthogonal matrix B of colour_transfer_IDT.m."""

R1_IDT: typing.Final[FloatArray] = np.vstack([np.eye(3, dtype=np.float64), B6])
"""R{1} of colour_transfer_IDT.m: the three axes, then the three of B, six
projections in all, inverted by least squares."""


def _floats(x: npt.ArrayLike) -> FloatArray:
    """Returns x as a float64 array (a view when it already is one)."""
    return np.asarray(x, dtype=np.float64)


def _check_abort(abort: AbortFn | None) -> None:
    """Raises RuntimeError("aborted") when abort is given and returns True."""
    if abort is not None and abort():
        raise RuntimeError("aborted")


# --------------------------------------------------------------------------
# Small numerical helpers, written so that pitie.h can do the same arithmetic
# in the same order (C++ vs Python parity at the ulp scale).
# --------------------------------------------------------------------------


def interp(x: npt.ArrayLike, xp: FloatArray, fp: FloatArray) -> FloatArray:
    """Linear interpolation of (xp, fp) at x, clamped at the ends.

    The formula is numpy.interp's, fp[j] + slope (x - xp[j]); it is written out
    so that pitie.h reproduces it operation for operation.

    Args:
        x: the points to interpolate at.
        xp: the abscissae, increasing, at least two.
        fp: the values at xp.

    Returns:
        The interpolated values, fp[0] at or below xp[0] and fp[-1] at or above
        xp[-1].
    """
    xa = _floats(x)
    n = len(xp)
    j = np.clip(np.searchsorted(xp, xa, side="right") - 1, 0, n - 2)
    slope = (fp[j + 1] - fp[j]) / (xp[j + 1] - xp[j])
    y = slope * (xa - xp[j]) + fp[j]
    y = np.where(xa <= xp[0], fp[0], y)
    return np.where(xa >= xp[-1], fp[-1], y)


def pinv_rows(R: npt.ArrayLike) -> FloatArray:
    """Least-squares inverse (R^T R)^-1 R^T of a (P, 3) matrix.

    It is what MATLAB's R \\ X computes for P >= 3, up to rounding. The 3 x 3
    inverse uses cofactors, as pitie.h does.

    Args:
        R: a (P, 3) matrix of full column rank.

    Returns:
        The (3, P) least-squares inverse.
    """
    Ra = _floats(R)
    G = np.zeros((3, 3))
    for a in range(3):
        for b in range(3):
            s = 0.0
            for p in range(Ra.shape[0]):
                s += Ra[p, a] * Ra[p, b]
            G[a, b] = s
    c00 = G[1, 1] * G[2, 2] - G[1, 2] * G[2, 1]
    c01 = G[1, 2] * G[2, 0] - G[1, 0] * G[2, 2]
    c02 = G[1, 0] * G[2, 1] - G[1, 1] * G[2, 0]
    det = G[0, 0] * c00 + G[0, 1] * c01 + G[0, 2] * c02
    inv = np.array([
        [c00, G[0, 2] * G[2, 1] - G[0, 1] * G[2, 2], G[0, 1] * G[1, 2] - G[0, 2] * G[1, 1]],
        [c01, G[0, 0] * G[2, 2] - G[0, 2] * G[2, 0], G[0, 2] * G[1, 0] - G[0, 0] * G[1, 2]],
        [c02, G[0, 1] * G[2, 0] - G[0, 0] * G[2, 1], G[0, 0] * G[1, 1] - G[0, 1] * G[1, 0]],
    ], dtype=np.float64) / det
    out = np.zeros((3, Ra.shape[0]))
    for a in range(3):
        for p in range(Ra.shape[0]):
            out[a, p] = inv[a, 0] * Ra[p, 0] + inv[a, 1] * Ra[p, 1] + inv[a, 2] * Ra[p, 2]
    return out


def project(x: FloatArray, R: FloatArray) -> FloatArray:
    """Projects colours on the rows of R.

    Args:
        x: (N, 3) colours.
        R: (P, 3) projection axes.

    Returns:
        (N, P), each column summed in the order r0 x0 + r1 x1 + r2 x2, as in
        pitie.h.
    """
    return np.stack([(R[p, 0] * x[:, 0] + R[p, 1] * x[:, 1]) + R[p, 2] * x[:, 2]
                     for p in range(R.shape[0])], 1)


def back(d: FloatArray, Pinv: FloatArray) -> FloatArray:
    """Maps per-axis displacements back to colour space.

    Args:
        d: (N, P) displacements along the P axes.
        Pinv: (3, P) least-squares inverse of the axes.

    Returns:
        (N, 3), summed over p in order.
    """
    out = np.zeros((d.shape[0], 3))
    for a in range(3):
        s = np.zeros(d.shape[0])
        for p in range(d.shape[1]):
            s = s + Pinv[a, p] * d[:, p]
        out[:, a] = s
    return out


# --------------------------------------------------------------------------
# The 1D transfer (pdf_transfer.m)
# --------------------------------------------------------------------------


def bin_centres(datamin: float, datamax: float, bins: int) -> FloatArray:
    """The bin centres of pdf_transfer.m.

    Args:
        datamin: the lower end of the range.
        datamax: the upper end of the range.
        bins: the number of bins.

    Returns:
        u = (0:(bins-1))/(bins-1)*(datamax - datamin) + datamin.
    """
    return np.arange(bins, dtype=np.float64) / (bins - 1) * (datamax - datamin) + datamin


def matlab_hist(y: FloatArray, u: FloatArray, w: npt.ArrayLike | None = None) -> FloatArray:
    """MATLAB's hist(y, u) with bin centres u, optionally weighted.

    The bin edges are the midpoints u(k) + (u(k+1) - u(k))/2, the first and
    last bins are open-ended, and a value on an edge goes to the lower bin
    (hist's "( ]" intervals). Samples are added in order.

    Args:
        y: the values.
        u: the bin centres, increasing.
        w: optional weights, one per value: each sample adds its weight
            instead of 1 (an extension: the MATLAB code counts pixels).

    Returns:
        The count (or total weight) of each bin.
    """
    edges = u[:-1] + np.diff(u) / 2.0
    idx = np.searchsorted(edges, y, side="left")
    wa = np.ones(len(y)) if w is None else np.asarray(w, dtype=np.float64)
    return np.bincount(idx, weights=wa, minlength=len(u)).astype(np.float64)


def pdf_transfer1d(pX: FloatArray, pY: FloatArray, damping: float = 1e-6) -> FloatArray:
    """pdf_transfer1D of pdf_transfer.m: the map that takes histogram pX to pY.

    PX = cumsum(pX + damping) normalised, the same for PY, then
    f = interp1(PY, 0:nbins-1, PX), with 0 where PX <= PY(1) and nbins-1 where
    PX >= PY(end).

    Args:
        pX: the Source histogram.
        pY: the Target histogram, on the same bins.
        damping: added to every count (1e-6 in the MATLAB code), so it is in
            units of one sample's weight.

    Returns:
        The map f, in 0-based bin coordinates, one value per bin.
    """
    nb = len(pX)
    cX = np.cumsum(pX + damping)
    PX = cX / cX[-1]
    cY = np.cumsum(pY + damping)
    PY = cY / cY[-1]
    f = interp(PX, PY, np.arange(nb, dtype=np.float64))
    f = np.where(PX <= PY[0], 0.0, f)
    f = np.where(PX >= PY[-1], nb - 1.0, f)
    return f


class Step:
    """One IDT iteration.

    Attributes:
        R: the (P, 3) projection axes.
        Pinv: their (3, P) least-squares inverse.
        relaxation: the relaxation.
        ranges: per projection, the range (datamin, datamax).
        maps: per projection, the 1D map f (one value per bin, 0-based bin
            coordinates).
        offset: 1.0 reproduces pdf_transfer.m's "- 1", 0.0 the corrected map.
    """

    def __init__(self, R: npt.ArrayLike, relaxation: float, ranges: list[tuple[float, float]],
                 maps: list[FloatArray], offset: float) -> None:
        """Initialises the step.

        Args:
            R: the (P, 3) projection axes.
            relaxation: the relaxation.
            ranges: per projection, (datamin, datamax).
            maps: per projection, the 1D map f.
            offset: the bin offset, 0.0 (corrected) or 1.0 (published).
        """
        self.R: FloatArray = _floats(R)
        self.Pinv: FloatArray = pinv_rows(self.R)
        self.relaxation: float = float(relaxation)
        self.ranges: list[tuple[float, float]] = ranges
        self.maps: list[FloatArray] = maps
        self.offset: float = offset

    def map1d(self, p: int, v: FloatArray) -> FloatArray:
        """The moved projection of v on axis p.

        Inside [datamin, datamax], as pdf_transfer.m:
        (interp1(u, f, v) - offset)/(bins-1)*(datamax-datamin) + datamin.
        Outside (only lattice nodes and other colours not in the samples get
        there), the map is extended by a translation, v + (g(edge) - edge), so
        the grade keeps its offset at the edge instead of clamping (interp1
        would give NaN). This extension is ours.

        Args:
            p: the axis.
            v: the projections on axis p.

        Returns:
            The moved projections.
        """
        d0, d1 = self.ranges[p]
        f = self.maps[p]
        nb = len(f)
        u = bin_centres(d0, d1, nb)
        vc = np.clip(v, d0, d1)
        g = (interp(vc, u, f) - self.offset) / (nb - 1) * (d1 - d0) + d0
        return g + (v - vc)

    def apply(self, x: FloatArray) -> FloatArray:
        """Moves colours by this step.

        Args:
            x: (N, 3) colours.

        Returns:
            The moved (N, 3) colours.
        """
        proj = project(x, self.R)
        moved = np.stack([self.map1d(p, proj[:, p]) for p in range(self.R.shape[0])], 1)
        return self.relaxation * back(moved - proj, self.Pinv) + x


class Transport:
    """The IDT result as a map of colours: the sequence of its steps.

    apply() works on any colours: the samples it was fitted on (where it
    reproduces the moved samples) and the nodes of a 3D LUT.

    Attributes:
        steps: the iterations, in order.
    """

    def __init__(self, steps: list[Step]) -> None:
        """Initialises the transport.

        Args:
            steps: the iterations, in order.
        """
        self.steps: list[Step] = steps

    def apply(self, x: npt.ArrayLike, abort: AbortFn | None = None) -> FloatArray:
        """Moves colours through every step.

        Args:
            x: (N, 3) colours.
            abort: optional; called before each step, which raises when it
                returns True.

        Returns:
            The moved (N, 3) colours.

        Raises:
            RuntimeError: abort returned True.
        """
        xa = np.array(x, dtype=np.float64)
        for s in self.steps:
            _check_abort(abort)
            xa = s.apply(xa)
        return xa


def idt(d0: npt.ArrayLike, d1: npt.ArrayLike, rotations: collections.abc.Iterable[npt.ArrayLike],
        relaxation: float = 1.0, bins: int = 300, w0: npt.ArrayLike | None = None,
        w1: npt.ArrayLike | None = None, damping: float = 1e-6, matlab_offset: bool = False,
        abort: AbortFn | None = None) -> tuple[FloatArray, Transport]:
    """The iterative distribution transfer of pdf_transfer.m on samples.

    The range of each projection is pdf_transfer.m's, min/max over both sample
    sets, -/+ eps; with weights, Target samples of weight 0 are left out of it
    (Source samples are all moved, so all count).

    Args:
        d0: (N0, 3), the samples to move (the Source).
        d1: (N1, 3), the Target samples.
        rotations: (P, 3) projection matrices, one per iteration.
        relaxation: pdf_transfer.m's optional argument (1 in
            colour_transfer_IDT.m).
        bins: 300 in pdf_transfer.m.
        w0: optional Source weights (an extension; None = 1 each, as in MATLAB).
        w1: optional Target weights, likewise.
        damping: 1e-6 in pdf_transfer1D.
        matlab_offset: True reproduces the "- 1" of pdf_transfer.m's mapping
            line, D0R_ = (interp1(u, f', D0R) - 1)/(300-1)*(datamax-datamin) +
            datamin, where f is already 0-based (pdf_transfer1D interpolates
            0:nbins-1), so every projection moves one bin,
            (datamax - datamin)/(bins - 1), too low. False (the default) maps bin k
            to bin k. With True and unit weights, the result is
            pdf_transfer.m's.
        abort: optional; called before each iteration, which raises when it
            returns True.

    Returns:
        (the moved d0, the Transport).

    Raises:
        RuntimeError: abort returned True.
    """
    x0 = np.array(d0, dtype=np.float64)
    x1 = _floats(d1)
    w0n = None if w0 is None else _floats(w0)
    w1n = None if w1 is None else _floats(w1)
    t_in: BoolArray = np.ones(len(x1), dtype=np.bool_) if w1n is None else (w1n > 0)
    offset = 1.0 if matlab_offset else 0.0
    steps: list[Step] = []
    for rot in rotations:
        _check_abort(abort)
        R = _floats(rot)
        D0R = project(x0, R)
        D1R = project(x1, R)
        ranges: list[tuple[float, float]] = []
        maps: list[FloatArray] = []
        for i in range(R.shape[0]):
            a, b = D0R[:, i], D1R[t_in, i]
            datamin = float(min(a.min(), b.min())) - MATLAB_EPS
            datamax = float(max(a.max(), b.max())) + MATLAB_EPS
            u = bin_centres(datamin, datamax, bins)
            p0 = matlab_hist(a, u, w0n)
            p1 = matlab_hist(D1R[:, i], u, w1n)
            maps.append(pdf_transfer1d(p0, p1, damping))
            ranges.append((datamin, datamax))
        st = Step(R, relaxation, ranges, maps, offset)
        x0 = st.apply(x0)
        steps.append(st)
    return x0, Transport(steps)


# --------------------------------------------------------------------------
# Rotations
# --------------------------------------------------------------------------


class SplitMix64:
    """The seeded generator shared with pitie.h (SplitMix64, Steele et al. 2014).

    The "random" rotations are then the same in both. MATLAB's randn stream
    can't be reproduced outside MATLAB; this replaces it.

    Attributes:
        state: the 64-bit state.
    """

    MASK: typing.Final[int] = (1 << 64) - 1

    def __init__(self, seed: int) -> None:
        """Initialises the generator.

        Args:
            seed: the seed, taken modulo 2^64.
        """
        self.state: int = int(seed) & self.MASK

    def next_u64(self) -> int:
        """Returns the next 64-bit output."""
        self.state = (self.state + 0x9E3779B97F4A7C15) & self.MASK
        z = self.state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & self.MASK
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & self.MASK
        return z ^ (z >> 31)

    def uniform(self) -> float:
        """Returns a uniform value in (0, 1]: ((x >> 11) + 1) 2^-53."""
        return ((self.next_u64() >> 11) + 1) * (1.0 / 9007199254740992.0)

    def uniform01(self) -> float:
        """Returns a uniform value in [0, 1), as MatchGrade.md 6.4: (x >> 11) 2^-53."""
        return (self.next_u64() >> 11) * (1.0 / 9007199254740992.0)

    def normal(self) -> float:
        """Returns a normal value: Box-Muller, cosine branch only (two uniforms)."""
        u1 = self.uniform()
        u2 = self.uniform()
        return math.sqrt(-2.0 * math.log(u1)) * math.cos(2.0 * math.pi * u2)


def grams_rows(A: npt.ArrayLike) -> FloatArray:
    """generate_rotations.m's grams() applied to the rows of A.

    Its callers pass b_prev' and transpose back. Gram-Schmidt in row order,
    each row made orthogonal to the previous (already orthogonalised) ones,
    then normalised.

    Args:
        A: an (n, m) matrix of independent rows.

    Returns:
        The orthonormalised rows.
    """
    Q = np.array(A, dtype=np.float64)
    n = Q.shape[0]
    for j in range(n):
        for k in range(j):
            mult = (Q[j] @ Q[k]) / (Q[k] @ Q[k])
            Q[j] = Q[j] - mult * Q[k]
    return Q / np.sqrt((Q * Q).sum(1))[:, None]


def gram_schmidt3(G: npt.ArrayLike) -> FloatArray:
    """Orthonormal rows from a 3 x 3 matrix, written out for pitie.h parity.

    Args:
        G: a 3 x 3 matrix of independent rows.

    Returns:
        The orthonormalised rows.
    """
    Q = np.array(G, dtype=np.float64)
    for j in range(3):
        for k in range(j):
            d = Q[j, 0] * Q[k, 0] + Q[j, 1] * Q[k, 1] + Q[j, 2] * Q[k, 2]
            Q[j] = Q[j] - d * Q[k]
        nrm = math.sqrt(Q[j, 0] * Q[j, 0] + Q[j, 1] * Q[j, 1] + Q[j, 2] * Q[j, 2])
        Q[j] = Q[j] / nrm
    return Q


def random_rotations(iterations: int, seed: int = 0) -> list[FloatArray]:
    """colour_transfer_IDT.m's sequence of projections.

    R{1} = [I; B] (6 axes), then R{i} = R{1} * Q_i with Q_i a random orthogonal
    matrix (MATLAB: orth(randn(3,3))). Here Q_i is the Gram-Schmidt
    orthonormalisation of the rows of a 3 x 3 matrix of SplitMix64 normals
    (row-major), the same in pitie.h. A random orthogonal matrix either way;
    MATLAB's stream itself can't be reproduced.

    Args:
        iterations: the number of matrices.
        seed: the SplitMix64 seed.

    Returns:
        The (6, 3) projection matrices.
    """
    rng = SplitMix64(seed)
    out: list[FloatArray] = []
    for i in range(iterations):
        if i == 0:
            out.append(R1_IDT.copy())
            continue
        G = np.array([[rng.normal() for _ in range(3)] for _ in range(3)], dtype=np.float64)
        Q = gram_schmidt3(G)
        R = np.zeros((6, 3))
        for p in range(6):
            for k in range(3):
                R[p, k] = (R1_IDT[p, 0] * Q[0, k] + R1_IDT[p, 1] * Q[1, k]) + R1_IDT[p, 2] * Q[2, k]
        out.append(R)
    return out


def _hyper2cart(x: FloatArray) -> FloatArray:
    """hyperspherical2cartesianT of generate_rotations.m."""
    c = np.zeros(len(x) + 1)
    sk = 1.0
    for k in range(len(x)):
        c[k] = sk * math.cos(x[k])
        sk = sk * math.sin(x[k])
    c[-1] = sk
    return c


def _basis(x: FloatArray, ndim: int = 3) -> FloatArray:
    """The orthonormal basis of generate_rotations.m's angles x."""
    hdim = ndim - 1
    return grams_rows(np.stack([_hyper2cart(x[j * hdim:(j + 1) * hdim]) for j in range(ndim)]))


def _potential(c_x: FloatArray, c_prev: FloatArray) -> float:
    """myfun of generate_rotations.m.

    The sum over the new axes x and the previous axes p of
    1/(1 + |p - x|^2) + 1/(1 + |p + x|^2).
    """
    dm = ((c_prev[None, :, :] - c_x[:, None, :]) ** 2).sum(2)
    dp = ((c_prev[None, :, :] + c_x[:, None, :]) ** 2).sum(2)
    return float((1.0 / (1.0 + dm)).sum() + (1.0 / (1.0 + dp)).sum())


def fminsearch(fun: collections.abc.Callable[[FloatArray], float], x0: npt.ArrayLike,
               tolx: float = 1e-10, tolf: float = 1e-4, maxiter: int | None = None,
               maxfev: int | None = None) -> tuple[FloatArray, float]:
    """Nelder-Mead as MATLAB's fminsearch documents it.

    The algorithm of the "fminsearch Algorithm" page, after Lagarias et al.,
    SIAM J. Optim. 9(1), 1998: initial simplex x0 and x0 + 5 % in each
    coordinate (0.00025 for a zero one); reflection 1, expansion 2,
    contraction 0.5, shrink 0.5. generate_rotations.m sets TolX to 1e-10.

    Args:
        fun: the function to minimise.
        x0: the starting point.
        tolx: the simplex size at which to stop (TolX).
        tolf: the spread of values at which to stop (TolFun).
        maxiter: the iteration limit, 200 n by default.
        maxfev: the evaluation limit, 200 n by default.

    Returns:
        (the best point, its value).
    """
    xs = _floats(x0)
    n = len(xs)
    maxiter = 200 * n if maxiter is None else maxiter
    maxfev = 200 * n if maxfev is None else maxfev
    v: list[FloatArray] = [xs.copy()]
    for j in range(n):
        y = xs.copy()
        y[j] = 1.05 * y[j] if y[j] != 0 else 0.00025
        v.append(y)
    fv: list[float] = [fun(p) for p in v]
    nfev = n + 1
    it = 0
    while nfev < maxfev and it < maxiter:
        o = np.argsort(fv, kind="stable")
        v = [v[i] for i in o]
        fv = [fv[i] for i in o]
        if (max(abs(fv[0] - f) for f in fv[1:]) <= max(tolf, 10 * np.spacing(fv[0]))
                and max(np.abs(p - v[0]).max() for p in v[1:]) <= max(tolx, 10 * np.spacing(np.abs(v[0]).max()))):
            break
        it += 1
        m = np.mean(v[:-1], 0)
        xr = 2 * m - v[-1]
        fr = fun(xr)
        nfev += 1
        if fr < fv[0]:
            xe = 3 * m - 2 * v[-1]
            fe = fun(xe)
            nfev += 1
            v[-1], fv[-1] = (xe, fe) if fe < fr else (xr, fr)
        elif fr < fv[-2]:
            v[-1], fv[-1] = xr, fr
        else:
            if fr < fv[-1]:
                xc = 1.5 * m - 0.5 * v[-1]
                fc = fun(xc)
                nfev += 1
                ok = fc <= fr
            else:
                xc = 0.5 * m + 0.5 * v[-1]
                fc = fun(xc)
                nfev += 1
                ok = fc < fv[-1]
            if ok:
                v[-1], fv[-1] = xc, fc
            else:
                for j in range(1, n + 1):
                    v[j] = v[0] + 0.5 * (v[j] - v[0])
                    fv[j] = fun(v[j])
                nfev += n
    i = int(np.argmin(fv))
    return v[i], fv[i]


def generate_rotations(count: int, seed: int = 0, starts: int = 10, ndim: int = 3,
                       verbose: bool = False) -> list[FloatArray]:
    """generate_rotations.m: an optimised sequence of orthonormal bases.

    The first is the identity (l = [0 0 pi/2 0 pi/2 pi/2]); each next one
    minimises the potential against every axis of the previous bases
    (find_next), best of `starts` Nelder-Mead runs from x0 = rand*pi - pi/2.
    The random starts come from SplitMix64(seed), so the sequence is
    reproducible, but not MATLAB's (whose rand stream can't be reproduced).

    Args:
        count: the number of bases.
        seed: the SplitMix64 seed.
        starts: the Nelder-Mead runs per basis (10 in the MATLAB code).
        ndim: the dimension; only 3 is supported.
        verbose: print each basis's potential.

    Returns:
        The (3, 3) bases, rows = axes.

    Raises:
        ValueError: ndim is not 3.
    """
    if ndim != 3:
        raise ValueError(ndim)
    rng = SplitMix64(seed)
    bases = [_basis(np.array([0.0, 0.0, math.pi / 2, 0.0, math.pi / 2, math.pi / 2], dtype=np.float64))]
    for i in range(1, count):
        c_prev = np.vstack(bases)

        def objective(z: FloatArray, c_prev: FloatArray = c_prev) -> float:
            return _potential(_basis(z), c_prev)

        best: FloatArray | None = None
        bestf = math.inf
        for _ in range(starts):
            x0 = np.array([rng.uniform() * math.pi - math.pi / 2 for _ in range(6)], dtype=np.float64)
            x, f = fminsearch(objective, x0)
            f = _potential(_basis(x), c_prev)
            if f < bestf:
                best, bestf = x, f
        if best is None:
            raise ValueError("no finite potential")
        bases.append(_basis(best))
        if verbose:
            print(f"rotation {i} potential {bestf:.6f}", flush=True)
    return bases


def potential_sequence(bases: collections.abc.Sequence[FloatArray]) -> list[float]:
    """The potential of each basis against all the previous ones.

    Used to compare sequences made from different random starts.

    Args:
        bases: the (3, 3) bases, in order.

    Returns:
        One potential per basis after the first.
    """
    return [_potential(bases[i], np.vstack(bases[:i])) for i in range(1, len(bases))]


# --------------------------------------------------------------------------
# Bounded memory: the subset of MatchGrade.md, section 12.1
# --------------------------------------------------------------------------

MAX_SAMPLES: typing.Final[int] = 1 << 18
"""The most samples that each input contributes (MatchGrade.md 12.1)."""


def subset_indices(count: int, seed: int, max_count: int = MAX_SAMPLES) -> IntArray:
    """The fixed pseudo-random subset of MatchGrade.md, section 12.1.

    When count > max_count, the first max_count entries of a partial
    Fisher-Yates shuffle of 0 .. count - 1: step m swaps entry m with entry
    m + floor(u (count - m)), u the next SplitMix64(seed).uniform01(). The
    samples are indexed in the order of section 12.1 (reference frames in
    increasing frame number, rows bottom to top, pixels left to right), and
    the seed is 0 for the Source and 1 for the Target. As pitie.h's
    subsetIndices().

    Args:
        count: the number of selected samples.
        seed: the SplitMix64 seed.
        max_count: the subset size.

    Returns:
        The kept indices, in shuffle order; every index, in order, when
        count <= max_count.
    """
    idx = np.arange(count, dtype=np.int64)
    if count <= max_count:
        return idx
    rng = SplitMix64(seed)
    for m in range(max_count):
        j = m + int(math.floor(rng.uniform01() * float(count - m)))
        idx[m], idx[j] = idx[j], idx[m]
    return idx[:max_count].copy()


# --------------------------------------------------------------------------
# Baking into MatchGrade's 3D LUT (MatchGrade.md Section 4)
# --------------------------------------------------------------------------

_BLACK: typing.Final[float] = 95.0
_WHITE: typing.Final[float] = 685.0
_DGAMMA: typing.Final[float] = 0.002 / 0.6
_OFF: typing.Final[float] = 10.0 ** ((_BLACK - _WHITE) * _DGAMMA)


def cineon_log2lin(c: npt.ArrayLike) -> FloatArray:
    """The Cineon log-to-linear curve of MatchGrade.md, section 4.2.

    Args:
        c: log code values in [0, 1] (code / 1023).

    Returns:
        The linear values.
    """
    return (10.0 ** ((1023.0 * _floats(c) - _WHITE) * _DGAMMA) - _OFF) / (1.0 - _OFF)


def cineon_lin2log(x: npt.ArrayLike) -> FloatArray:
    """Inverse of cineon_log2lin, the logarithm's argument clamped at 1e-6.

    Args:
        x: linear values.

    Returns:
        The log code values (code / 1023).
    """
    xa = _floats(x)
    return (np.log10(np.maximum(xa * (1.0 - _OFF) + _OFF, 1e-6)) / _DGAMMA + _WHITE) / 1023.0


def source_domain(src: npt.ArrayLike, prelut: PreLut = "linear") -> tuple[FloatArray, FloatArray]:
    """The stored domain of MatchGrade.md, sections 5.2 and 12.1.

    The per-channel range of the finite Source samples (the caller passes the
    masked-out ones too), in the pre-LUT's units: linear values, or Cineon log
    code through cineon_lin2log with the log pre-LUT. A constant channel gets a
    domain 0.002 wide around its value, in those units.

    Args:
        src: (N, 3) Source colours.
        prelut: "linear" or "log".

    Returns:
        (lo, hi), in the pre-LUT's units.

    Raises:
        ValueError: an unknown pre-LUT, or no finite sample.
    """
    s = _floats(src)
    s = s[np.all(np.isfinite(s), 1)]
    if len(s) == 0:
        raise ValueError("no finite sample")
    if prelut == "log":
        s = cineon_lin2log(s)
    elif prelut != "linear":
        raise ValueError(prelut)
    lo: FloatArray = s.min(0)
    hi: FloatArray = s.max(0)
    const = hi <= lo
    return np.where(const, lo - 0.001, lo), np.where(const, hi + 0.001, hi)


# --------------------------------------------------------------------------
# Working space of the transfer
# --------------------------------------------------------------------------
# The MATLAB code works on display values in [0, 1]: 300 bins over the data
# range. On scene-linear plates (values up to 10 or more, most pixels below
# 0.2) a bin is then about 0.05 wide, coarser than the whole shadow range, and
# the transfer fails on such plates. The transfer therefore runs on an
# encoding of the colours. "acescct" is the ACEScct curve (Academy
# S-2016-001): linear below 2^-7, log2 above, defined for every real value,
# so negatives and highlights survive the round trip. (Ours.)
_CCT_A: typing.Final[float] = 10.5402377416545
_CCT_B: typing.Final[float] = 0.0729055341958355
_CCT_X0: typing.Final[float] = 0.0078125
_CCT_Y0: typing.Final[float] = 0.155251141552511  # (log2(2^-7) + 9.72) / 17.52


def encode(x: npt.ArrayLike, space: Space = "linear") -> FloatArray:
    """Encodes linear colours to the working space.

    Args:
        x: linear colours.
        space: "linear" or "acescct".

    Returns:
        The encoded colours.

    Raises:
        ValueError: an unknown space.
    """
    xa = _floats(x)
    if space == "linear":
        return xa
    if space == "acescct":
        with np.errstate(divide="ignore", invalid="ignore"):
            return np.where(xa <= _CCT_X0, _CCT_A * xa + _CCT_B, (np.log2(np.maximum(xa, _CCT_X0)) + 9.72) / 17.52)
    raise ValueError(space)


def decode(y: npt.ArrayLike, space: Space = "linear") -> FloatArray:
    """Decodes working-space colours to linear values.

    The ACEScct inverse is capped at 65504, the largest half-float value, as
    S-2016-001 specifies.

    Args:
        y: encoded colours.
        space: "linear" or "acescct".

    Returns:
        The linear colours.

    Raises:
        ValueError: an unknown space.
    """
    ya = _floats(y)
    if space == "linear":
        return ya
    if space == "acescct":
        with np.errstate(over="ignore"):
            return np.where(ya <= _CCT_Y0, (ya - _CCT_B) / _CCT_A, np.minimum(2.0 ** (ya * 17.52 - 9.72), 65504.0))
    raise ValueError(space)


class SpaceTransport:
    """A Transport fitted in an encoded space, as a map of linear colours.

    Attributes:
        transport: the Transport, on encoded colours.
        space: the working space ("linear" or "acescct").
    """

    def __init__(self, transport: Transport, space: Space) -> None:
        """Initialises the map.

        Args:
            transport: the Transport, on encoded colours.
            space: the working space.
        """
        self.transport: Transport = transport
        self.space: Space = space

    def apply(self, x: npt.ArrayLike, abort: AbortFn | None = None) -> FloatArray:
        """Moves linear colours: encode, transport, decode.

        Args:
            x: (N, 3) linear colours.
            abort: as in Transport.apply.

        Returns:
            The moved (N, 3) linear colours.

        Raises:
            RuntimeError: abort returned True.
        """
        return decode(self.transport.apply(encode(x, self.space), abort), self.space)


def idt_space(d0: npt.ArrayLike, d1: npt.ArrayLike, rotations: collections.abc.Iterable[npt.ArrayLike],
              space: Space = "acescct", relaxation: float = 1.0, bins: int = 300,
              w0: npt.ArrayLike | None = None, w1: npt.ArrayLike | None = None, damping: float = 1e-6,
              matlab_offset: bool = False, abort: AbortFn | None = None) -> tuple[FloatArray, SpaceTransport]:
    """idt() in a working space.

    Args:
        d0: (N0, 3) linear Source samples.
        d1: (N1, 3) linear Target samples.
        rotations: as in idt().
        space: "linear" or "acescct".
        relaxation: as in idt().
        bins: as in idt().
        w0: as in idt().
        w1: as in idt().
        damping: as in idt().
        matlab_offset: as in idt().
        abort: as in idt().

    Returns:
        (the moved d0 in linear values, the SpaceTransport).

    Raises:
        ValueError: an unknown space.
        RuntimeError: abort returned True.
    """
    y, T = idt(encode(d0, space), encode(d1, space), rotations, relaxation=relaxation, bins=bins, w0=w0,
               w1=w1, damping=damping, matlab_offset=matlab_offset, abort=abort)
    return decode(y, space), SpaceTransport(T, space)


class ColourMap(typing.Protocol):
    """Anything that maps colours: a Transport or a SpaceTransport."""

    def apply(self, x: npt.ArrayLike, abort: AbortFn | None = None) -> FloatArray:
        """Maps (N, 3) colours."""
        ...


class BakedLut(typing.TypedDict):
    """A 3D LUT baked by bake_lut().

    Attributes:
        lut_lin: (n, n, n, 3) the graded colours in linear values, indexed
            [r, g, b].
        lut: the stored node values: lut_lin for the linear pre-LUT, its
            Cineon log code for the log one.
        lo: the stored domain's lower corner (linear, or log code).
        hi: its upper corner.
        is_log: whether the pre-LUT is the log one.
    """

    lut_lin: FloatArray
    lut: FloatArray
    lo: FloatArray
    hi: FloatArray
    is_log: bool


def bake_lut(transport: ColourMap, lo: npt.ArrayLike, hi: npt.ArrayLike, n: int = 32,
             prelut: PreLut = "linear", abort: AbortFn | None = None) -> BakedLut:
    """Bakes a transport into the n^3 nodes of MatchGrade's 3D LUT.

    The domain is the stored one, in the pre-LUT's units (source_domain()).
    Node i of a channel sits at lo + t_i (hi - lo), t_i = i/(n - 1) and
    t_{n-1} = 1 exactly (MatchGrade.md 12.5): in linear values with the
    "linear" pre-LUT (4.1), at the linear position cineon_log2lin() of that
    code with "log" (4.2).

    Args:
        transport: the map to bake.
        lo: the stored domain's lower corner, in the pre-LUT's units.
        hi: its upper corner.
        n: the LUT resolution.
        prelut: "linear" or "log".
        abort: as in Transport.apply.

    Returns:
        The baked LUT.

    Raises:
        ValueError: an unknown pre-LUT.
        RuntimeError: abort returned True.
    """
    slo, shi = _floats(lo), _floats(hi)
    t = np.arange(n, dtype=np.float64) / (n - 1)
    t[-1] = 1.0
    if prelut == "linear":
        axes = [slo[c] + t * (shi[c] - slo[c]) for c in range(3)]
    elif prelut == "log":
        axes = [cineon_log2lin(slo[c] + t * (shi[c] - slo[c])) for c in range(3)]
    else:
        raise ValueError(prelut)
    g = np.stack(np.meshgrid(axes[0], axes[1], axes[2], indexing="ij"), -1).reshape(-1, 3)
    y = transport.apply(g, abort).reshape(n, n, n, 3)
    stored = y if prelut == "linear" else cineon_lin2log(y)
    return {"lut_lin": y, "lut": stored, "lo": slo, "hi": shi, "is_log": prelut == "log"}


def apply_lut_inside(rgb: npt.ArrayLike, baked: BakedLut) -> FloatArray:
    """Trilinear application of a baked LUT for colours inside its domain.

    As MatchGrade.md 4.1 and 4.2: weights in linear units, linearised node
    values. Colours outside the domain need the extension of MatchGrade.md,
    section 4.1, which this function leaves out.

    Args:
        rgb: (N, 3) linear colours inside the domain.
        baked: the LUT.

    Returns:
        The graded (N, 3) colours.
    """
    x = _floats(rgb)
    lut = baked["lut_lin"]
    n = lut.shape[0]
    t = np.arange(n, dtype=np.float64) / (n - 1)
    t[-1] = 1.0
    u = np.zeros(x.shape)
    for c in range(3):
        if baked["is_log"]:
            pos = cineon_log2lin(baked["lo"][c] + t * (baked["hi"][c] - baked["lo"][c]))
        else:
            pos = baked["lo"][c] + t * (baked["hi"][c] - baked["lo"][c])
        j = np.clip(np.searchsorted(pos, x[:, c], side="right") - 1, 0, n - 2)
        u[:, c] = j + np.clip((x[:, c] - pos[j]) / (pos[j + 1] - pos[j]), 0, 1)
    i0 = np.clip(np.floor(u).astype(np.int64), 0, n - 2)
    f = u - i0
    out = np.zeros((len(u), 3))
    for dr in (0, 1):
        for dg in (0, 1):
            for db in (0, 1):
                w = ((f[:, 0] if dr else 1 - f[:, 0]) * (f[:, 1] if dg else 1 - f[:, 1])
                     * (f[:, 2] if db else 1 - f[:, 2]))
                out += w[:, None] * lut[i0[:, 0] + dr, i0[:, 1] + dg, i0[:, 2] + db]
    return out


# --------------------------------------------------------------------------
# Regrain (regrain.m, CVIU 2007 Section 6)
# --------------------------------------------------------------------------


def _resize_weights(n_in: int, n_out: int) -> FloatArray:
    """The 1D weights of MATLAB's imresize(..., 'bilinear').

    From its documented behaviour: output pixel x (1-based) maps to
    u = x/s + 0.5 (1 - 1/s) with s = n_out/n_in; triangle kernel, widened to
    2/s and scaled by s when shrinking (antialiasing, imresize's default);
    weights normalised to sum 1; indices outside mirrored (symmetric padding).

    Args:
        n_in: the input size.
        n_out: the output size.

    Returns:
        A dense (n_out, n_in) matrix.
    """
    s = n_out / n_in
    aa = s < 1
    width = 2.0 / s if aa else 2.0
    x = np.arange(1, n_out + 1, dtype=np.float64)
    u = x / s + 0.5 * (1 - 1 / s)
    left = np.floor(u - width / 2)
    P = int(math.ceil(width)) + 2
    pos = left[:, None] + np.arange(P)[None, :]
    d = u[:, None] - pos
    if aa:
        d = s * d
    k = np.maximum(0.0, 1.0 - np.abs(d))
    if aa:
        k = s * k
    k = k / k.sum(1, keepdims=True)
    aux = np.concatenate([np.arange(1, n_in + 1), np.arange(n_in, 0, -1)])
    ind = aux[np.mod(pos.astype(np.int64) - 1, len(aux))] - 1
    W = np.zeros((n_out, n_in))
    for r in range(n_out):
        np.add.at(W[r], ind[r], k[r])
    return W


def imresize_bilinear(img: FloatArray, rows: int, cols: int) -> FloatArray:
    """Resizes an image as MATLAB's bilinear imresize documents it.

    Args:
        img: (H, W, K) image.
        rows: the output height.
        cols: the output width.

    Returns:
        The (rows, cols, K) image, resized along each axis with
        _resize_weights, vertically first.
    """
    Wr = _resize_weights(img.shape[0], rows)
    Wc = _resize_weights(img.shape[1], cols)
    out: FloatArray = np.einsum("rh,hwk->rwk", Wr, img)
    return np.einsum("cw,rwk->rck", Wc, out)


def _shift(a: FloatArray, axis: int, step: int) -> FloatArray:
    """MATLAB's index vectors of regrain.m.

    Step +1 is a(:, [2:end end]) (the next pixel, edge repeated), step -1 is
    a(:, [1 1:end-1]).
    """
    n = a.shape[axis]
    idx = np.r_[1:n, n - 1] if step > 0 else np.r_[0, 0:n - 1]
    return np.take(a, idx, axis=axis)


def regrain_solve(irr: FloatArray, i0: FloatArray, ir: FloatArray, nbits: int, smoothness: float,
                  level: int) -> FloatArray:
    """solve() of regrain.m: relaxed Jacobi iterations at one pyramid level.

    Args:
        irr: the current regrained image (IRR), (H, W, 3).
        i0: the original image (I0).
        ir: the graded image (IR).
        nbits: the number of iterations.
        smoothness: the smoothness.
        level: the pyramid level (h = 2^-level).

    Returns:
        The updated regrained image.
    """
    G0x = _shift(i0, 1, +1) - _shift(i0, 1, -1)
    G0y = _shift(i0, 0, +1) - _shift(i0, 0, -1)
    dI = np.sqrt((G0x ** 2 + G0y ** 2).sum(2))
    h = 2.0 ** (-level)
    psi = np.minimum(256 * dI / 5, 1)
    phi = 30.0 / (1 + 10 * dI / max(smoothness, MATLAB_EPS)) * h
    # neighbours 1..4 of regrain.m: right (y1,x1), down (y2,x2), left (y3,x3), up (y4,x4)
    nb = [(1, +1), (0, +1), (1, -1), (0, -1)]
    phis = [(_shift(phi, ax, st) + phi) / 2 for ax, st in nb]
    i0n_all = [_shift(i0, ax, st) for ax, st in nb]
    rho = 1.0 / 5.0
    den = psi + phis[0] + phis[1] + phis[2] + phis[3]
    for _ in range(nbits):
        num = psi[..., None] * ir
        for (ax, st), ph, i0n in zip(nb, phis, i0n_all):
            num = num + ph[..., None] * (_shift(irr, ax, st) - i0n + i0)
        irr = num / (den + MATLAB_EPS)[..., None] * (1 - rho) + rho * irr
    return irr


def _regrain_rec(irr: FloatArray, i0: FloatArray, ir: FloatArray, nbits: list[int], smoothness: float,
                 level: int) -> FloatArray:
    """The coarse-to-fine recursion of regrain.m."""
    vres, hres = int(i0.shape[0]), int(i0.shape[1])
    vres2, hres2 = int(math.ceil(vres / 2)), int(math.ceil(hres / 2))
    if len(nbits) > 1 and hres2 > 20 and vres2 > 20:
        i02 = imresize_bilinear(i0, vres2, hres2)
        ir2 = imresize_bilinear(ir, vres2, hres2)
        irr2 = imresize_bilinear(irr, vres2, hres2)
        irr2 = _regrain_rec(irr2, i02, ir2, nbits[1:], smoothness, level + 1)
        irr = imresize_bilinear(irr2, vres, hres)
    return regrain_solve(irr, i0, ir, nbits[0], smoothness, level)


def regrain(i0: npt.ArrayLike, ir: npt.ArrayLike, smoothness: float = 1.0,
            nbits: collections.abc.Sequence[int] = (4, 16, 32, 64, 64, 64)) -> FloatArray:
    """regrain.m: keeps the colours of the graded image and the original's gradients.

    The result reduces the grain and the stretching artefacts of the
    transfer. It starts from the original, coarse to fine, on levels of half
    size while they stay above 20 pixels. Smoothness 0 returns the graded
    image exactly, a plug-in choice (MatchGrade.md 12.7): regrain.m's weighting
    degenerates there and would leave exactly flat areas of the original at
    their border's colour. At any other smoothness, exactly flat areas (zero
    gradient) take their colour from their border by diffusion, not from the
    graded image.

    Args:
        i0: the original image (I0), (H, W, 3), values in [0, 1] (the
            constants 256/5 and 10 of regrain.m assume that range).
        ir: the graded image (IR), likewise.
        smoothness: the weight of the smoothness constraint; 0 returns ir.
        nbits: the iterations per level, finest first.

    Returns:
        The regrained image (IRR).
    """
    i0a = _floats(i0)
    ira = _floats(ir)
    if smoothness == 0.0:
        return ira.copy()
    return _regrain_rec(i0a.copy(), i0a, ira, list(nbits), smoothness, 0)
