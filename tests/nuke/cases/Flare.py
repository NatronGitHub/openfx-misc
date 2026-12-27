"""The compatibility cases of Flare (net.sf.openfx.Flare, #613).

The compatibility mode, for a Flare built with -DFLARE_NK_COMPAT (Flare.cpp):
run the suite with FLARE_NK_COMPAT=1 in the environment. That build keeps the
reference's dent at the corners above a Corner Sharpness of 0.967, so the
cases of a sharpness of 0.98 pass (_COMPAT_FIXED, after KNOWN).
"""

import os

from cases.common import DOCUMENTED, IMAGES, PROJECT, case, cx, ofx_id, twin

CASES = []

FLARE = ofx_id("Flare")
COMPAT = os.environ.get("FLARE_NK_COMPAT") == "1"

# The input, the size of the project: a flat grey, with an alpha step at
# x = 360 pixels for the visibility mask (the red is the alpha's half).
IMAGES["flare_bg"] = {
    "nuke": ("0.1", "0.2", "0.3", "0.5"),
    "py": lambda x, y: (.1, .2, .3, .5),
    "box": (0, 0) + PROJECT,
}
IMAGES["flare_matte"] = {
    "nuke": ("x < 360 ? 0.5 : 0", "0.1", "0.1", "x < 360 ? 1 : 0"),
    "py": lambda x, y: (.5 if x < 360 else 0., .1, .1, 1. if x < 360 else 0.),
    "box": (0, 0) + PROJECT,
}

# The light of most cases: off the center of the project (360, 288 pixels),
# with flares of 40, 50 and 60 pixels that stay inside the project.
_LIGHT = (250, 200)
_SMALL = [40, 50, 60]


def _position(x, y):
    """The OFX position of a reference position, in canonical coordinates.

    The reference centers the flare on the center of the pixel of its
    position (x + 0.5, y + 0.5 in pixels); canonical x is the pixel x times
    the pixel aspect ratio, and the flare is round in canonical coordinates
    (its radii are canonical)."""
    return [cx(x + .5), y + .5]


def _flare(name, knobs, params, light=_LIGHT, radius=_SMALL, **kwargs):
    """A Flare case over the project (one pixel in 8x8), on flare_bg: the
    reference knobs and the OFX params, with the light and the radii given
    to both sides (light and radius None: the defaults of each side)."""
    kwargs.setdefault("channels", "rgba")
    kwargs.setdefault("tolerance", 1e-5)
    kwargs.setdefault("region", "project")
    image = kwargs.pop("image", "flare_bg")
    knobs, params = dict(knobs), dict(params)
    if light is not None:
        knobs.setdefault("position", list(light))
        params.setdefault("position", _position(*light))
    if radius is not None:
        knobs.setdefault("radius", list(radius))
        params.setdefault("radius", list(radius))
    CASES.append(case("Flare " + name, ("Flare", knobs), (FLARE, params),
                      input=image, clips={"Source": image},
                      project_format=True, **kwargs))


# the radial profile: Inner Color inside the inner radius, Ring Color at the
# middle radius, black beyond the outer radius, added to the input's RGB
_flare("defaults, light 100 300", {}, {}, light=(100, 300), radius=None)
_flare("light 250 200, radius 40 50 60", {}, {})
# a row through the light, every pixel
_flare("light 250 200, radius 40 50 60, row", {}, {},
       region=(180, 200, 320, 201))
_flare("radius 0 30 60", {}, {}, radius=[0, 30, 60])
_flare("size mult 1.5", {"size_mult": 1.5}, {"sizeMult": 1.5})
# a negative Size Mult: its absolute value (DOCUMENTED below)
_flare("size mult -1", {"size_mult": -1}, {"sizeMult": -1})
# ours draws the flare of the absolute value, as the reference does for a
# large negative value (DOCUMENTED below)
_flare("size mult -1, as 1", {"size_mult": 1}, {"sizeMult": -1})
_flare("anamorph -2, as 2", {"anamorph": 2}, {"anamorph": -2})
_flare("anamorph 2", {"anamorph": 2}, {"anamorph": 2})
_flare("ring 1 0.5 0.2, inner 0.1 0.3 0.6",
       {"ring_color": [1, .5, .2], "inner_color": [.1, .3, .6]},
       {"ringColor": [1, .5, .2], "innerColor": [.1, .3, .6]})
_flare("outer falloff 2 0.5 1", {"outer_falloff": [2, .5, 1]},
       {"outerFalloff": [2, .5, 1]})
_flare("inner falloff 0.5 2 1", {"inner_falloff": [.5, 2, 1]},
       {"innerFalloff": [.5, 2, 1]})
_flare("brightness 0.5 1 2", {"brightness": [.5, 1, 2]},
       {"brightness": [.5, 1, 2]})

# the chromatic effects
for _spread in (.1, -.2):
    _flare("chroma spread %g" % _spread, {"chroma_spread": _spread},
           {"chromaSpread": _spread})
_flare("chroma shift 10, angle 30",
       {"chroma_shift": 10, "chroma_shift_angle": 30},
       {"chromaShift": 10, "chromaShiftAngle": 30})
_flare("chroma shift 10, angle 30 rel",
       {"chroma_shift": 10, "chroma_shift_angle": 30,
        "chroma_shift_angle_add": 1},
       {"chromaShift": 10, "chromaShiftAngle": 30, "chromaShiftAngleRel": 1})

# the position of the flare on the line from the light to the center of the
# project (DOCUMENTED below); the light near the center keeps the flare in
# the project at the ends of the Offset slider (the probe case of Offset in
# test_param_ranges)
for _offset in (.5, 1, -1):
    _flare("offset %g" % _offset, {"offset": _offset}, {"offset": _offset})
_flare("offset 0.5, light 350 280", {"offset": .5}, {"offset": .5},
       light=(350, 280))

# the polygon: Edge Flattening, Corner Sharpness, Corners and their angle
for _flat, _sharp in ((1, 1), (1, 0), (.5, .5), (1, .5), (1, .98)):
    _flare("flattening %g, sharpness %g" % (_flat, _sharp),
           {"flattening": _flat, "sharpness": _sharp},
           {"flattening": _flat, "sharpness": _sharp})
# the rounded-corner law at other numbers of corners and sharpnesses (0.98:
# beyond the fit's 0.95, where the reference dents the corners, DOCUMENTED
# below)
for _flat, _sharp, _corners, _angle in ((1, .25, 3, 0), (.75, .8, 7, 10),
                                        (1, .98, 3, 0)):
    _flare("flattening %g, sharpness %g, corners %g, angle %g"
           % (_flat, _sharp, _corners, _angle),
           {"flattening": _flat, "sharpness": _sharp, "corners": _corners,
            "corners_angle": _angle},
           {"flattening": _flat, "sharpness": _sharp, "corners": _corners,
            "cornersAngle": _angle})
# (corners 8, angle 20: float rounding at the edges of the octagon, 1.8e-5)
for _corners, _angle, _tol in ((3, 0, 1e-5), (8, 20, 1e-4), (2, 0, 1e-5)):
    _flare("flattening 1, sharpness 1, corners %g, angle %g"
           % (_corners, _angle),
           {"flattening": 1, "sharpness": 1, "corners": _corners,
            "corners_angle": _angle},
           {"flattening": 1, "sharpness": 1, "corners": _corners,
            "cornersAngle": _angle}, tolerance=_tol)
_flare("flattening 1, sharpness 1, corners 4, angle rel",
       {"flattening": 1, "sharpness": 1, "corners": 4, "corner_angle_add": 1},
       {"flattening": 1, "sharpness": 1, "corners": 4, "cornersAngleRel": 1})

# the asymmetry
_flare("asym repeat 3, multiplier 0.2",
       {"asym_repeat": 3, "asym_multiplier": .2},
       {"asymRepeat": 3, "asymMultiplier": .2})
_flare("asym repeat 3, multiplier 0.2, falloff 2, angle 30",
       {"asym_repeat": 3, "asym_multiplier": .2, "asym_falloff": 2,
        "asym_angle": 30},
       {"asymRepeat": 3, "asymMultiplier": .2, "asymFalloff": 2,
        "asymAngle": 30})
_flare("asym repeat 2, multiplier 0, angle rel",
       {"asym_repeat": 2, "asym_multiplier": 0, "asym_angle_add": 1},
       {"asymRepeat": 2, "asymMultiplier": 0, "asymAngleRel": 1})

# the visibility: the light leaves the project (the flare is large enough to
# be seen from there), In and Out
_BIG = [300, 350, 400]
for _x in (700, 800, 900):
    _flare("visibility, light %d 288" % _x, {}, {}, light=(_x, 288),
           radius=_BIG)
_flare("visibility in 0.5 out 1, light 500 400",
       {"vis_in": .5, "vis_out": 1}, {"visIn": .5, "visOut": 1},
       light=(500, 400), radius=_BIG)
# Out below In: Out comes first, the flare is invisible from Out on (the
# light is at 1.05 of the half diagonal, the flare halfway to the center)
_flare("visibility in 2 out 0.9, light 760 560, offset 0.5",
       {"vis_in": 2, "vis_out": .9, "offset": .5},
       {"visIn": 2, "visOut": .9, "offset": .5}, light=(760, 560))
# Out below In within the sliders, the light between them (at 1.75 half
# diagonals; the flare, large, reaches into the frame): invisible, as Out
# comes first; with In and Out the other way round, it fades
_flare("visibility in 2 out 1.5, light 1060 688",
       {"vis_in": 2, "vis_out": 1.5}, {"visIn": 2, "visOut": 1.5},
       light=(1060, 688), radius=[300, 400, 500])
_flare("visibility in 1.5 out 2, light 1060 688",
       {"vis_in": 1.5, "vis_out": 2}, {"visIn": 1.5, "visOut": 2},
       light=(1060, 688), radius=[300, 400, 500])
# the visibility mask: the input's alpha (or red) around the light, away
# from the step of flare_matte (1 or 0 there) and across it (DOCUMENTED below)
for _x in (330, 390, 358):
    _flare("vis mask alpha, light %d 288" % _x,
           {"vis_mask": "rgba.alpha"}, {"visMask": 4}, light=(_x, 288),
           image="flare_matte")
# the mask's kernel across the step at other blurs, 8 and 6 (7.5 and 5.6
# pixels along x)
for _size in (8, 6):
    _flare("vis mask alpha, blur %g, light 362 288" % _size,
           {"vis_mask": "rgba.alpha", "vis_mask_size": _size},
           {"visMask": 4, "visMaskSize": _size}, light=(362, 288),
           image="flare_matte")
_flare("vis mask red, blur 10, light 330 288",
       {"vis_mask": "rgba.red", "vis_mask_size": 10},
       {"visMask": 1, "visMaskSize": 10}, light=(330, 288),
       image="flare_matte")


# the presets: the button after the knobs of the case (the position)
def _preset(name, button, button_ofx, then=None, then_ofx=None, **kwargs):
    post = "nuke.frame(0)\nn[%r].execute()" % button
    params = {button_ofx: None}
    for knob, value in (then or {}).items():
        post += "\nn[%r].setValue(%r)" % (knob, value)
    params.update(then_ofx or {})
    _flare("preset " + name, {}, params, radius=None, nuke_post=post,
           **kwargs)


_preset("LgRainbow", "LgRainbow", "presetLgRainbow", light=(300, 250))
_preset("Bright", "Bright", "presetBright")
_preset("ManyBright", "ManyBright", "presetManyBright")
_preset("Symmetry4", "Symmetry4", "presetSymmetry4")
# MultiPenta's 18 random flares, as one flare (its other values)
_preset("MultiPenta, repeat 1", "MultiPenta", "presetMultiPenta",
        {"mult_num": 1}, {"multNum": 1})

# several flares: the random variations (DOCUMENTED below)
_flare("repeat 3, size 0.5", {"mult_num": 3, "mult_size": .5},
       {"multNum": 3, "multSize": .5})

KNOWN = {
    DOCUMENTED: [
        # The reference draws its flare in pixel-index coordinates: a light
        # at P (pixels) is drawn centered at P + 0.5, the center of pixel P,
        # a translation of the whole drawing by half a pixel. The cases
        # absorb this for the light (see _position), but the reference's
        # center of the project, the other end of the Offset line, is then
        # half a pixel off too: (w/2 + 0.5, h/2 + 0.5) in our coordinates.
        # Its visibility mask and its own Radial node use pixel centers: the
        # mask is read around P itself (on an alpha step at x = 100, the
        # mask's half point is at P = 100.0 exactly, at Mask Blur 2 and 6,
        # probe b1; the case "vis mask alpha, light 358 288"
        # below), and Radial's area centered at 100 (90 to 110) is centered
        # at 100 (pixels 99 and 100 equal), where its Flare at 100 is
        # centered at 100.5 (pixel 100 the brightest; probe p1, 201x201
        # format): the reference's Flare is inconsistent with its own mask
        # and Radial, a defect not copied. In OFX
        # canonical coordinates, which put the center of pixel i at
        # i + 0.5, ours centers the flare at Position and the project at
        # its center. Measured: the flare moves by half a pixel times
        # Offset; 0.057 at most at Offset 0.5 (89 pixels), 0.108 and 0.114
        # at 1 and -1 (98 and 93 pixels), 0.054 with the light near the
        # center (91 pixels).
        ("Flare offset 0.5", twin(95, .063)),
        # the same half pixel in the visibility: the reference's distance of
        # the light from its center of the project, half a pixel off, moves
        # the fade between In and Out. Measured: 224 of the 6480 pixels past
        # the tolerance, up to 0.0047 (In 1.5, Out 2, the light at 1.75).
        ("Flare visibility in 1.5 out 2, light 1060 688", twin(235, .005)),
        ("Flare offset 1", twin(105, .12)),
        ("Flare offset -1", twin(100, .125)),
        ("Flare offset 0.5, light 350 280", twin(96, .06)),
        # The angles relative to the light's direction (Chroma Shift Angle,
        # Corners Angle and Asymmetry Angle with their Rel options, and
        # LgRainbow, which sets Asymmetry Rel) take that direction in the
        # reference as atan2 of the offsets in pixels; ours takes it in
        # canonical coordinates, where the picture's angles are true. At
        # the project's pixel aspect ratio (768/720), the two differ by
        # about 1.8 degrees for this light; an angle taken in pixels at a
        # non-square pixel aspect ratio is a defect, not copied. Probe p1: at
        # a pixel aspect ratio of 2, a light at (60, 60) pixels and Corners
        # Angle Rel draw the square of a fixed angle of 45 degrees, the
        # direction to the center of the project in pixels (26.6 degrees in
        # the picture). Measured:
        # 0.0495 at most on 155 pixels (chroma shift), 0.0317 on 166
        # (asymmetry), 8.5e-4 on 601 (LgRainbow), 0.815 on 61 (corners 4,
        # with the gap below).
        ("Flare chroma shift 10, angle 30 rel", twin(160, .055)),
        ("Flare asym repeat 2, multiplier 0, angle rel", twin(175, .035)),
        ("Flare preset LgRainbow", twin(620, 9.5e-4)),
        ("Flare flattening 1, sharpness 1, corners 4, angle rel",
         twin(65, .85)),
        # With sharp corners (Edge Flattening 1, Corner Sharpness 1), the
        # reference draws no flare on the row of pixels through the center
        # of the flare, from the center toward its first corner (the angle 0
        # exactly): the input shows through a one-pixel line. It is a
        # defect (the polygon is closed on both sides of that line): probe
        # p1 shows the line only when the center is exactly on a pixel
        # center (a light at 100, 100), and none at 100.25, 100.25. Ours
        # draws the polygon there. Measured: 0.993 and 0.997 at most (the
        # whole flare, Inner Color 1 on a grey of 0.3), on 9 pixels.
        ("Flare flattening 1, sharpness 1", twin(10, 1.)),
        ("Flare flattening 1, sharpness 1, corners 3, angle 0",
         twin(10, 1.)),
        # MultiPenta: the center of the project of the offset cases (Offset
        # 0.1); its rounded corners (Edge Flattening 0.82, Corner Sharpness
        # 0.73) follow the law fitted to the reference's renders (see
        # Flare.md). Measured: 1.05e-3
        # at most, on 39 pixels of its ring.
        ("Flare preset MultiPenta, repeat 1", twin(42, 1.2e-3)),
        # The visibility mask, where the light is near the alpha step at x =
        # 360: the reference's renders match a mask read around P, half a
        # pixel from the center of its flare (see the offset cases). Ours
        # weighs the pixels by 1 - smoothstep(|d| / r), r the Mask Blur in
        # pixels along x (Mask Blur / pixel aspect ratio) and along y; the
        # reference's renders match this kernel only with r replaced by 64 /
        # k, where k is 64 / r rounded to an integer of at least 1, and with d
        # k rounded to an integer (probes m1 to m3 of #794: an impulse mask at
        # Mask Blur 1.5 to 16, the light moved by 1/8 pixel, within 2e-8): a
        # radius of 64 / k (32 at 30, 10.67 at 10, 3.76 at 4 here) and the
        # light moved by up to 1 / (2 k) pixel, exact at powers of 2 up to 64
        # with the light on a 1 / k grid, a quantization defect, not copied.
        # At the default Mask Blur here, the half pixel changes the mask by
        # 0.071 and the quantization by 1e-3 (the mask of 0.923 in the
        # reference, 0.853 in ours; read at the reference's P, ours would be
        # 0.927). Measured: 0.0701, 0.034 and 0.0603 at most on 166 pixels
        # (Mask Blur 4, 8 and 6).
        ("Flare vis mask alpha, light 358 288", twin(175, .075)),
        ("Flare vis mask alpha, blur 8, light 362 288", twin(175, .037)),
        ("Flare vis mask alpha, blur 6, light 362 288", twin(175, .065)),
        # The random variations of several flares (Repeat above 1) come
        # from a random number generator of the reference that is not
        # documented: ours draws them from a hash of the seeds and of the
        # index of the flare, so the flares are not where the reference
        # puts them. Measured: 2.68 at most, on 592 pixels; the twin
        # bounds them, and rendertest's "Flare repeat 3" checks our flares.
        ("Flare repeat 3, size 0.5", twin(600, 3.)),
        # A negative Size Mult: the reference draws the flare of its
        # absolute value when the flare is large (probe f6, 201x201 format,
        # radii 10 20 30 at 100 100: the profile of radii 33 66 99 at -3.3,
        # 100 200 300 at -10 in 401x401, Inner Color everywhere at -1000),
        # but nothing when it is small (-3 and above there: a cull that
        # depends on the size of the image, a jump from nothing to the whole
        # flare). Ours draws the flare of the absolute value at every
        # negative size, continuous at 0. Measured: the whole flare, 0.999
        # at most on 166 pixels.
        ("Flare size mult -1", twin(171, 1.)),
        # Above a Corner Sharpness of 0.967, the reference's corners are a
        # little nearer than the ends of their rounded parts: a dent of 0.08
        # %, 0.5 % and 1.3 % of the radius at 0.97, 0.98 and 0.99, which the
        # law fitted below 0.95 (Flare.md, The polygon) gives with its
        # coefficient beta(s) negative there. A dent at the corners of a
        # polygon whose corners are being sharpened is a defect, not copied:
        # ours clamps beta(s) at 0, so that the end of each edge is the arc
        # through the end of its straight part (FLARE_NK_COMPAT keeps the
        # dent, and these cases pass in that build). Measured: 0.0124 at most
        # on 7 pixels (5 corners), 0.0609 on 5 (3 corners), at the corners.
        ("Flare flattening 1, sharpness 0.98", twin(10, .015)),
        ("Flare flattening 1, sharpness 0.98, corners 3, angle 0",
         twin(8, .07)),
    ],
}

# The compatibility mode (see the module's docstring): its corners keep the
# reference's dent above a Corner Sharpness of 0.967.
_COMPAT_FIXED = ["Flare flattening 1, sharpness 0.98",
                 "Flare flattening 1, sharpness 0.98, corners 3, angle 0"]
if COMPAT:
    KNOWN = {_issue: [(_n, _t) for _n, _t in _entries
                      if _n not in _COMPAT_FIXED]
             for _issue, _entries in KNOWN.items()}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "chromaShiftAngleRel": "chroma_shift_angle_add",
    "cornersAngleRel": "corner_angle_add",
    "asymAngleRel": "asym_angle_add",
    "presetMultiPenta": "MultiPenta",
    "presetLgRainbow": "LgRainbow",
    "presetBright": "Bright",
    "presetManyBright": "ManyBright",
    "presetSymmetry4": "Symmetry4",
    "presetReset": "all",
}
