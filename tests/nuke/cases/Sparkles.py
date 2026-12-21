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
# The mask's weights (the impulse probe of #794: an alpha impulse, the light
# moved by 1/4 pixel, Mask Blurs 2 to 8): the mean of the mask around the light,
# weighted by one minus the smoothstep of the distance over Mask Blur
# (LightUtils.h). The mask is the row y = 200 alone (the same pixels along x,
# whose weights then sum to 1 at any pixel aspect ratio), and the light is on
# that row's bottom edge, or 1/4 or 1/2 pixel above it, where the reference's
# renders center its mask (in pixel coordinates; ours centers its mask at the
# same point, and the reference's ray is then half a pixel right of ours). The
# ray is thick (Thickness 5) and does not fade (Ray Falloff 0), and the
# compared pixels are inside its core, clipped to 1 in both: each is the input
# plus the mask's mean. The reference's renders match ours exactly at these
# blurs and lights; (1 - t^2)^2 is 0.008 to 0.015 off. At other blurs they match
# a radius of 64 / k pixels (as Flare's, see Flare.md; not copied): 2.2e-3 off
# at a Mask Blur of 6.5.
IMAGES["sparkles_row"] = {
    "nuke": ("0.1", "0.2", "0.3", "y == 200 ? 1 : 0"),
    "py": lambda x, y: (.1, .2, .3, 1. if y == 200 else 0.),
    "box": (0, 0) + PROJECT,
}
for _blur, _y in ((2, 200), (4, 200.25), (8, 200.5)):
    _sparkles("one ray, mask alpha row, blur %g, light %g" % (_blur, _y),
              {"position": [_LIGHT[0], _y], "vismask": "rgba.alpha",
               "vismask_size": _blur, "ray_thick": 5, "ray_falloff": 0},
              {"position": [cx(_LIGHT[0]), _y], "vismask": 4,
               "vismaskSize": _blur, "rayThick": 5, "rayFalloff": 0},
              image="sparkles_row", region=(299, 212, 302, 260),
              tolerance=1e-3)
# The Sparkles and Fireworks modes draw rays from the center, of random
# lengths, in both: the reference's Seed-23 ray is 20.3 pixels long at a Size
# of 150 (probe q12, 2026-12-20: its end's half-value 1.3 pixels before that,
# as the Rays mode's), ours is the longest, of Size; the cases give each host
# its Size, and ours the seed whose ray points near the reference's, so that
# the crawl's direction from the ray is the same
_SPARK_SIZE_REFERENCE = 150 / _reference_ray()[1]
_SPARK_LENGTH = 20.3
_SPARK_BAND = (290, 196, 311, 226)
_UP_SEED_AS_REFERENCE = 90 - math.degrees(_T_SEED_AS_REFERENCE)


def _spark_ray(name, knobs, params):
    """A one-ray case of the Sparkles or Fireworks mode: the ray up from
    _LIGHT, 20.3 pixels long in both."""
    _sparkles(name, dict({"size": _SPARK_SIZE_REFERENCE}, **knobs),
              dict({"size": _SPARK_LENGTH, "seed": _SEED_AS_REFERENCE,
                    "rotation": _UP_SEED_AS_REFERENCE}, **params),
              region=_SPARK_BAND)


# the profiles along the ray (probes q12 and q15)
for _mode, _n in (("Sparkles", 1), ("Fireworks", 2)):
    for _rf, _sf in ((1, 0), (2, .05), (1, .3)):
        _spark_ray("one ray, %s, falloff %g, sparkle falloff %g"
                   % (_mode, _rf, _sf),
                   {"mode": _mode, "ray_falloff": _rf, "spark_falloff": _sf},
                   {"mode": _n, "rayFalloff": _rf, "sparkFalloff": _sf})
# Sparkle Crawl on the ray (probes q7, q8, q11, q12 and q16): the ray grows
# (Direction opposite it, in the star) or shrinks (Direction along it), at a
# speed of 1; the period; Ray Fade in the Sparkles mode (the default 30, at the
# default Ray Falloff 2), and none in the Fireworks mode
_GROW_REFERENCE = math.degrees(_T_REFERENCE) + 180
_GROW_OURS = math.degrees(_T_SEED_AS_REFERENCE) + 180
for _mode, _n in (("Fireworks", 2), ("Sparkles", 1)):
    for _what, _m, _grow in (("grows, motion 8", 8, True),
                             ("shrinks, motion 8", 8, False),
                             ("grows, motion 30", 30, True),
                             ("motion 0", 0, True)):
        _d = (_GROW_REFERENCE, _GROW_OURS) if _grow else \
            (_GROW_REFERENCE - 180, _GROW_OURS - 180)
        _spark_ray("one ray, %s, crawl %s" % (_mode, _what),
                   {"mode": _mode, "sparkle_crawl": 1, "motion": _m,
                    "direction": _d[0], "ray_falloff": 1},
                   {"mode": _n, "sparkleCrawl": 1, "motion": _m,
                    "direction": _d[1], "rayFalloff": 1})
_spark_ray("one ray, Sparkles, crawl grows, motion 8, ray fade 0",
           {"mode": "Sparkles", "sparkle_crawl": 1, "motion": 8,
            "direction": _GROW_REFERENCE, "ray_falloff": 1,
            "fadeTolerance": 0},
           {"mode": 1, "sparkleCrawl": 1, "motion": 8,
            "direction": _GROW_OURS, "rayFalloff": 1, "fadeTolerance": 0})
_spark_ray("one ray, Sparkles, crawl grows, motion -5",
           {"mode": "Sparkles", "sparkle_crawl": 1, "motion": -5,
            "direction": _GROW_REFERENCE, "ray_falloff": 1,
            "fadeTolerance": 0},
           {"mode": 1, "sparkleCrawl": 1, "motion": -5,
            "direction": _GROW_OURS, "rayFalloff": 1, "fadeTolerance": 0})
# a negative Ray Falloff in the Sparkles and Fireworks modes, beyond the
# slider, and on an uncrawled ray of the Sparkles mode, which Ray Fade darkens
for _mode, _n in (("Sparkles", 1), ("Fireworks", 2)):
    _spark_ray("one ray, %s, falloff -1, sparkle falloff 0.05" % _mode,
               {"mode": _mode, "ray_falloff": -1, "spark_falloff": .05},
               {"mode": _n, "rayFalloff": -1, "sparkFalloff": .05})
_spark_ray("one ray, Sparkles, crawl motion 0, falloff -1",
           {"mode": "Sparkles", "sparkle_crawl": 1, "motion": 0,
            "ray_falloff": -1},
           {"mode": 1, "sparkleCrawl": 1, "motion": 0, "rayFalloff": -1})
# a ray shorter than its end edge (1.2 pixels), uncrawled at a Motion of 0: the
# same as without Sparkle Crawl
for _crawl in ("", ", crawl motion 0"):
    _sparkles("one ray, Fireworks%s, length 1.2" % _crawl,
              dict({"mode": "Fireworks", "ray_falloff": 1,
                    "size": _SPARK_SIZE_REFERENCE * 1.2 / _SPARK_LENGTH},
                   **({"sparkle_crawl": 1, "motion": 0} if _crawl else {})),
              dict({"mode": 2, "rayFalloff": 1, "size": 1.2,
                    "seed": _SEED_AS_REFERENCE,
                    "rotation": _UP_SEED_AS_REFERENCE},
                   **({"sparkleCrawl": 1, "motion": 0} if _crawl else {})),
              region=(296, 196, 305, 205))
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
# Sparkle Crawl at a Motion of 0: the Fireworks rays uncrawled, at any Ray
# Fade (#799), and in the Sparkles mode at the default Ray Fade, no ray (#783:
# the reference's render is the input), in both
_sparkles("50 rays, Fireworks, crawl, motion 0",
          {"ray_nb": 50, "mode": "Fireworks", "sparkle_crawl": 1, "motion": 0},
          {"rayNb": 50, "mode": 2, "sparkleCrawl": 1, "motion": 0},
          region=_FULL)
_sparkles("50 rays, Sparkles, crawl, motion 0",
          {"ray_nb": 50, "mode": "Sparkles", "sparkle_crawl": 1, "motion": 0},
          {"rayNb": 50, "mode": 1, "sparkleCrawl": 1, "motion": 0},
          region=_FULL)
# Sparkle Crawl at a Motion of 20: the rays opposite Direction grow from the
# center, those towards it shrink back to it (random rays: DOCUMENTED below)
_sparkles("50 rays, Sparkles, crawl, motion 20",
          {"ray_nb": 50, "mode": "Sparkles", "sparkle_crawl": 1, "motion": 20},
          {"rayNb": 50, "mode": 1, "sparkleCrawl": 1, "motion": 20},
          region=_FULL)
_sparkles("50 rays, Fireworks, crawl, motion 20, direction 90",
          {"ray_nb": 50, "mode": "Fireworks", "sparkle_crawl": 1, "motion": 20,
           "direction": 90},
          {"rayNb": 50, "mode": 2, "sparkleCrawl": 1, "motion": 20,
           "direction": 90},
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
        # that ours does not copy, and the end of its ray reaches 3 pixels
        # farther (to y = 257, ours 254). In the reference's renders, a
        # stretched ray ends with a cut: at Ray Falloff 1, its last row keeps
        # 0.66 of the ray at Anamorphic 1.5 and 0.94 at 2, where at
        # Anamorphic 1 the ray fades out over its last pixels (probe s782b,
        # this case at Ray Falloffs 1 to -1000), so the clipped ray of a very
        # negative Ray Falloff is lit up to that cut; ours keeps the
        # antialiased end of every ray, whose growth stops at the edge of the
        # end (not copied: a cut aliases). The twin is the strip right of
        # the core, before that end, where a ray widened by its tails would
        # light two more columns. Measured: 64 of its 1170 pixels past the tolerance, up to
        # 0.5 (the wobble of the band's edge).
        ("Sparkles one ray, falloff -1000, anamorphic 1.5, thickness 1",
         dict(twin(66, 0.53), region=(303, 190, 321, 255))),
        # The Sparkles and Fireworks modes on the one ray (probes q12, q14
        # and q15 of #794, one ray at Sizes 150 and 600, Ray Falloff 0 to 5,
        # Sparkle Falloff 0 to 1): in both, every mode draws its rays from
        # the center, the Sparkles and Fireworks modes with the same random
        # lengths, and the ray is P(t) ** RayFalloff, with t from 0 at the
        # center to 1 at the end of the ray, and P = SparkleFalloff min(t,
        # 1/2) + sin(2 pi (t - 1/2)) / 2 beyond t = 1/2 in the Sparkles
        # mode (brightest at three quarters of the ray), 2 SparkleFalloff
        # min(t, 1/2) + sin(pi (t - 1/2)) in the Fireworks mode (brightest
        # at its end). The cases give each host its Size, so that both rays
        # are 20.3 pixels long. What differs is the antialiasing and the
        # row-to-row wobble across the ray of "Sparkles one ray", here on
        # the band of the short ray, where the profile changes fastest.
        # Measured: 77, 72 and 127 (Sparkles), 83, 98 and 138 (Fireworks)
        # of the 630 pixels past the tolerance, up to 0.0745, 0.0517,
        # 0.0878, 0.074, 0.0816 and 0.0965.
        ("Sparkles one ray, Sparkles, falloff 1, sparkle falloff 0",
         twin(80, 0.078)),
        ("Sparkles one ray, Sparkles, falloff 2, sparkle falloff 0.05",
         twin(75, 0.055)),
        ("Sparkles one ray, Sparkles, falloff 1, sparkle falloff 0.3",
         twin(131, 0.092)),
        ("Sparkles one ray, Fireworks, falloff 1, sparkle falloff 0",
         twin(86, 0.078)),
        ("Sparkles one ray, Fireworks, falloff 2, sparkle falloff 0.05",
         twin(101, 0.086)),
        ("Sparkles one ray, Fireworks, falloff 1, sparkle falloff 0.3",
         twin(142, 0.1)),
        # Sparkle Crawl on the one ray (probes q7, q8, q11, q12, q16 and q17
        # of #794: one ray and 12 rays, Motion -5 to 80 and 1000 to 1080,
        # Direction every 30 degrees, Rotation 60, Anamorphic 1.5, Ray Fade
        # 0 to 50): in both, the end of each ray moves along it at a speed
        # of -cos(a - Direction) per unit of Motion, where a is the ray's
        # angle in the star (after Anamorphic, before Rotation: the crawl
        # turns with the star), with no random factor (fitted: a scale of
        # 1.005, a residual of 0.004); a ray opposite Direction grows from
        # the center, one towards it shrinks back to it, and the rays near
        # right angles barely move (ours draws a ray at exactly right angles
        # whole). The end starts again after the ray's length (a period of
        # 19 and 38 Motion units for rays of 19 and 38 pixels), a negative
        # Motion runs the crawl backwards, and at Motion 0 the rays are
        # uncrawled. In the Sparkles mode only, Ray Fade multiplies P,
        # before the power of Ray Falloff, by (length - end) / RayFade, up
        # to 1: an uncrawled ray is dark at any Ray Fade above 0, and Ray
        # Fade does nothing at 0 and below, at a Ray Falloff of 0, or in the
        # Fireworks mode. The reference's lengths move by whole pixels (its
        # row sums step by one pixel's worth, held over 1 / speed Motion
        # units), a raster step that ours does not copy: ours moves the end
        # continuously, and the largest differences are at the ray's end,
        # where the Fireworks profile is brightest (and, at Motion 30, past
        # one period, where the two periods' rounding differs most). The
        # rest is the profiles' antialiasing, as above. These cases fail on
        # a build with another crawl law (the previous one: up to 0.56).
        # Measured, in the order below: 62, 79, 82 and 125 (Fireworks), 50,
        # 60, 66, 57 and 87 (Sparkles) of the 630 pixels past the tolerance,
        # up to 0.0858, 0.149, 0.295, 0.0777, 0.0354, 0.0196, 0.0254, 0.0824
        # and 0.0512; "one ray, Sparkles, crawl motion 0" matches (no ray
        # in both).
        ("Sparkles one ray, Fireworks, crawl grows, motion 8",
         twin(65, 0.09)),
        ("Sparkles one ray, Fireworks, crawl shrinks, motion 8",
         twin(82, 0.156)),
        ("Sparkles one ray, Fireworks, crawl grows, motion 30",
         twin(85, 0.31)),
        ("Sparkles one ray, Fireworks, crawl motion 0",
         twin(129, 0.082)),
        ("Sparkles one ray, Sparkles, crawl grows, motion 8",
         twin(52, 0.038)),
        ("Sparkles one ray, Sparkles, crawl shrinks, motion 8",
         twin(62, 0.021)),
        ("Sparkles one ray, Sparkles, crawl grows, motion 30",
         twin(68, 0.027)),
        ("Sparkles one ray, Sparkles, crawl grows, motion 8, ray fade 0",
         twin(59, 0.087)),
        ("Sparkles one ray, Sparkles, crawl grows, motion -5",
         twin(90, 0.054)),
        # A negative Ray Falloff in the Sparkles and Fireworks modes: in both,
        # the ray is 1 / P ** |RayFalloff|, its sum clipped to 1, so that it is
        # bright where P is small, and an uncrawled ray of the Sparkles mode,
        # whose P Ray Fade makes 0, is bright along its whole length, not dark.
        # The light's pixel keeps the input in the reference's renders: the
        # hole at an integer Position of "Sparkles one ray" above, not copied
        # (gone with the light moved by half a pixel along the ray, probe r3 of
        # #794), which shows here because ours is 1 there. The rest is the
        # profiles' antialiasing and the reference's row-to-row wobble across
        # the clipped ray, which reaches its side columns, and the last row of
        # the uncrawled ray. Measured: 142, 142 and 78 of the 630 pixels past
        # the tolerance, up to 1 (the light's pixel); the twins leave out the
        # rows up to the light's (124, 124 and 60 of 525, up to 0.458, 0.481
        # and 0.75).
        ("Sparkles one ray, Sparkles, falloff -1, sparkle falloff 0.05",
         dict(twin(126, 0.47), region=(290, 201, 311, 226))),
        ("Sparkles one ray, Fireworks, falloff -1, sparkle falloff 0.05",
         dict(twin(126, 0.49), region=(290, 201, 311, 226))),
        ("Sparkles one ray, Sparkles, crawl motion 0, falloff -1",
         dict(twin(62, 0.77), region=(290, 201, 311, 226))),
        # A ray shorter than the edge of its end (1.2 pixels): Sparkle Crawl
        # at a Motion of 0 draws it uncrawled in both, the same as without
        # it. The reference's renders step a ray's length by whole pixels
        # (#794: rays of 0.3 to 5 pixels): nothing below 1 pixel, one dot of
        # unit mass around the light up to 2 pixels, one more dot per pixel
        # beyond, a step that ours does not copy. The dot is as bright as the
        # brightest point of the ray's inner half: the Sparkle Falloff in the
        # Fireworks mode (0.05 here; also checked at 0.15 and 0.3), half of
        # it in the Sparkles mode (at Ray Falloffs 1 and 2), the start's 1 in
        # the Rays mode. Ours draws that dot below 1.8 pixels, where it and
        # the ray have the same geometry and mass (Sparkles.cpp), and blends
        # to the ray's own profile up to 2.8 pixels (its brightness moves by
        # 2 % at most at 1.8 and 2.8). What differs here is the light's
        # pixel, the reference's hole at an integer Position (see "Sparkles
        # one ray"): 0.0166 there, and at most 0.0022 elsewhere. The twin
        # allows that pixel alone past 0.0025, which a render without the ray
        # fails (6 pixels past 0.0025, up to 0.0064).
        ("Sparkles one ray, Fireworks, length 1.2",
         dict(twin(1, 0.017), tolerance=0.0025)),
        ("Sparkles one ray, Fireworks, crawl motion 0, length 1.2",
         dict(twin(1, 0.017), tolerance=0.0025)),
        # The random directions and lengths of the rays: no generator of the
        # reference's is documented, ours hashes Seed. In both, the rays
        # start at the center, with the profiles of the one-ray cases
        # above, and both add the rays up and clip their sum to 1 (probe
        # s6). Measured: 3339, 1938 and 2043 of the 10201 pixels past the
        # tolerance, up to 1 (the light's pixel), 0.594 and 0.79; rendertest's
        # "Sparkles default rays", "Sparkles sparkles mode" and "Sparkles
        # fireworks" check ours.
        ("Sparkles 50 rays, Rays", twin(3440, 1.01)),
        ("Sparkles 50 rays, Sparkles", twin(1990, 0.62)),
        ("Sparkles 50 rays, Fireworks", twin(2100, 0.83)),
        # the same rays: Sparkle Crawl at a Motion of 0 draws them
        # uncrawled, in both (in the Sparkles mode, at the default Ray Fade,
        # no ray in both: "50 rays, Sparkles, crawl, motion 0" matches)
        ("Sparkles 50 rays, Fireworks, crawl, motion 0", twin(2100, 0.83)),
        # Sparkle Crawl on the random rays, with the law of the one-ray
        # cases above: the twins bound the difference of the random stars,
        # and they also pass on a build with another crawl law, so the
        # one-ray cases and rendertest's crawl means guard the law.
        # Measured: 704 and 932 of the 10201 pixels past the tolerance, up
        # to 0.428 and 0.847.
        ("Sparkles 50 rays, Sparkles, crawl, motion 20", twin(730, 0.45)),
        ("Sparkles 50 rays, Fireworks, crawl, motion 20, direction 90",
         twin(960, 0.86)),
    ],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"triangleThick": "triangle_thick", "rayNb": "ray_nb",
               "vismaskSize": "vismask_size"}
