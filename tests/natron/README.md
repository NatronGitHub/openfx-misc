# Natron-driven tests

These tests run openfx-misc plug-ins in Natron's headless renderer
(`NatronRenderer -t`), for what openfx's hostDemo cannot do:

- **Clip connections after the params:** Python `param.set()` changes a
  value as a project load restores it, and `connectInput()` then sends the
  clip's `instanceChanged` as a user edit. Some hosts load projects in that
  order (#460).
- **Parametric params**, which hostDemo has only with `--parametric`, which
  smoketest and rendertest do not pass yet (#569).

The cases:

- `regression/cases.py` (one past bug each): a restored Premult, and the
  restored R, G, B, A of Clamp and ClipTest, are kept when Source is
  connected later (#460); the output frame range of Retime 2 at constant
  and animated speeds, with Reverse input and for a one-frame input, and of
  Retime 1 (#524); ColorLookup with A unchecked premultiplies the colour by
  the source's alpha (#271); HistEQCImg's Mode Input Range equalizes over the
  range of the finite values, with a NaN or infinite value in the image
  (hostDemo inputs must be finite); STMap and IDistort read U and V from a
  layer other than the color layer (#603).
- `functional/cases.py` (a behaviour each):
  - a new node still takes Premult and R, G, B, A from its first input (#462);
  - each of the R, G, B, A checkboxes of ColorLookup, and of the R, G, B
    checkboxes of HueCorrect, changes only its channel (#462);
  - the curves of ColorLookup, HueCorrect and HueKeyer (#317);
  - Retime 2, Timing set to Input frame: Input frame, if never set, is keyed
    to the identity over the input frame range (the project's for a
    one-frame or disconnected input), and one already set is kept (#598);
  - CopyOFX with layers: a channel of another layer of A into the alpha, Layer
    Copy Layer, a channel of A into another layer of B, Inject into mask.a, and
    the mask channel picked by Natron's channel selector of the Mask input.
  - HueShiftOFX: Inject into mask.a (from the Mask input, from Mask From
    Input, and without a mask), and Mask From Input by a channel of another
    layer of the input.

The pixel values are read with ImageStatistics (Analyze Frame), so no writer
plug-in and no OpenColorIO configuration are needed.

The driver:

- `natronlib.py`: the helpers of the cases, and the list of all the cases.
- `natronrun.py`: the `-t` script; it runs the case named by
  `$NATRON_MISC_CASE` and exits with 0 (pass), 77 (skip), 78 (an expected
  failure) or 1 (fail).
- `test_natron.py`, `conftest.py`, `pytest.ini`: the pytest suite, one
  NatronRenderer process per case.

A case whose plug-in is not loaded (the Templates bundle needs
`-DBUILD_TEMPLATES=ON`) is skipped; with `--no-skip`, every skip is a failure.
A case that a known Natron bug breaks is a strict expected failure on a
Natron that has the bug, found by a probe of the behaviour, and a plain test
otherwise: `functional/channels_fresh` before Natron's fix of 2026-12-03.

## Requirements

- An openfx-misc install: `cmake --install build --prefix PREFIX`.
  `PREFIX/OFX/Plugins` is Natron's `OFX_PLUGIN_PATH`. Natron must not also
  load another copy of the same bundles: remove them from a Natron package
  (`Plugins/OFX/Natron/*.ofx.bundle`).
- A NatronRenderer of Natron RB-2.6 (2.6 or later), e.g. the Linux package
  of Natron's `natron_testing` release, or a build.
- pytest.

## Running

    pytest tests/natron --natron NATRONRENDERER --ofx-prefix PREFIX [--no-skip] [-k Clamp]

`--natron` defaults to `$NATRON_RENDERER` and `--ofx-prefix` to
`$OFX_PREFIX`; without them, every test is skipped (fails with `--no-skip`).
`$NATRON_WRAPPER` is a command that runs NatronRenderer, e.g. a debugger
script that prints a backtrace on a crash. A case that takes more than 60 s
(`$NATRON_MISC_CASE_TIMEOUT`) is stopped with SIGTERM. Test ids are the case
names, e.g. `regression/premult_restored/net.sf.openfx.Quantize`.

To run one case by hand:

    NATRON_MISC_CASE=functional/hue_keyer_amount OFX_PLUGIN_PATH=PREFIX/OFX/Plugins \
      NatronRenderer --no-settings -t tests/natron/natronrun.py < /dev/null

## CI

The Ubuntu job of `ci.yml` runs the suite with `--no-skip` on its install,
with the Linux NatronRenderer of Natron's `natron_testing` release
(`Natron-RB-2.6-Linux-x86_64.tar.xz`, checked against its SHA-256), from
which it removes the bundled plug-ins.
