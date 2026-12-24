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
"""Checks MatchGradeIDT.cpp and MatchGradeRegrain.cpp, through test_idt, against idt_reference.py.

Usage: idt_check.py TEST_IDT [WORKDIR]

MatchGrade.md, section 14.3. It writes synthetic cases, runs the test_idt
executable on each, and compares its results with idt_reference.py's, two
independent readings of the task's specification:

- the subset of 2^18 of 300000 samples, with the Source's and the Target's
  states: the same indices;
- the Random axes of seeds 2 and 5: within 1e-13 per coefficient;
- the Optimised table: each basis orthonormal within 1e-12, the identity first,
  and each later basis a local minimum of the potential against the bases
  before it (none of 52 rotations, 26 directions by 1e-3 and 1e-2 rad, lowers
  it);
- analyses of display clouds (Optimised, Random seeds 2 and 5, 20 iterations,
  Relaxation 0.7, 128 bins, the log pre-LUT), of a cloud with a constant
  channel, of scene-linear clouds in both working spaces, and with 0
  iterations: the moved samples, the exact application to colours inside and
  outside the domain, and the baked table, within 3e-11 of each channel's range
  (the baked float32 values also within 1 float ulp);
- the bilinear resize, within 1e-15, and the regraining of a textured frame
  with a NaN and of a frame with a flat bar and values above 1, at Smoothness 1
  and 0.4, and of a 400 x 352 frame that reaches the pyramid's fifth level, at
  Smoothness 1: within 1 float ulp, with NaN at the same pixels; Smoothness 0:
  the graded frame, bit for bit;
- test_idt's own checks (test_idt self): the decoder's refusals, a zero-width
  range (accepted, the identity), the round trips, the invalid settings and
  the cancellation.

Exits 1 if a check fails. Needs NumPy.
"""

from __future__ import annotations

import itertools
import os
import struct
import subprocess
import sys
import tempfile
import typing

import numpy as np
import numpy.typing as npt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import idt_reference as ref  # noqa: E402  pylint: disable=wrong-import-position

FloatArray = npt.NDArray[np.float64]

FAILURES: list[str] = []

# The bounds, just above the largest deviations measured on Linux (GCC 13, x86-64) and macOS (Apple
# clang, arm64), as C++17 and C++20 (the same on both standards), with the largest in parentheses:
AXES_BOUND = 1e-13           # the Random axes, per coefficient (3.6e-14)
ANALYSIS_TOLERANCE = 3e-11   # the analyses, relative to each channel's range (1.1e-11)
BAKE_ULP = 1                 # the baked float32 table (0)
RESIZE_BOUND = 1e-15         # the bilinear resize (2.2e-16)
REGRAIN_ULP = 1              # the regraining, in float ulp (0)


def check(name: str, what: str, value: float, bound: float) -> None:
    """Records a check of value <= bound."""
    ok = bool(value <= bound)
    print("%s: %s %s: %.3g (bound %.3g)" % ("ok" if ok else "FAILED", name, what, value, bound))
    if not ok:
        FAILURES.append("%s %s" % (name, what))


def run(exe: str, *args: typing.Any) -> str:
    """Runs test_idt; returns its standard output."""
    r = subprocess.run([exe] + [str(a) for a in args], capture_output=True, text=True, check=False,
                       stdin=subprocess.DEVNULL, timeout=600)
    if r.returncode != 0:
        raise SystemExit("test_idt %s exited %d:\n%s%s" % (args[0], r.returncode, r.stdout, r.stderr))
    return r.stdout


def decode_tail(b: bytes) -> tuple[bool, list[ref.Pass]]:
    """The working space and the iterations of a stored transport (MatchGrade.md, section 12.5)."""
    space, count = struct.unpack_from("<II", b, 0)
    o = 8
    passes = []
    for _ in range(count):
        k, n = struct.unpack_from("<II", b, o)
        (rho,) = struct.unpack_from("<d", b, o + 8)
        o += 16
        d = np.frombuffer(b, "<f8", 5 * k + k * n, o)
        o += 8 * (5 * k + k * n)
        axes = d[:3 * k].reshape(k, 3).copy()
        d0, d1 = d[3 * k:4 * k], d[4 * k:5 * k]
        f = d[5 * k:].reshape(k, n)
        passes.append(ref.Pass(axes, rho, [ref.AxisMap(float(d0[p]), float(d1[p]), f[p].copy()) for p in range(k)]))
    if o != len(b):
        raise ValueError("trailing bytes")
    return space == 1, passes


# ---------------------------------------------------------------------------
# The data


def display_pair(rng: np.random.Generator, count: int) -> tuple[FloatArray, FloatArray]:
    """A clustered display-referred Source and a re-graded, different Target, in [0, 1]."""
    # bounded noise, no clipping: a lone sample far in a tail, or a mass of samples on the
    # range's end, is moved by the steep end of the maps and amplifies rounding (section 14.3)
    centres = rng.uniform(0.2, 0.8, (6, 3))
    s = centres[rng.integers(0, 6, count)] + rng.uniform(-0.15, 0.15, (count, 3))
    t = centres[rng.integers(0, 6, count)][:, ::-1] + rng.uniform(-0.12, 0.12, (count, 3))
    t = t ** np.array([1.3, 0.9, 0.7])
    return s, t


def scene_pair(rng: np.random.Generator, count: int) -> tuple[FloatArray, FloatArray]:
    """Scene-linear clouds with highlights in two colours, no sample brightest in all channels."""
    s = np.exp(rng.normal(-2.0, 1.0, (count, 3)))
    hi = rng.random(count) < 0.05
    s[hi] = np.array([4.0, 3.0, 1.5]) * rng.uniform(0.8, 1.2, (int(hi.sum()), 1))
    t = np.exp(rng.normal(-1.6, 0.8, (count, 3))) * np.array([1.2, 1.0, 0.8])
    hi = rng.random(count) < 0.05
    t[hi] = np.array([1.5, 2.5, 5.0]) * rng.uniform(0.8, 1.2, (int(hi.sum()), 1))
    return s, t


def tofloat(a: FloatArray) -> FloatArray:
    """The float32 values that the plug-in passes, as float64."""
    return np.asarray(a, dtype=np.float32).astype(np.float64)


# ---------------------------------------------------------------------------
# The checks


def check_subset(exe: str, work: str) -> None:
    """The subset of 300000 samples with both states."""
    for state in (ref.SOURCE_STATE, ref.TARGET_STATE):
        out = os.path.join(work, "subset%d.u64" % state)
        run(exe, "subset", 300000, state, out)
        ours = np.fromfile(out, "<u8").astype(np.int64)
        same = np.array_equal(ours, ref.subset_indices(300000, state))
        check("subset state %d" % state, "differing indices", 0 if same else 1, 0)


def check_random(exe: str, work: str) -> None:
    """The Random axes."""
    for seed in (2, 5):
        out = os.path.join(work, "random%d.f64" % seed)
        run(exe, "random", 20, seed, out)
        ours = np.fromfile(out, "<f8").reshape(20, 6, 3)
        theirs = np.array(ref.random_axes(20, seed))
        check("random seed %d" % seed, "axes", float(np.max(np.abs(ours - theirs))),
              AXES_BOUND)


def check_table(exe: str, work: str) -> list[FloatArray]:
    """The Optimised table; returns it."""
    out = os.path.join(work, "table.f64")
    run(exe, "table", out)
    data = np.fromfile(out, "<f8")
    table = [data[9 * k:9 * k + 9].reshape(3, 3) for k in range(ref.OPTIMISED_BASES)]
    check("table", "orthonormality", max(float(np.max(np.abs(b @ b.T - np.eye(3)))) for b in table), 1e-12)
    check("table", "first basis - identity", float(np.max(np.abs(table[0] - np.eye(3)))), 0)
    # Each basis k >= 1 is a local minimum of the potential against the bases before it: no rotation
    # of 1e-3 or 1e-2 rad about the 26 directions of the cube's neighbours lowers it. The smallest
    # rise measured on the shipped table is 4.4e-11 relative (basis 2 at 1e-3 rad), far above the
    # rounding of the potential; the bound only allows that rounding.
    directions = [np.array(d, float) / np.linalg.norm(d)
                  for d in itertools.product((-1, 0, 1), repeat=3) if any(d)]
    lowering = -np.inf
    for k in range(1, ref.OPTIMISED_BASES):
        previous = np.vstack(table[:k])
        phi = ref.potential(table[k], previous)
        for angle in (1e-3, 1e-2):
            for w in directions:
                rotated = table[k] @ rotation(w, angle).T
                lowering = max(lowering, (phi - ref.potential(rotated, previous)) / phi)
    check("table", "potential lowered by a small rotation (relative)", lowering, 1e-14)
    return table


def rotation(w: FloatArray, angle: float) -> FloatArray:
    """The rotation by angle about the unit vector w (Rodrigues' formula)."""
    k = np.array([[0.0, -w[2], w[1]], [w[2], 0.0, -w[0]], [-w[1], w[0], 0.0]])
    return np.eye(3) + np.sin(angle) * k + (1.0 - np.cos(angle)) * (k @ k)


class Case(typing.NamedTuple):
    """One analysis case."""

    name: str
    data: str            # display, constant or scene
    iterations: int
    random: bool
    seed: int
    relaxation: float
    bins: int
    acescct: bool
    n: int
    log: bool


CASES = [
    Case("display optimised", "display", 20, False, 0, 0.7, 128, True, 17, True),
    Case("display random seed 2", "display", 20, True, 2, 0.7, 128, True, 17, True),
    Case("display random seed 5", "display", 20, True, 5, 1.0, 300, False, 9, False),
    Case("constant channel log", "constant", 10, False, 0, 1.0, 300, True, 9, True),
    Case("scene-linear ACEScct", "scene", 10, False, 0, 1.0, 300, True, 17, True),
    Case("scene-linear Linear", "scene", 10, False, 0, 1.0, 300, False, 17, False),
    Case("zero iterations", "display", 0, False, 0, 1.0, 300, True, 9, True),
]


def check_case(exe: str, work: str, case: Case, table: list[FloatArray]) -> None:
    """One analysis: moved samples, exact application, bake."""
    rng = np.random.default_rng({"display": 11, "constant": 12, "scene": 13}[case.data])
    if case.data == "scene":
        s, t = scene_pair(rng, 30000)
    else:
        s, t = display_pair(rng, 25000)
        if case.data == "constant":
            s[:, 1] = 0.42
    s, t = tofloat(s), tofloat(t)
    d = os.path.join(work, case.name.replace(" ", "_"))
    os.makedirs(d, exist_ok=True)
    s.astype("<f4").tofile(os.path.join(d, "src.f32"))
    t.astype("<f4").tofile(os.path.join(d, "tgt.f32"))
    run(exe, "analyze", os.path.join(d, "src.f32"), os.path.join(d, "tgt.f32"), case.iterations, int(case.random),
        case.seed, repr(case.relaxation), case.bins, int(case.acescct), case.n, int(case.log), d)
    with open(os.path.join(d, "tail.bin"), "rb") as f:
        acescct, cpp_passes = decode_tail(f.read())
    check(case.name, "working space and iterations",
          0 if (acescct == case.acescct and len(cpp_passes) == case.iterations) else 1, 0)
    axes = ref.random_axes(case.iterations, case.seed) if case.random else ref.optimised_axes(case.iterations,
                                                                                                table)
    moved, passes = ref.analyze(s, t, axes, case.relaxation, case.bins, case.acescct)
    scale = np.maximum(np.ptp(np.vstack([s, t]), 0), 1e-3)
    # the moved samples, and the transport of colours inside and outside the domain
    probe = np.vstack([s[:2000], rng.uniform(-0.2, 1.2, (500, 3)) * np.ptp(s, 0).max(), t[:500]])
    probe.astype("<f8").tofile(os.path.join(d, "probe.f64"))
    run(exe, "apply", os.path.join(d, "tail.bin"), os.path.join(d, "probe.f64"), os.path.join(d, "probe_out.f64"))
    ours = np.fromfile(os.path.join(d, "probe_out.f64"), "<f8").reshape(-1, 3)
    reference = ref.transport(passes, case.acescct, probe)
    lin_moved = ref.acescct_decode(moved) if case.acescct else moved
    check(case.name, "moved samples",
          float(np.max(np.abs(ours[:2000] - lin_moved[:2000]) / scale)),
          ANALYSIS_TOLERANCE)
    # inside the domain relative to each channel's range; outside it (the translations, and
    # ACEScct's exponential decoding) relative to the larger of the range and the value
    inside = np.r_[np.ones(2000, bool), np.zeros(500, bool), np.ones(500, bool)]
    outscale = np.maximum(scale, np.abs(reference))
    check(case.name, "exact application inside the domain",
          float(np.max(np.abs(ours - reference)[inside] / scale)),
          ANALYSIS_TOLERANCE)
    check(case.name, "exact application outside the domain",
          float(np.max(np.abs(ours - reference)[~inside] / outscale[~inside])),
          ANALYSIS_TOLERANCE)
    # the same stored transport applied by both
    theirs = ref.transport(cpp_passes, acescct, probe)
    check(case.name, "exact application of the stored transport",
          float(np.max(np.abs(ours - theirs) / np.maximum(scale, np.abs(theirs)))),
          ANALYSIS_TOLERANCE)
    # the bake, on the domain that the plug-in computed
    dom = np.fromfile(os.path.join(d, "domain.f64"), "<f8")
    values = np.fromfile(os.path.join(d, "values.f32"), "<f4").reshape(-1, 3).astype(np.float64)
    baked = ref.bake(passes, case.acescct, case.n, case.log, dom[:3], dom[3:]).astype(np.float64)
    vscale = np.maximum(np.ptp(baked, 0), 1e-3)
    ulp = np.spacing(np.abs(baked).astype(np.float32)).astype(np.float64)
    excess = (np.abs(values - baked)
              - np.maximum(ANALYSIS_TOLERANCE * vscale, BAKE_ULP * ulp))
    check(case.name,
          "baked table beyond max(tolerance x range, %d float ulp)" % BAKE_ULP,
          float(np.max(excess)), 0)


def check_regrain(exe: str, work: str) -> None:
    """The resize and the regraining."""
    rng = np.random.default_rng(21)
    img = rng.random((37, 53, 3))
    for w2, h2 in ((27, 19), (106, 74), (53, 37)):
        p = os.path.join(work, "resize_in.f64")
        img.astype("<f8").tofile(p)
        run(exe, "resize", p, 53, 37, w2, h2, os.path.join(work, "resize_out.f64"))
        ours = np.fromfile(os.path.join(work, "resize_out.f64"), "<f8").reshape(h2, w2, 3)
        check("resize %dx%d" % (w2, h2), "values", float(np.max(np.abs(ours - ref.resize(img, w2, h2)))),
              RESIZE_BOUND)
    w, h = 160, 120
    yy, xx = np.mgrid[0:h, 0:w]
    base = np.stack([0.5 + 0.4 * np.sin(xx / 9.0 + c) * np.cos(yy / 13.0 - c) for c in range(3)], 2)
    src1 = base + rng.normal(0, 0.02, (h, w, 3))
    graded1 = np.clip(src1, 0, None) ** np.array([1.4, 1.0, 0.8]) + rng.normal(0, 0.01, (h, w, 3))
    graded1[5, 7, 0] = np.nan
    src2 = src1.copy() * 1.4
    src2[40:60, :, :] = (0.3, 0.4, 0.5)  # the flat bar
    graded2 = src2 * np.array([0.9, 1.05, 0.7]) + 0.02
    # 400 x 352 reaches level 4 (25 x 22), with the 64-iteration levels 3 and 4
    w3, h3 = 400, 352
    yy3, xx3 = np.mgrid[0:h3, 0:w3]
    src3 = np.stack([0.5 + 0.4 * np.sin(xx3 / 23.0 + c) * np.cos(yy3 / 31.0 - c) for c in range(3)], 2)
    src3 = src3 + rng.normal(0, 0.02, (h3, w3, 3))
    graded3 = np.clip(src3, 0, None) ** np.array([0.7, 1.2, 1.5]) + rng.normal(0, 0.01, (h3, w3, 3))
    cases = (("texture", src1, graded1, w, h, (1.0, 0.4, 0.0)),
             ("flat bar", src2, graded2, w, h, (1.0, 0.4, 0.0)),
             ("five levels", src3, graded3, w3, h3, (1.0,)))
    for name, src, graded, w, h, smoothnesses in cases:
        sp, gp = os.path.join(work, "rg_src.f32"), os.path.join(work, "rg_graded.f32")
        src.astype("<f4").tofile(sp)
        graded.astype("<f4").tofile(gp)
        for smooth in smoothnesses:
            out = os.path.join(work, "rg_out.f32")
            run(exe, "regrain", sp, gp, w, h, repr(smooth), out)
            ours = np.fromfile(out, "<f4").reshape(h, w, 3)
            theirs = ref.regrain(src.astype(np.float32), graded.astype(np.float32), smooth)
            label = "regrain %s smoothness %g" % (name, smooth)
            if smooth == 0:
                same = ours.tobytes() == graded.astype(np.float32).tobytes()
                check(label, "differs from the graded frame", 0 if same else 1, 0)
                continue
            mismatch = np.isnan(ours) != np.isnan(theirs)
            check(label, "NaN mismatches", int(mismatch.sum()), 0)
            finite = ~(np.isnan(ours) | np.isnan(theirs))
            diff = np.abs(ours[finite].astype(np.float64) - theirs[finite])
            ulp = np.spacing(np.abs(theirs[finite])).astype(np.float64)
            check(label, "float ulp", float(np.max(diff / ulp)), REGRAIN_ULP)


def main(argv: list[str]) -> int:
    """Runs every check."""
    if len(argv) < 2:
        print(__doc__)
        return 2
    exe = os.path.abspath(argv[1])
    work = argv[2] if len(argv) > 2 else tempfile.mkdtemp(prefix="test_idt.")
    os.makedirs(work, exist_ok=True)
    out = subprocess.run([exe, "self"], capture_output=True, text=True, check=False, timeout=600)
    print(out.stdout, end="")
    if out.returncode != 0:
        FAILURES.append("test_idt self")
    check_subset(exe, work)
    check_random(exe, work)
    table = check_table(exe, work)
    for case in CASES:
        check_case(exe, work, case, table)
    check_regrain(exe, work)
    if FAILURES:
        print("%d failed: %s" % (len(FAILURES), ", ".join(FAILURES)))
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
