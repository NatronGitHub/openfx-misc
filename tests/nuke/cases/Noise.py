"""The compatibility cases of Noise (net.sf.openfx.NoisePlugin)."""

import math

from cases.common import (DOCUMENTED, GEN, PAR, PARAM_OUTPUT, Script, case,
                          cx, ofx_id, stats_twin, twin)

CASES = []

# Noise (#566): the pattern can't match pixel for pixel (the lattice hash
# differs), so the cases compare the statistics of the value ("stats", see
# harness.STATS_TOLERANCE): its mean, std, skew and kurtosis, and its
# autocorrelation at "lag" pixels along x and y, over "samples" renders, each
# one translated far away. The size is small where the case doesn't test it,
# so that each render has many lattice cells. Translate and Center only move
# the pattern (they are checked by the rendertest golden values).
NOISE = ofx_id("NoisePlugin")

# Nuke knob -> OFX param, where they differ; size and scale are 2D.
_NOISE_PARAMS = {"size": "noiseSize", "rotate": "transformRotate",
                 "scale": "transformScale", "skewX": "transformSkewX",
                 "skewY": "transformSkewY", "skew_order": "transformSkewOrder",
                 "center": "transformCenter",
                 "invert_matrix": "invertMatrix"}


# The reference's Noise repeats every 16 lattice cells along z (hidden by its
# default rotation); NoiseOFX's lattice is aperiodic unless Period says
# otherwise, so the stats cases set Period (0, 0, 16), as a converted graph
# does.
_NOISE_PERIOD = [0, 0, 16]


def _noise(name, knobs, params, samples=16, lag=8, nuke_par=None,
           **stats):
    """A Noise stats case (knobs: the Nuke knobs, params: the OFX ones).

    nuke_par: the pixel aspect ratio of the reference's format, if not
    hostDemo's (cases.PAR).
    """
    params = dict({"period": _NOISE_PERIOD}, **params)
    extra = {} if nuke_par is None else {"nuke_par": nuke_par}
    return case("Noise " + name, ("Noise", knobs), (NOISE, params),
                compare="stats", channels="rgba", tolerance=1.,
                stats=dict(stats, samples=samples, lag=lag), **extra)


def _noise_same(name, knobs, **kwargs):
    """A Noise stats case whose OFX params have the Nuke knob names.

    hostDemo takes the booleans as 0 or 1. NoiseOFX's size and center are
    canonical and the reference's are in pixels: their x is multiplied by
    the PAR, so that both have the same cells. Rotate and the skews are the
    same on both sides: the reference applies them in canonical
    coordinates too (see the "PAR 2" cases).
    """
    params = {_NOISE_PARAMS.get(k, k): int(v) if isinstance(v, bool) else v
              for k, v in knobs.items()}
    for knob in ("size", "center"):
        if knob in knobs:
            params[_NOISE_PARAMS[knob]] = [cx(knobs[knob][0]),
                                           knobs[knob][1]]
    return _noise(name, knobs, params, **kwargs)


CASES += [
    # the defaults: size 350 has few cells per render, so more renders
    _noise("defaults", {}, {}, samples=64, lag=64),
    # NoiseOFX's default Period, 0 (aperiodic, the hashed lattice): at the
    # defaults (size 350, few cells per render) its statistics are within
    # the tolerance; at size 50 the difference shows (a known difference)
    _noise("defaults, Period 0", {}, {"period": [0, 0, 0]}, samples=64,
           lag=64),
    _noise("size 50, Period 0", {"size": [50, 50]},
           {"noiseSize": [cx(50), 50], "period": [0, 0, 0]}, lag=16),
    _noise_same("size 50", {"size": [50, 50]}, lag=16),
    _noise_same("type turbulence, size 50", {"type": 1, "size": [50, 50]},
                lag=16),
    _noise_same("size (20, 80), anisotropic", {"size": [20, 80]}, lag=16),
    _noise_same("size (-30, -30)", {"size": [-30, -30]}, lag=16),
    _noise_same("octaves 1, size 50", {"octaves": 1, "size": [50, 50]},
                lag=16),
    _noise_same("octaves 4, size 50", {"octaves": 4, "size": [50, 50]},
                lag=16),
    # 0 octaves are one octave
    _noise_same("octaves 0, size 50", {"octaves": 0, "size": [50, 50]},
                lag=16),
    # Nyquist: size 5 keeps 3 octaves of 10 (on), all 10 (off)
    _noise_same("size 5, Nyquist on", {"size": [5, 5]}, lag=2),
    _noise_same("size 5, Nyquist off", {"size": [5, 5], "nyquist": False},
                lag=2),
    # at the limit: size 4 keeps 2 octaves (octave 2 would be 0.5 cell/px)
    _noise_same("size 4, Nyquist at the limit", {"size": [4, 4]}, lag=2),
    # the cells per pixel along the pixel axis where they are fewest: 3
    # octaves for size (5, 50) rotated 45 degrees, 6 without the rotation
    _noise_same("size (5, 50), Nyquist", {"size": [5, 50]}, lag=2),
    _noise_same("size (5, 50) rotate 45, Nyquist",
                {"size": [5, 50], "rotate": 45}, lag=2),
    # the transform scale counts: 4 octaves for size 50 scale 0.2
    _noise_same("size 50 scale 0.2, Nyquist", {"size": [50, 50],
                                                "scale": [.2, .2]}, lag=2),
    _noise_same("lacunarity 3, size 50", {"lacunarity": 3., "size": [50, 50]},
                lag=16),
    _noise_same("lacunarity 1.5, gain 0.7, size 50",
                {"lacunarity": 1.5, "gain": .7, "size": [50, 50]}, lag=16),
    _noise_same("gain 0.3, size 50", {"gain": .3, "size": [50, 50]}, lag=16),
    # gain 1 with 10 octaves: values below 0 (kept as they are by gamma) and
    # above 1
    _noise_same("gain 1, size 20, Nyquist off",
                {"gain": 1., "size": [20, 20], "nyquist": False}, lag=8),
    _noise_same("gamma 1, size 50", {"gamma": 1., "size": [50, 50]}, lag=16),
    _noise_same("gamma 2, size 50", {"gamma": 2., "size": [50, 50]}, lag=16),
    # gamma 0: 1 where the value is at least 1, else 0
    _noise_same("gamma 0, gain 1, size 20, Nyquist off",
                {"gamma": 0., "gain": 1., "size": [20, 20],
                 "nyquist": False}, lag=8),
    _noise_same("turbulence gamma 1, gain 0.7, size 50",
                {"type": 1, "gamma": 1., "gain": .7, "size": [50, 50]},
                lag=16),
    # X/Y Rotate 0: the image is a lattice plane, its statistics depend on z
    _noise_same("x/y rotate 0, z 0, size 20",
                {"xrotate": 0., "yrotate": 0., "size": [20, 20]}, lag=8),
    _noise_same("x/y rotate 0, z 0.25, size 20",
                {"xrotate": 0., "yrotate": 0., "zoffset": .25,
                 "size": [20, 20]}, lag=8),
    _noise_same("x/y rotate 0, z 0.5, size 20",
                {"xrotate": 0., "yrotate": 0., "zoffset": .5,
                 "size": [20, 20]}, lag=8),
    _noise_same("x rotate 60, y rotate 10, z 3.3, size 20",
                {"xrotate": 60., "yrotate": 10., "zoffset": 3.3,
                 "size": [20, 20]}, lag=8),
    _noise_same("size (10, 40) rotate 30", {"size": [10, 40], "rotate": 30.},
                lag=8),
    _noise_same("size 20 scale (2, 0.5)", {"size": [20, 20],
                                           "scale": [2., .5]}, lag=8),
    _noise_same("size 20 skew X 1", {"size": [20, 20], "skewX": 1.}, lag=8),
    _noise_same("size 20 skew Y 1", {"size": [20, 20], "skewY": 1.}, lag=8),
    # the skew order: X then Y, or Y then X
    _noise_same("size 20 skew 1 1 order XY",
                {"size": [20, 20], "skewX": 1., "skewY": 1.}, lag=8),
    _noise_same("size 20 skew 1 1 order YX",
                {"size": [20, 20], "skewX": 1., "skewY": 1.,
                 "skew_order": 1}, lag=8),
    # Invert: scale (2, 0.5) inverted is (0.5, 2)
    _noise_same("size 20 scale (2, 0.5) inverted",
                {"size": [20, 20], "scale": [2., .5], "invert_matrix": True},
                lag=8),
    _noise_same("size 20 rotate 30 center (100, 50)",
                {"size": [20, 20], "rotate": 30., "center": [100, 50]},
                lag=8),
]

# The direction of X Rotate and Y Rotate, and their order, which the stats
# can't tell (a plane tilted one way or the other has the same statistics).
# Z moves the image plane along its normal, so the pattern doesn't slide with
# it; but with a z period of 16 cells (the reference's, Period (0, 0, 16) in
# NoiseOFX), the image at Z + 16 c is the image at Z moved by 16 (a, b)
# cells, where (a, b, c) is the lattice z axis in the frame of the image
# plane: (sin(y) cos(x), -sin(x), cos(y) cos(x)) for the rotation about Y,
# then about X (NoiseOFX's Rx(-x) Ry(-y)), (sin(y), -sin(x) cos(y),
# cos(y) cos(x)) for the other order. The cases compare that slide ("slide",
# see harness.run_slide_case), which a flipped angle changes by 32 pixels or
# more and the other order by 6; the sizes and angles make it whole pixels
# (sin 30 = 1/2; sin and cos 3/5 and 4/5 at 36.87 degrees). Measured, the
# same on both sides: (16, 0) pixels for Y Rotate 30 (size 2), (0, -16) for
# X Rotate 30, (24, -30) for X and Y Rotate 36.87 (size 3.125), where the
# other order would give (30, -24).
_SLIDE_Z = .3
_SLIDE_ANGLE = math.degrees(math.atan2(3., 4.))


def _noise_slide(name, size, xrotate, yrotate):
    """A Noise "slide" case: one octave, Z from _SLIDE_Z to a period."""
    period_z = 16. * math.cos(math.radians(xrotate)) * math.cos(
        math.radians(yrotate))
    knobs = {"size": [size, size], "octaves": 1, "xrotate": xrotate,
             "yrotate": yrotate}
    params = {"noiseSize": [cx(size), size], "octaves": 1,
              "xrotate": xrotate, "yrotate": yrotate,
              "period": _NOISE_PERIOD}
    return case("Noise slide " + name, ("Noise", knobs), (NOISE, params),
                compare="slide", channels="rgba", tolerance=1.,
                region=(100, 100, 196, 196, 1),
                slide={"knob": "zoffset", "max_lag": 32,
                       "values": [_SLIDE_Z, _SLIDE_Z + period_z]})


CASES += [
    _noise_slide("y rotate 30", 2., 0., 30.),
    _noise_slide("y rotate -30", 2., 0., -30.),
    _noise_slide("x rotate 30", 2., 30., 0.),
    _noise_slide("x rotate -30", 2., -30., 0.),
    # the order: (24, -30) pixels, (30, -24) for the other one
    _noise_slide("x and y rotate 36.87", 3.125, _SLIDE_ANGLE, _SLIDE_ANGLE),
    _noise_slide("x rotate 36.87, y rotate -36.87", 3.125, _SLIDE_ANGLE,
                 -_SLIDE_ANGLE),
]

# The pixel aspect ratio. The reference's Noise is in pixels on a format of
# any PAR (its size, translate and center; a PAR-2 render is the square-pixel
# one), but it applies Rotate and the skews in canonical coordinates: its
# pixel transform is D^-1 T D, with D = diag(PAR, 1). hostDemo's PAR is fixed
# (768/720), so these cases render the reference on a PAR-2 format
# (nuke_par) and give NoiseOFX the transform E^-1 T E, with E = diag(_E, 1)
# and _E = 2 / PAR, which makes the same pixel transform: skew X 1 / _E, skew
# Y _E, and for a rotation of 90 degrees R diag(_E, 1 / _E), NoiseOFX's
# rotate 90 after a scale (_E, 1 / _E). The Nyquist limit of the rotation
# case is off, so that both sides keep every octave. The anisotropy of the
# autocorrelation shows a wrong PAR handling: with the reference's transform
# taken as a pixel one (NoiseOFX's skew X PAR, skew Y 1 / PAR, rotate 90
# after a scale (1 / PAR, PAR)), the three cases fail by 3.5, 5.9 and 9.5
# times the tolerance (measured).
_E = 2. / PAR
CASES += [
    _noise("size 20, PAR 2", {"size": [20, 20]}, {"noiseSize": [cx(20), 20]},
           lag=8, nuke_par=2.),
    _noise("size 20 skew X 1, PAR 2", {"size": [20, 20], "skewX": 1.},
           {"noiseSize": [cx(20), 20], "transformSkewX": 1. / _E}, lag=8,
           nuke_par=2.),
    _noise("size 20 skew Y 1, PAR 2", {"size": [20, 20], "skewY": 1.},
           {"noiseSize": [cx(20), 20], "transformSkewY": 1. * _E}, lag=8,
           nuke_par=2.),
    _noise("size 20 rotate 90, Nyquist off, PAR 2",
           {"size": [20, 20], "rotate": 90., "nyquist": False},
           {"noiseSize": [cx(20), 20], "transformRotate": 90.,
            "transformScale": [_E, 1. / _E], "nyquist": 0}, lag=8,
           nuke_par=2.),
]

CASES += [
    # Octaves is an integer: the reference truncates a fraction toward 0
    _noise("octaves 2.5 (2), size 50", {"octaves": 2.5, "size": [50, 50]},
           {"octaves": 2, "noiseSize": [cx(50), 50]}, lag=16),
    # values outside the display ranges (none of them is clamped)
    _noise_same("lacunarity -2, size 50", {"lacunarity": -2.,
                                           "size": [50, 50]}, lag=16),
    _noise_same("lacunarity 0, size 50", {"lacunarity": 0.,
                                          "size": [50, 50]}, lag=16),
    _noise_same("gain 2, 3 octaves, size 50",
                {"gain": 2., "octaves": 3, "size": [50, 50]}, lag=16),
    _noise_same("gain -0.5, size 50", {"gain": -.5, "size": [50, 50]},
                lag=16),
    _noise_same("x rotate 400, size 50", {"xrotate": 400.,
                                          "size": [50, 50]}, lag=16),
    _noise_same("z -5, size 50", {"zoffset": -5., "size": [50, 50]},
                lag=16),
    _noise_same("size (-20, -20)", {"size": [-20, -20]}, lag=8),
    # and beyond the other sides of the sliders: each value would render
    # differently if it were clamped to the slider's bound (the Lacunarity
    # of the second octave, z 6.25 on a lattice plane, the cell size of Size
    # and Scale, the direction of an anisotropic cell, the skewed
    # autocorrelation)
    _noise_same("lacunarity 20, 2 octaves, gain 1, size 50",
                {"lacunarity": 20., "octaves": 2, "gain": 1.,
                 "size": [50, 50]}, lag=2),
    _noise_same("x/y rotate 0, z 6.25, size 20",
                {"xrotate": 0., "yrotate": 0., "zoffset": 6.25,
                 "size": [20, 20]}, lag=8),
    _noise_same("x rotate -30, y rotate 0, size 20",
                {"xrotate": -30., "yrotate": 0., "size": [20, 20]}, lag=8),
    _noise_same("size 1500 scale 0.02", {"size": [1500, 1500],
                                         "scale": [.02, .02]}, lag=8),
    _noise_same("size 1 scale 20", {"size": [1, 1], "scale": [20., 20.]},
                lag=8),
    _noise_same("size 40 scale -0.5", {"size": [40, 40],
                                       "scale": [-.5, -.5]}, lag=8),
    _noise_same("size (10, 40) rotate 270", {"size": [10, 40],
                                             "rotate": 270.}, lag=8),
    _noise_same("size (10, 40) rotate -270", {"size": [10, 40],
                                              "rotate": -270.}, lag=8),
    _noise_same("size 20 skew X 3", {"size": [20, 20], "skewX": 3.}, lag=8),
    _noise_same("size 20 skew X -3", {"size": [20, 20], "skewX": -3.},
                lag=8),
    _noise_same("size 20 skew Y 3", {"size": [20, 20], "skewY": 3.}, lag=8),
    _noise_same("size 20 skew Y -3", {"size": [20, 20], "skewY": -3.},
                lag=8),
    _noise_same("octaves 20, size 50", {"octaves": 20, "size": [50, 50]},
                lag=16),
    _noise_same("octaves 40, size 50", {"octaves": 40, "size": [50, 50]},
                lag=16),
    # the fine octaves of a gain of 1 (KNOWN: the reference's stop adding
    # far from the origin)
    _noise_same("octaves 30, gain 1, size 20, Nyquist off",
                {"octaves": 30, "gain": 1., "size": [20, 20],
                 "nyquist": False}, lag=8),
    _noise_same("octaves 40, gain 1, size 20, Nyquist off",
                {"octaves": 40, "gain": 1., "size": [20, 20],
                 "nyquist": False}, lag=8),
]

# The distribution of the values (quantiles and the Kolmogorov-Smirnov
# distance, see harness.STATS_HISTOGRAM), over 128 renders of size 10 cells,
# so that its sampling floor (4 standard errors of the difference, about
# 0.002 for the quantiles and 0.003 for the distance) is well below the
# tolerance (STATS_HISTOGRAM_TOLERANCE). The Nyquist limit is off, so that
# every octave is computed. The distribution doesn't depend on the size:
# the defaults are compared at size 10 with the 9 octaves that the Nyquist
# limit keeps at size 350.
_HIST = {"size": [10, 10], "nyquist": False}


def _noise_histogram(name, knobs, samples=128, lag=4):
    """A Noise stats case that also compares the histograms."""
    return _noise_same("histogram " + name, knobs, samples=samples, lag=lag,
                       histogram=True)


CASES += [
    _noise_histogram("defaults (size 10, 9 octaves)", dict(_HIST, octaves=9)),
    _noise_histogram("octaves 1", dict(_HIST, octaves=1)),
    _noise_histogram("octaves 4", dict(_HIST, octaves=4)),
    _noise_histogram("octaves 8", dict(_HIST, octaves=8)),
    _noise_histogram("turbulence", dict(_HIST, type=1)),
    _noise_histogram("x/y rotate 0, z 0",
                     dict(_HIST, xrotate=0., yrotate=0.)),
    _noise_histogram("x/y rotate 0, z 0.25",
                     dict(_HIST, xrotate=0., yrotate=0., zoffset=.25)),
    _noise_histogram("x/y rotate 0, z 0.5",
                     dict(_HIST, xrotate=0., yrotate=0., zoffset=.5)),
    _noise_histogram("gamma 1", dict(_HIST, gamma=1.)),
    _noise_histogram("gamma 2", dict(_HIST, gamma=2.)),
    _noise_histogram("size 5, Nyquist on", {"size": [5, 5]}, lag=2),
    _noise_histogram("size 5, Nyquist off", {"size": [5, 5],
                                             "nyquist": False}, lag=2),
    _noise_histogram("lacunarity 3", dict(_HIST, lacunarity=3.)),
]

CASES += [
    # a zero size or scale: the noise is 0 (0.5, then 0.25 after gamma 0.5)
    case("Noise size (0, 20)", ("Noise", {"size": [0, 20]}),
         (NOISE, {"noiseSize": [0, 20]}), **dict(GEN, tolerance=1e-6)),
    case("Noise scale (0, 1)", ("Noise", {"scale": [0, 1]}),
         (NOISE, {"transformScale": [0, 1]}), **dict(GEN, tolerance=1e-6)),
    # the RoD: the project without an input, else the input's format (a
    # 48x48 image, beyond the 32x32 format)
    case("Noise RoD", ("Noise", {}), (NOISE, {}), compare="rod",
         channels="rgba", tolerance=1e-6),
    case("Noise RoD over an input", ("Noise", {}), (NOISE, {}),
         input="rect_beyond", compare="rod", channels="rgba",
         tolerance=1e-6),
]

# Noise drawn over its input (#566), on a flat noise: size 0 gives the noise
# 0, so the value v is 0.5^(1/gamma) everywhere (0.5 at gamma 1), and each
# case checks the compositing exactly. Aa01's colours go outside [0, 1] and
# its alpha goes from 0 to 1.
_DRAW_POINTS = {"nuke": {"p0": [4, 6], "p1": [26, 20]},
                "ofx": {"p0": [cx(4), 6], "p1": [cx(26), 20]}}

_DRAW_COLOURS = {"color0": [.1, .2, .3, .4], "color": [.9, .8, .7, .6]}

_DRAW_MASK = {"nuke_inputs": ["Aa01", "mask"],
              "clips": {"Source": "Aa01", "Mask": "mask"}}


def _noise_draw(name, knobs, params, gamma=1., **kwargs):
    """A flat Noise drawn over Aa01 (by default), the knobs and params added."""
    kwargs = dict({"input": "Aa01", "channels": "rgba"}, **kwargs)
    if "nuke_inputs" in kwargs:
        del kwargs["input"]
    return case("Noise draw " + name,
                ("Noise", dict({"size": [0, 0], "gamma": gamma}, **knobs)),
                (NOISE, dict({"noiseSize": [0, 0], "gamma": gamma}, **params)),
                **kwargs)


def _noise_ramp(kind, **kwargs):
    """A flat Noise with the colour ramp `kind` (the Nuke option name)."""
    return _noise_draw("ramp " + kind,
                       dict(_DRAW_COLOURS, ramp=kind, **_DRAW_POINTS["nuke"]),
                       dict(_DRAW_COLOURS, ramp=kind.capitalize(),
                            **_DRAW_POINTS["ofx"]), **kwargs)


def _premult(channels):
    """The Premult params of the channels (a subset of "rgba")."""
    return {"premult" + c.upper(): 1 for c in channels}


_NO_ALPHA = {"NatronOfxParamProcessA": 0}

_ALPHA_ONLY = {"NatronOfxParamProcess" + _c: 0 for _c in "RGB"}

CASES += [
    _noise_draw("defaults (gamma 0.5)", {}, {}, gamma=.5),
    _noise_draw("gamma 1", {}, {}),
    _noise_draw("color", {"color": [.2, .4, .6, .8]},
                {"color": [.2, .4, .6, .8]}),
    # the colour isn't clamped
    _noise_draw("color outside [0, 1]", {"color": [2., 1.5, -1., 3.]},
                {"color": [2., 1.5, -1., 3.]}),
    _noise_draw("color, no input", {"color": [.2, .4, .6, .8]},
                {"color": [.2, .4, .6, .8]}, input=None,
                **dict(GEN, tolerance=1e-6)),
    _noise_draw("output rgb", {"output": "rgb"}, _NO_ALPHA),
    _noise_draw("output alpha", {"output": "alpha"}, _ALPHA_ONLY),
    _noise_draw("premult rgb", {"premult": "rgb"}, _premult("rgb")),
    _noise_draw("premult rgba", {"premult": "rgba"}, _premult("rgba")),
    _noise_draw("premult alpha", {"premult": "alpha"}, _premult("a")),
    # Premult is any set of channels
    _noise_draw("premult red", {"premult": Script("rgba.red")},
                _premult("r")),
    _noise_draw("premult red green",
                {"premult": Script("rgba.red rgba.green")}, _premult("rg")),
    _noise_draw("replace", {"replace": True}, {"replace": 1}),
    _noise_draw("replace, output rgb", {"replace": True, "output": "rgb"},
                dict(_NO_ALPHA, replace=1)),
    _noise_draw("invert (gamma 4)", {"invert": True}, {"invert": 1},
                gamma=4.),
    _noise_draw("premult rgb, invert (gamma 4)",
                {"premult": "rgb", "invert": True},
                dict(_premult("rgb"), invert=1), gamma=4.),
    # Opacity is clamped to [0, 1]
    _noise_draw("opacity 0", {"opacity": 0.}, {"opacity": 0.}),
    _noise_draw("opacity 0.5", {"opacity": .5}, {"opacity": .5}),
    _noise_draw("opacity 2", {"opacity": 2.}, {"opacity": 2.}),
    _noise_draw("opacity -0.5", {"opacity": -.5}, {"opacity": -.5}),
    _noise_draw("replace, opacity 0.5", {"replace": True, "opacity": .5},
                {"replace": 1, "opacity": .5}),
    # the mask: the Mask input's alpha, or another of its channels
    _noise_draw("mask", {}, {}, **_DRAW_MASK),
    _noise_draw("mask inverted", {"invert_mask": True}, {"maskInvert": 1},
                **_DRAW_MASK),
    _noise_draw("mask, opacity 0.5", {"opacity": .5}, {"opacity": .5},
                **_DRAW_MASK),
    # a mask outside [0, 1] (#557, see KNOWN)
    _noise_draw("mask -0.5 to 1.5", {}, {}, nuke_inputs=["Aa01", "mask_beyond"],
                clips={"Source": "Aa01", "Mask": "mask_beyond"}),
    _noise_draw("premult rgb, mask", {"premult": "rgb"}, _premult("rgb"),
                **_DRAW_MASK),
    # the Mask input is 0 outside its region (black beyond the box)
    _noise_draw("mask from 3, 5", {}, {}, nuke_inputs=["Aa01",
                                                       "mask_box35_black"],
                clips={"Source": "Aa01", "Mask": "mask_box35_black"}),
    _noise_draw("mask from 3, 5, inverted", {"invert_mask": True},
                {"maskInvert": 1},
                nuke_inputs=["Aa01", "mask_box35_black"],
                clips={"Source": "Aa01", "Mask": "mask_box35_black"}),
    # a mask channel that the Mask image lacks (alpha of an RGB mask) is an
    # error: no image
    _noise_draw("mask without its channel (RGB mask, alpha)", {}, {},
                nuke_inputs=["Aa01", "ramp_rgb"],
                clips={"Source": "Aa01", "Mask": "ramp_rgb"},
                render_fails=True),
    _noise_draw("RGB mask, mask channel red", {"maskChannelMask": "rgba.red"},
                {"maskChannelMask": "R"}, nuke_inputs=["Aa01", "ramp_rgb"],
                clips={"Source": "Aa01", "Mask": "ramp_rgb"}),
    _noise_draw("mask channel green", {"maskChannelMask": "rgba.green"},
                {"maskChannelMask": "G"}, nuke_inputs=["Aa01", "hsv_matte"],
                clips={"Source": "Aa01", "Mask": "hsv_matte"}),
    # a channel of the input is the mask, even with the Mask input connected
    _noise_draw("mask channel from the input", {"maskChannelInput":
                                                "rgba.alpha"},
                {"maskChannelInput": "A"}),
    _noise_draw("mask channel from the input, inverted, mask connected",
                {"maskChannelInput": "rgba.red", "invert_mask": True},
                {"maskChannelInput": "R", "maskInvert": 1}, **_DRAW_MASK),
    # the colour ramp, from color0 at p0 to color at p1
    _noise_ramp("linear"),
    _noise_ramp("smooth0"),
    _noise_ramp("smooth1"),
    _noise_ramp("smooth"),
    # Color 0 isn't clamped either
    _noise_draw("ramp linear, color 0 outside [0, 1]",
                dict(_DRAW_COLOURS, color0=[-.5, 1.5, 2., -1.],
                     ramp="linear", **_DRAW_POINTS["nuke"]),
                dict(_DRAW_COLOURS, color0=[-.5, 1.5, 2., -1.],
                     ramp="Linear", **_DRAW_POINTS["ofx"])),
    _noise_draw("ramp linear, invert (gamma 4)",
                dict(_DRAW_COLOURS, ramp="linear", invert=True,
                     **_DRAW_POINTS["nuke"]),
                dict(_DRAW_COLOURS, ramp="Linear", invert=1,
                     **_DRAW_POINTS["ofx"]), gamma=4.),
    # p0 = p1: color above the point, color0 elsewhere
    _noise_draw("ramp linear, p0 = p1",
                dict(_DRAW_COLOURS, ramp="linear", p0=[10, 12], p1=[10, 12]),
                dict(_DRAW_COLOURS, ramp="Linear", p0=[cx(10), 12],
                     p1=[cx(10), 12])),
    # fewer than 0 octaves: none, the noise is 0 (0.25 after gamma 0.5)
    case("Noise octaves -3", ("Noise", {"octaves": -3, "size": [20, 20]}),
         (NOISE, {"octaves": -3, "noiseSize": [cx(20), 20]}),
         **dict(GEN, tolerance=1e-6)),
]

# Clip To: the RoD over an input that goes beyond the format (rect_beyond)
# and over one that covers part of it (mask_box35); Format is the default
# ("Noise RoD over an input"). hostDemo gives a file input its bounds as
# its format, so over mask_box35 the input has the WIDTH x HEIGHT format of
# the reference's side (mask_box35_fmt) for Format, Union and None.
CASES += [
    case("Noise clip to %s, RoD over %s" % (_clip, _image),
         ("Noise", {"cliptype": _clip}),
         (NOISE, {"cliptype": {"bbox": "BBox"}.get(_clip,
                                                   _clip.capitalize())}),
         input=_image, compare="rod", channels="rgba", tolerance=1e-6)
    for _image, _clips in (("rect_beyond", ("none", "bbox", "union",
                                            "intersect")),
                           ("mask_box35", ("bbox", "intersect")),
                           ("mask_box35_fmt", ("format", "union", "none")))
    for _clip in _clips
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
# The stats cases (#566) use Period (0, 0, 16) unless they say otherwise: a
# z period that is a multiple of 16 gives SupportExt's periodic z lattice,
# whose statistics and 16-cell z repeat match the reference's (measured: 73
# of the 75 stats cases with that period pass at the standard tolerance).
# "octaves 30/40, gain 1": the reference's octaves add nothing where the
# lattice point is past about 2^23 cells on every axis (octave 23 and up at
# size 20; measured: its mean 0.429 and std 0.632 at both 30 and 40
# octaves). Single-precision lattice points give exactly that rule (an
# earlier NoiseOFX that rounded them to float matched these two cases), so
# that is the likely cause. NoiseOFX's lattice points are in double, and
# every octave adds: its mean is 0.524 and 0.595, its std 0.932 and 1.156
# (1.47 and 1.83 times the reference's). The reference's rule is a defect:
# Octaves asks for every octave, and under that rule which octaves add would
# depend on the distance from the origin, so a translated pattern would
# change.
# 4 of their 6 statistics are past the standard tolerance, the
# autocorrelations are within; the ratios of their differences to their
# allowed differences are, at 30 and 40 octaves: mean 5.3 and 9.3, std 6.46
# and 11.3, skew 1.9 and 3.1, kurtosis 1.7 and 2.8. The twins bound each of
# those at 1.05 times it, rounded up to two significant digits (stats_twin),
# and keep the autocorrelations at the standard tolerance.
# "size 50, Period 0": NoiseOFX's default Period, 0, gives SupportExt's hashed
# lattice, which has more contrast than the reference's node at the same size
# (std 0.1490 against 0.1359, 9.6 % more; mean, skew, kurtosis and
# the autocorrelations within the tolerance; worst 1.72 times the tolerance,
# on the std: the twin allows 1.9 on the std, the others at the standard
# tolerance). Period (0, 0, 16) matches it ("size 50" passes): the hashed
# lattice is a choice of ours, an aperiodic pattern with no z repeat, and its
# contrast is a property of that lattice, not a defect of either side (an
# accepted difference). At the full defaults ("defaults, Period 0", size 350)
# the renders have too few cells for the difference to show, and that case
# passes.
KNOWN = {
    DOCUMENTED: [
        # A mask m outside [0, 1]: the reference draws the noise over the
        # Source with the raw mask, v x m x color + Source x max(0, 1 - v
        # x m) (v: the noise value times Opacity); ours clamps m, after
        # Invert Mask, to [0, 1] (#557, the rule of every masked plug-in:
        # the maintainer's decision). The pixels where m is outside [0, 1]
        # differ:
        # - mask -0.5 to 1.5: 512 of the 1024 pixels, by up to 0.488 (x=31,
        #   y=9, green: the reference 0.512, ours 0.0234);
        # - RGB mask, mask channel red (a ramp beyond [0, 1]): 768 pixels,
        #   by up to 1.45 (x=31, y=9, green: 1.469 against 0.0234);
        # - mask channel green: 352 pixels, by up to 0.465 (x=31, y=0,
        #   green: -1.419 against -0.953);
        # - mask channel from the input (red, beyond [0, 1]), inverted: 768
        #   pixels, by up to 1.89 (x=31, y=9, green: -2.845 against -0.953).
        ("Noise draw mask -0.5 to 1.5", twin(518, 0.49)),
        ("Noise draw RGB mask, mask channel red", twin(776, 1.5)),
        ("Noise draw mask channel green", twin(356, 0.47)),
        ("Noise draw mask channel from the input, inverted, mask connected",
         twin(776, 1.9)),
        ("Noise size 50, Period 0", stats_twin(std=1.9)),
        ("Noise octaves 30, gain 1, size 20, Nyquist off",
         stats_twin(mean=5.6, std=6.8, skew=2., kurtosis=1.9)),
        ("Noise octaves 40, gain 1, size 20, Nyquist off",
         stats_twin(mean=9.8, std=12., skew=3.3, kurtosis=3.)),
    ],
}


# Parameter order (test_param_order.py). The reference node has no area
# knob: our generator area is compared at the place it takes (after
# yrotate), so that its "size" doesn't match the reference's (our
# noiseSize). Our premult is the reference's premult channels, not an
# (un)premult checkbox.
PARAM_NAMES = dict(
    PARAM_OUTPUT, noiseSize="size",
    **{"premult" + _c: "premult" for _c in "RGBA"},
    transformTranslate="translate", transformRotate="rotate",
    transformScale="scale", transformSkewX="skewX",
    transformSkewY="skewY", transformSkewOrder="skew_order",
    transformCenter="center", bottomLeft="yrotate", size="yrotate")
