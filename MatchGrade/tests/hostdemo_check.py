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
"""MatchGrade's functional cases on hostDemo that rendertest.sh can't express.

Usage: hostdemo_check.py HOSTDEMO PLUGIN_PATH [WORKDIR]

- Smoothness 0 (MatchGrade.md, section 12.7): Match Different Clip (Pitie) with
  Regrain on and Smoothness 0 renders exactly the frame that it renders with
  Regrain off, on a Source with a flat area and values above 1, so that the
  regraining's sRGB encode, clip and decode are bypassed too.
- The panel states (MatchGrade.md, section 1.1): the enabled and secret states
  of a node made by a script, at hostDemo's @dump-params checkpoints, follow
  the parameter values from the start. With MATCHGRADE_NX_COMPAT=1 in the
  environment (a build with the macro of that name), they follow
  MatchGrade-compat.md, section 2.17 instead: every parameter is enabled and
  visible until the first begin-edit action (hostDemo's @begin-edit), which
  sets the states, and they keep following every change after the end-edit
  action.

HOSTDEMO is openfx's hostDemo; PLUGIN_PATH holds Misc.ofx.bundle. Exits 1 if a
check fails. Needs only the Python standard library.
"""

import json
import os
import struct
import subprocess
import sys
import tempfile
import typing

PLUGIN = "net.sf.openfx.MatchGrade"
COMPAT = os.environ.get("MATCHGRADE_NX_COMPAT") == "1"
W, H = 64, 48

States = dict[str, tuple[bool, bool]]  # parameter: (enabled, secret)


def write_pfm(path: str, pixels: list[list[tuple[float, ...]]]) -> None:
    """Writes (H rows of W (r, g, b)) as a little-endian colour PFM, bottom row first."""
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1\n" % (W, H))
        for row in reversed(pixels):
            for rgb in row:
                f.write(struct.pack("<3f", *rgb))


def read_pfm(path: str) -> tuple[bytes, bytes]:
    """The raw float data of a PFM (any channel count), as bytes, and its header."""
    with open(path, "rb") as f:
        data = f.read()
    header_end = 0
    for _ in range(3):
        header_end = data.index(b"\n", header_end) + 1
    return data[:header_end], data[header_end:]


def floats(data: bytes) -> tuple[float, ...]:
    """The little-endian float32 values of data."""
    return struct.unpack("<%df" % (len(data) // 4), data)


def inputs(work: str) -> None:
    """A Source with a flat bar and values up to 1.6, and a different Target."""
    def src(x: int, y: int, c: int) -> float:
        if 16 <= y < 24:
            return (0.3, 0.4, 0.5)[c]  # the flat bar
        v = ((x * 7919 + y * 104729 + c * 4099) * 2654435761) % 1000003 / 1000003.0
        return 0.05 + 1.55 * v * v

    def tgt(x: int, y: int, c: int) -> float:
        v = ((x * 3571 + y * 6007 + c * 911) * 40503) % 999983 / 999983.0
        return 0.02 + 0.9 * v ** (1.0 + 0.3 * c)

    write_pfm(os.path.join(work, "src.pfm"),
              [[tuple(src(x, y, c) for c in range(3)) for x in range(W)] for y in range(H)])
    write_pfm(os.path.join(work, "tgt.pfm"),
              [[tuple(tgt(x, y, c) for c in range(3)) for x in range(W)] for y in range(H)])


def run(hostdemo: str, path: str, work: str, name: str, args: list[str]) -> tuple[bytes, dict[str, typing.Any]]:
    """Renders MatchGrade at t=0; returns (the RGB data of the left view, the report)."""
    out = os.path.join(work, name)
    cmd = [hostdemo, "-p", PLUGIN, "-c", "general", "-d", "float", "--format", "pfm", "--frames", "0",
           "-i", "Source=file:" + os.path.join(work, "src.pfm"),
           "-i", "Target=file:" + os.path.join(work, "tgt.pfm"),
           "-o", out, "--report", out + ".json"]
    for a in args:
        cmd += ["-s", a]
    env = dict(os.environ, OFX_PLUGIN_PATH=path)
    with open(out + ".log", "w", encoding="utf-8") as log:
        status = subprocess.run(cmd, env=env, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                timeout=600, check=False).returncode
    if status != 0:
        raise RuntimeError("%s: hostDemo exited %d (see %s.log)" % (name, status, out))
    with open(out + ".json", encoding="utf-8") as f:
        report = json.load(f)
    return read_pfm(out + ".0l.pfm")[1], report


PITIE = ["matchGradeTask=2", "addSourceRefFrame", "addTargetRefFrame", "analyzeRefFrames"]

# The panel checkpoints: the -s sequence, then per checkpoint the expected (enabled, secret) states
# of some parameters, those that the values set so far decide (MatchGrade.md, section 1.1).
FRESH = {  # a node made by a script: Match Graded Source, no reference frame, Transform 3D LUT
    "analyzeRefFrames": (False, False), "transform": (False, False), "analysisType": (True, False),
    "applyToMask": (True, True), "colorspace": (False, True), "pitieIterations": (True, True),
    "targetRefFrames": (True, True), "alignTargetToSource": (True, False), "slope": (False, True),
    "outfile": (False, False),
}
PITIE_TASK = {  # Match Different Clip (Pitie), no reference frame yet
    "analyzeRefFrames": (False, False), "analysisType": (False, False), "pitieIterations": (True, False),
    "pitieSmoothness": (True, False), "colorspace": (False, True), "targetRefFrames": (True, False),
    "alignTargetToSource": (True, True),
}
FRAMES = {"analyzeRefFrames": (True, False), "transform": (True, False), "colorspace": (True, True)}
DIFFERENT_CDL = {  # Match Different Clip, analysed, Transform CDL, Lock Power on
    "colorspace": (True, False), "pitieIterations": (True, True), "slope": (True, False),
    "power": (False, False), "lockPower": (True, False), "calculateCDL": (True, False),
    "outfile": (True, False), "mask": (True, False), "applyToMask": (True, True),
}
ALL_SHOWN = None  # every parameter enabled and visible, apart from FIXED
# the states that the descriptor fixes, in both builds: the hidden analysis storage, and the
# read-only displays
FIXED = {"analysis": (True, True), "cdlError": (False, False), "prelutUsed": (False, False)}


def panel_sequence() -> list[tuple[str, typing.Optional[States]]]:
    """[(-s token or None for a checkpoint, expected states)], for this build."""
    seq: list[tuple[str, typing.Optional[States]]] = []
    if COMPAT:
        seq += [("@dump-params", ALL_SHOWN)]
        seq += [("matchGradeTask=2", None), ("@dump-params", ALL_SHOWN)]
        seq += [("@begin-edit", None), ("@dump-params", PITIE_TASK)]
    else:
        seq += [("@dump-params", FRESH)]
        seq += [("matchGradeTask=2", None), ("@dump-params", PITIE_TASK)]
        seq += [("@begin-edit", None), ("@dump-params", PITIE_TASK)]
    seq += [("addSourceRefFrame", None), ("addTargetRefFrame", None), ("@dump-params", FRAMES)]
    seq += [("@end-edit", None)]
    # after the end-edit action, the states keep following (both builds)
    seq += [("matchGradeTask=1", None), ("analyzeRefFrames", None), ("transform=1", None), ("lockPower=1", None),
            ("@dump-params", DIFFERENT_CDL)]
    return seq


def check_panel(hostdemo: str, path: str, work: str, failures: list[str]) -> None:
    """The panel states at each checkpoint of panel_sequence() (MatchGrade.md, section 1.1)."""
    seq = panel_sequence()
    _, report = run(hostdemo, path, work, "panel", [t for t, _ in seq])
    checkpoints = report.get("paramCheckpoints") or []
    expected = [e for t, e in seq if t == "@dump-params"]
    if len(checkpoints) != len(expected):
        failures.append("panel: %d checkpoints, %d expected" % (len(checkpoints), len(expected)))
        return
    for i, (cp, exp) in enumerate(zip(checkpoints, expected)):
        params = cp["params"]
        if exp is None:  # ALL_SHOWN
            bad = sorted(n for n, s in params.items() if n not in FIXED and (not s["enabled"] or s["secret"]))
            bad += ["%s %s" % (n, (params[n]["enabled"], params[n]["secret"])) for n, s in sorted(FIXED.items())
                    if (params[n]["enabled"], params[n]["secret"]) != s]
            ok = not bad
            print("panel checkpoint %d (position %d): every parameter enabled and visible: %s"
                  % (i, cp["position"], "ok" if ok else "FAIL " + ", ".join(bad)))
        else:
            bad = ["%s %s (expected %s)" % (n, (params[n]["enabled"], params[n]["secret"]), s)
                   for n, s in sorted(exp.items()) if (params[n]["enabled"], params[n]["secret"]) != s]
            ok = not bad
            print("panel checkpoint %d (position %d): %d states: %s"
                  % (i, cp["position"], len(exp), "ok" if ok else "FAIL " + "; ".join(bad)))
        if not ok:
            failures.append("panel checkpoint %d" % i)
        interactive = seq.index(("@begin-edit", None)) < cp["position"] < seq.index(("@end-edit", None))
        if bool(cp["interactive"]) != interactive:
            failures.append("panel checkpoint %d: interactive %s" % (i, cp["interactive"]))


def check_smoothness0(hostdemo: str, path: str, work: str, failures: list[str]) -> None:
    """Regrain with Smoothness 0 renders the frame without Regrain, bit for bit (section 12.7)."""
    off, _ = run(hostdemo, path, work, "pitie", PITIE)
    zero, _ = run(hostdemo, path, work, "pitie_smooth0", PITIE + ["pitieRegrain=1", "pitieSmoothness=0"])
    one, _ = run(hostdemo, path, work, "pitie_smooth1", PITIE + ["pitieRegrain=1", "pitieSmoothness=1"])
    above = sum(1 for v in floats(off) if v > 1.0)
    same = zero == off
    print("smoothness 0: %s the render without Regrain (%d values above 1); smoothness 1: %s"
          % ("identical to" if same else "FAIL differs from", above, "regrained" if one != off else "FAIL unchanged"))
    if not same:
        failures.append("smoothness 0")
    if above == 0:
        failures.append("smoothness 0: the graded frame has no value above 1")
    if one == off:
        failures.append("smoothness 1: Regrain changes nothing")


def main(argv: list[str]) -> int:
    """Runs both checks; returns the exit status (1 if one fails)."""
    hostdemo, path = argv[1], argv[2]
    work = argv[3] if len(argv) > 3 else tempfile.mkdtemp(prefix="matchgrade_hostdemo.")
    os.makedirs(work, exist_ok=True)
    inputs(work)
    failures: list[str] = []
    print("build: %s" % ("compatibility (MATCHGRADE_NX_COMPAT=1)" if COMPAT else "default"))
    check_smoothness0(hostdemo, path, work, failures)
    check_panel(hostdemo, path, work, failures)
    if failures:
        print("FAILED: " + ", ".join(failures))
        return 1
    print("all checks pass")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
