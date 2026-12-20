"""The compatibility cases of Dither (net.sf.openfx.Dither).

The rule, found by black-box renders of flat images and ramps (values from
-0.5 to 1.5; Amount -0.2, 0.1, 0.5, 1 and 2, Seed -3, 0, 1, 2 and 1e6,
frames 1, 2 and 5, Static Seed on and off, Mono Dither on and off,
(Un)premult by alpha, inverted or not): each processed channel x becomes x +
Amount (u - 1/2) (1 + 2 sqrt(max(x, 0))), where u is uniform in [0, 1) and
independent from pixel to pixel (no correlation at lags 1 to 8, measured)
and nearly so from channel to channel (the reference's channels correlate by
up to 0.08, an amount that changes with the seed: an artifact of its
generator, not copied; ours are independent), the same for a given pixel and
seed at every Amount and every input value (this formula gives the renders
of the ramps from those of a black image to 2e-7); a negative Amount flips
the noise. With Mono Dither, the channels of a pixel share one u. The
pattern depends on Seed (an integer) plus the frame, unless Static Seed is
checked (Seed 2 at frame 1 renders as Seed 1 at frame 2). Mix 0.5 halves the
noise. With (Un)premult, x is the unpremultiplied value, and the alpha is
not dithered.

The pattern can't match pixel for pixel (the hash differs), so the cases
compare its statistics ("stats", see harness.py) over 16 renders whose
Seed is the case's value plus 0 to 15: the moments, the autocorrelation
and the histogram. compare_stats wants every channel equal to red, so the
cases dither flat greys with Mono Dither (the independence of the channels
without it was measured, not tested here); the levels 0 and 0.5 test the
growth of the noise with the value.
"""

from cases.common import IMAGES, case, ofx_id

CASES = []

DITHER = ofx_id("Dither")

# a flat grey on the whole project, opaque in the alpha's sense: 0.5 in
# every channel, so that the alpha (processed by default) is dithered too
IMAGES["dither_grey"] = {
    "color": ("0.5", "0.5", "0.5", "0.5"),
    "ofx": "solid:0.5,0.5,0.5,0.5",
}

# black: the noise is not scaled there
IMAGES["dither_black"] = {
    "color": ("0", "0", "0", "0"),
    "ofx": "solid:0,0,0,0",
}

_SEED = ("seed", "seed", 1)  # the knob, the param and their default


def _dither(name, knobs, params, image="dither_grey", **stats):
    """A Dither stats case with Mono Dither (knobs: the reference's, params:
    ours), varying Seed, with a histogram unless stats has histogram=False
    (values beyond the histogram's range, -0.5 to 2.5)."""
    knobs = dict({"monodither": True}, **knobs)
    params = dict({"monoDither": 1}, **params)
    return case("Dither " + name, ("Dither", knobs), (DITHER, params),
                input=image, region="project", compare="stats",
                channels="rgba", tolerance=1.,
                stats=dict({"seed": _SEED, "histogram": True}, **stats))


CASES += [
    _dither("mono, defaults", {}, {}),
    _dither("mono, amount 0.5", {"amount": .5}, {"amount": .5}),
    _dither("mono, black, amount 0.5", {"amount": .5}, {"amount": .5},
            image="dither_black"),
    # beyond the slider (0.0001 to 1): used on both sides
    _dither("mono, amount 2", {"amount": 2.}, {"amount": 2.},
            histogram=False),
    _dither("mono, amount -0.2", {"amount": -.2}, {"amount": -.2}),
    # Seed beyond its slider (0 to 1): seeds -3 to 12
    _dither("mono, seed -3", {"seed": -3}, {"seed": -3}),
    _dither("mono, static seed", {"static_seed": True}, {"staticSeed": 1}),
    _dither("mono, mix 0.5", {"mix": .5}, {"mix": .5}),
    # Mix beyond the slider: the reference clamps it to 1
    _dither("mono, mix 1.5", {"mix": 1.5}, {"mix": 1.}),
]
