"""The compatibility cases of ScreenKeyer (net.sf.openfx.ScreenKeyer).

The reference is the keyer that the reference host's Keyer menu creates for
a colour-difference key against one screen colour (an OFX node of its own,
OFXuk.co.thefoundry.keylight.keylight_v201; harness.nuke_command runs it).
Its inputs are Source, InM, OutM and Bg, as ScreenKeyer's clips.

The images are a screen colour mixed with pseudo-random foreground colours
in five steps (from the pure screen to the pure foreground), with an alpha
that varies, so that every case sees keyed, partly keyed and opaque pixels.
"""

import os

from cases.common import (DOCUMENTED, HEIGHT, IMAGES, PAR, WIDTH, _HASH, case,
                          twin, value_twin)

CASES = []

NODE = "OFXuk.co.thefoundry.keylight.keylight_v201"
PLUGIN = "net.sf.openfx.ScreenKeyer"

# The reference's knob -> our param, for the knobs that a case sets.
PARAM_NAMES = {
    "unpremultiply": "unPreMultiply", "screenColor": "screenColour",
    "despillBiasIsAlphaBias": "gangBiases", "screenPreBlur": "preBlur",
    "screenDilate": "screenGrowShrink", "screenReplace": "screenReplaceMethod",
    "screenReplaceColor": "screenReplaceColour", "shadowGain": "lowGain",
    "midtonesGain": "midGain", "highlightsGain": "highGain",
    "insideReplace": "insideReplaceMethod",
    "insideReplaceColor": "insideReplaceColour",
    "cropXMethod": "SourceXMethod", "cropYMethod": "SourceYMethod",
    "cropEdgeColor": "SourceEdgeColour", "cropLeft": "SourceCropL",
    "cropRight": "SourceCropR", "cropBottom": "SourceCropB",
    "cropTop": "SourceCropT",
}
_OFX_NAME = {v: k for k, v in PARAM_NAMES.items()}

# The reference's formats have square pixels unless a case sets nuke_par:
# with the PAR of hostDemo's project on its source and no spatial processing
# or pre-blur, the reference loses the last column of that source (see "PAR
# of the project" below).
#
# ScreenKeyer's spatial sizes are pixels whatever the pixel aspect ratio,
# so on hostDemo (whose clips have its project's PAR, 16/15) they act as
# the same number of pixels as the reference's on square pixels. The
# reference multiplies them by its source's pixel aspect ratio: the cases at
# a nuke_par other than 1 are documented differences (behaviour 6 of #729).


def _ofx_params(knobs):
    params = {}
    for knob, value in knobs.items():
        name = _OFX_NAME.get(knob, knob)
        if isinstance(value, bool):
            value = int(value)
        elif isinstance(value, tuple):
            value = list(value)
        params[name] = value
    return params


# The compatibility mode, for a ScreenKeyer built with -DSCREENKEYER_KL_COMPAT
# (ScreenKeyer-compat.md): run the suite with SCREENKEYER_KL_COMPAT=1 in the
# environment. That build multiplies its sizes by its source's pixel aspect
# ratio, hostDemo's 16/15, as the reference does: the reference side of every
# case with a spatial size then renders at that aspect too, so that the sizes
# compare like for like. The PAR 2 cases are included: hostDemo's clips keep
# its project's aspect, so that mode cannot test the build at an aspect of 2,
# and those cases repeat the checks at 16/15. The cases without a spatial
# size keep square pixels, where the reference keeps the last column of its
# source (see "PAR of the project"). The documented differences that this
# build reproduces are expected to pass (_COMPAT_FIXED, at the end).
COMPAT = os.environ.get("SCREENKEYER_KL_COMPAT") == "1"
_SPATIAL = ("preBlur", "screenClipRollback", "screenGrowShrink",
            "screenSoftness", "screenDespotBlack", "screenDespotWhite")


def sk(name, knobs, source="sk_blue", inm=None, outm=None, bg=None,
       **kwargs):
    """A case: the reference node and ScreenKeyer with the same knobs."""
    nuke_knobs = {k: (list(v) if isinstance(v, tuple) else v)
                  for k, v in knobs.items()}
    clips = {"Source": source}
    for clip, image in (("InM", inm), ("OutM", outm), ("Bg", bg)):
        if image:
            clips[clip] = image
    # The reference side of every case is set up here only (its knobs, its
    # inputs, one render thread). With several threads, the reference's
    # renders of the grow change from one render to the next, along rows
    # whose place moves with the number of threads; with one, they are
    # deterministic.
    args = dict(nuke_inputs=[source, inm, outm, bg], clips=clips,
                channels="rgba", tolerance=1e-4, context="general",
                nuke_par=1., nuke_threads=1)
    args.update(kwargs)
    if COMPAT and any(knobs.get(k) for k in _SPATIAL):
        args["nuke_par"] = PAR
    # The reference sets the Screen Balance from each Screen Colour edit only
    # on a node whose panel was opened, never on these scripted nodes, while
    # hostDemo's params are user edits: balanceSet, set first, keeps ours from
    # changing the balance too (the rule has its own rendertest).
    params = dict(balanceSet=1, **_ofx_params(knobs))
    return case(name, (NODE, nuke_knobs), (PLUGIN, params), **args)


# Images. _mix(x, y) is the foreground amount, 0 (the screen) to 1, in five
# steps; the foreground is the "hash" colour.
_MIX = "(fmod(7 * x + 3 * y, 5) / 4)"
_ALPHA = "(fmod(x + 2 * y, 4) / 3)"
_HASHX = ["(fmod(%d * x * x + %d * y + %d * x * y, %d) / %d)"
          % (a, b, c, m, m) for a, b, c, m in _HASH]

SCREENS = {"blue": (.2, .3, .9), "green": (.1, .8, .2), "red": (.8, .1, .3)}


def _hash3(x, y):
    return [((a * x * x + b * y + c * x * y) % m) / float(m)
            for a, b, c, m in _HASH]


def _screen_image(screen):
    def pixel(x, y):
        t = ((7 * x + 3 * y) % 5) / 4.
        h = _hash3(x, y)
        return tuple(s + (f - s) * t for s, f in zip(screen, h)) + (
            ((x + 2 * y) % 4) / 3.,)
    nuke = tuple("(%r + (%s - %r) * %s)" % (s, f, s, _MIX)
                 for s, f in zip(screen, _HASHX)) + (_ALPHA,)
    return {"nuke": nuke, "py": pixel}


for _name, _screen in SCREENS.items():
    IMAGES["sk_" + _name] = _screen_image(_screen)


# The blue screen image with one pixel of 1e6 in its blue channel, at
# (16, 16): finite, far above the image's range (for the pre-blur's sums).
def _sk_big(x, y):
    p = IMAGES["sk_blue"]["py"](x, y)
    return p[:2] + (1e6,) + p[3:] if (x, y) == (16, 16) else p


IMAGES["sk_big"] = {
    "nuke": tuple(("x == 16 && y == 16 ? 1e6 : %s" % e) if i == 2 else e
                  for i, e in enumerate(IMAGES["sk_blue"]["nuke"])),
    "py": _sk_big}


# A mask: luminance rising with y, alpha with x.
def _sk_mask(x, y):
    lum = min(max((y - 6.) / 20., 0.), 1.)
    return lum, lum, lum, min(max((x - 8.) / 16., 0.), 1.)


IMAGES["sk_mask"] = {
    "nuke": ("min(max((y - 6) / 20, 0), 1)",) * 3
    + ("min(max((x - 8) / 16, 0), 1)",),
    "py": _sk_mask}

# The same mask on a box smaller than the source, black outside it (on the
# reference's side, a Crop with a black outside): hostDemo gives no pixels
# there, which ScreenKeyer reads as transparent black (kOfxStatFailed of
# clipGetImage in ofxImageEffect.h: "assume the image was black and
# transparent"), so an inverted component is 1 outside the box.
IMAGES["sk_mask_box"] = dict(IMAGES["sk_mask"], box=(8, 8, 24, 24),
                             black=True)


# Unpremultiply Result at tiny alphas, on an opaque warm colour (no blue
# saturation, so a matte of 1). First under an outside mask of alpha
# 1 - 2^(-10 - x / 2): the final alpha goes from 2^-10 at x = 0 (2^-15 at
# x = 10) down to 0 where the mask rounds to 1. The reference truncates the
# mask to a multiple of 1/65535, so its final alpha stays at least 1/65535
# until then; ours differs from it by less than 1/65535 (within the
# tolerance), and both divide the colour back to the warm colour.
IMAGES["sk_warm"] = {"nuke": ("0.8", "0.6", "0.3", "1"),
                     "py": lambda x, y: (.8, .6, .3, 1.)}
IMAGES["sk_tiny_outside"] = {
    "nuke": ("0", "0", "0", "1 - pow(2, -10 - x / 2.)"),
    "py": lambda x, y: (0., 0., 0., 1. - 2. ** (-10 - x / 2.))}
# Then through the source alpha, 2^(-10 - 14 x / 31), from 2^-10 down to
# 2^-24, the step of the reference's final alphas near 0.
IMAGES["sk_warm_tiny"] = {
    "nuke": ("0.8", "0.6", "0.3", "pow(2, -10 - 14 * x / 31.)"),
    "py": lambda x, y: (.8, .6, .3, 2. ** (-10 - 14 * x / 31.))}


# Source alphas outside [0, 1]: eight colours along x (the blue screen
# scaled by 1, 0.75, 0.5, 0.25 and 0, a warm foreground, black and a bright
# spill), eight source alphas along y, repeated every 8 pixels.
_RANGE_COLOURS = [tuple(c * f for c in (.2, .3, .9))
                  for f in (1., .75, .5, .25, 0.)] + [
                      (.8, .4, .2), (0., 0., 0.), (.6, .7, 1.2)]
_RANGE_ALPHAS = (-1., -.2, 0., .3, 1., 1.00001, 1.5, 3.)


def _sk_alpha_range(x, y):
    return _RANGE_COLOURS[x % 8] + (_RANGE_ALPHAS[y % 8],)


def _pick(var, values):
    """A Nuke expression of values[fmod(var, 8)]."""
    return "".join("fmod(%s, 8) == %d ? %r : " % (var, i, v)
                   for i, v in enumerate(values[:-1])) + repr(values[-1])


IMAGES["sk_alpha_range"] = {
    "nuke": tuple(_pick("x", [c[i] for c in _RANGE_COLOURS])
                  for i in range(3)) + (_pick("y", _RANGE_ALPHAS),),
    "py": _sk_alpha_range}


# A pure screen colour that is not a float, (0.3, 0.3, 0.65): its pixels key to
# alpha 0 exactly in the reference's renders. A key that compared the float
# pixel with the double Screen Colour would leave an alpha of about 1e-7
# there, above 2^-24, which Unpremultiply Result would divide into colour.
IMAGES["sk_pure_screen"] = {"nuke": ("0.3", "0.3", "0.65", "1"),
                            "py": lambda x, y: (.3, .3, .65, 1.)}


# A binary matte: an opaque warm block (no blue saturation) on the blue
# screen, its edges on the axes.
_BLOCK = "(x >= 10 && x < 22 && y >= 9 && y < 21)"


def _sk_block(x, y):
    if 10 <= x < 22 and 9 <= y < 21:
        return .8, .6, .3, 1.
    return .2, .3, .9, 1.


IMAGES["sk_block"] = {
    "nuke": tuple("%s ? %r : %r" % (_BLOCK, f, s)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_block}


# A vertical step: the warm foreground on the left half, the screen on the
# right (an edge along an axis, away from the image borders).
def _sk_step(x, y):
    del y  # along x
    return (.8, .6, .3, 1.) if x < 16 else (.2, .3, .9, 1.)


IMAGES["sk_step"] = {
    "nuke": tuple("x < 16 ? %r : %r" % (f, s)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_step}


# A ramp from the warm foreground (left) to the screen (right): a grey
# matte that falls from 1 to 0 along x.
def _sk_ramp(x, y):
    del y  # along x
    t = min(max((x - 4.) / 24., 0.), 1.)
    return tuple(f + (s - f) * t for f, s in zip((.8, .6, .3), (.2, .3, .9))
                 ) + (1.,)


_RAMP_T = "min(max((x - 4) / 24, 0), 1)"
IMAGES["sk_ramp"] = {
    "nuke": tuple("%r + (%r - %r) * %s" % (f, s, f, _RAMP_T)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_ramp}

# Grey steps: eight matte levels from 0 to 1 along x, four pixels each (the
# blue screen mixed with the warm foreground by t, whose matte is about
# 1.615 t up to 1).
def _sk_steps(x, y):
    del y  # along x
    t = (x // 4) / 7. * .619
    return tuple(s + (f - s) * t for f, s in zip((.8, .6, .3), (.2, .3, .9))
                 ) + (1.,)


_STEPS_T = "(floor(x / 4) / 7 * 0.619)"
IMAGES["sk_steps"] = {
    "nuke": tuple("%r + (%r - %r) * %s" % (s, f, s, _STEPS_T)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_steps}


# Grey levels: runs of 1 or 2 pixels at 11 matte levels from 0 to 1 along
# x (the same mix as the steps), for the rollback's rule with both clip
# levels at sizes that are not integers.
def _sk_greys(x, y):
    del y  # along x
    t = ((7 * (x // 2) + 3 * (x // 5)) % 11) / 10. * .619
    return tuple(s + (f - s) * t for f, s in zip((.8, .6, .3), (.2, .3, .9))
                 ) + (1.,)


_GREYS_T = "(fmod(7 * floor(x / 2) + 3 * floor(x / 5), 11) / 10 * 0.619)"
IMAGES["sk_greys"] = {
    "nuke": tuple("%r + (%r - %r) * %s" % (s, f, s, _GREYS_T)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_greys}

# Grey runs: runs of 1 to 5 pixels at random levels along x (the same mix
# as the steps, mattes from 0.09 to 0.99), where the reference's erosion by 3
# differs from ScreenKeyer's grow at one column (#717).
_RUNS = (.0548, .0548, .5128, .5128, .3726, .2772, .3066, .3066, .4701,
         .0728, .0728, .0728, .3307, .3307, .3307, .2756, .2756, .2756,
         .2756, .4722, .4722, .4722, .4722, .612, .612, .612, .612, .612,
         .4151, .4151, .4456, .4456)


def _sk_runs(x, y):
    del y  # along x
    t = _RUNS[x]
    return tuple(s + (f - s) * t for f, s in zip((.8, .6, .3), (.2, .3, .9))
                 ) + (1.,)


_RUNS_T = "".join("x < %d ? %r : " % (_x + 1, _t)
                  for _x, _t in enumerate(_RUNS[:-1])) + repr(_RUNS[-1])
IMAGES["sk_runs"] = {
    "nuke": tuple("%r + (%r - %r) * (%s)" % (s, f, s, _RUNS_T)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_runs}


# A fine ramp for the 16-bit mattes (#749): the screen matte (21/13 of the
# mix t on this screen and foreground) goes up by 1/8 of a 16-bit step,
# 1/524280, per pixel in raster order, from 19661/65535 (about 0.3), so that
# each step of 1/65535 is 8 pixels long; every matte is 1/16 of a step away
# from a multiple of 1/65535, far more than the rounding of either host's
# key. "_grey" adds 100 to every channel, which leaves the key unchanged
# and makes the colour large, so that a change of the matte by one step
# moves the colour well past the tolerance; but a float near 100 has an
# ulp of 7.6e-6, about 2/3 of a 16-bit step in the matte, so "_grey" does
# not keep the 1/16 step: it serves the outside mask only, which no
# spatial stage truncates, not the screen matte's truncation.
def _sk_fine_t(x, y):
    return (19661. + (x + 32. * y) / 8. + 1. / 16.) / 65535. * 13. / 21.


def _sk_fine(offset):
    def pixel(x, y):
        t = _sk_fine_t(x, y)
        return tuple(offset + s + (f - s) * t
                     for f, s in zip((.8, .6, .3), (.2, .3, .9))) + (1.,)
    t = "((19661 + (x + 32 * y) / 8 + 0.0625) / 65535 * 13 / 21)"
    return {"nuke": tuple("%r + %r + (%r - %r) * %s" % (offset, s, f, s, t)
                          for f, s in zip((.8, .6, .3), (.2, .3, .9)))
            + ("1",), "py": pixel}


IMAGES["sk_fine"] = _sk_fine(0.)
# (its self-test is relative: one float step at 100 is 7.6e-6)
IMAGES["sk_fine_grey"] = dict(_sk_fine(100.), noop={"relative": "rgb"})


# A grey random matte: 29 levels of the mix t from 0 to 0.62 (mattes from 0
# to 1), pseudo-random in x and y, where more pixels of the grow differ
# than on sk_blue, whose matte has larger steps (#717).
def _sk_grey_random_t(x, y):
    return (5 * x * x + 11 * y + 2 * x * y + 3 * x) % 29 / 29. * .62


_GREY_RANDOM_T = "(fmod(5 * x * x + 11 * y + 2 * x * y + 3 * x, 29) / 29 * 0.62)"
IMAGES["sk_grey_random"] = {
    "nuke": tuple("%r + (%r - %r) * %s" % (s, f, s, _GREY_RANDOM_T)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": lambda x, y: tuple(s + (f - s) * _sk_grey_random_t(x, y)
                             for f, s in zip((.8, .6, .3), (.2, .3, .9)))
    + (1.,)}

# Two-pixel cells: four 16 x 16 cells, each with a grey pixel at (6, 6) of
# the cell and a second one at an offset (1, 2), (0, 2), (3, 1) or (1, 3)
# from it, of mattes about 0.6 and 0.9 (swapped in two cells), on the
# screen. Each output pixel that both reach tells which of its two kernel
# offsets the grow visits first.
_CELLS = (((0, 0), (1, 2), .6, .9), ((16, 0), (0, 2), .9, .6),
          ((0, 16), (3, 1), .6, .9), ((16, 16), (1, 3), .9, .6))
_CELL_PIXELS = {}
for (_cx, _cy), (_ox, _oy), _a, _b in _CELLS:
    _CELL_PIXELS[(_cx + 6, _cy + 6)] = _a / 1.615
    _CELL_PIXELS[(_cx + 6 + _ox, _cy + 6 + _oy)] = _b / 1.615


def _sk_cells(x, y):
    t = _CELL_PIXELS.get((x, y), 0.)
    return tuple(s + (f - s) * t for f, s in zip((.8, .6, .3), (.2, .3, .9))
                 ) + (1.,)


_CELLS_T = "".join("x == %d && y == %d ? %r : " % (_x, _y, _t)
                   for (_x, _y), _t in sorted(_CELL_PIXELS.items())) + "0"
IMAGES["sk_cells"] = {
    "nuke": tuple("%r + (%r - %r) * (%s)" % (s, f, s, _CELLS_T)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_cells}

# A grow pair: on the screen, two grey pixels at (14, 16) and (14, 17), of
# mattes `first` and 1 (the matte is about 1.615 t up to 1), two pixels to
# the right of (12, 16) and (12, 17).
def _grow_pair(first):
    pixels = {(14, 16): first / 1.615, (14, 17): 1. / 1.615}

    def pixel(x, y):
        t = pixels.get((x, y), 0.)
        return tuple(s + (f - s) * t
                     for f, s in zip((.8, .6, .3), (.2, .3, .9))) + (1.,)
    expr = "".join("x == %d && y == %d ? %r : " % (_x, _y, _t)
                   for (_x, _y), _t in sorted(pixels.items())) + "0"
    return {"nuke": tuple("%r + (%r - %r) * (%s)" % (s, f, s, expr)
                          for f, s in zip((.8, .6, .3), (.2, .3, .9)))
            + ("1",), "py": pixel}


IMAGES["sk_grow_pair_99"] = _grow_pair(.99)
IMAGES["sk_grow_pair_1"] = _grow_pair(1.)

# Spots: the foreground on the left half with screen holes of 1 and 2
# pixels, the screen on the right half with foreground spots of 1 and 2
# pixels.
_FG_SPOT = ("(x == 24 && y == 8) || (x >= 24 && x < 26 && y >= 20 && y < 22)")
_HOLE = ("(x == 6 && y == 8) || (x >= 6 && x < 8 && y >= 20 && y < 22)")
_SPOTS_FG = "((x < 16 && !(%s)) || (%s))" % (_HOLE, _FG_SPOT)


def _sk_spots(x, y):
    hole = (x, y) == (6, 8) or (6 <= x < 8 and 20 <= y < 22)
    spot = (x, y) == (24, 8) or (24 <= x < 26 and 20 <= y < 22)
    if (x < 16 and not hole) or spot:
        return .8, .6, .3, 1.
    return .2, .3, .9, 1.


IMAGES["sk_spots"] = {
    "nuke": tuple("%s ? %r : %r" % (_SPOTS_FG, f, s)
                  for f, s in zip((.8, .6, .3), (.2, .3, .9))) + ("1",),
    "py": _sk_spots}



# The same holes without the spots (for Screen Despot Black, which fills
# holes), and the same spots on the screen alone (for Screen Despot White,
# which removes spots): without the foreground half, whose edge meets the
# image's top and bottom edges, where the reference's opening changes from
# run to run.
def _only(holes, spots):
    def pixel(x, y):
        hole = holes and ((x, y) == (6, 8) or (6 <= x < 8 and 20 <= y < 22))
        spot = spots and ((x, y) == (24, 8) or (24 <= x < 26 and 20 <= y < 22))
        if (holes and x < 16 and not hole) or spot:
            return .8, .6, .3, 1.
        return .2, .3, .9, 1.
    fg = "(%s%s)" % ("(x < 16 && !(%s))" % _HOLE if holes else "",
                     "(%s)" % _FG_SPOT if spots else "")
    return {"nuke": tuple("%s ? %r : %r" % (fg, f, s)
                          for f, s in zip((.8, .6, .3), (.2, .3, .9)))
            + ("1",), "py": pixel}


IMAGES["sk_holes"] = _only(True, False)
IMAGES["sk_white_spots"] = _only(False, True)

# A ramp of the blue primary over every level of a 1024-entry table:
# (0.1, 0.15, v) with v = (x + 32 y) / 1023, opaque (for the tuning curve).
IMAGES["sk_tuning_ramp"] = {
    "nuke": ("0.1", "0.15", "(x + %d * y) / 1023." % WIDTH, "1"),
    "py": lambda x, y: (.1, .15, (x + WIDTH * y) / 1023., 1.)}

BLUE = {"screenColour": SCREENS["blue"]}
GREEN = {"screenColour": SCREENS["green"]}
RED = {"screenColour": SCREENS["red"]}

# The key, the despill and the tuning.
CASES += [
    sk("ScreenKeyer defaults", {}),
    sk("ScreenKeyer blue screen", BLUE),
    sk("ScreenKeyer green screen", GREEN, source="sk_green"),
    sk("ScreenKeyer red screen", RED, source="sk_red"),
    sk("ScreenKeyer balance 0", dict(BLUE, screenBalance=0.)),
    sk("ScreenKeyer balance 1", dict(BLUE, screenBalance=1.)),
    sk("ScreenKeyer balance 0.2, green", dict(GREEN, screenBalance=.2),
       source="sk_green"),
    sk("ScreenKeyer gain 1.5", dict(BLUE, screenGain=1.5)),
    sk("ScreenKeyer gain 0.5", dict(BLUE, screenGain=.5)),
    sk("ScreenKeyer gain 0", dict(BLUE, screenGain=0.)),
    sk("ScreenKeyer alpha bias", dict(BLUE, alphaBias=(.4, .5, .7))),
    sk("ScreenKeyer alpha bias, a zero channel",
       dict(BLUE, alphaBias=(0., .5, .7))),
    sk("ScreenKeyer despill bias, not ganged",
       dict(BLUE, despillBias=(.6, .5, .3), gangBiases=False)),
    sk("ScreenKeyer despill bias, ganged (ignored)",
       dict(BLUE, despillBias=(.6, .5, .3))),
    sk("ScreenKeyer both biases", dict(BLUE, alphaBias=(.4, .5, .7),
                                       despillBias=(.6, .5, .3),
                                       gangBiases=False)),
    sk("ScreenKeyer shadow gain 1.5", dict(BLUE, lowGain=1.5)),
    sk("ScreenKeyer midtones gain 2", dict(BLUE, midGain=2.)),
    sk("ScreenKeyer highlights gain 0.3", dict(BLUE, highGain=.3)),
    sk("ScreenKeyer tuning, mid tones at 0.25",
       dict(BLUE, midPoint=.25, midGain=2., lowGain=.6)),
    sk("ScreenKeyer tuning, mid tones at 0.95",
       dict(BLUE, midPoint=.95, midGain=2., highGain=1.4)),
    sk("ScreenKeyer tuning, mid tones at 0", dict(BLUE, midPoint=0.,
                                                   highGain=.5)),
    sk("ScreenKeyer tuning, green, gain 1.5",
       dict(GREEN, midGain=.6, highGain=1.5, screenGain=1.5),
       source="sk_green"),
    sk("ScreenKeyer tuning, ramp of every level",
       dict(BLUE, midPoint=.5, lowGain=0., midGain=2., highGain=0.),
       source="sk_tuning_ramp"),
    # a grey screen keys nothing
    sk("ScreenKeyer grey screen", {"screenColour": (.5, .5, .5)}),
]

# The clip and the replace colours.
CASES += [
    sk("ScreenKeyer clip black 0.3", dict(BLUE, screenClipMin=.3)),
    sk("ScreenKeyer clip white 0.6", dict(BLUE, screenClipMax=.6)),
    sk("ScreenKeyer clip 0.2-0.7, None",
       dict(BLUE, screenClipMin=.2, screenClipMax=.7,
            screenReplaceMethod="None")),
    sk("ScreenKeyer clip 0.2-0.7, Source",
       dict(BLUE, screenClipMin=.2, screenClipMax=.7,
            screenReplaceMethod="Source")),
    sk("ScreenKeyer clip 0.2-0.7, Hard Colour",
       dict(BLUE, screenClipMin=.2, screenClipMax=.7,
            screenReplaceMethod="Hard Colour",
            screenReplaceColour=(.9, .2, .4))),
    sk("ScreenKeyer clip 0.2-0.7, Soft Colour",
       dict(BLUE, screenClipMin=.2, screenClipMax=.7,
            screenReplaceColour=(.9, .2, .4))),
    sk("ScreenKeyer clip white 0.6, black Soft Colour",
       dict(BLUE, screenClipMax=.6, screenReplaceColour=(0., 0., 0.))),
    sk("ScreenKeyer clip black 0.5 = clip white", dict(
        BLUE, screenClipMin=.5, screenClipMax=.5)),
    sk("ScreenKeyer clip inverted 0.7-0.2", dict(
        BLUE, screenClipMin=.7, screenClipMax=.2)),
]

# The masks and the source alpha.
for _comp in ("Luminance", "Inverted Luminance", "Alpha", "Inverted Alpha"):
    CASES.append(sk("ScreenKeyer inside mask, %s" % _comp,
                    dict(BLUE, insideComponent=_comp), inm="sk_mask"))
    CASES.append(sk("ScreenKeyer outside mask, %s" % _comp,
                    dict(BLUE, outsideComponent=_comp), outm="sk_mask"))
# inverted masks smaller than the source: 1 outside their box
CASES += [
    sk("ScreenKeyer inside mask, Inverted Luminance, smaller than the source",
       dict(BLUE, insideComponent="Inverted Luminance"), inm="sk_mask_box"),
    sk("ScreenKeyer inside mask, Inverted Luminance, smaller than the "
       "source, Combined Matte",
       dict(BLUE, insideComponent="Inverted Luminance",
            show="Combined Matte"), inm="sk_mask_box"),
    sk("ScreenKeyer outside mask, Inverted Alpha, smaller than the source",
       dict(BLUE, outsideComponent="Inverted Alpha"), outm="sk_mask_box"),
]
for _method in ("None", "Source", "Hard Colour", "Soft Colour"):
    CASES.append(sk("ScreenKeyer inside mask, %s, clip white 0.6" % _method,
                    dict(BLUE, insideComponent="Alpha", screenClipMax=.6,
                         insideReplaceMethod=_method,
                         insideReplaceColour=(.2, .7, .4)),
                    inm="sk_mask"))
CASES += [
    sk("ScreenKeyer inside and outside masks",
       dict(BLUE, insideComponent="Luminance", outsideComponent="Alpha"),
       inm="sk_mask", outm="sk_mask"),
    sk("ScreenKeyer inside mask, not ganged",
       dict(BLUE, insideComponent="Alpha", despillBias=(.6, .5, .3),
            gangBiases=False), inm="sk_mask"),
    sk("ScreenKeyer inside mask, component None",
       dict(BLUE, insideComponent="None"), inm="sk_mask"),
    # the inside mask adds to the processed matte, not to the Screen Matte
    # view's max(matte, despilled colour): they differ where Clip Black
    # lowers the matte below the despilled colour (Screen Replace None, so
    # that the colour is not lowered with the matte)
    sk("ScreenKeyer inside mask, clip black 0.5, Combined Matte",
       dict(BLUE, insideComponent="Alpha", screenClipMin=.5,
            screenReplaceMethod="None", show="Combined Matte"),
       inm="sk_mask"),
    sk("ScreenKeyer inside mask, clip black 0.5",
       dict(BLUE, insideComponent="Alpha", screenClipMin=.5,
            screenReplaceMethod="None"), inm="sk_mask"),
    sk("ScreenKeyer source alpha Normal",
       dict(BLUE, sourceAlphaHandling="Normal")),
    sk("ScreenKeyer source alpha Add To Inside Mask",
       dict(BLUE, sourceAlphaHandling="Add To Inside Mask")),
    sk("ScreenKeyer source alpha Add To Inside Mask, with InM",
       dict(BLUE, sourceAlphaHandling="Add To Inside Mask",
            insideComponent="Luminance"), inm="sk_mask"),
]

# Source alphas outside [0, 1] with Normal: the reference caps the source
# alpha at 1 and passes a negative one through (the colour goes negative);
# ScreenKeyer clamps it to [0, 1] (behaviour 1.9 of ScreenKeyer-compat.md)
for _view in ("Final Result", "Status"):
    CASES.append(sk("ScreenKeyer source alpha Normal, out of range, %s, rgb"
                    % _view,
                    dict(BLUE, sourceAlphaHandling="Normal", show=_view),
                    source="sk_alpha_range", channels="rgb"))

# Source alphas outside [0, 1] with Add To Inside Mask: the reference does
# not clamp the sum with the inside mask (above 1 the colour extrapolates),
# and a negative sum counts as 0; ScreenKeyer clamps the source alpha to
# [0, 1] first (behaviour 1.8 of ScreenKeyer-compat.md)
for _view, _inm in (("Final Result", None), ("Final Result", "sk_mask"),
                    ("Status", "sk_mask")):
    CASES.append(sk("ScreenKeyer source alpha Add To Inside Mask, out of "
                    "range, %s%s, rgb" % (_view, ", with InM" if _inm else ""),
                    dict(BLUE, sourceAlphaHandling="Add To Inside Mask",
                         show=_view, **({"insideComponent": "Alpha"}
                                        if _inm else {})),
                    source="sk_alpha_range", inm=_inm, channels="rgb"))

# The final alpha caps only the colour term at 1, so in the reference's
# renders it leaves [0, 1] with the source alpha (the Intermediate Result
# view clamps it); ScreenKeyer's stays within [0, 1]
for _view in ("Final Result", "Combined Matte", "Intermediate Result"):
    CASES.append(sk("ScreenKeyer source alpha Normal, out of range, %s"
                    % _view,
                    dict(BLUE, sourceAlphaHandling="Normal", show=_view),
                    source="sk_alpha_range"))
    CASES.append(sk("ScreenKeyer source alpha Add To Inside Mask, out of "
                    "range, %s, with InM" % _view,
                    dict(BLUE, sourceAlphaHandling="Add To Inside Mask",
                         insideComponent="Alpha", show=_view),
                    source="sk_alpha_range", inm="sk_mask"))
CASES.append(sk("ScreenKeyer source alpha Normal, out of range, "
                "unpremultiply",
                dict(BLUE, sourceAlphaHandling="Normal", unPreMultiply=True),
                source="sk_alpha_range"))

# The views, on one setup that uses every stage.
_ALL = dict(BLUE, screenClipMin=.1, screenClipMax=.8,
            insideComponent="Luminance", outsideComponent="Inverted Alpha",
            sourceAlphaHandling="Normal")
for _view in ("Source", "Source Alpha", "Screen Matte", "Inside Mask",
              "Outside Mask", "Combined Matte", "Status",
              "Intermediate Result", "Final Result", "Composite"):
    CASES.append(sk("ScreenKeyer view %s" % _view, dict(_ALL, show=_view),
                    inm="sk_mask", outm="sk_mask", bg="hash"))
CASES += [
    sk("ScreenKeyer view Composite without Bg", dict(BLUE, show="Composite")),
    sk("ScreenKeyer unpremultiply", dict(BLUE, unPreMultiply=True)),
    sk("ScreenKeyer unpremultiply, tiny alphas",
       dict(BLUE, unPreMultiply=True, outsideComponent="Alpha"),
       source="sk_warm", outm="sk_tiny_outside"),
    sk("ScreenKeyer unpremultiply, pure screen",
       {"screenColour": (.3, .3, .65), "unPreMultiply": True},
       source="sk_pure_screen"),
    sk("ScreenKeyer unpremultiply, tiny source alphas",
       dict(BLUE, unPreMultiply=True, sourceAlphaHandling="Normal"),
       source="sk_warm_tiny"),
    # every stage with Source Alpha Normal and Unpremultiply Result: where
    # the source alpha is 0, some of the reference's final alphas are float
    # residues of a few 1e-8 that its division turns into colour
    sk("ScreenKeyer unpremultiply, source alpha Normal, every stage",
       dict(BLUE, screenClipMin=.37, screenClipMax=.95, screenSoftness=3.9,
            insideComponent="Inverted Alpha", outsideComponent="Luminance",
            sourceAlphaHandling="Normal", unPreMultiply=True),
       inm="sk_mask", outm="sk_mask"),
    sk("ScreenKeyer view Status, clip", dict(BLUE, show="Status",
                                             screenClipMin=.3,
                                             screenClipMax=.6)),
]

# The crops.
_CROP = dict(BLUE, SourceCropL=.2, SourceCropR=.7, SourceCropB=.1,
             SourceCropT=.8, SourceEdgeColour=(.1, .9, .2, .5))
for _x, _y in (("Colour", "Colour"), ("Repeat", "Reflect"),
               ("Wrap", "Repeat"), ("Reflect", "Wrap"), ("Colour", "Wrap")):
    CASES.append(sk("ScreenKeyer crop %s, %s" % (_x, _y),
                    dict(_CROP, SourceXMethod=_x, SourceYMethod=_y)))
CASES += [
    sk("ScreenKeyer crop, view Source", dict(_CROP, show="Source",
                                             SourceXMethod="Reflect")),
    sk("ScreenKeyer crop inverted bounds", dict(
        BLUE, SourceCropL=.7, SourceCropR=.3, SourceXMethod="Wrap")),
    sk("ScreenKeyer crop equal bounds", dict(
        BLUE, SourceCropB=.4, SourceCropT=.4)),
    # the spatial processing runs on the kept rectangle, and the crop
    # method maps it outside
    sk("ScreenKeyer crop Repeat, Repeat, softness 2", dict(
        _CROP, SourceXMethod="Repeat", SourceYMethod="Repeat",
        screenSoftness=2.)),
    sk("ScreenKeyer crop Colour, Colour, softness 2", dict(
        _CROP, screenSoftness=2.)),
    # where the Colour method fills the source, ScreenKeyer's matte is the
    # Edge Colour's own key, the reference's the mean of its red, green and
    # blue (0.4667 here)
    sk("ScreenKeyer crop Colour, Repeat, softness 3, opaque Edge Colour",
       dict(_CROP, SourceYMethod="Repeat", screenSoftness=3.,
            SourceEdgeColour=(.8, .5, .1, 1.))),
    # the pre-blur alone: the cropped source is blurred over the whole image
    # (kept pixels near the crop see the Edge Colour), then the pixels that
    # a Colour crop fills key from the unblurred Edge Colour, and a Repeat
    # axis takes the blurred value of the nearest kept pixel
    sk("ScreenKeyer crop Colour, Colour, pre-blur 2", dict(
        _CROP, preBlur=2.)),
    sk("ScreenKeyer crop Repeat, Colour, pre-blur 2", dict(
        _CROP, SourceXMethod="Repeat", preBlur=2.)),
    # on a Reflect or Wrap axis, the pixels outside the crop take the blurred
    # matte of the kept pixel that the method maps them to
    sk("ScreenKeyer crop Reflect, Wrap, pre-blur 2", dict(
        BLUE, SourceCropL=.15, SourceCropR=.8, SourceCropB=.2,
        SourceCropT=.85, SourceXMethod="Reflect", SourceYMethod="Wrap",
        preBlur=2.)),
    sk("ScreenKeyer crop Wrap, Reflect, pre-blur 2", dict(
        BLUE, SourceCropL=.15, SourceCropR=.8, SourceCropB=.2,
        SourceCropT=.85, SourceXMethod="Wrap", SourceYMethod="Reflect",
        preBlur=2.)),
    sk("ScreenKeyer crop Colour, Colour, rollback 1", dict(
        _CROP, screenClipMax=.6, screenClipRollback=1.)),
    # the grows at the crop's edges (ScreenKeyer-compat.md, section 1.10),
    # with each crop method: a Repeat crop, where the default build differs
    # at the kept pixels only, the same crop with its left side on the
    # image's edge (the four kept edges repeat, that one too), a Colour crop
    # with a despot (two grows in a row), and a Wrap and Reflect crop, whose
    # method maps pixels farther than the nearest kept one
    sk("ScreenKeyer crop Repeat, Repeat, dilate 0.75", dict(
        _CROP, SourceXMethod="Repeat", SourceYMethod="Repeat",
        screenGrowShrink=.75)),
    sk("ScreenKeyer crop Repeat, Repeat, left 0, dilate 0.75", dict(
        _CROP, SourceCropL=0., SourceXMethod="Repeat",
        SourceYMethod="Repeat", screenGrowShrink=.75)),
    sk("ScreenKeyer crop Colour, Colour, despot black 0.75", dict(
        _CROP, screenDespotBlack=.75)),
    sk("ScreenKeyer crop Wrap, Reflect, dilate -1.2", dict(
        _CROP, SourceXMethod="Wrap", SourceYMethod="Reflect",
        screenGrowShrink=-1.2)),
]

# The spatial stages on the binary block.
CASES += [
    sk("ScreenKeyer softness 2", dict(BLUE, screenSoftness=2.),
       source="sk_block"),
    sk("ScreenKeyer softness 5", dict(BLUE, screenSoftness=5.),
       source="sk_block"),
    # a box radius of the image size less one (31), then far past it
    sk("ScreenKeyer softness 93, block", dict(BLUE, screenSoftness=93.),
       source="sk_block"),
    sk("ScreenKeyer softness 300, block", dict(BLUE, screenSoftness=300.),
       source="sk_block"),
    sk("ScreenKeyer softness 2, random", dict(BLUE, screenSoftness=2.)),
    sk("ScreenKeyer pre-blur 3", dict(BLUE, preBlur=3.)),
    sk("ScreenKeyer pre-blur 3, softness 2", dict(BLUE, preBlur=3.,
                                                   screenSoftness=2.)),
    sk("ScreenKeyer dilate 2", dict(BLUE, screenGrowShrink=2.),
       source="sk_block"),
    sk("ScreenKeyer dilate -2", dict(BLUE, screenGrowShrink=-2.),
       source="sk_block"),
    sk("ScreenKeyer dilate 1.5", dict(BLUE, screenGrowShrink=1.5),
       source="sk_block"),
    sk("ScreenKeyer despot black 2", dict(BLUE, screenDespotBlack=2.),
       source="sk_block"),
    sk("ScreenKeyer despot white 2", dict(BLUE, screenDespotWhite=2.),
       source="sk_block"),
    sk("ScreenKeyer rollback 1, clip white 0.5",
       dict(BLUE, screenClipMax=.5, screenClipRollback=1.)),
    sk("ScreenKeyer rollback 1, clip black 0.3",
       dict(BLUE, screenClipMin=.3, screenClipRollback=1.),
       source="sk_block"),
    # the larger sizes, on the grey (random) matte
    sk("ScreenKeyer dilate 2.5", dict(BLUE, screenGrowShrink=2.5)),
    sk("ScreenKeyer dilate 3", dict(BLUE, screenGrowShrink=3.)),
    sk("ScreenKeyer dilate -3", dict(BLUE, screenGrowShrink=-3.)),
    sk("ScreenKeyer dilate 2, random", dict(BLUE, screenGrowShrink=2.)),
    sk("ScreenKeyer dilate -1.5, random", dict(BLUE, screenGrowShrink=-1.5)),
]

# The order of the grow's offsets: from sqrt(2) up, a core rectangle of
# offsets comes first (1 by 1 half-sizes from sqrt(2) to 2, 1 by 2 at 2.5,
# 2 by 2 at 3.5, 2 by 3 at 4), then the others in raster order.
for _size in (2.5, 3.5, 4.):
    CASES.append(sk("ScreenKeyer dilate %g, cells" % _size,
                    dict(BLUE, screenGrowShrink=_size), source="sk_cells"))
# Just above sqrt(2) the core is already there, at 1.375 not yet (in the
# compatibility mode, 1.547 and 1.467: both have the core). The dilates past
# sqrt(2) keep the 3 pixels of the grow on grey mattes (documented
# differences, below).
for _size in (1.45, -1.45, 1.375):
    CASES.append(sk("ScreenKeyer dilate %g, random" % _size,
                    dict(BLUE, screenGrowShrink=_size)))
# The grow on a finer grey random matte, at whole and fractional sizes.
for _size in (3., -1.45):
    CASES.append(sk("ScreenKeyer dilate %g, grey random" % _size,
                    dict(BLUE, screenGrowShrink=_size),
                    source="sk_grey_random"))

# The grow is not monotone on grey mattes: at a Screen Dilate of 1.7,
# raising the first pixel of the grow pair from 0.99 to 1 lowers the pixel
# two to its left (behaviour "The grow skips dominated offsets" of
# ScreenKeyer-compat.md, section 2).
for _first in ("99", "1"):
    CASES.append(sk("ScreenKeyer dilate 1.7, grow pair %s"
                    % ("0.99" if _first == "99" else "1"),
                    dict(BLUE, screenGrowShrink=1.7),
                    source="sk_grow_pair_" + _first))

# The spatial stages on axis-aligned edges and isolated spots, at whole
# sizes (the operator of the reference matches there).
for _size in (1., 2., 3., -1., -2.):
    CASES.append(sk("ScreenKeyer dilate %g, step" % _size,
                    dict(BLUE, screenGrowShrink=_size), source="sk_step"))
# Fractional sizes where two neighbouring offsets both have fractional
# weights (about 0.414 to 1, and 1.236 to 1.5): the grow skips an offset
# whose heavier left or lower neighbour is at least as large, so the pixel
# just past the edge is 0.83395 at 0.75 (0.88971 with the whole chain).
for _size in (.6, .75, 1.3):
    CASES.append(sk("ScreenKeyer dilate %g, step" % _size,
                    dict(BLUE, screenGrowShrink=_size), source="sk_step"))
for _size in (1., 3.):
    CASES.append(sk("ScreenKeyer despot black %g, spots" % _size,
                    dict(BLUE, screenDespotBlack=_size), source="sk_spots"))
    CASES.append(sk("ScreenKeyer despot white %g, spots" % _size,
                    dict(BLUE, screenDespotWhite=_size), source="sk_spots"))
for _size in (1., 3., 4.):
    CASES.append(sk("ScreenKeyer despot black %g, holes" % _size,
                    dict(BLUE, screenDespotBlack=_size), source="sk_holes"))
    CASES.append(sk("ScreenKeyer despot white %g, white spots" % _size,
                    dict(BLUE, screenDespotWhite=_size),
                    source="sk_white_spots"))
CASES += [
    sk("ScreenKeyer despot black and white 1, spots",
       dict(BLUE, screenDespotBlack=1., screenDespotWhite=1.),
       source="sk_spots"),
    # A Hard Colour of 11 scales the change that the processing makes to the
    # matte, and with it the 16-bit conversion of the matte (documented
    # differences in both modes, below)
    sk("ScreenKeyer dilate 1, Hard Colour 11",
       dict(BLUE, screenGrowShrink=1., screenReplaceMethod="Hard Colour",
            screenReplaceColour=(11., 11., 11.))),
    sk("ScreenKeyer softness 1, Hard Colour 11",
       dict(BLUE, screenSoftness=1., screenReplaceMethod="Hard Colour",
            screenReplaceColour=(11., 11., 11.))),
    # The 16-bit mattes and masks of the reference's renders (#749), on the
    # fine ramp: a narrow clip window scales the matte's truncation before
    # the processing by 1000; a Hard Colour of 100 scales the conversion
    # after it (the replace adds the matte's change times that colour); a
    # colour of about 100 scales the outside mask's truncation.
    sk("ScreenKeyer dilate 1, clip 0.3005-0.3015, fine ramp",
       dict(BLUE, screenClipMin=.3005, screenClipMax=.3015,
            screenGrowShrink=1.), source="sk_fine"),
    sk("ScreenKeyer dilate 1, Hard Colour 100, fine ramp",
       dict(BLUE, screenGrowShrink=1., screenReplaceMethod="Hard Colour",
            screenReplaceColour=(100., 100., 100.)), source="sk_fine"),
    sk("ScreenKeyer softness 1, Hard Colour 100, fine ramp",
       dict(BLUE, screenSoftness=1., screenReplaceMethod="Hard Colour",
            screenReplaceColour=(100., 100., 100.)), source="sk_fine"),
    sk("ScreenKeyer outside mask Luminance, fine ramp, grey 100",
       dict(BLUE, outsideComponent="Luminance"), source="sk_fine_grey",
       outm="sk_mask"),
    sk("ScreenKeyer softness 3, step", dict(BLUE, screenSoftness=3.),
       source="sk_step"),
    sk("ScreenKeyer dilate 1, softness 2, step",
       dict(BLUE, screenGrowShrink=1., screenSoftness=2.), source="sk_step"),
    sk("ScreenKeyer rollback 1, clip white 0.6, ramp",
       dict(BLUE, screenClipMax=.6, screenClipRollback=1.),
       source="sk_ramp"),
    sk("ScreenKeyer rollback 1, clip black 0.3, ramp",
       dict(BLUE, screenClipMin=.3, screenClipRollback=1.),
       source="sk_ramp"),
    sk("ScreenKeyer rollback 1, clip 0.2-0.8, ramp",
       dict(BLUE, screenClipMin=.2, screenClipMax=.8,
            screenClipRollback=1.), source="sk_ramp"),
    sk("ScreenKeyer rollback 2, clip 0.2-0.8, ramp",
       dict(BLUE, screenClipMin=.2, screenClipMax=.8,
            screenClipRollback=2.), source="sk_ramp"),
    # both clip levels (ScreenKeyer.md, section 3.2: the cap is a dilation
    # of the black-clipped matte and the eroded clipped matte clipped again)
    sk("ScreenKeyer rollback 1, clip 0.2-0.8, steps",
       dict(BLUE, screenClipMin=.2, screenClipMax=.8,
            screenClipRollback=1.), source="sk_steps"),
    sk("ScreenKeyer rollback 1.5, clip 0.2-0.8, steps",
       dict(BLUE, screenClipMin=.2, screenClipMax=.8,
            screenClipRollback=1.5), source="sk_steps"),
    sk("ScreenKeyer rollback 3, clip 0.2-0.6, steps",
       dict(BLUE, screenClipMin=.2, screenClipMax=.6,
            screenClipRollback=3.), source="sk_steps"),
    sk("ScreenKeyer rollback 1.5, clip 0.3-0.6, grey levels",
       dict(BLUE, screenClipMin=.3, screenClipMax=.6,
            screenClipRollback=1.5), source="sk_greys"),
    sk("ScreenKeyer rollback 2.5, clip 0.2-0.8, grey levels",
       dict(BLUE, screenClipMin=.2, screenClipMax=.8,
            screenClipRollback=2.5), source="sk_greys"),
    # and in 2D, on the random grey matte
    sk("ScreenKeyer rollback 2.5, clip 0.2-0.8, random",
       dict(BLUE, screenClipMin=.2, screenClipMax=.8,
            screenClipRollback=2.5)),
    # the erosion of #717 at 3 on grey runs, alone and in the rollback
    sk("ScreenKeyer dilate -3, grey runs",
       dict(BLUE, screenGrowShrink=-3.), source="sk_runs"),
    sk("ScreenKeyer rollback 3, clip 0.15-0.55, grey runs",
       dict(BLUE, screenClipMin=.15, screenClipMax=.55,
            screenClipRollback=3.), source="sk_runs"),
    sk("ScreenKeyer rollback 0.5, clip 0.2-0.8, steps",
       dict(BLUE, screenClipMin=.2, screenClipMax=.8,
            screenClipRollback=.5), source="sk_steps"),
    sk("ScreenKeyer rollback 1, clip black 0.3, step",
       dict(BLUE, screenClipMin=.3, screenClipRollback=1.),
       source="sk_step"),
    # the pre-blur with the other stages
    sk("ScreenKeyer pre-blur 3, clip white 0.7",
       dict(BLUE, preBlur=3., screenClipMax=.7)),
    sk("ScreenKeyer pre-blur 2, clip black 0.3",
       dict(BLUE, preBlur=2., screenClipMin=.3)),
    sk("ScreenKeyer pre-blur 3, inside mask",
       dict(BLUE, preBlur=3., insideComponent="Luminance"), inm="sk_mask"),
    sk("ScreenKeyer pre-blur 3.2, inside mask",
       dict(BLUE, preBlur=3.2, insideComponent="Luminance"), inm="sk_mask"),
    sk("ScreenKeyer pre-blur 2, dilate 1, step",
       dict(BLUE, preBlur=2., screenGrowShrink=1.), source="sk_step"),
    sk("ScreenKeyer pre-blur 1.5, step", dict(BLUE, preBlur=1.5),
       source="sk_step"),
    # a finite value far above the range: the reference's pre-blur leaves
    # residues of it along its passes
    sk("ScreenKeyer pre-blur 2, a pixel of 1e6", dict(BLUE, preBlur=2.),
       source="sk_big"),
]

# Non-square pixels: the reference multiplies each size by its source's
# pixel aspect ratio, on both axes (a dilate of 1 at aspect 2 acts as 2
# pixels along x and y), where ScreenKeyer's sizes stay pixels (behaviour 6
# of #729). On hostDemo's PAR, the cases use sizes that the reference turns
# into a whole number of pixels.
for _par, _label, _sizes in ((2., "2", (1., 1.5)), (PAR, "of the project",
                                                     (1.875, 2.8125))):
    for _size in _sizes:
        CASES.append(sk("ScreenKeyer PAR %s, dilate %g, step"
                        % (_label, _size),
                        dict(BLUE, screenGrowShrink=_size), source="sk_step",
                        nuke_par=_par))
    _size = _sizes[0]
    CASES += [
        sk("ScreenKeyer PAR %s, dilate %g, block" % (_label, _size),
           dict(BLUE, screenGrowShrink=_size), source="sk_block",
           nuke_par=_par),
        sk("ScreenKeyer PAR %s, softness %g" % (_label, _size),
           dict(BLUE, screenSoftness=_size), source="sk_block",
           nuke_par=_par),
        sk("ScreenKeyer PAR %s, pre-blur %g, step" % (_label, _size),
           dict(BLUE, preBlur=_size), source="sk_step", nuke_par=_par),
        sk("ScreenKeyer PAR %s, despot black %g, holes" % (_label, _size),
           dict(BLUE, screenDespotBlack=_size), source="sk_holes",
           nuke_par=_par),
        # (spots of 1 and 2 pixels: a despot of 1 pixel keeps the larger)
        sk("ScreenKeyer PAR %s, despot white %g, spots" % (_label, _size),
           dict(BLUE, screenDespotWhite=_size), source="sk_spots",
           nuke_par=_par),
        sk("ScreenKeyer PAR %s, rollback %g, clip white 0.6, ramp"
           % (_label, _size),
           dict(BLUE, screenClipMax=.6, screenClipRollback=_size),
           source="sk_ramp", nuke_par=_par),
    ]

# Degenerate settings.
CASES += [
    # a screen whose saturation is 0 at balance 1: ScreenKeyer keys nothing,
    # the reference keys the pixels of negative saturation to transparent
    # black
    sk("ScreenKeyer zero-saturation screen",
       {"screenColour": (.1, .7, .7), "screenBalance": 1.}),
    # the same screen at other gains, where ScreenKeyer's saturation stays
    # exactly 0
    sk("ScreenKeyer zero-saturation screen, gain 1.5",
       {"screenColour": (.1, .7, .7), "screenBalance": 1.,
        "screenGain": 1.5}),
    sk("ScreenKeyer zero-saturation screen, gain 0.5",
       {"screenColour": (.1, .7, .7), "screenBalance": 1.,
        "screenGain": .5}, channels="a"),
    sk("ScreenKeyer zero-saturation screen, gain 0.5, rgb",
       {"screenColour": (.1, .7, .7), "screenBalance": 1.,
        "screenGain": .5}, channels="rgb"),
    # screens whose saturation in ScreenKeyer's arithmetic is a rounding
    # residue: 5e-8, 2e-7 and -2e-7
    sk("ScreenKeyer saturation residue",
       {"screenColour": (.1, .6, .2), "screenBalance": 1.,
        "alphaBias": (.5, .3, .1)}),
    sk("ScreenKeyer larger saturation residue",
       {"screenColour": (.1, .3, .9), "screenBalance": 1.,
        "alphaBias": (.5, .1, .3)}),
    sk("ScreenKeyer negative saturation residue",
       {"screenColour": (.2, .9, .3), "screenBalance": 1.,
        "alphaBias": (.5, .3, .1)}),
    sk("ScreenKeyer negative screen colour",
       {"screenColour": (-.1, .2, .9)}),
    sk("ScreenKeyer all-zero alpha bias", dict(BLUE, alphaBias=(0., 0., 0.))),
    # the bias of each channel is its inverse, a zero mean or a negative
    # bias included
    sk("ScreenKeyer zero-mean alpha bias", dict(BLUE, alphaBias=(1., -1., 0.))),
    sk("ScreenKeyer negative alpha bias", dict(BLUE, alphaBias=(.5, -.4, .8))),
    # a screen that is grey only after the bias keys nothing; one 1e-7 off
    # grey keys
    sk("ScreenKeyer grey biased screen",
       {"screenColour": (.2, .5, .25), "alphaBias": (.2, .5, .25)}),
    sk("ScreenKeyer near-grey screen",
       {"screenColour": (.5, .5, .5000001)}),
    sk("ScreenKeyer all-zero despill bias",
       dict(BLUE, despillBias=(0., 0., 0.), gangBiases=False)),
    sk("ScreenKeyer view Inside Mask, Add To Inside Mask",
       dict(BLUE, show="Inside Mask", sourceAlphaHandling="Add To Inside Mask",
            insideComponent="Luminance"), inm="sk_mask"),
    # where a Colour crop fills the source, the reference adds the Edge
    # Colour channel by channel; ScreenKeyer shows the Edge Colour's alpha
    sk("ScreenKeyer view Inside Mask, Add To Inside Mask, Colour crop",
       dict(BLUE, show="Inside Mask", sourceAlphaHandling="Add To Inside Mask",
            SourceCropL=.2, SourceCropR=.7, SourceCropB=.1, SourceCropT=.8,
            SourceXMethod="Colour", SourceYMethod="Colour",
            SourceEdgeColour=(.3, .6, .9, .5))),
    # hostDemo's project PAR on the reference side too
    sk("ScreenKeyer PAR of the project", BLUE, nuke_par=PAR),
]

# The known differences. The reference side renders with one thread (see
# sk()), so its renders are deterministic; each twin's bound is the
# largest deviation measured plus the tolerance (2026-12-16).
# The twins of a difference confined to the last column: every other column
# at the standard tolerance, and that column alone.
_ALL_BUT_LAST = {"region": (0, 0, WIDTH - 1, HEIGHT)}
_LAST = (WIDTH - 1, 0, WIDTH, HEIGHT)


# The prefixes of the names of the cases with source alphas out of range.
_SA_N = "ScreenKeyer source alpha Normal, out of range, "
_SA_A = "ScreenKeyer source alpha Add To Inside Mask, out of range, "

KNOWN = {
    # The intended differences (DOCUMENTED): defects of the reference that
    # ScreenKeyer does not copy (#719), those of #729, by behaviour, and
    # differences whose rule is not known (ScreenKeyer-compat.md, section 3).
    DOCUMENTED: [
        # The grow on grey mattes (#717): the order of the chain of lerps
        # (the core rectangle first, then the other offsets in raster
        # order) matches every pixel of the binary images and of the
        # two-pixel cells, and all but a few pixels of the grey ones: there
        # the reference's renders match the same chain with one grey pixel
        # of the core's middle column counted later than the others (as if
        # lower than its row neighbour), for some pixels only, with no rule
        # found; ScreenKeyer keeps its chain, an accepted difference. At 2,
        # one pixel of the grey matte is 1.6e-4 off.
        ("ScreenKeyer dilate 2, random", twin(2, 2.6e-4)),
        # at a dilate of 1.45, 3 pixels differ, by up to 0.0182 at (21, 6)
        # (measured 2026-12-20)
        ("ScreenKeyer dilate 1.45, random", twin(5, .019)),
        # on a finer grey matte, more pixels: at 3, 11 pixels by up to
        # 0.0418, and at -1.45, 7 pixels by up to 0.0151 (measured
        # 2026-12-22)
        ("ScreenKeyer dilate 3, grey random", twin(13, .042)),
        ("ScreenKeyer dilate -1.45, grey random", twin(9, .016)),
        # A defect: on the grey runs, the erosion by 3 differs at x = 5 in
        # the two rows above a lower boundary of the runs (here the image's
        # bottom edge, y = 0 and 1; also above a band of matte 1 placed
        # below them, but not at the top edge, nor with the runs along y: an
        # asymmetry along y), by 0.0475: the reference gives 0.4953, above
        # that pixel's own matte, 0.4478, which no erosion reaches (the chain
        # starts from the pixel's own value, the centre of weight 1, and only
        # rises, so 1 - grow(1 - a) never exceeds a); ScreenKeyer gives
        # 0.4478. The rollback at 3, which erodes by 3, differs next
        # to it, on 15 pixels by up to 0.0945; the rest of each image
        # matches. Both stay expected failures in the compatibility mode
        # (sizes 3.2), where these twins hold.
        ("ScreenKeyer dilate -3, grey runs", twin(4, .048)),
        ("ScreenKeyer rollback 3, clip 0.15-0.55, grey runs",
         twin(17, .095)),
        # The 16-bit mattes and masks of the reference's renders (behaviour
        # 1.6 of ScreenKeyer-compat.md, #749), which the default build keeps
        # in floating point, scaled past the tolerance on the fine ramp
        # (measured 2026-12-22): the matte's truncation before the
        # processing, through a clip window of 0.001 (527 pixels, by up to
        # 0.0143); its truncation after a dilate and its rounding after a
        # softness, through a Hard Colour of 100 (1023 pixels by up to
        # 0.00156, and 68 by up to 0.0025); the outside mask's truncation,
        # on a colour of about 100 (480 pixels by up to 0.00116).
        ("ScreenKeyer dilate 1, clip 0.3005-0.3015, fine ramp",
         twin(530, .015)),
        ("ScreenKeyer dilate 1, Hard Colour 100, fine ramp",
         value_twin(.0017)),
        ("ScreenKeyer softness 1, Hard Colour 100, fine ramp",
         twin(70, .0026)),
        ("ScreenKeyer outside mask Luminance, fine ramp, grey 100",
         twin(485, .0013)),
        # #719: with the PAR of hostDemo's project (768/720) on the
        # reference side and no spatial processing or pre-blur, the
        # reference's output loses the last column of its source (x = 31:
        # colour 0, alpha as for a black pixel), a defect; ScreenKeyer keeps
        # it, and so does the reference with any spatial stage (the cases
        # "PAR of the project, ..."). The format here sets the PAR of both
        # the source and the project, but it is the source's that counts:
        # at the project's PAR alone the column is kept. It is lost at some
        # widths only (30, 32, 33 and 40 pixels at this PAR, not 31) and at
        # some PARs only (not 4/3, 1.5 or 2), with no rule found, so no
        # build reproduces it (measured 2026-12-18). The twin compares the
        # other columns at the standard tolerance; the last column has no
        # bound, as its 32 pixels all differ by up to 1, the whole range.
        ("ScreenKeyer PAR of the project", _ALL_BUT_LAST),
        # Behaviour 1: where a Colour crop fills the source and a spatial
        # stage is on, ScreenKeyer keeps the Edge Colour's key; the
        # reference's matte there is the mean of its red, green and blue
        # (0.4 for (0.1, 0.9, 0.2), keyed to 1 here). The filled pixels
        # differ, the kept ones match. A defect: the Edge Colour is the
        # colour the crop fills with, so the fill is keyed as that colour;
        # the mean of its channels is not a key of it.
        ("ScreenKeyer crop Colour, Colour, softness 2", twin(674, .61)),
        ("ScreenKeyer crop Colour, Repeat, softness 3, opaque Edge Colour",
         twin(514, .54)),
        ("ScreenKeyer crop Colour, Colour, rollback 1", twin(674, .61)),
        # The grows at a crop's edges (behaviour 1.10 of
        # ScreenKeyer-compat.md): with a crop, the reference's renders match
        # grows that read the pixels outside the kept rectangle as the
        # nearest kept pixel, whatever the crop method, on its four sides,
        # also a side on the image's edge; ScreenKeyer's skip them, as at
        # the image's edges.
        # The pixels near the crop's edges differ, and those that the
        # Repeat, Reflect and Wrap methods map to them (measured 2026-12-20;
        # the Colour case also has the fill of behaviour 1). A defect: the
        # crop method says what lies outside the kept rectangle, and the
        # reference's grows ignore it there.
        ("ScreenKeyer crop Repeat, Repeat, dilate 0.75", twin(258, .086)),
        ("ScreenKeyer crop Repeat, Repeat, left 0, dilate 0.75",
         twin(117, .086)),
        ("ScreenKeyer crop Colour, Colour, despot black 0.75",
         twin(739, .61)),
        ("ScreenKeyer crop Wrap, Reflect, dilate -1.2", twin(18, .034)),
        # Behaviour 2: with Add To Inside Mask, ScreenKeyer's Inside Mask view
        # shows m + a (1 - m), alpha 1; the reference's adds the source alpha
        # (or the Edge Colour) to all four channels, up to 2. The pixels of
        # alpha 0 match. A defect: a mask view shows a matte, in [0, 1] with
        # alpha 1, and the sum of two mattes past 1 is not one.
        ("ScreenKeyer view Inside Mask, Add To Inside Mask", twin(770, 1.1)),
        ("ScreenKeyer view Inside Mask, Add To Inside Mask, Colour crop",
         twin(938, 1.1)),
        # Behaviour 3: a screen colour without saturation at its balance keys
        # nothing; the reference keys the pixels of negative saturation to
        # transparent black. The others match. A defect: a grey screen has
        # no colour to key, and the reference's matte then depends on the
        # sign of a difference that no screen defines.
        ("ScreenKeyer zero-saturation screen", twin(831, 1.1)),
        # Behaviour 6: ScreenKeyer's sizes are pixels; the reference's are
        # multiplied by its source's pixel aspect ratio (2, or hostDemo's
        # 16/15), on both axes. The pixels near the edges differ, by up to 1
        # on binary mattes. ScreenKeyer's sizes stay in pixels, so the same
        # pixels give the same matte at any PAR; the reference's grow on
        # both axes with the PAR, which is a ratio of the width to the
        # height, so it changes even the vertical size: a defect.
        ("ScreenKeyer PAR 2, dilate 1, step", twin(34, 1.1)),
        ("ScreenKeyer PAR 2, dilate 1.5, step", twin(66, 1.1)),
        ("ScreenKeyer PAR 2, dilate 1, block", twin(66, 1.1)),
        ("ScreenKeyer PAR 2, softness 1", twin(290, .087)),
        ("ScreenKeyer PAR 2, pre-blur 1, step", twin(254, .12)),
        ("ScreenKeyer PAR 2, despot white 1, spots", twin(7, .087)),
        ("ScreenKeyer PAR 2, rollback 1, clip white 0.6, ramp",
         twin(258, .12)),
        ("ScreenKeyer PAR of the project, dilate 1.875, step",
         twin(34, .13)),
        ("ScreenKeyer PAR of the project, dilate 2.8125, step",
         twin(34, .19)),
        ("ScreenKeyer PAR of the project, dilate 1.875, block",
         twin(62, .15)),
        ("ScreenKeyer PAR of the project, softness 1.875", twin(286, .0071)),
        ("ScreenKeyer PAR of the project, pre-blur 1.875, step",
         twin(254, .0089)),
        ("ScreenKeyer PAR of the project, despot black 1.875, holes",
         twin(66, .11)),
        ("ScreenKeyer PAR of the project, despot white 1.875, spots",
         twin(83, .11)),
        ("ScreenKeyer PAR of the project, rollback 1.875, clip white 0.6, "
         "ramp", twin(194, .015)),
        # A pre-blur over a pixel of 1e6: the reference's renders leave
        # residues of it along the blur's passes, which come from the order
        # of a running sum (no rule found); ScreenKeyer's blur leaves none.
        # 128 pixels differ, by up to 0.0144 (measured 2026-12-18).
        ("ScreenKeyer pre-blur 2, a pixel of 1e6", twin(132, .015)),
        # A Screen Softness past the image size (ScreenKeyer-compat.md,
        # section 3): from a box radius of 32 on a 32-pixel image,
        # ScreenKeyer's blur stops growing, and the reference's renders keep
        # changing up to a radius of about 100: every pixel of the block
        # differs, by up to 0.0342 (renders of 2026-12-18). Past the image
        # size, a box blur has covered the whole image, so ScreenKeyer's
        # stops changing; the reference's later changes follow no rule
        # found, an accepted difference.
        ("ScreenKeyer softness 300, block", value_twin(.035)),
        # Screens whose saturation is a rounding residue (ScreenKeyer-compat.md,
        # section 3), no rule known: at a Screen Gain of 0.5 the reference's
        # renders despill the colour of the 829 keyed pixels by a huge ratio
        # (up to 2.3e6; the alpha matches, "..., gain 0.5"); with a residue
        # of +5e-8 in ScreenKeyer's arithmetic, ScreenKeyer keys 34 pixels
        # that the renders keep opaque (measured 2026-12-18).
        ("ScreenKeyer zero-saturation screen, gain 0.5, rgb",
         twin(838, 2.3e6)),
        ("ScreenKeyer saturation residue", twin(36, 1.1)),
        # A Screen Replace of Hard Colour 11 after a Screen Dilate or a Screen
        # Softness of 1, on the random matte: the reference's renders differ
        # from ScreenKeyer's by up to 3.43e-4 (219 pixels) and 5.61e-4 (552
        # pixels), about two 16-bit steps scaled by 11, and the compatibility
        # build's 16-bit matte, which the fine-ramp cases above confirm, does
        # not remove the difference on this matte (below); ScreenKeyer's
        # float result is the exact replace of its matte; no rule found.
        # Renders of 2026-12-18.
        ("ScreenKeyer dilate 1, Hard Colour 11", twin(225, 3.6e-4)),
        ("ScreenKeyer softness 1, Hard Colour 11", twin(565, 5.9e-4)),
        # Source alphas outside [0, 1] (behaviours 1.8 and 1.9 of
        # ScreenKeyer-compat.md): ScreenKeyer clamps the source alpha to
        # [0, 1]; the reference's renders use it as it is with Add To Inside
        # Mask (above 1 the colour extrapolates and the alpha goes above 1, a
        # negative sum gives no inside mask) and cap it at 1 only with Normal
        # (a negative one makes the colour and the alpha negative). The
        # pixels of those alphas differ, 64 to 192 of 1024, by up to the
        # whole signal (4 after the unpremultiply), in renders of 2026-12-18. A
        # defect: an alpha outside [0, 1] is no coverage, and the two
        # reference rules turn it into colours and alphas that no keyed
        # pixel has.
        (_SA_N + "Final Result, rgb", twin(66, 0.84)),
        (_SA_A + "Final Result, rgb", twin(164, 0.98)),
        (_SA_A + "Final Result, with InM, rgb", twin(196, 0.98)),
        (_SA_A + "Status, with InM, rgb", twin(196, 2.1)),
        (_SA_N + "Final Result", twin(66, 0.84)),
        (_SA_A + "Final Result, with InM", twin(196, 2.1)),
        (_SA_N + "Combined Matte", twin(66, 0.46)),
        (_SA_A + "Combined Matte, with InM", twin(196, 2.1)),
        (_SA_A + "Intermediate Result, with InM", twin(74, 0.53)),
        (_SA_N + "unpremultiply", twin(66, 4.2)),
        # The tuning curve: ScreenKeyer evaluates the warp of its levels
        # exactly; the reference's renders match the curve sampled on a
        # table of 1024 entries whose knots are the entries floor(1024 q)
        # of the levels q, read at 1023 v, shifted from the warp by up to
        # one entry (the compatibility build's rule). Measured 2026-12-18.
        # The renders follow a sampled approximation of the curve, a defect
        # of the reference that ScreenKeyer's exact warp doesn't copy.
        ("ScreenKeyer shadow gain 1.5", twin(150, 2.3e-4)),
        ("ScreenKeyer midtones gain 2", twin(565, 1.9e-3)),
        ("ScreenKeyer highlights gain 0.3", twin(754, 1.6e-3)),
        ("ScreenKeyer tuning, mid tones at 0.25", twin(617, 1.2e-3)),
        ("ScreenKeyer tuning, mid tones at 0.95", twin(7, 3.3e-4)),
        ("ScreenKeyer tuning, mid tones at 0", twin(720, 5.2e-4)),
        ("ScreenKeyer tuning, green, gain 1.5", twin(337, 2.9e-3)),
        ("ScreenKeyer tuning, ramp of every level", twin(597, 4.2e-3)),
        # Unpremultiply Result where the source alpha is 0 (Source Alpha
        # Normal): some of the reference's final alphas there are float
        # rounding residues of 3e-8 or 6e-8 instead of 0, which its division
        # turns into the colour of the matte before the source alpha;
        # ScreenKeyer's alpha is 0 and its colour 0. No rule was found for
        # which pixels keep a residue, and the alpha itself differs by less
        # than the tolerance.
        # 80 pixels differ, by up to 1 in colour.
        ("ScreenKeyer unpremultiply, source alpha Normal, every stage",
         twin(91, 1.1)),
    ],
}

# The compatibility mode (see COMPAT above). The documented differences that
# the compatibility build reproduces (behaviours 1, 2, 3 and 6 of #729, the
# tuning table, the source alphas out of range and the grows at a crop's
# edges) are expected to match.
_COMPAT_FIXED = [
    "ScreenKeyer crop Colour, Colour, softness 2",
    "ScreenKeyer crop Colour, Colour, rollback 1",
    "ScreenKeyer crop Repeat, Repeat, dilate 0.75",
    "ScreenKeyer crop Repeat, Repeat, left 0, dilate 0.75",
    "ScreenKeyer crop Colour, Colour, despot black 0.75",
    "ScreenKeyer crop Wrap, Reflect, dilate -1.2",
    "ScreenKeyer crop Colour, Repeat, softness 3, opaque Edge Colour",
    "ScreenKeyer view Inside Mask, Add To Inside Mask",
    "ScreenKeyer view Inside Mask, Add To Inside Mask, Colour crop",
    "ScreenKeyer zero-saturation screen",
    "ScreenKeyer shadow gain 1.5",
    "ScreenKeyer midtones gain 2",
    "ScreenKeyer highlights gain 0.3",
    "ScreenKeyer tuning, mid tones at 0.25",
    "ScreenKeyer tuning, mid tones at 0.95",
    "ScreenKeyer tuning, mid tones at 0",
    "ScreenKeyer tuning, green, gain 1.5",
    "ScreenKeyer tuning, ramp of every level",
    _SA_N + "Final Result, rgb",
    _SA_A + "Final Result, rgb",
    _SA_A + "Final Result, with InM, rgb",
    _SA_A + "Status, with InM, rgb",
    _SA_N + "Final Result",
    _SA_A + "Final Result, with InM",
    _SA_N + "Combined Matte",
    _SA_A + "Combined Matte, with InM",
    _SA_A + "Intermediate Result, with InM",
    _SA_N + "unpremultiply",
    "ScreenKeyer dilate 1, clip 0.3005-0.3015, fine ramp",
    "ScreenKeyer dilate 1, Hard Colour 100, fine ramp",
    "ScreenKeyer outside mask Luminance, fine ramp, grey 100",
] + [_name for _name, _twin in KNOWN[DOCUMENTED]
     if _name.startswith("ScreenKeyer PAR ")
     and _name != "ScreenKeyer PAR of the project"]
# The other differences of that mode, measured with that build (2026-12-17).
# Its spatial sizes are 16/15 of the cases' on both sides, so the rollbacks
# with both clips run at sizes between those of the default cases (they
# match: the rule of ScreenKeyer.md section 3.2 holds at every size, except
# on the grey runs of #717, where the erosion by 3.2 differs on 2 pixels by
# up to 0.0304 and the rollback on 2 pixels by up to 0.0760, within the
# default twins), and the grow at 2.133 instead of 2.
# In _COMPAT_KNOWN, None takes a case out of the known differences of that
# mode, and _NO_TWIN keeps it a strict expected failure without a twin.
_NO_TWIN = "no twin"
_COMPAT_KNOWN = {
    DOCUMENTED: {
        # the grow on grey mattes: a dilate of 2.133, where the pixel of
        # "dilate 2, random" matches
        "ScreenKeyer dilate 2, random": None,
        # the dilate of 1.375 at 1.467, past sqrt(2): its 3 pixels, by up to
        # 0.0167 at (21, 6), as "dilate 1.45, random" in the default build
        "ScreenKeyer dilate 1.375, random": twin(5, .017),
        # at 3.2 and -1.547 on the finer grey matte: 3 pixels by up to
        # 0.028, and 7 by up to 0.0103 (measured 2026-12-22)
        "ScreenKeyer dilate 3, grey random": twin(5, .029),
        "ScreenKeyer dilate -1.45, grey random": twin(9, .011),
        # the bottom rows after a softness: the reference's renders, one or
        # two 16-bit steps lower in the matte on the row y = 0 (and a tenth
        # of that on 3 pixels of y = 1), no rule found; the other rows match
        # the rounding of behaviour 1.6 (measured 2026-12-22)
        "ScreenKeyer softness 1, Hard Colour 100, fine ramp":
            [{"region": (0, 2, WIDTH, HEIGHT)},
             dict(twin(37, .0029), region=(0, 0, WIDTH, 2))],
        # a pre-blur with an inside mask, no other spatial stage, at the
        # project's aspect: the reference's renders match an inside mask of
        # 0 in the last column (x = 31), the lost column of "PAR of the
        # project" (25 pixels, where the mask is above 0; the same at a
        # pre-blur of 2, so not a fractional size). The first twin compares
        # the other columns at the standard tolerance, the second the last
        # column, where 25 of the 32 pixels differ, by up to 0.343.
        "ScreenKeyer pre-blur 3, inside mask":
            [_ALL_BUT_LAST, dict(twin(27, .35), region=_LAST)],
        "ScreenKeyer pre-blur 3.2, inside mask":
            [_ALL_BUT_LAST, dict(twin(27, .35), region=_LAST)],
        # the softness at 16/15 of 93, a box radius of 33 past the image
        # size: every pixel of the block, by up to 0.0211
        "ScreenKeyer softness 93, block": value_twin(.022),
        # the saturation of (0.1, 0.7, 0.7) at balance 1 is exactly 0 at every
        # gain in ScreenKeyer's arithmetic, so the compatibility build keys
        # the pixels of negative saturation at a gain of 1.5 too, where the
        # reference's renders key nothing: 829 pixels, by up to 1
        "ScreenKeyer zero-saturation screen, gain 1.5": twin(838, 1.1),
        # at a gain of 0.5 it gives an infinite ratio, so inf in the colour
        # of the 829 keyed pixels, where the renders give up to 2.3e6: no
        # finite bound exists; the alpha, case "..., gain 0.5", passes in
        # this mode
        "ScreenKeyer zero-saturation screen, gain 0.5, rgb": _NO_TWIN,
        # the scaled 16-bit cases (#749 above): 136 pixels up to 3.36e-4 and
        # 552 pixels up to 5.06e-4 at the sizes 1.067
        "ScreenKeyer dilate 1, Hard Colour 11": twin(140, 3.5e-4),
        "ScreenKeyer softness 1, Hard Colour 11": twin(565, 5.3e-4),
        # the float residues of the final alpha: 112 pixels at these sizes
        "ScreenKeyer unpremultiply, source alpha Normal, every stage":
            twin(123, 1.1),
    },
}
if COMPAT:
    for _issue, _changes in _COMPAT_KNOWN.items():
        _entries = [(_n, _changes.get(_n, _t)) for _n, _t in KNOWN.get(_issue, [])
                    if _n not in _COMPAT_FIXED]
        _names = {_n for _n, _t in _entries}
        _entries += [(_n, _t) for _n, _t in _changes.items()
                     if _n not in _names]
        KNOWN[_issue] = [(_n, None if _t is _NO_TWIN else _t)
                         for _n, _t in _entries if _t is not None]
    KNOWN = {_issue: _entries for _issue, _entries in KNOWN.items()
             if _entries}
