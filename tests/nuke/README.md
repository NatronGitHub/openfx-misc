# Compatibility tests

These tests render small synthetic images through openfx-misc plug-ins
(with openfx's hostDemo) and through the nodes of the same name in Foundry's
Nuke, and compare the pixels. They are local tests: CI does not run them,
and they are separate from openfx-misc's own tests (`.github/tools`).

- `cases/`: the cases (one test each), one module per plug-in,
  `cases/<Plugin>.py` (`<Plugin>` as in the test ids, e.g. `Merge.py`,
  `BlurCImg.py`), with its `CASES`, its known differences (`KNOWN`) and the
  images that only it uses; the shared images, helpers and constants are in
  `cases/common.py` (its docstring gives the format of the images and the
  cases), and `cases/__init__.py` gathers the modules (`import cases`:
  `cases.CASES`, `cases.ISSUES`, `cases.IMAGES`...).
- `menu_classes.txt`: the node classes that Nuke's menus create, written
  by `menu_classes.py` in Nuke (`nuke --nc --safe --nukex -t
  tests/nuke/menu_classes.py`, from the toolbar script that Nuke ships;
  re-run it when Nuke is upgraded). A case tests the node that the menu
  creates (a wrapper, a gizmo, the latest version of a node):
  `cases/__init__.py` fails, without Nuke, on a case whose class is not in
  the list, unless `NOT_MENU_CLASSES` of `cases/common.py` allows the
  class for the case's module, with its reason (the bare DirBlur and
  EdgeDetect ops, which our bare plug-ins are tested against, and Fill,
  which Nuke creates by name only); an entry there that the menu creates,
  or that no case of its module uses, also fails.
- `harness.py`: the Nuke and hostDemo runners, PFM files and comparison.
  The node classes that only NukeX has (`NUKEX_NODE_CLASSES`: MatchGrade)
  run in a NukeX session (`--nukex`), which Nuke Non-Commercial includes.
- `test_compatibility.py`, `conftest.py`, `pytest.ini`: the pytest suite.
- `test_param_order.py`: for each plug-in with cases, its parameters must
  be in the same relative order as the knobs of the Nuke node (maintainer
  rule, 2026-11-24); name differences are mapped in the module of the
  plug-in (`PARAM_NAMES`, and `PARAM_EXCLUDED`, `PARAM_KNOWN`), those of
  all plug-ins in the test (`COMMON_NAMES`).
- `test_param_ranges.py`: for the same plug-ins, the type and display
  range of each numeric parameter must be those of its Nuke knob, and a
  value outside the knob's slider must render as in Nuke: used, clamped or
  reset to the default (maintainer rule, 2026-12-08). Its hard range
  follows what Nuke renders beyond the slider on each side (maintainer
  rule, 2026-12-14): unbounded where the value is used, bounded at the
  slider's end where Nuke clamps it, resets it, or fails at an exact bound
  (`REFERENCE_SIDES`, which the render test checks; a side that no probe
  case can tell is recorded as insensitive, counts as used and has its
  reason in the test). It uses the name
  mapping of `test_param_order.py`, and one Nuke process per plug-in for
  the renders.
- `test_matchgrade_panel.py`: MatchGrade's panel states (enabled and
  visible) of a node made by a script, against the reference's, and after
  its panel was opened, against the states recorded on the reference's
  interface (`PANEL_OPENED` in `cases/MatchGrade.py`).
- `test_generatelut.py`: GenerateLUT's LUT files (.cube and .csp), made
  from the reference's CMSTestPattern run through a colour correction,
  then applied by the reference's OCIOFileTransform to a test image: the
  result must be that of the correction (the reference's own GenerateLUT
  is not available in a Non-Commercial session).
- `test_sampler.py`: Sampler's curves against the reference's, which it
  fills only on its interface: `sampler/measure_reference.py` measured them
  there once (its docstring says how to run it again), into
  `sampler/reference.json`; the test builds the same inputs in NumPy and
  runs the plug-in through openfx's `ofxh` Python module (configure with
  `-DOFX_PYTHON_BINDINGS=ON` and put `<build>/openfx/HostSupport/python` on
  `PYTHONPATH`), without Nuke; it is skipped without `ofxh`. Its functional
  cases, with no reference, cover the integer depths, Alpha inputs, an
  infinite region of definition and a refused fetch.
- `test_gridwarp_host.py`: GridWarp on the same `ofxh` host, without a
  reference: what hostDemo can't run (the transition context, draft tiles
  whose inputs are cropped to the region of interest) and a few render
  rules (a mask without an image, Output Destination, Morph with Mix 0);
  skipped without `ofxh`.
- `test_shadertoy_host.py`: Shadertoy on the same `ofxh` host, without a
  reference: instances whose Shader Language and Source change between the
  renders, rendered in turn, with OpenGL (and on the CPU with the OSMesa
  Shadertoy), and the host's OpenGL state before and after a render
  (`host_gl_state.py`); skipped without `ofxh` or an OpenGL context.
- `test_cimg_gpu_message.py`: on the same `ofxh` host, without a reference: a
  good render of a CImg filter clears the error of an earlier one, on the CPU
  and with each GPU API that `ofxh` was built with; skipped without `ofxh`.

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
`case()`, or `(name, twin)` in the `KNOWN` of the plug-in's module):
- `twin(outliers, outlier_tolerance)`: up to `outliers` pixels may be past
  the tolerance, each within `outlier_tolerance`; a NaN or an infinite
  difference never passes. `outliers` is the count of pixels past the
  tolerance in the expected failure's message plus max(2, 1 % of it,
  rounded up), for rounding noise, but at most every pixel but one, and
  with no margin where every compared pixel of the differing frames already
  differs (FrameRange 10-20: frames 5 and 25 differ on all their pixels, so
  any extra pixel would be a regression of frame 15);
  `outlier_tolerance` is the largest difference plus the tolerance,
  rounded up to two significant digits.
- `value_twin(tolerance)`, where every compared pixel differs: that bound
  as the tolerance, when it is under about a tenth of the range of the
  values.
- `stats_twin(mean=..., std=...)`, for a statistics case (`"compare":
  "stats"`, Noise, Dither): a bound for each statistic that differs, 1.05
  times the ratio of its difference to its allowed difference (the
  "ratio" of that statistic in the expected failure's message), rounded
  up to two significant digits; the other statistics, and a histogram's
  comparison, stay at the case's tolerance, so that a statistic that
  agrees still fails if it starts to differ. A statistics case's twin is
  always a `stats_twin`.
- `{"nuke_inf_finite": True}`, where the reference gives an infinite value
  and ours a finite one by design (Log2Lin): those count as equal, a NaN
  still fails.
- `quality_twin(max, mean)`, for a case of few samples judged by its
  distance to the converged render (`quality`, DirBlur): larger quality
  tolerances, in max and in mean, each 1.05 times the measured excess of
  ours over the reference's distance, rounded up to two significant
  digits, or 1e-5 where ours is not farther; or
  `dict(twin(...), quality=None)`, which compares it equal to the reference
  at the same sample count instead, where a flat image would pass the
  quality check at the measured distances.
- `{"frames": ..., "ofx_times": ...}`, where ours shows a known other
  frame (TimeWarp outside the input range: ours holds the end keys): the
  reference's frames that ours must match, at the standard tolerance.
- `{"region": (x1, y1, x2, y2)}`, where the difference is confined to
  pixels that a region can leave out (a column or a row): the other pixels,
  at the standard tolerance.
- a list of twins, where one alone can't bound every pixel (a region
  that leaves out a column, and a bound on that column alone): the cases
  `<name>, bound`, `<name>, bound 2`, ...
- `None` (no twin) where every pixel differs by more than that; the note
  says why it differs and that all N pixels do.

Each twin runs right after its case. A twin that changes only how the
renders are compared (a tolerance, outliers, `nuke_inf_finite`, a
`stats_twin` or a `quality_twin`) reuses the renders of its case instead
of making them again; one that changes the frames, the times or the region
renders its own. A twin that doesn't run right after its case (a `-k`
that leaves out its case, or another pytest-xdist worker) renders its own
too.

Every known difference has a twin, whatever its cause (a reference
defect, a difference by design, an open issue), except those where every
pixel differs by more than a tight bound (`None`). A change that moves a
difference updates its twin.

## Adding cases

Add the cases of a plug-in to its module, `cases/<Plugin>.py`, and its
known differences to the `KNOWN` of that module, with the titles of their
issues in its `ISSUES` (an issue of several plug-ins has its title in
`cases/common.py`). `<Plugin>` is the name of the plug-in in the test ids:
the last part of its identifier, without a final `Plugin`, with a `CImg`
prefix moved to the end, and with a capital first letter
(`net.sf.openfx.MergePlugin`: `Merge.py`, `net.sf.cimg.CImgBlur`:
`BlurCImg.py`). For a plug-in that has none, create the module
(`CASES = []`, then the cases): the modules are found by their names. A
module holds only the cases of its plug-in, except a loop over several
plug-ins, whose other plug-ins it lists in `OTHER_PLUGINS`; `cases/__init__.py`
checks it. An image or a helper that only that plug-in uses goes in its
module (images: `IMAGES["name"] = ...`); one that several plug-ins use goes
in `cases/common.py`. Every image, whichever module defines it, has a
self-test in `cases/NoOp.py`: a `NoOp/noop <image>` case checks that both
sides give the same pixels (an image with a Python function, `"py"`, or a
hostDemo `solid:` input), or, for a hostDemo `rod:` input, the same region
of definition (`compare="rod"`). The images of hostDemo's default pattern
(`frame`, `views`, `views_n`) have cases of their own in `NoOp.py`, and
collection stops at an image that no NoOp case takes as its input.
The tests of a plug-in run in the order of its
`CASES`, the plug-ins in the order of their module names.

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
- pytest, with numpy and OpenImageIO for the Grain statistics cases
  (MacPorts: `/opt/local/bin/pytest-3.14`, from py314-pytest, py314-numpy
  and py314-openimageio; MacPorts has no py311-openimageio). pytest-xdist is
  optional; two Non-Commercial sessions can run at the same time, so
  `-n 2` works (do not use more).

## Running

    pytest tests/nuke --ofx-prefix PREFIX [--nuke NUKE] [--keep DIR] [-k Merge]

`--ofx-prefix` defaults to `$OFX_PREFIX` and `--nuke` to `$NUKE`;
`$HOSTDEMO` (with `$HOSTDEMO_REAL`) runs hostDemo through a wrapper.
Test ids are `<plug-in>/<case>`, e.g. `Merge/over alpha outside 0-1`:
`-k Merge` selects one plug-in. `--keep DIR` keeps the scripts, logs and
images of each case for inspection.

Each compatibility mode is set by an environment variable, for a build with
the matching define; the whole suite still runs, and the variable adapts the
tests it lists to that build:

- `ADDMIX_NK_COMPAT=1`: the AddMix cases, for an AddMix built with
  `-DADDMIX_NK_COMPAT` (see `cases/AddMix.py`).
- `SCREENKEYER_KL_COMPAT=1`: the ScreenKeyer cases and range probes, for a
  ScreenKeyer built with `-DSCREENKEYER_KL_COMPAT`; its spatial-size cases
  also render the reference at a pixel aspect ratio of 16/15 (see
  `cases/ScreenKeyer.py`).
- `GODRAYS_NK_COMPAT=1`: the GodRays cases and range probes, for a GodRays
  built with `-DGODRAYS_NK_COMPAT` (see `cases/GodRays.py`).
- `MATCHGRADE_NX_COMPAT=1`: the MatchGrade cases, range probes and panel
  test, for a MatchGrade built with `-DMATCHGRADE_NX_COMPAT` (see
  `cases/MatchGrade.py` and `test_matchgrade_panel.py`).
- `ROLLOFFCONTRAST_NK_COMPAT=1`: the RolloffContrast cases and range probes,
  for a RolloffContrast built with `-DROLLOFFCONTRAST_NK_COMPAT` (see
  `cases/RolloffContrast.py`).
- `SAMPLER_NK_COMPAT=1`: `test_sampler.py`, for a Sampler built with
  `-DSAMPLER_NK_COMPAT` (see its docstring).
- `ZDEFOCUS_NK_COMPAT=1`: the ZDefocusCImg cases and range probes, for a
  ZDefocusCImg built with `-DZDEFOCUS_NK_COMPAT` (see `cases/ZDefocusCImg.py`).
- `GLINT_NK_COMPAT=1`: the Glint cases and range probes, for a Glint built
  with `-DGLINT_NK_COMPAT` (see `cases/Glint.py`).
- `FLARE_NK_COMPAT=1`: the Flare cases, for a Flare built with
  `-DFLARE_NK_COMPAT` (see `cases/Flare.py`).
