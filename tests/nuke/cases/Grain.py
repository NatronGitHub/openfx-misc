"""The compatibility cases of Grain (net.sf.openfx.GrainPlugin).

The reference's menu creates Grain2, a group: per channel, a Noise node
(two octaves of fBm, gamma 1, z offset frame + k seed + irregularity / 2,
X and Y rotations of 45 irregularity degrees), then a MergeExpression
max(minimum, c + (2 A - 1) (c intensity + black)), mixed with the input by
its alpha (Apply Only Through Alpha). A grain can't match pixel for pixel
(the noise's hash differs), so the cases compare the statistics of the
grain, the output minus a flat input ("grain", see grain.py): its
histogram and power spectrum, per channel, level and seed, and where a
case tests them, its autocorrelation at given lags and the correlation of
the grain of two frames or two seeds.

Grain reproduces the reference's behaviour exactly, including the repeats
of its 16-cell z period (maintainer decision of 2026-12-14, an exception
for Grain only): at irregularity 0, frame f and f + 16 give the same
grain, and so do seeds 16 apart, and consecutive frames anticorrelate; at
irregularity 2, the grain repeats every 16 sizes along y. Cases check
these behaviours.

Sizes: hostDemo's project has a pixel aspect ratio of 768 / 720; Grain's
sizes are canonical (the width counts the PAR, as every position of the
plug-ins), the reference's in pixels (its Noise ignores the PAR,
measured), so a reference width w is cx(w) here, and the reference side
of a case at Grain's defaults or presets gets w / PAR, as a converted
graph would.
"""

from cases.common import PAR, case, cx, ofx_id

CASES = []

GRAIN = ofx_id("GrainPlugin")

_CHANNELS = ("red", "green", "blue")

# Grain's param of each reference knob of a channel ("%s": red, green, blue)
_CHANNEL_PARAMS = {"%s_size": "%sSize", "%s_i": "%sIrregularity",
                   "%s_m": "%sIntensity"}

# The reference's defaults, and its presets (from its Presets menu), as
# (sizes, irregularities, intensities) of red, green and blue.
_DEFAULTS = ((3.3, 2.9, 2.5), (.6, .6, .6), (.416, .46, .85))
_PRESETS = [
    ("Kodak 5248", ((3.30, 2.90, 2.5), (.60, .60, .60), (.42, .46, .85))),
    ("Kodak 5279", ((2.70, 2.60, 2.40), (1., .76, .65), (.37, .60, 1.65))),
    ("Kodak FX214", ((1.87, 2.60, 2.44), (1., .76, .79), (.41, .60, 1.80))),
    ("Kodak GT5274", ((.04, .10, .90), (.90, .76, .81), (.49, .50, 1.55))),
    ("Kodak 5217", ((.23, 1.20, 1.40), (.60, .86, .60), (.48, .42, .87))),
    ("Kodak 5218", ((.10, 1.60, 1.91), (.60, .86, .73), (.38, .17, .87))),
]

LEVELS = (.1, .25, .5, 1.)

# the param cases: fewer levels (the scaling by the level is checked by the
# defaults and the presets)
_LEVELS2 = (.25, 1.)


def _size(value):
    """A size knob value as (w, h)."""
    return tuple(value) if isinstance(value, (list, tuple)) else (value,
                                                                  value)


def _params(knobs):
    """Grain's params from the reference's knobs (sizes in pixels)."""
    params = {}
    for knob, value in knobs.items():
        name = knob.split("_")[0]
        channel_knob = knob.replace(name, "%s", 1)
        if name in _CHANNELS and channel_knob in _CHANNEL_PARAMS:
            param = _CHANNEL_PARAMS[channel_knob] % name
            if channel_knob == "%s_size":
                w, h = _size(value)
                value = [cx(w), h]
            params[param] = value
        elif knob in ("black", "minimum"):
            params[knob] = list(value) if isinstance(value, list) else \
                [value] * 3
        elif knob == "maskgrain":
            params["maskGrain"] = int(value)
        elif knob == "maskinvert":
            params["maskInvert"] = int(value)
        else:
            raise ValueError("no Grain param for the knob %s" % knob)
    return params


def _knobs(values, black=None):
    """The reference's knobs of (sizes, irregularities, intensities), with
    the sizes of Grain's canonical values (w / PAR in pixels)."""
    sizes, irregularities, intensities = values
    knobs = {}
    for c, size, i, m in zip(_CHANNELS, sizes, irregularities, intensities):
        knobs["%s_size" % c] = [size / PAR, size]
        knobs["%s_i" % c] = i
        knobs["%s_m" % c] = m
    if black is not None:
        knobs["black"] = black
    return knobs


def _grain(name, knobs, params=None, levels=_LEVELS2, **grain):
    """A Grain case: the reference's knobs, and Grain's params (by default
    those of the knobs, sizes in pixels)."""
    return case("Grain2 " + name, ("Grain2", knobs),
                (GRAIN, _params(knobs) if params is None else params),
                compare="grain", tolerance=1., channels="rgb",
                grain=dict(grain, levels=levels))


def _same(knobs):
    """The defaults' knobs plus knobs, sizes in pixels (cx() applied in
    Grain's params by _params)."""
    return dict(_knobs(_DEFAULTS), **knobs)


CASES += [
    # the defaults (Grain's canonical sizes: the reference's w / PAR)
    _grain("defaults", _knobs(_DEFAULTS), {}, levels=LEVELS),
]

# the presets, through Grain's Presets menu (hostDemo sets it as a user
# edit, after Black): it sets the sizes, the irregularities, the
# intensities and Black (to 0)
CASES += [
    _grain("preset %s" % label, _knobs(values, black=0.),
           {"black": [.1, .1, .1], "presets": index}, levels=LEVELS)
    for index, (label, values) in enumerate(_PRESETS)
]

CASES += [
    # the sizes: anisotropic, one octave (2 pixels or less), negative
    # (mirrored)
    _grain("sizes (10, 4), 1.5, -3",
           _same({"red_size": [10., 4.], "green_size": 1.5,
                  "blue_size": -3.})),
    # size 0: no grain
    _grain("green size 0", _same({"green_size": 0.})),
    # the irregularities: the plane through the lattice and its z offset
    _grain("irregularity 0", _same({"red_i": 0., "green_i": 0.,
                                    "blue_i": 0.})),
    _grain("irregularities 0.3, 1, 1.5", _same({"red_i": .3, "green_i": 1.,
                                                "blue_i": 1.5})),
    _grain("irregularity 2", _same({"red_i": 2., "green_i": 2.,
                                    "blue_i": 2.})),
    # the intensities, also beyond 1 and negative
    _grain("intensities 0.2, 1, 2", _same({"red_m": .2, "green_m": 1.,
                                           "blue_m": 2.})),
    _grain("intensity -0.4", _same({"red_m": -.4, "green_m": -.4,
                                    "blue_m": -.4})),
    # Black adds grain everywhere, also at level 0, where Minimum (0) clips
    # it
    _grain("black 0.02, 0.05, 0.1", _same({"black": [.02, .05, .1]}),
           levels=(0., .5)),
    # Minimum clips the low values (a fifth of the grain at level 0.1)
    _grain("minimum 0.09, 0.08, 0.07", _same({"minimum": [.09, .08, .07]}),
           levels=(.1, .5)),
    # beyond the sliders, the sides that the cases above don't reach
    # (test_param_ranges.py's NO_PROBE_CASE): Size above 100 (along x,
    # where the lag shows it: at 100, the case fails), Irregularity below 0
    # (at 0 or at its default, the case fails), Black below 0 and above 1
    # (at 0 and 1, or at the default 0, it fails), Minimum below 0 (at
    # level 0 and Black 0.1, where it clips the grain at -0.05; at 0, it
    # fails)
    _grain("red size (300, 3), lag 100",
           _same({"red_size": [300., 3.]}), lags=((100, 0),)),
    _grain("irregularity -0.5", _same({"red_i": -.5, "green_i": -.5,
                                       "blue_i": -.5})),
    _grain("black -0.05, 1.5, 0.1", _same({"black": [-.05, 1.5, .1]}),
           levels=(0., .5)),
    _grain("minimum -0.05, black 0.1", _same({"black": .1,
                                              "minimum": -.05}),
           levels=(0., .5)),
    # the alpha mix: alpha 0.5, inverted, 0, and 2 (clamped to 1); off
    _grain("alpha 0.5", _same({}), alpha=.5),
    _grain("alpha 0.5, maskinvert", _same({"maskinvert": True}), alpha=.5),
    _grain("alpha 0", _same({}), alpha=0.),
    _grain("alpha 0, maskgrain off", _same({"maskgrain": False}), alpha=0.),
    _grain("alpha 2", _same({}), alpha=2.),
    # no alpha: an error with Apply Only Through Alpha, grain without it
    _grain("rgb input", _same({}), rgb=True, fails=True),
    _grain("rgb input, maskgrain off", _same({"maskgrain": False}),
           rgb=True),
]

# The repeats of the 16-cell z period (reproduced, see above), and their
# absence at the presets' irregularities.
CASES += [
    # frame f + 16 is frame f, consecutive frames anticorrelate
    _grain("irregularity 0, frames 1, 2, 17",
           _same({"red_i": 0., "green_i": 0., "blue_i": 0.}), levels=(.5,),
           frames=(1, 2, 17), frame_pairs=((1, 17), (1, 2))),
    # seeds 16 apart give the same grain (7 and 23: a correlation of at least
    # grainstats.REPEAT on each side); 7 and 1000 are 993 apart, 1, 2 and 3 modulo
    # 16 in red, green and blue: neighbouring planes, whose correlation is
    # compared over three frames (three samples of each lattice)
    _grain("irregularity 0, seeds 7, 23, 1000",
           _same({"red_i": 0., "green_i": 0., "blue_i": 0.}), levels=(.5,),
           seeds=(7, 23, 1000), frames=(1, 2, 3), seed_pairs=((7, 1000),),
           seed_repeats=((7, 23),)),
    # the default irregularity hides the repeats
    _grain("defaults, frames 1, 2, 17", _knobs(_DEFAULTS), {},
           levels=(.5,), frames=(1, 2, 17), frame_pairs=((1, 17), (1, 2))),
    # irregularity 2 repeats every 16 sizes along y (64 pixels at size 4),
    # not along x; the plane's normal is then the lattice's x axis, so that
    # frames 1 and 2 are neighbouring planes (the z offset turns with the
    # plane)
    _grain("irregularity 2, size 4, lags",
           _same({"red_i": 2., "green_i": 2., "blue_i": 2.,
                  "red_size": 4., "green_size": 4., "blue_size": 4.}),
           levels=(.5,), lags=((0, 64), (64, 0), (0, 32)), frames=(1, 2),
           frame_pairs=((1, 2),)),
]

# Grain's params and the reference's knobs, where they differ by more than
# case and "_" (test_param_order.py)
PARAM_NAMES = dict(
    {"%sIrregularity" % c: "%s_i" % c for c in _CHANNELS},
    **{"%sIntensity" % c: "%s_m" % c for c in _CHANNELS},
    maskInvert="maskinvert")
