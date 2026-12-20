"""The compatibility cases of Sparkles (net.sf.openfx.Sparkles, #613)."""

import math

from cases.common import DOCUMENTED, IMAGES, PAR, PROJECT, case, cx, ofx_id, twin

CASES = []

SPARKLES = ofx_id("Sparkles")

IMAGES["sparkles_bg"] = {
    "nuke": ("0.1", "0.2", "0.3", "0.5"),
    "py": lambda x, y: (.1, .2, .3, .5),
    "box": (0, 0) + PROJECT,
}

# The directions of the rays are random, from Seed, in both hosts, and their
# generators differ: with one ray (Rays 1), the cases turn each host's ray up
# (+y, where the lengths in pixels and in canonical coordinates are the same)
# with Rotation. At Seed 23, our ray points at 114.0594 degrees (the hash of
# Seed, see Sparkles.cpp), and the reference's at 167.179 at a pixel aspect
# ratio of 1 (probe s8). The reference's star is not round at another pixel
# aspect ratio: a ray of angle t ends at Size (cos t, PAR sin t) in canonical
# coordinates, before Rotation, which turns it in canonical coordinates
# (probe s8: at PAR 2 its ray points at 155.5 degrees and is 7 % longer, at
# 16/15 at 166.355 and 0.34 % longer, each Rotation adding to it exactly). Ours
# keeps the star round (a ray of angle t ends at Size (cos t, sin t)); the
# cases set the reference's Rotation and Size so that its ray is ours.
_T_REFERENCE = math.radians(167.179)


def _reference_ray(anamorphic=1.):
    """The direction (degrees, canonical) and the length factor of the
    reference's Seed-23 ray at PAR, stretched by Anamorphic, before
    Rotation."""
    x = anamorphic * math.cos(_T_REFERENCE)
    y = PAR * math.sin(_T_REFERENCE) / anamorphic
    return math.degrees(math.atan2(y, x)), math.hypot(x, y)


_UP_REFERENCE = 90 - _reference_ray()[0]
_SIZE_REFERENCE = 80 / _reference_ray()[1]
_UP_OURS = 90 - 114.0594
# Our Seed whose ray points at 166.944 degrees, near the reference's (166.94403),
# for the cases where the ray's own direction matters (Anamorphic stretches the
# star before Rotation, Sparks selects the rays by their direction in it)
_SEED_AS_REFERENCE = 1073278
_T_SEED_AS_REFERENCE = math.radians(166.94403)
_LIGHT = (300, 200)
# the band around the ray (80 pixels up from the light)
_BAND = (290, 196, 311, 290)


def _sparkles(name, knobs, params, region=_BAND, image="sparkles_bg",
              **kwargs):
    """A Sparkles case of one ray up from _LIGHT, of Size 80, on
    sparkles_bg (or image)."""
    kwargs.setdefault("channels", "rgba")
    kwargs.setdefault("tolerance", 1e-5)
    knobs = dict({"position": list(_LIGHT), "size": _SIZE_REFERENCE,
                  "ray_nb": 1, "rotation": _UP_REFERENCE}, **knobs)
    params = dict({"position": [cx(_LIGHT[0] + .5), _LIGHT[1] + .5],
                   "size": 80, "rayNb": 1, "rotation": _UP_OURS}, **params)
    CASES.append(case("Sparkles " + name, ("Sparkles", knobs),
                      (SPARKLES, params), input=image,
                      clips={"Source": image}, project_format=True,
                      region=region, **kwargs))


# no ray: the input
_sparkles("rays 0", {"ray_nb": 0}, {"rayNb": 0})
_sparkles("thickness 0", {"ray_thick": 0}, {"rayThick": 0})
# one ray: the fade along it, its thickness, its color
_sparkles("one ray", {}, {})
for _falloff in (0, 1, 4):
    _sparkles("one ray, falloff %g" % _falloff, {"ray_falloff": _falloff},
              {"rayFalloff": _falloff})
for _thick in (.5, 1, 3):
    _sparkles("one ray, thickness %g" % _thick, {"ray_thick": _thick},
              {"rayThick": _thick})
_sparkles("one ray, size 40", {"size": 40 / _reference_ray()[1]}, {"size": 40})
_sparkles("one ray, brightness 2, color 1 0.5 0.25",
          {"brightness": 2, "color": [1, .5, .25]},
          {"brightness": 2, "color": [1, .5, .25]})
_sparkles("one ray, chroma spread 0.1", {"chroma_spread": .1},
          {"chromaSpread": .1})
_sparkles("one ray, triangle, thickness 3",
          {"triangle_thick": 1, "ray_thick": 3},
          {"triangleThick": 1, "rayThick": 3})
# Anamorphic: the star stretched by 1.5 along x and shrunk by it along y,
# then turned by Rotation; our ray of 166.944 degrees (_SEED_AS_REFERENCE)
# ends on the ellipse of 120 by 53.3 pixels. The reference's Rotation and Size
# put its stretched ray on ours (the length factor of its star at PAR, above,
# changes its ellipse by 0.3 % or less). The light is off the pixel centers
# (no hole, see KNOWN).
_OFF_LIGHT = (300.25, 200.25)


def _stretched(anamorphic, t):
    """The direction (degrees) and the length factor of our ray of angle t
    stretched by Anamorphic."""
    x, y = anamorphic * math.cos(t), math.sin(t) / anamorphic
    return math.degrees(math.atan2(y, x)), math.hypot(x, y)


for _name, _a, _rot, _region in (
        # at Rotation 0: 174.1 degrees, 117.5 pixels long
        ("anamorphic 1.5", 1.5, 0, (176, 186, 311, 216)),
        # turned to 45 degrees, where the ellipse stops it at 68.9 pixels
        ("anamorphic 1.5, rotation -129.1155", 1.5, -129.1155,
         (290, 190, 361, 261)),
        # turned to 90 degrees: 53.1 pixels long, 1.5 times brighter
        ("anamorphic 0.5, rotation -47.1513", .5, -47.1513,
         (290, 190, 311, 261))):
    _ours = _stretched(_a, _T_SEED_AS_REFERENCE)
    _ref = _reference_ray(_a)
    _sparkles("one ray, %s" % _name,
              {"position": list(_OFF_LIGHT), "anamorphic": _a,
               "rotation": _ours[0] + _rot - _ref[0],
               "size": 80 * _ours[1] / _ref[1]},
              {"position": [cx(_OFF_LIGHT[0] + .5), _OFF_LIGHT[1] + .5],
               "anamorphic": _a, "rotation": _rot,
               "seed": _SEED_AS_REFERENCE}, region=_region)

# a very negative Ray Falloff, beyond the slider: the ray brightens towards its end, every value of its
# cross-section clipped to 1, and keeps its width (the stretched ray turned up, 53.3 pixels long; the region is
# wide enough to see a ray widened by the tails of its cross-section)
_ours = _stretched(1.5, _T_SEED_AS_REFERENCE)
_ref = _reference_ray(1.5)
_UP_STRETCHED = 90 - _ours[0]
_sparkles("one ray, falloff -1000, anamorphic 1.5, thickness 1",
          {"position": list(_OFF_LIGHT), "anamorphic": 1.5, "ray_falloff": -1000,
           "ray_thick": 1, "rotation": 90 - _ref[0],
           "size": 80 * _ours[1] / _ref[1]},
          {"position": [cx(_OFF_LIGHT[0] + .5), _OFF_LIGHT[1] + .5],
           "anamorphic": 1.5, "rayFalloff": -1000, "rayThick": 1,
           "rotation": _UP_STRETCHED, "seed": _SEED_AS_REFERENCE},
          region=(280, 190, 321, 261))

# the Effects, the Sparkles mode and the visibility mask on the ray up (the
# probe cases of their params beyond the sliders, test_param_ranges.py)
IMAGES["sparkles_matte"] = {
    "nuke": ("0.1", "0.2", "0.3", "x < 305 ? 1 : 0"),
    "py": lambda x, y: (.1, .2, .3, 1. if x < 305 else 0.),
    "box": (0, 0) + PROJECT,
}
_sparkles("one ray, mask alpha, blur 10",
          {"vismask": "rgba.alpha", "vismask_size": 10},
          {"vismask": 4, "vismaskSize": 10}, image="sparkles_matte")
_sparkles("one ray, Sparkles, sparkle falloff 0.3",
          {"mode": "Sparkles", "spark_falloff": .3},
          {"mode": 1, "sparkFalloff": .3})
_sparkles("one ray, broken, 100%, breaks 0.3",
          {"broken_rays": 1, "broken_affected": 100, "broken_holes": .3},
          {"brokenRays": 1, "brokenAffected": 100, "brokenHoles": .3})
# (Sparks selects the rays by their direction in the star, before Rotation:
# ours with the seed whose ray is near the reference's, at 166.944 degrees)
_sparkles("one ray, sparks, direction 170, angle 30",
          {"sparks": 1, "sparks_direction": 170, "sparks_angle": 30},
          {"sparks": 1, "sparksDirection": 170, "sparksAngle": 30,
           "seed": _SEED_AS_REFERENCE,
           "rotation": 90 - math.degrees(_T_SEED_AS_REFERENCE)})
# (Sparkle Crawl has no effect in the Rays mode, in both: the one ray)
_sparkles("one ray, crawl, motion 40, direction 90",
          {"sparkle_crawl": 1, "motion": 40, "direction": 90},
          {"sparkleCrawl": 1, "motion": 40, "direction": 90})

# many rays, in each mode (random: DOCUMENTED below)
_FULL = (200, 100, 401, 301, 2)
for _mode, _n in (("Rays", 0), ("Sparkles", 1), ("Fireworks", 2)):
    _sparkles("50 rays, %s" % _mode, {"ray_nb": 50, "mode": _mode},
              {"rayNb": 50, "mode": _n}, region=_FULL)
# Sparkle Crawl at a Motion of 0: the Fireworks' streaks uncrawled, in both
# (#799, measured 2026-12-20: the reference's render is that of Crawl off,
# at any Ray Fade)
_sparkles("50 rays, Fireworks, crawl, motion 0",
          {"ray_nb": 50, "mode": "Fireworks", "sparkle_crawl": 1, "motion": 0},
          {"rayNb": 50, "mode": 2, "sparkleCrawl": 1, "motion": 0},
          region=_FULL)

# the region of the ray's body, above the light's pixel (and its hole)
_BODY = (290, 203, 311, 290)


def _twins(band_outliers, band_tolerance, body_outliers, body_tolerance):
    """The twins of a one-ray case: the band, and the ray's body alone."""
    return [twin(band_outliers, band_tolerance),
            dict(twin(body_outliers, body_tolerance), region=_BODY)]


KNOWN = {
    DOCUMENTED: [
        # Across a ray, both draw floor(5 Thickness) lines of unit mass spread
        # over the Thickness, antialiased by a Gaussian (the reference's
        # unclipped profiles of probe s11: masses 1, 1, 2, 3, 4 and 4.95 at
        # Thicknesses 0.2, 0.3, 0.4, 0.6, 0.8 and 1, a standard deviation of
        # 0.71 pixel at 0.2, ours 0.7), and both clip the rays' sum to 1
        # before the pixel's antialiasing (probe s9: the clipped profile has
        # the same soft shoulder at every Thickness, 0.57, 0.71, 0.80, 0.91
        # and 0.98 over a pixel, and its row sum is 2.61 at Thickness 1
        # where the unclipped profile clipped at the pixel centers gives
        # 2.95; ours clips on a grid of 4 x 4 points in the pixel). The
        # reference's profile moves by up to about 0.2 pixel across the ray
        # from row to row (0.55 / 1 / 0.93 at one row, 0.61 / 1 / 0.88 at the
        # next, ours 0.76 / 1 / 0.76 at Thickness 1), its row sums constant
        # within 1 % at the default Thickness and 3.5 % at 1 and 3, a wobble
        # that ours does not copy: the pixels of the ray differ, the sums
        # across it match within 1 % at Thicknesses 0.4 to 5 (probes s9 and
        # s11; ours clips with an antialiasing of 0.578 pixel, fitted to the
        # reference's sums), except at Thickness 1 and 3, where the
        # reference's row sums oscillate with a period of about 5 rows: ours
        # follows their peaks and is heavier in their troughs, about 4 % on
        # average. With Triangle, both thin the ray
        # linearly from Thickness at its start to 1 pixel at its end (probes
        # s12 and s13: thinner rays get thicker), their row sums within the
        # same wobble (5 % either way along the ray). Both start the
        # ray with a cap of half a pixel behind the start (probe p1: the row
        # sums behind the start are 0.25 and 0.01 of the ray's, as the
        # Gaussian edge gives), and end it with the same edge 1.3 pixels
        # before its length (Falloff 0: row sums 0.86, 0.29 and 0.02 over its
        # last three pixels). The reference also leaves a hole at the pixel of
        # the light when its Position is an integer (as here; it draws in
        # pixel-index coordinates, as Flare, whence the _LIGHT + 0.5 of ours):
        # that pixel keeps the input, between neighbours of the full ray (0
        # between 1 and 1 at Thickness 3), and the hole is gone at a light
        # moved by half a pixel along the ray (probe p1), a defect that ours
        # does not copy: the largest difference is on that pixel (0.43; 0.84
        # at Thickness 0.5, 1 at 1 and 3, 0.87 at Brightness 2). Each case
        # has two twins: the band, which has the hole, and the ray's body
        # from y = 203, which has none, each set just above its measure (in
        # the band, 261 to 639 of the 1974 pixels past the tolerance, up to 1
        # at the hole; in the body, 225 to 595 of the 1827, up to 0.34 at
        # Thickness 3 with Triangle, 0.24 and 0.26 at Thickness 1 and 3, 0.071
        # at the defaults: what remains in the body is the wobble, and the
        # near-start excess at Thickness 1 and 3). The mask, Broken Rays and
        # Sparks cases are the same ray (the mask's mean, the breaks near the
        # faded end and the selected ray agree).
        ("Sparkles one ray",
         _twins(506, 0.46, 469, 0.075)),
        # (Sparkle Crawl has no effect in the Rays mode, in both: the one
        # ray, #799)
        ("Sparkles one ray, crawl, motion 40, direction 90",
         _twins(506, 0.46, 469, 0.075)),
        ("Sparkles one ray, falloff 0",
         _twins(601, 0.46, 564, 0.093)),
        ("Sparkles one ray, falloff 1",
         _twins(568, 0.46, 531, 0.082)),
        ("Sparkles one ray, falloff 4",
         _twins(415, 0.46, 377, 0.063)),
        ("Sparkles one ray, thickness 0.5",
         _twins(544, 0.89, 507, 0.18)),
        ("Sparkles one ray, thickness 1",
         _twins(561, 1.01, 522, 0.25)),
        ("Sparkles one ray, thickness 3",
         _twins(659, 1.01, 613, 0.28)),
        ("Sparkles one ray, size 40",
         _twins(269, 0.46, 232, 0.062)),
        ("Sparkles one ray, brightness 2, color 1 0.5 0.25",
         _twins(534, 0.92, 497, 0.15)),
        ("Sparkles one ray, chroma spread 0.1",
         _twins(578, 0.46, 541, 0.12)),
        ("Sparkles one ray, triangle, thickness 3",
         _twins(604, 1.01, 559, 0.36)),
        ("Sparkles one ray, mask alpha, blur 10",
         _twins(504, 0.41, 469, 0.077)),
        ("Sparkles one ray, broken, 100%, breaks 0.3",
         _twins(483, 0.46, 445, 0.075)),
        ("Sparkles one ray, sparks, direction 170, angle 30",
         _twins(506, 0.46, 469, 0.075)),
        # The same antialiasing along the anamorphic rays (the light off the
        # pixel centers: no hole). Measured: 634 of 4050, 484 of 5041 and
        # 324 of 1491 pixels past the tolerance, up to 0.066, 0.094 and
        # 0.152 (where the ray starts).
        ("Sparkles one ray, anamorphic 1.5", twin(654, 0.07)),
        ("Sparkles one ray, anamorphic 1.5, rotation -129.1155",
         twin(499, 0.099)),
        ("Sparkles one ray, anamorphic 0.5, rotation -47.1513",
         twin(334, 0.16)),
        # Ray Falloff -1000, beyond the slider: both keep the ray's width,
        # every value of its cross-section clipped to 1 (probe s14: at a
        # pixel aspect ratio of 1 the reference's clipped band reaches 2.2,
        # 2 and 1.8 pixels beyond the half thickness at Thicknesses 0.2, 1
        # and 3, ours 2.3, 2.2 and 2.2, without its row-to-row wobble). The
        # reference has NaN and -inf on 18 pixels of the ray's core, a defect
        # that ours does not copy, and the end of its ray, cut by the
        # ellipse, reaches 3 pixels farther (to y = 257, ours 254), which no
        # probe explains yet (open, #782). The twin is the strip right of the core, before
        # that end, where a ray widened by its tails would light two more
        # columns. Measured: 64 of its 1170 pixels past the tolerance, up to
        # 0.5 (the wobble of the band's edge).
        ("Sparkles one ray, falloff -1000, anamorphic 1.5, thickness 1",
         dict(twin(66, 0.53), region=(303, 190, 321, 255))),
        # The random lengths of the Sparkles mode, even for the first ray: no
        # generator of the reference's is documented, ours hashes Seed (the
        # reference's ray is about 12 pixels long in the Sparkles mode, ours
        # 80, the longest). Measured: 478 of the 1974 pixels past the
        # tolerance, up to 0.279.
        ("Sparkles one ray, Sparkles, sparkle falloff 0.3", twin(493, 0.3)),
        # The random directions, lengths and positions of the rays: no
        # generator of the reference's is documented, ours hashes Seed.
        # Both add the rays up and clip their sum to 1 (probe s6).
        # Measured: 3339, 1927 and 1835 of the 10201 pixels past the
        # tolerance, up to 1 (the light's pixel), 1 and 0.789; rendertest's
        # "Sparkles default rays" and "Sparkles fireworks" check ours.
        ("Sparkles 50 rays, Rays", twin(3440, 1.01)),
        ("Sparkles 50 rays, Sparkles", twin(1985, 1.01)),
        ("Sparkles 50 rays, Fireworks", twin(1891, 0.83)),
        # the same streaks: Sparkle Crawl at a Motion of 0 draws them
        # uncrawled, in both
        ("Sparkles 50 rays, Fireworks, crawl, motion 0", twin(1891, 0.83)),
    ],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"triangleThick": "triangle_thick", "rayNb": "ray_nb",
               "vismaskSize": "vismask_size"}
