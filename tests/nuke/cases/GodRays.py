"""The compatibility cases of GodRays (net.sf.openfx.GodRays).

The compatibility mode, for a GodRays built with -DGODRAYS_NK_COMPAT (GodRays.md, "Where the rays leave the
image"): run the suite with GODRAYS_NK_COMPAT=1 in the environment. Its out-of-slider probes then expect the
model's renders (test_param_ranges.py), and the twins of the full-frame and Scale 0 cases are set just above that
build's deviations (_COMPAT_TWINS); the cases keep their strict xfails in both builds.
"""

import os

from cases.common import (DOCUMENTED, HEIGHT, MASKED, WIDTH, case, cx, ofx_id,
    twin)

CASES = []

COMPAT = os.environ.get("GODRAYS_NK_COMPAT") == "1"

# GodRays 2 evaluates each pass's filter kernel at the exact width and tap distance. The reference's renders
# match filters read from a table of 1/64 pixel: a tap's distance rounded to the nearest entry (a tie toward
# -inf), a filter widened by w reading round(64 / w) entries per pixel (an effective width of 64 / round(64 /
# w)), and a Mitchell that is the cubic of B = C = 0.33 (0.89 at 0 and 0.055 at one pixel; 1/3 gives 8/9 and
# 1/18). Those precision limits are not copied (SupportExt's Rows option copies the table and its widths for
# Transform, but not that Mitchell). The tolerances are set just above the measured differences they give (on the
# ramp, from 7.8e-4 to 2.1e-3 for the Scales above 1, Max included, and 5.7e-3 where Scale 0.5 widens the
# filters; times the colors above 1).
# the channels that GodRays does not process are the source's (#271)
CASES.append(case(
    "GodRays scale 2, steps 5, channels rgb",
    ("GodRays", {"scale": 2, "steps": 5, "center": [16, 16],
                 "channels": "rgb"}),
    (ofx_id("GodRays"), {"scale": [2, 2], "steps": 5, "center": [cx(16), 16],
                         "NatronOfxParamProcessA": 0}),
    input="ramp", channels="rgba", tolerance=1e-3,
    clips={"Source": "ramp", "Mask": "white"}))

# (Steps 1 renders the same in both versions: a guard, it passes on master)
for _steps in (1, 2, 3, 5):
    CASES.append(case(
        "GodRays scale 2, steps %d" % _steps,
        ("GodRays", {"scale": 2, "steps": _steps, "center": [16, 16]}),
        (ofx_id("GodRays"), {"scale": [2, 2], "steps": _steps,
                             "center": [cx(16), 16]}),
        input="ramp", channels="rgba", tolerance=1e-3,
        clips={"Source": "ramp", "Mask": "white"}))

# GodRays colors (the reference's, measured with a one-pixel dot along a ray): a geometric decrease from From
# Color to To Color, each at least 0.001^(1/Gamma), or 0 for a Gamma of 0 (where the reference's colors are all 1:
# DOCUMENTED). The first case has the GodRays values of a production project. These are GodRays 2 renders (its
# colors and its renderer in Steps passes); GodRays 1 renders as before, with its 2.5.0 colors.
_GODRAYS_COLORS = [
    ("scale 4, steps 5, from 3, to 0 0 0 1, gamma 2.07",
     {"scale": 4, "steps": 5}, [3, 3, 3, 3], [0, 0, 0, 1], [2.0687805] * 4),
    ("scale 2, steps 3, from 2, to 0.25, gamma 2",
     {"scale": 2, "steps": 3}, [2, 2, 2, 2], [0.25, 0.25, 0.25, 0.25], [2] * 4),
    ("scale 2, steps 3, from 2, to 0.05, gamma 0.5 1 2 4",
     {"scale": 2, "steps": 3}, [2, 2, 2, 2], [0.05, 0.05, 0.05, 0.05], [0.5, 1, 2, 4]),
    ("scale 2, steps 3, from 2, to 0.5, gamma 0",
     {"scale": 2, "steps": 3}, [2, 2, 2, 2], [0.5, 0.5, 0.5, 0.5], [0] * 4),
    ("scale 2, steps 3, from 3 0.5 0 1, to 0 1 2 0.01, gamma 1",
     {"scale": 2, "steps": 3}, [3, 0.5, 0, 1], [0, 1, 2, 0.01], [1] * 4),
    ("scale 2, steps 3, max, from 2, to 0.25, gamma 3",
     {"scale": 2, "steps": 3, "max": True}, [2, 2, 2, 2], [0.25, 0.25, 0.25, 0.25], [3] * 4),
]

for _name, _knobs, _from, _to, _gamma in _GODRAYS_COLORS:
    _nuke = dict(_knobs, center=[16, 16], from_color=_from, to_color=_to, gamma=_gamma)
    _ofx = {"scale": [_knobs["scale"]] * 2, "steps": _knobs["steps"], "center": [cx(16), 16],
            "fromColor": _from, "toColor": _to, "gamma": _gamma}
    if _knobs.get("max"):
        _ofx["max"] = 1
    CASES.append(case(
        "GodRays " + _name, ("GodRays", _nuke), (ofx_id("GodRays"), _ofx),
        # (Max: measured 2.12e-3, the brightest of the filtered samples)
        input="ramp", channels="rgba", tolerance=2.5e-3 if _knobs.get("max") else 1e-3,
        clips={"Source": "ramp", "Mask": "white"}))

# the sample positions with a rotation (interpolated linearly) and a scale (geometrically)
CASES.append(case(
    "GodRays rotate 20, scale 1.5, steps 3",
    ("GodRays", {"rotate": 20, "scale": 1.5, "steps": 3, "center": [16, 16]}),
    (ofx_id("GodRays"), {"rotate": 20, "scale": [1.5, 1.5], "steps": 3, "center": [cx(16), 16]}),
    input="ramp", channels="rgba", tolerance=1.5e-3,  # measured 1.11e-3
    clips={"Source": "ramp", "Mask": "white"}))

# the reference node at its defaults, with only its input set (an identity: Scale 1; a guard, it passes on
# master), a Scale below 1 (the rays point inward), and a mask (the output is mixed with the source under the
# mask). The format of the cases has a PAR of 16/15: every case renders the passes in square pixels.
CASES.append(case(
    "GodRays defaults", ("GodRays", {}), (ofx_id("GodRays"), {}),
    input="ramp", channels="rgba", tolerance=1e-3,
    clips={"Source": "ramp", "Mask": "white"}))

CASES.append(case(
    "GodRays scale 0.5, steps 3",
    ("GodRays", {"scale": 0.5, "steps": 3, "center": [16, 16]}),
    (ofx_id("GodRays"), {"scale": [0.5, 0.5], "steps": 3, "center": [cx(16), 16]}),
    input="ramp", channels="rgba", tolerance=6.5e-3,  # measured 5.74e-3
    clips={"Source": "ramp", "Mask": "white"}))

# the weight mask x Mix is clamped to [0, 1] (#557): the source where the
# mask is 0 or less, the rays where it is 1 or more
CASES.append(case(
    "GodRays scale 2, steps 3, mask -0.5 to 1.5",
    ("GodRays", dict(MASKED, scale=2, steps=3, center=[16, 16])),
    (ofx_id("GodRays"), {"scale": [2, 2], "steps": 3,
                         "center": [cx(16), 16]}),
    nuke_inputs=["ramp", "mask_beyond"], channels="rgba", tolerance=1e-3,
    clips={"Source": "ramp", "Mask": "mask_beyond"}))

CASES.append(case(
    "GodRays scale 2, steps 3, masked",
    ("GodRays", dict(MASKED, scale=2, steps=3, center=[16, 16])),
    (ofx_id("GodRays"), {"scale": [2, 2], "steps": 3,
                         "center": [cx(16), 16]}),
    nuke_inputs=["ramp", "mask"], channels="rgba", tolerance=1e-3,
    clips={"Source": "ramp", "Mask": "mask"}))

# Translate: the reference's renders match intermediate images that are fractional powers of the whole transform
# (probed with a one-pixel dot), so the translation follows the scale and the rotation; alone, it grows linearly.
# Where the rays leave the image, the reference's renders differ from one rule at every edge, along x and y
# differently, a defect of the reference, documented and not matched (maintainer, 2026-12-10): ours has one rule at
# every edge (black beyond the box of each transformed copy, with Black Outside). Each case compares the frame
# without that strip (the first columns and the top rows: 4 and 2 for the translation alone), and its full-frame
# twin is a documented difference (DOCUMENTED). With a rotation, a ray that enters through the top strip still
# differs inside (1.57e-3 at (5, 28), with the exact filter taps); with a skew, the frame without the strip matches
# at 1e-3; with a scale, the exact taps differ by 7.8e-4.
for _name, _knobs, _region, _tolerance in (
        ("translate 3 -2", {"translate": [3, -2]}, (4, 0, WIDTH, HEIGHT - 2), 1e-5),
        ("translate 3 -2, scale 1.5", {"translate": [3, -2], "scale": 1.5}, None, 1e-3),
        ("translate 3 -2, rotate 10", {"translate": [3, -2], "rotate": 10}, (5, 6, WIDTH, HEIGHT - 3), 2e-3),
        ("translate 3 -2, skew 0.2", {"translate": [3, -2], "skew": 0.2}, (6, 0, WIDTH, HEIGHT - 3), 1e-3)):
    _ofx = {"translate": [cx(_knobs["translate"][0]), _knobs["translate"][1]], "steps": 3, "center": [cx(16), 16]}
    if "scale" in _knobs:
        _ofx["scale"] = [_knobs["scale"]] * 2
    if "rotate" in _knobs:
        _ofx["rotate"] = _knobs["rotate"]
    if "skew" in _knobs:
        _ofx["skewX"] = _knobs["skew"]
    _nuke = ("GodRays", dict(_knobs, steps=3, center=[16, 16]))
    if _region is None:
        CASES.append(case(
            "GodRays %s, steps 3" % _name, _nuke, (ofx_id("GodRays"), _ofx),
            input="ramp", channels="rgba", tolerance=_tolerance,
            clips={"Source": "ramp", "Mask": "white"}))
        continue
    CASES.append(case(
        "GodRays %s, steps 3" % _name, _nuke, (ofx_id("GodRays"), _ofx),
        input="ramp", region=_region, channels="rgba", tolerance=_tolerance,
        clips={"Source": "ramp", "Mask": "white"}))
    CASES.append(case(
        "GodRays %s, steps 3, full frame" % _name, _nuke, (ofx_id("GodRays"), _ofx),
        input="ramp", channels="rgba", tolerance=1e-3,
        clips={"Source": "ramp", "Mask": "white"}))

# values outside the sliders (the parameter-range test): bright colors, which multiply any difference in the
# filtering of the passes, and negative Scales (their absolute values) and a Scale of 0
for _name, _nuke, _ofx, _tolerance in (
        # (measured: 3.35e-3, 1.23e-3 and 3.52e-3)
        ("from 11", {"from_color": [11] * 4}, {"fromColor": [11] * 4}, 4e-3),
        ("to 2", {"to_color": [2] * 4}, {"toColor": [2] * 4}, 1.5e-3),
        ("to 11", {"to_color": [11] * 4}, {"toColor": [11] * 4}, 4e-3),
        ("scale -1", {"scale": -1}, {"scale": [-1, -1]}, 1e-3),
        ("scale -2", {"scale": -2}, {"scale": [-2, -2]}, 1e-3),
        # an identity transform (Scale 1): the source times the mean of the colors, in both
        ("to 0.25 (identity transform)", {"scale": 1, "to_color": [.25] * 4},
         {"scale": [1, 1], "toColor": [.25] * 4}, 1e-3),
        # Scale 0 is a Scale of 1e-5: the copies are scaled down by up to 1e-5, and the filters widen to the
        # footprint (DOCUMENTED, with its twin)
        ("scale 0", {"scale": 0}, {"scale": [0, 0]}, 1e-3),
        # a Steps of 0 or less: one image, the source times From Color (the reference renders the source
        # unchanged: DOCUMENTED)
        ("from 2, steps -1", {"from_color": [2] * 4, "steps": -1}, {"fromColor": [2] * 4, "steps": -1}, 1e-3)):
    CASES.append(case(
        "GodRays %s" % _name,
        ("GodRays", dict({"scale": 2, "steps": 3, "center": [16, 16]}, **_nuke)),
        (ofx_id("GodRays"), dict({"scale": [2, 2], "steps": 3, "center": [cx(16), 16]}, **_ofx)),
        input="ramp", channels="rgba", tolerance=_tolerance,
        clips={"Source": "ramp", "Mask": "white"}))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # GodRays 2 where the rays leave the image: the reference's
        # renders differ along x and y at the edges, a defect of the
        # reference, not matched (maintainer, 2026-12-10). The rule
        # found: its renders differ from one rule at every edge only in
        # a strip along the first columns and the top rows (4 columns
        # and 2 rows for Translate 3,-2 alone), where the rays leave the
        # image. The model of GODRAYS_NK_COMPAT (GodRays.md) explains
        # that strip with a rotation, not with a translation alone or
        # with a skew. Ours is black beyond the box of each transformed
        # copy (Black Outside), at every edge. Measured, the largest
        # difference: "translate 3 -2" 0.932 (x = 0, y = 29, green: the
        # reference 1.374, ours 0.442); with "rotate 10" 0.665 (0, 31:
        # 0.980, 0.316); with "skew 0.2" 0.912 (0, 8, blue: 1.452,
        # 0.540). Pixels beyond the tolerance (1e-3, any channel), of
        # the 1024 compared: 184, all in the strip of 4 columns and 2
        # rows (every pixel of it); with "rotate 10", 168: 148 in its
        # strip of 5 columns, 6 bottom rows and 3 top rows (403 pixels),
        # and 20 inside it (by at most 1.57e-3, the ray that enters
        # through the top strip); with "skew 0.2", 187, all in its strip
        # of 6 columns and 3 rows (270 pixels). The same renders without
        # that strip pass (the twins: not every pixel differs, so they
        # are kept).
        ("GodRays translate 3 -2, steps 3, full frame", twin(186, 0.94)),
        ("GodRays translate 3 -2, rotate 10, steps 3, full frame",
         twin(170, 0.67)),
        ("GodRays translate 3 -2, skew 0.2, steps 3, full frame",
         twin(189, 0.92)),
        # With Gamma 0, the reference's GodRays renders as if every
        # intermediate image were drawn in the colour 1, ignoring From
        # Color and To Color (#583, where GodRays 2 first copied it). We
        # use the limit as Gamma tends to 0: the colours go
        # geometrically from From Color to To Color with a floor of 0,
        # as a negative Gamma also gives (GodRays 1.1's Gamma 0 is a
        # geometric ramp too, over its own steps). This is a defect of
        # the reference: the colour params stop working at the single
        # value 0, while Gamma 0.01 renders the geometric ramp.
        # Measured: 0.57 at most (x = 31, y = 0, red: the reference
        # 2.465, ours 3.037); all 1024 pixels differ (no twin).
        # Evidence: this case passed when GodRays copied it.
        ("GodRays scale 2, steps 3, from 2, to 0.5, gamma 0", None),
        # With a Steps of 0 or less, the reference's GodRays renders the
        # source unchanged: From Color (and To Color) are ignored. Its
        # documentation says that the number of intermediate images is
        # 2^steps and that the initial image is multiplied by From Color, so
        # 2^0 = 1 image times From Color. GodRays 2 renders that: the source
        # times From Color. (With an identity transform, both render the
        # source times the mean of the colors: "GodRays to 0.25 (identity
        # transform)" passes.) This is a defect of the reference of the same
        # kind as Gamma 0: a colour param stops working at some values of
        # another param. Measured: 2.94 at most
        # (x = 31, y = 0, red: the reference 2.9375, the source, ours
        # 5.875, twice the source); all 1024 pixels differ (no twin).
        # Evidence: this case passed while GodRays 2 copied the pass-through.
        ("GodRays from 2, steps -1", None),
        # GodRays 2 with a Scale of 0, which it renders as 1e-5: the copies
        # of the first passes are scaled down to almost a point, and each
        # pass widens its filter to the footprint, up to 64 pixels (SupportExt
        # 183a814; 16 before). The reference renders are closer to a
        # narrower limit: with 16 pixels, ours matched them within 7.93e-3.
        # A limit on the filter width, not a defect of either; not matched.
        # Measured: 1.6e-2 at most, at 3 pixels from the center, 7.93e-3
        # elsewhere; 53 of the 1024 pixels past 1e-3, which its twin allows.
        ("GodRays scale 0", twin(55, 0.017))],
}

# The compatibility mode (see above): the deviations measured in that build,
# of the 1024 pixels past the tolerance (1e-3): "translate 3 -2" 124, up to
# 0.646; with "rotate 10" 88, up to 0.0065 (the model explains it); with
# "skew 0.2" 118, up to 0.713; "scale 0" 31, up to 0.0154.
_COMPAT_TWINS = {
    "GodRays translate 3 -2, steps 3, full frame": twin(136, 0.71),
    "GodRays translate 3 -2, rotate 10, steps 3, full frame": twin(97, 0.0072),
    "GodRays translate 3 -2, skew 0.2, steps 3, full frame": twin(130, 0.78),
    "GodRays scale 0": twin(34, 0.017),
}
if COMPAT:
    KNOWN = {_issue: [(_n, _COMPAT_TWINS.get(_n, _t)) for _n, _t in _entries]
             for _issue, _entries in KNOWN.items()}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"skewX": "skew", "skewY": "skew"}
