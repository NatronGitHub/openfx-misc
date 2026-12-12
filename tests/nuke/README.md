# Compatibility tests

These tests render small synthetic images through openfx-misc plug-ins
(with openfx's hostDemo) and through the nodes of the same name in Foundry's
Nuke, and compare the pixels. They are local tests: CI does not run them,
and they are separate from openfx-misc's own tests (`.github/tools`).

- `cases.py`: the input images and the cases (one test each).
- `harness.py`: the Nuke and hostDemo runners, PFM files and comparison.
- `test_compatibility.py`, `conftest.py`, `pytest.ini`: the pytest suite.
- `test_param_order.py`: for each plug-in with cases, its parameters must
  be in the same relative order as the knobs of the Nuke node (maintainer
  rule, 2026-11-24); name differences are mapped in the test.

A case that matches is a plain test. A known difference is a strict
expected failure whose reason is the GitHub issue that records it (label
`compatibility`); a test that starts to match fails, so update the case. A
plug-in that is not in the install (e.g. a Debug-only one) is skipped.
Only the latest version of each plug-in is tested for parity: no case for
an older major version or an obsolete plug-in. A PR that fixes a known
difference removes its `known=` and its twin in the same PR and runs
`pytest tests/nuke -k <plug-in>`.

Each known difference also has a passing twin, the case `<name>, bound`,
so that an accepted difference that grows or spreads still fails. The
twin is the same case with its `twin` keys (`known=..., twin=...` in
`case()`, or `(name, twin)` in `KNOWN`):
- `twin(outliers, outlier_tolerance)`: up to `outliers` pixels may be past
  the tolerance, each within `outlier_tolerance`; a NaN or an infinite
  difference never passes. `outliers` is the count of pixels past the
  tolerance in the expected failure's message plus max(2, 1 % of it,
  rounded up), for rounding noise, but at most every pixel but one;
  `outlier_tolerance` is the largest difference plus the tolerance,
  rounded up to two significant digits.
- `value_twin(tolerance)`, where every compared pixel differs: that bound
  as the tolerance, when it is under about a tenth of the range of the
  values.
- `{"nuke_inf_finite": True}`, where the reference gives an infinite value
  and ours a finite one by design (Log2Lin): those count as equal, a NaN
  still fails.
- `{"frames": ..., "ofx_times": ...}`, where ours shows a known other
  frame (TimeWarp outside the input range: ours holds the end keys): the
  reference's frames that ours must match, at the standard tolerance.
- `None` (no twin) where every pixel differs by more than that; the note
  says why it differs and that all N pixels do.

Every known difference has a twin, whatever its cause (a reference
defect, a difference by design, an open issue), except those where every
pixel differs by more than a tight bound (`None`). A change that moves a
difference updates its twin.

## Requirements

- An openfx-misc install with hostDemo: configure with
  `-DOFX_BUILD_HOSTDEMO=ON`, then `cmake --install build --prefix PREFIX`.
- Nuke (the newest `/Applications/Nuke*/Nuke*.app` is found, or `--nuke`).
  A Nuke Non-Commercial licence is enough once you are signed in: the tests
  run `nuke --nc --safe -t`, one process per case, because a Non-Commercial
  session allows only 10 node objects. `--safe` skips your `~/.nuke` and
  `$NUKE_PATH` init files, so the reference gets only Nuke's own knob
  defaults (`plugins/knobdefaults.py`). Without a working Nuke, the whole
  session is skipped.
- pytest (MacPorts: `/opt/local/bin/pytest-3.11`). pytest-xdist is
  optional; two Non-Commercial sessions can run at the same time, so
  `-n 2` works (do not use more).

## Running

    pytest tests/nuke --ofx-prefix PREFIX [--nuke NUKE] [--keep DIR] [-k Merge]

`--ofx-prefix` defaults to `$OFX_PREFIX` and `--nuke` to `$NUKE`;
`$HOSTDEMO` (with `$HOSTDEMO_REAL`) runs hostDemo through a wrapper.
Test ids are `<plug-in>/<case>`, e.g. `Merge/over alpha outside 0-1`:
`-k Merge` selects one plug-in. `--keep DIR` keeps the scripts, logs and
images of each case for inspection.
