"""The compatibility cases of SoftClip (net.sf.openfx.SoftClip).

The formula, found by black-box renders (per-channel ramps from 0 to 4 with a
second channel at half the first, single colours with a luminance above and
below the limit, negative values, and each conversion with Softclip Min 0,
0.2, 0.5, 0.8, 1 and 1.5 and Softclip Max 0.5, 1, 1.2, 1.5, 2, 3, 4 and 5).
With m = softclip min, M = softclip max, and max = max(R, G, B):
- the conversion, where max > M: "preserve hue and brightness" moves the
  colour towards its luminance Y = 0.2125 R + 0.7154 G + 0.0721 B (the
  weights fitted on 39 colours, to 1e-7), keeping Y, until max is M
  ((1.3, 0.55, 0.7) -> (1, 0.6381, 0.7104) with M = 1), and gives the grey M
  where Y >= M ((2, 1.9, 1.8) -> (1, 1, 1)); "preserve hue and saturation"
  scales by M / max ((2, 1.9, 1.8) -> (1, 0.95, 0.9));
- then each channel x > m is compressed, with t = (x - m) / (1 - m): to
  m + (1 - m) t / (1 + t) for none and the two preserve modes, only when
  M > 1 (with M = 1 or 0.5 nothing is compressed; M = 1.2, 1.5, 2 and 5 give
  the same curve: 0.6 -> 0.58333, 1 -> 0.75, 2 -> 0.875 with m = 0.5), and
  never when m >= 1; to m + (1 - m) (1 - exp(-t^M))^(1/M) for logarithmic
  compress (m = 0, M = 2: 1 -> 0.79506; M = 4: 1 -> 0.89166; m = 0.8,
  M = 1: 1 -> 0.92642);
- reverse compresses first and converts afterwards (so with M >= 1 the
  conversion has nothing left to do).
Alpha is never changed. The reference has no mask, mix or (un)premult.
"""

from cases.common import case, ofx_id

CASES = []

SOFTCLIP = ofx_id("SoftClip")


def _sc(name, knobs, params, **kwargs):
    """A SoftClip case on the ramp (every channel outside 0-1)."""
    return case("SoftClip " + name, ("SoftClip", knobs), (SOFTCLIP, params),
                **dict({"input": "ramp"}, **kwargs))


CASES += [
    _sc("defaults", {}, {}, channels="rgba"),
    _sc("none, min 0.5 max 3", {"softclip_min": .5, "softclip_max": 3.},
        {"softclipMin": .5, "softclipMax": 3.}),
    _sc("none, min 0.2 max 1.2", {"softclip_min": .2, "softclip_max": 1.2},
        {"softclipMin": .2, "softclipMax": 1.2}),
    _sc("brightness", {"conversion": 1}, {"conversion": 1}),
    _sc("brightness, min 0.5 max 1.6",
        {"conversion": 1, "softclip_min": .5, "softclip_max": 1.6},
        {"conversion": 1, "softclipMin": .5, "softclipMax": 1.6}),
    _sc("saturation", {"conversion": 2}, {"conversion": 2}),
    _sc("saturation, min 0.5 max 2",
        {"conversion": 2, "softclip_min": .5, "softclip_max": 2.},
        {"conversion": 2, "softclipMin": .5, "softclipMax": 2.}),
    _sc("log", {"conversion": 3}, {"conversion": 3}),
    _sc("log, min 0 max 4",
        {"conversion": 3, "softclip_min": 0., "softclip_max": 4.},
        {"conversion": 3, "softclipMin": 0., "softclipMax": 4.}),
    _sc("log, min 0.5 max 2",
        {"conversion": 3, "softclip_min": .5, "softclip_max": 2.},
        {"conversion": 3, "softclipMin": .5, "softclipMax": 2.}),
    _sc("brightness, min 0.5 max 3, reverse",
        {"conversion": 1, "softclip_min": .5, "softclip_max": 3.,
         "reverse": True},
        {"conversion": 1, "softclipMin": .5, "softclipMax": 3.,
         "reverse": 1}),
    _sc("saturation, alpha unchanged",
        {"conversion": 2, "softclip_min": .5, "softclip_max": 2.},
        {"conversion": 2, "softclipMin": .5, "softclipMax": 2.},
        input="Aa", channels="rgba"),
]
