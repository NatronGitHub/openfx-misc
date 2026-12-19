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
"""Checks pitie.h, through test_pitie, against pitie.py (MatchGrade.md, section 14).

Usage: cpp_check.py TEST_PITIE [WORKDIR]

Writes synthetic cases to WORKDIR (a new temporary directory by default), runs
the test_pitie executable on each, and compares its results with pitie.py's:
the rotations, the moved samples, the baked tables, the regrained frames and
the subset of section 12.1. The optimised rotation table of pitie.h is
compared by its potentials and its orthonormality, not basis for basis: its
optimum is degenerate (bases that differ by their axes' signs or order, and
other symmetric choices, have the same potential), so pitie.py's Nelder-Mead
regeneration lands on another of them on another platform; the model then
moves the samples with the shipped table. The tolerance is 1e-6 of the range on scene-linear
data and 1e-10 on display data (section 14), which allows for fused
multiply-adds moving a sample across a bin edge. Exits 1 if a comparison
fails. Needs NumPy.
"""

import os
import subprocess
import sys
import tempfile
import typing

import numpy as np
import numpy.typing as npt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pitie  # noqa: E402  pylint: disable=wrong-import-position

SUBSET_COUNT = 1000003  # more than 2^18 samples: the subset of section 12.1 keeps 2^18

FloatArray = npt.NDArray[np.float64]
# source, source weights, target, target weights, test_pitie's parameters, tolerance
CloudCase = tuple[FloatArray, typing.Optional[FloatArray], FloatArray, typing.Optional[FloatArray],
                  dict[str, typing.Any], float]


def _plate(rng: np.random.Generator, width: int = 240, height: int = 135) -> FloatArray:
    """A scene-linear plate: smooth shapes, mostly between 0.005 and 2, highlights up to about 16.

    Like a real plate, and unlike a log-normal cloud, its highlights are areas, so that the
    sparse bins of the linear working space still hold several samples.
    """
    y, x = np.mgrid[0:height, 0:width] / float(height)
    v = np.zeros((height, width, 3))
    for _ in range(25):
        cx, cy, r = rng.random() * 1.8, rng.random(), 0.05 + 0.2 * rng.random()
        v += rng.random(3) * np.exp(-((x - cx) ** 2 + (y - cy) ** 2) / (r * r))[..., None]
    v = 0.005 + 0.4 * v
    # two highlights of different colours, so that no pixel holds the top of every channel: the
    # corner node of the table would then sit on the edge of every projection range, where the
    # sparse bins of the highlight make the map so steep that a relative change of 1e-13 moves the
    # node by 10 % (real plates have no such pixel either)
    for cx, cy, colour in ((1.2, 0.3, (15.0, 11.0, 6.0)), (0.4, 0.7, (5.0, 9.0, 12.0))):
        v += np.exp(-((x - cx) ** 2 + (y - cy) ** 2) / 0.003)[..., None] * np.array(colour)
    v *= 1.0 + 0.02 * rng.random(v.shape)  # texture
    return v.reshape(-1, 3)


def cloud_cases() -> dict[str, CloudCase]:
    """The cases of the transfer, by name: (source, source weights, target, target weights, params, tolerance)."""
    rng = np.random.default_rng(11)
    a = rng.random((20000, 3))
    b = np.stack([a[:, 0] ** 2 * 1.3, 0.2 + 0.6 * a[:, 1], a[:, 2] ** 0.5], 1)[rng.permutation(20000)]
    wa = rng.random(20000)
    wb = rng.random(20000) * (rng.random(20000) > 0.2)
    s = _plate(rng)
    t = np.power(_plate(rng) * [1.2, 1.0, 0.7] + 0.01, 0.8)
    ac = a.copy()
    ac[:, 1] = 0.18  # a constant channel, baked with the log pre-LUT: a domain 0.002 wide in code
    p = dict(iterations=10, rotations=0, seed=0, relaxation=1.0, bins=300, matlab_offset=0, lut=0,
             log=0, space=0)
    display, scene = 1e-10, 1e-6
    return {
        "display_optimised": (a, None, b, None, dict(p, lut=17), display),
        "display_random_weights": (a, wa, b, wb, dict(p, rotations=1, seed=5, relaxation=0.7, bins=128,
                                                      matlab_offset=1, lut=9, log=1), display),
        "display_random_20": (a, None, b, None, dict(p, rotations=1, seed=2, iterations=20), display),
        "display_constant_log": (ac, None, b, None, dict(p, lut=9, log=1), display),
        "scene_linear": (s, None, t, None, dict(p, lut=17, log=1), scene),
        "scene_acescct": (s, None, t, None, dict(p, lut=17, log=1, space=1), scene),
        "scene_acescct_random": (s, None, t, None, dict(p, rotations=1, seed=9, lut=9, log=1, space=1), scene),
    }


def regrain_cases() -> dict[str, tuple[FloatArray, FloatArray, float]]:
    """The cases of the regraining, by name: (graded frame I0, regrained-from frame IR, smoothness), sRGB values."""
    rng = np.random.default_rng(13)
    i0 = rng.random((61, 87, 3)) * 0.5 + 0.25
    i0[10:20] = 0.3  # a flat bar
    ir = np.clip(i0 * 1.3 - 0.05, 0, 1)
    # Smoothness 0 returns the graded frame exactly, a flat area and values outside [0, 1]
    # included (section 12.7)
    f0 = np.zeros((64, 64, 3))
    f0[:, :32] = 0.2
    f0[:, 32:] = np.linspace(0.3, 0.9, 32)[None, :, None]
    return {"regrain": (i0, ir, 1.0), "regrain_smooth0": (f0, 1.5 * f0 - 0.1, 0.0)}


def _run(exe: str, d: str) -> None:
    """Runs test_pitie on the case directory d."""
    subprocess.run([exe, d], check=True)


def _rel(a: npt.ArrayLike, b: npt.ArrayLike) -> float:
    """The largest difference between a and b, relative to the largest magnitude of b."""
    fa, fb = np.asarray(a, float), np.asarray(b, float)
    return float(np.abs(fa - fb).max() / max(np.abs(fb).max(), 1e-300))


def main(argv: list[str]) -> int:
    """Runs every case; returns the exit status (1 if a comparison fails)."""
    exe = argv[1]
    root = argv[2] if len(argv) > 2 else tempfile.mkdtemp(prefix="test_pitie.")
    failures: list[str] = []

    def check(name: str, what: str, value: float, tolerance: float) -> None:
        ok = value <= tolerance
        print("%-24s %-10s %.3g (tolerance %g) %s" % (name, what, value, tolerance, "ok" if ok else "FAIL"))
        if not ok:
            failures.append("%s %s" % (name, what))

    for seed in (0, 1):
        d = os.path.join(root, "subset_%d" % seed)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "subset.txt"), "w", encoding="ascii") as f:
            f.write("%d %d\n" % (SUBSET_COUNT, seed))
        _run(exe, d)
        ours = np.fromfile(os.path.join(d, "cpp_subset.bin"), "<u8").astype(np.int64)
        same = np.array_equal(ours, pitie.subset_indices(SUBSET_COUNT, seed))
        check("subset_%d" % seed, "indices", 0. if same else 1., 0.)
    for name, (i0, ir, smooth) in regrain_cases().items():
        d = os.path.join(root, name)
        os.makedirs(d, exist_ok=True)
        i0.astype("<f4").tofile(os.path.join(d, "i0.bin"))
        ir.astype("<f4").tofile(os.path.join(d, "ir.bin"))
        with open(os.path.join(d, "regrain.txt"), "w", encoding="ascii") as f:
            f.write("%d %d %r\n" % (i0.shape[1], i0.shape[0], smooth))
        _run(exe, d)
        a, b = i0.astype(np.float32).astype(float), ir.astype(np.float32).astype(float)
        ours = np.fromfile(os.path.join(d, "cpp_regrain.bin"), "<f8").reshape(i0.shape)
        theirs = pitie.regrain(a, b, smooth)
        check(name, "regrain", _rel(ours, theirs), 1e-10)
        if smooth == 0.0:
            check(name, "graded", 0. if np.array_equal(ours, b) and np.array_equal(theirs, b) else 1., 0.)
    for name, (s, sw, t, tw, p, tolerance) in cloud_cases().items():
        d = os.path.join(root, name)
        os.makedirs(d, exist_ok=True)
        s.astype("<f8").tofile(os.path.join(d, "src.bin"))
        t.astype("<f8").tofile(os.path.join(d, "tgt.bin"))
        for file_name, w in (("srcw.bin", sw), ("tgtw.bin", tw)):
            np.asarray([] if w is None else w, "<f8").tofile(os.path.join(d, file_name))
        prelut = "log" if p["log"] else "linear"
        lo, hi = pitie.source_domain(s, prelut)
        np.concatenate([lo, hi]).astype("<f8").tofile(os.path.join(d, "domain.bin"))
        with open(os.path.join(d, "params.txt"), "w", encoding="ascii") as f:
            f.write("%d %d %d %r %d %d %d %d %d\n" % (p["iterations"], p["rotations"], p["seed"],
                                                    p["relaxation"], p["bins"], p["matlab_offset"],
                                                    p["lut"], p["log"], p["space"]))
        _run(exe, d)
        ours = np.fromfile(os.path.join(d, "cpp_rot.bin"), "<f8").reshape(p["iterations"], -1, 3)
        if p["rotations"]:
            rotations = [np.asarray(r, float).reshape(-1, 3)
                         for r in pitie.random_rotations(p["iterations"], p["seed"])]
            check(name, "rotations", _rel(ours, np.stack(rotations)), 1e-12)
        else:
            # The table of pitie.h. Its optimum is degenerate (symmetric bases have the same
            # potential), so the generator's bases depend on the platform's last bits: compare
            # the potentials, check that the bases are orthonormal, and move with the table.
            rotations = list(ours)
            generated = pitie.generate_rotations(p["iterations"], 0)
            check(name, "potentials", _rel(np.array(pitie.potential_sequence(rotations)),
                                           np.array(pitie.potential_sequence(generated))), 1e-6)
            check(name, "orthonormal", float(max(np.abs(r @ r.T - np.eye(3)).max() for r in rotations)),
                  1e-12)
        space = "acescct" if p["space"] else "linear"
        moved, transport = pitie.idt_space(s, t, rotations, space, relaxation=p["relaxation"],
                                           bins=p["bins"], w0=sw, w1=tw,
                                           matlab_offset=bool(p["matlab_offset"]))
        check(name, "moved", _rel(np.fromfile(os.path.join(d, "cpp_moved.bin"), "<f8").reshape(-1, 3),
                                  moved), tolerance)
        if p["lut"]:
            n = p["lut"]
            baked = pitie.bake_lut(transport, lo, hi, n, prelut)
            ours = np.fromfile(os.path.join(d, "cpp_lut.bin"), "<f8").reshape(n, n, n, 3)
            check(name, "table", _rel(ours.transpose(2, 1, 0, 3), baked["lut_lin"]), tolerance)
    if failures:
        print("FAILED: " + ", ".join(failures))
        return 1
    print("all comparisons pass")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
