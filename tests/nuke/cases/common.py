"""The images, helpers and constants that the cases of several plug-ins
share (see __init__.py).

Images: IMAGES maps a name to a dict with
- "nuke": the four expressions (r, g, b, a) of a Nuke Expression node, in
  x and y (pixel indices from the bottom left, as in OFX images); or
  "color": the four expressions, in frame, of a uniform Nuke Constant (the
  Expression node's `frame` is the frame being viewed, not the one a time
  node asks for, but a Constant's colour expressions follow time nodes);
- "py": a function of (x, y) giving the same (r, g, b, a), written to the
  PFM files given to hostDemo; or "ofx": a hostDemo -i spec instead (for
  images that change with the frame or the view);
- "views": (left "color", right "color") instead of "nuke", for images
  that differ per view (two Constants and a JoinViews in Nuke);
- "view_pattern": hostDemo's default pattern with --views, instead of
  "nuke": the frame times the colour of each view (VIEW_COLOURS; one
  Constant per view and a JoinViews in Nuke);
- "rgb": the image has no alpha (hostDemo #rgb, a Remove of alpha in Nuke);
  "alpha": the image has only an alpha (hostDemo #alpha, a Remove of rgb in
  Nuke);
- "premult": the OFX clip is premultiplied (#premult); "box": (x1, y1, x2,
  y2), the image is only defined there (a smaller PFM file at x1, y1 in
  OFX, whose RoD and format are the box; a Crop without black outside in
  Nuke, whose format stays WIDTH x HEIGHT); "format": (x1, y1, x2, y2), the
  format of the OFX clip of a "box" image (hostDemo's %x1,y1,x2,y2; without
  it, the format is the box), e.g. the WIDTH x HEIGHT format of the Nuke
  side;
- "noop": keys added to the image's self-test case (below), e.g. a
  relative tolerance for an image of large values.
Every image, those that the plug-in modules add included, has a self-test:
a "noop" case (NoOp.py) checks that both sides get the same pixels, or, for
a hostDemo "rod:" input, the same region of definition. An image with a
"py", a "solid:" input or a "rod:" input needs nothing more to get one;
collection stops at an image that has none (see NoOp.self_tests).

Cases: the CASES of each plug-in module are dicts with
- "name";
- "nuke": (node class, knobs): values are set with setValue, or fromScript
  for Script values; "nuke_post": Python lines run after that, with the
  node as `n`;
- "ofx": (plug-in identifier, params): hostDemo -s name=value (a list for
  a multi-dimensional param, None to press a push button); OFX positions
  are canonical: x in pixels times PAR;
- "input": the image of the only input (Nuke input 0, OFX clip Source), or
  "nuke_inputs" (the image of each Nuke input, None if disconnected) and
  "clips" (OFX clip name to image; the optional clips not listed are
  disconnected); no input for a generator;
- "context": the OFX context (default: filter, else general);
- "frames" (default [0]; whole frames only), "views" (default: the first project view):
  the compared views, among "project_views" (default ["left", "right"];
  hostDemo --views when given) and "view_sizes" (view name to the (width,
  height) in pixels of its inputs: per-view formats in Nuke, hostDemo
  --views=name:WxH, whose width is canonical: width times PAR must be a
  whole number);
- "compare": "rod" compares the regions of definition (Nuke's bounding
  boxes, in pixels; channels "rgba" are x1, y1, x2, y2) instead of pixels:
  for views of different sizes, where the pixels differ outside an input's
  box (Nuke repeats its edges, OFX inputs are black there); with
  "encloses", the region may be larger than Nuke's, never smaller (only
  the sides inside Nuke's count, against "tolerance"); "grain" compares
  the statistics of the grain, the output minus a flat input, instead (its
  histogram and power spectrum per channel, level and seed; "grain": the
  spec, see grain.py), with "tolerance" 1;
- "ofx_times": the times hostDemo renders, one per frame, for a case whose
  "nuke_post" adds a time node (e.g. a Retime) that samples the node at
  those, maybe fractional, times (Nuke's sample() only takes whole frames);
- "nuke_warmup": sample the compared pixels of each frame once before the
  compared samples (in Nuke, the first sample of a ColorCorrect with Mix
  Luminance differs, whatever the pixel, and sampling that pixel again
  is not enough);
- "nuke_edges": compare Nuke's pixels outside its bounding box as sample()
  gives them (the edge pixels repeated), not as 0;
- "nuke_par": the pixel aspect ratio of the Nuke formats (default PAR),
  e.g. 1 for a node whose output always has square pixels, so that the
  images have the same pixels on both sides (hostDemo gives all the clips
  the PAR of the project);
- "nuke_threads": the number of render threads of the Nuke process (its
  -m option; default Nuke's own), e.g. 1 for a node whose renders depend on
  how Nuke splits the image between its threads;
- "region": the compared pixels, (x1, y1, x2, y2[, step]) or "project"
  (the PAL project, one pixel in 8x8); default the WIDTH x HEIGHT image;
  generators, "project" regions and "project_format" cases use the PAL
  project format in Nuke, the others WIDTH x HEIGHT;
- "channels": the compared channels, e.g. "rgb" or "rgba";
- "tolerance": the largest accepted absolute difference;
- "relative": the channels (e.g. "g") whose tolerance is relative for
  values larger than 1 in magnitude (e.g. near a pole of the conversion,
  where the float rounding of the inputs is amplified);
- "planes": the extra layers of the case's only input ("input"), (hostDemo
  plane, Nuke layer, value) each (at most four): hostDemo --multiplane and -i
  Source@Plane=solid:value,value,0,0 (Plane is ForwardMotionVector,
  BackMotionVector, StereoDisparityLeft or StereoDisparityRight), and in
  Nuke the two channels of the layer set to value by an Expression;
- "render_fails": the reference gives no image (an error, its samples are
  0): the OFX render must fail cleanly (kOfxStatFailed, as
  harness.RenderFailed), and the reference's samples must be 0;
- "known": the GitHub issue of a known difference that the case confirms
  (the test is an expected failure, see ISSUES); None means the outputs
  must match;
- "outliers", "outlier_tolerance": the number of pixels that may be past
  "tolerance", and the bound that each of them must still be within (for
  the bound twin of an expected failure; NaN or inf on one side never
  passes);
- "quality": for a blur of few samples, {"knob", "samples", "tolerance"}:
  instead of the pixels, openfx-misc's distance (max and mean) to the
  reference's converged render (at that knob set to "samples") must not
  exceed the reference's own by more than "tolerance" (one value, or (max,
  mean)), see conftest.Renderer.check();
- "nuke_inf_finite": an infinite Nuke value against a finite openfx-misc
  one counts as equal (for a twin: e.g. Log2Lin's -inf for inputs of 0 or
  less); a NaN still fails;
- "twin": required for a known difference, None for none: the keys that
  make its passing twin, "<name>, bound", out of it, or a list of them
  ("<name>, bound 2", ...) (see README.md, twin(), value_twin(),
  quality_twin() and stats_twin(); "quality": None compares a quality case
  equal to the reference at the same sample count);
- "stats_tolerance": for the twin of a "stats" case (harness.compare_stats),
  statistic name -> the largest ratio of its difference to its allowed
  difference, in place of "tolerance" for that statistic (the histogram's
  comparison stays at "tolerance").
"""

import math

WIDTH = 32

HEIGHT = 32

PROJECT = (720, 576)  # hostDemo's PAL SD project, in pixels

PAR = 768. / 720.  # its pixel aspect ratio

# The colours of hostDemo's default pattern in each view with --views (red,
# cyan, green, magenta, blue, yellow, white), times the frame.
VIEW_COLOURS = [(1, 0, 0), (0, 1, 1), (0, 1, 0), (1, 0, 1), (0, 0, 1),
                (1, 1, 0), (1, 1, 1)]


class Script(str):
    """A knob value set with fromScript instead of setValue."""


def cx(x):
    """A canonical x coordinate (OFX) from a pixel one (Nuke)."""
    return x * PAR


def _u(x):
    return (x + .5) / WIDTH


def _v(y):
    return (y + .5) / HEIGHT


U = "((x + 0.5) / %d)" % WIDTH

V = "((y + 0.5) / %d)" % HEIGHT


def _clamp01(v):
    return min(max(v, 0.), 1.)


def _checker(x, y):
    return float((x // 4 + y // 4) % 2)


CHECKER = "fmod(floor(x / 4) + floor(y / 4), 2)"


def const(r, g, b, a):
    def pixel(x, y):
        del x, y  # uniform
        return r, g, b, a
    return {"nuke": tuple(repr(float(c)) for c in (r, g, b, a)), "py": pixel}


# The pixel functions of the images (x, y: pixel indices from the bottom
# left); each one gives the same values as the image's Nuke expressions.
def ramp(x, y):
    return -1. + 4. * _u(x), -.5 + 2.5 * _v(y), 1.5 - 2. * _u(x), 1.


def _grey_ramp(x, y):
    v = -.5 + 2. * (x + WIDTH * y) / (WIDTH * HEIGHT - 1.)
    return v, v, v, 1.


def _premult(x, y):
    a = y / (HEIGHT - 1.)
    r, g, b, _ = ramp(x, y)
    return r * a, g * a, b * a, a


def _lines(x, y):
    return float(x == 10), float(y == 20), float(x == 21 or y == 5), 1.


def _impulse(x, y):
    if (x, y) == (WIDTH // 2, HEIGHT // 2):
        return 1., 1., 1., 1.
    return 0., 0., 0., 1.


# Pseudo-random values in [0, 1), a different pattern in each channel:
# (a x^2 + b y + c x y) mod m / m, exact in floats on both sides.
_HASH = ((7, 13, 3, 31), (5, 11, 2, 29), (3, 17, 5, 23))


def _hash(x, y):
    return tuple(((a * x * x + b * y + c * x * y) % m) / float(m)
                 for a, b, c, m in _HASH) + (1.,)


_UVBLOCK = "(x >= 8 && x < 24 && y >= 8 && y < 24)"


def _uvblock(x, y):
    inside = 8 <= x < 24 and 8 <= y < 24
    return (3. if inside else 0., -2. if inside else 0., _hash(x, y)[2], 1.)


# The alphas of "uvblock_premult", by (x + y) % 6: 0 (no move), small
# ones, 1 and above 1.
_VB_ALPHAS = (0., .01, .02, .5, 1., 1.5)

_VB_ALPHA = "".join("fmod(x + y, 6) == %d ? %r : " % (_i, _a)
                    for _i, _a in enumerate(_VB_ALPHAS[:-1])) + repr(
                        _VB_ALPHAS[-1])


def _uvblock_premult(x, y):
    a = _VB_ALPHAS[(x + y) % 6]
    u, v, b, _ = _uvblock(x, y)
    return (u * a, v * a, b, a)


def _hue_wheel(x, y, radius):
    dx, dy = x - 15.5, y - 15.5
    return (.5 + dx / radius,
            .5 + (-.5 * dx + .8660254 * dy) / radius,
            .5 + (-.5 * dx - .8660254 * dy) / radius, 1.)


def _hues(x, y):
    return _hue_wheel(x, y, 16.)


def _hues01(x, y):
    return _hue_wheel(x, y, 48.)


def _hsv_matte(x, y):
    return -.5 + 1.5 * _u(x), -.5 + 1.5 * _v(y), 1. - 1.5 * _u(x), 1.


def _premult_alpha_matte(x, y):
    del x  # the same in each column
    a = y / (HEIGHT - 1.)  # the alpha of _premult
    return a, a, a, 1.


def _negative(x, y):
    del x, y  # uniform
    return -.1, -.2, -.3, 1.


def _checker_image(x, y):
    c = _checker(x, y)
    return -.25 + 1.75 * c, 1. - 1.25 * c, .5 * c, 1.


def _grey_checker(x, y):
    g = .25 + .5 * _checker(x, y)
    return g, g, g, g


def _merge_a(x, y, alpha=1.):
    del y  # A varies along x
    return -1. + 4. * _u(x), 2. - 3. * _u(x), .5, alpha


def _merge_b(x, y, alpha=1.):
    del x  # B varies along y
    return -1. + 4. * _v(y), 2. - 3. * _v(y), .25, alpha


def _merge_aa(x, y):
    return _merge_a(x, y, (y - 8.) / 16.)


def _merge_ba(x, y):
    return _merge_b(x, y, (x - 8.) / 16.)


def _merge_aa01(x, y):
    return _merge_a(x, y, _clamp01((y - 8.) / 16.))


def _merge_ba01(x, y):
    return _merge_b(x, y, _clamp01((x - 8.) / 16.))


def _mask(x, y):
    del y  # along x
    return (_clamp01((x - 8.) / 16.),) * 4


def _rect(x, y):
    inside = 8 <= x < 24 and 8 <= y < 24
    return (1., 1., 1., 1.) if inside else (0., 0., 0., 0.)


def _rect_beyond(x, y):
    inside = 8 <= x < 40 and 8 <= y < 40
    return (1., 1., 1., 1.) if inside else (0., 0., 0., 0.)


def _grey3(x, y):
    del y  # along x
    v = .1 if x < 11 else .5 if x < 22 else .9
    return v, v, v, 1.


def _uvwarp(x, y, alpha=1.):
    return (y - 16.) / 8., (x - 16.) / 16., 1.5 - 2. * _u(x), alpha


def _uvwarp_a(x, y):
    return _uvwarp(x, y, .5)


def _uvwarp_t(x, y):
    return (y - 16.) / 16., (x - 16.) / 8., 1.5 - 2. * _v(y), 1.


def _stmap(x, y):
    return .25 + .5 * _u(x) + .1 * _v(y), .2 + .6 * _v(y), 1., 1.


def _stmap_flip(x, y):
    u, v, _, _ = _stmap(x, y)
    return u, 1. - v, 1., 1.


def _stmap_a(x, y):
    u, v, _, _ = _stmap(x, y)
    return .5 * u, .5 * v, .5, .5


def _stmap_a0(x, y):
    if x < 8:
        return 0., 0., 0., 0.
    return _stmap(x, y)


# A premultiplied UV pass: alpha 0 on the 8 left columns, then from 1/7 to
# 27/28 (left to right)
def _alpha_ramp0(x):
    return 0. if x < 8 else (x - 4.) / 28.


_ALPHA_RAMP0 = "(x < 8 ? 0 : (x - 4) / 28)"


def _premultiplied(f, alpha=lambda x, y: _alpha_ramp0(x)):
    def g(x, y):
        a = alpha(x, y)
        return tuple(c * a for c in f(x, y)[:3]) + (a,)
    return g


# Another premultiplied UV pass: alpha 0 on the right and top (x or y >= 24,
# a transparent background), from 0.5 to 1 elsewhere
def _alpha_rt0(x, y):
    return 0. if (x >= 24 or y >= 24) else .5 + (x + y) / 92.


_ALPHA_RT0 = "(x >= 24 || y >= 24 ? 0 : 0.5 + (x + y) / 92)"


def _stmap_subpixel(x, y):
    return (x + .8) / WIDTH, (y + 1.2) / HEIGHT, 1., 1.


def _stmap_edge(x, y):
    return (x + .995) / WIDTH, (y + 1.005) / HEIGHT, 1., 1.


def _stmap_edge2(x, y):
    return (x + .9902) / WIDTH, (y + .9898) / HEIGHT, 1., 1.


def _stmap_minify(scale):
    def f(x, y):
        return ((16.8 + scale * (x - 16)) / WIDTH, (y + .7) / HEIGHT, 1., 1.)
    return f


def _kernel(x, y):
    return (float((x - 14) + 3 * (y - 14) + 1),) * 4


def _kernel_rgb(x, y):
    return (float((x, y) == (15, 15)), float((x, y) == (14, 15)),
            float((x, y) == (15, 16)), float((x, y) == (15, 15)))


def _bokeh_kernel(x, y):
    a = (1. if 9 <= x < 15 and 13 <= y < 19 else
         .5 if 17 <= x < 23 and 14 <= y < 17 else 0.)
    return ((x - 8) / 16., float(x >= 16), float(y >= 16), a)


IMAGES = {
    # Every channel goes outside [0, 1]: R from -1 to 3 (left to right),
    # G from -0.5 to 2 (bottom to top), B from 1.5 down to -0.5; opaque.
    "ramp": {
        "nuke": ("-1 + 4 * " + U, "-0.5 + 2.5 * " + V, "1.5 - 2 * " + U, "1"),
        "py": ramp,
    },
    # The ramp's colours premultiplied by an alpha from 0 (bottom row) to 1
    # (top row); flagged premultiplied in OFX.
    "premult": {
        "nuke": ("(-1 + 4 * %s) * y / %d" % (U, HEIGHT - 1),
                 "(-0.5 + 2.5 * %s) * y / %d" % (V, HEIGHT - 1),
                 "(1.5 - 2 * %s) * y / %d" % (U, HEIGHT - 1),
                 "y / %d" % (HEIGHT - 1)),
        "py": _premult,
        "premult": True,
    },
    # One white pixel at the centre, on black; opaque.
    # One-pixel lines: red at x = 10, green at y = 20, blue at x = 21 and
    # y = 5; opaque.
    "lines": {
        "nuke": ("x == 10 ? 1 : 0", "y == 20 ? 1 : 0",
                 "(x == 21 || y == 5) ? 1 : 0", "1"),
        "py": _lines,
    },
    "impulse": {
        "nuke": ("(x == %d && y == %d) ? 1 : 0" % (WIDTH // 2, HEIGHT // 2),)
        * 3 + ("1",),
        "py": _impulse,
    },
    # Pseudo-random values (a difference from the blur that is never 0);
    # opaque.
    "hash": {
        "nuke": tuple("fmod(%d * x * x + %d * y + %d * x * y, %d) / %d"
                      % (a, b, c, m, m) for a, b, c, m in _HASH) + ("1",),
        "py": _hash,
    },
    # VectorBlur: R and G are a vector in pixels, (3, -2) in a block and
    # (0, 0) around it; B is the picture that is blurred; opaque.
    "uvblock": {
        "nuke": (_UVBLOCK + " ? 3 : 0", _UVBLOCK + " ? -2 : 0",
                 "fmod(%d * x * x + %d * y + %d * x * y, %d) / %d" % (
                     _HASH[2] + _HASH[2][3:]), "1"),
        "py": _uvblock,
    },
    # "uvblock" with its vector premultiplied by an alpha of _VB_ALPHAS.
    "uvblock_premult": {
        "nuke": ("(" + _UVBLOCK + " ? 3 : 0) * (" + _VB_ALPHA + ")",
                 "(" + _UVBLOCK + " ? -2 : 0) * (" + _VB_ALPHA + ")",
                 "fmod(%d * x * x + %d * y + %d * x * y, %d) / %d" % (
                     _HASH[2] + _HASH[2][3:]), _VB_ALPHA),
        "py": _uvblock_premult,
    },
    # Black, defined in 8,8-24,24 only, inside a larger format: in OFX the
    # hostDemo PAL project (a "rod:" input), in the reference WIDTH x HEIGHT.
    # For the regions of definition of VectorBlur.
    "vb_box": {
        "nuke": ("0", "0", "0", "1"),
        "ofx": "rod:%r,8,%r,24" % (8 * PAR, 24 * PAR),
        "box": (8, 8, 24, 24),
    },
    # "vb_box" with its left side on the left edge of the format, and beyond
    # it (the reference repeats the edge there: black)
    "vb_box_left": {
        "nuke": ("0", "0", "0", "1"),
        "ofx": "rod:0,8,%r,24" % (24 * PAR),
        "box": (0, 8, 24, 24),
    },
    "vb_box_beyond": {
        "nuke": ("0", "0", "0", "1"),
        "ofx": "rod:%r,8,%r,24" % (-4 * PAR, 24 * PAR),
        "box": (-4, 8, 24, 24),
    },
    # "vb_box" entirely beyond the left edge of the format
    "vb_box_outside": {
        "nuke": ("0", "0", "0", "1"),
        "ofx": "rod:%r,8,%r,24" % (-12 * PAR, -4 * PAR),
        "box": (-12, 8, -4, 24),
    },
    # All hues around the centre, the saturation growing with the radius,
    # going outside [0, 1] in the corners; r + g + b = 1.5; opaque.
    "hues": {
        "nuke": ("0.5 + (x - 15.5) / 16",
                 "0.5 + (-0.5 * (x - 15.5) + 0.8660254 * (y - 15.5)) / 16",
                 "0.5 + (-0.5 * (x - 15.5) - 0.8660254 * (y - 15.5)) / 16",
                 "1"),
        "py": _hues,
    },
    # The uniform negative colour (-0.1, -0.2, -0.3); opaque.
    "negative": {
        "nuke": ("-0.1", "-0.2", "-0.3", "1"),
        "py": _negative,
    },
    # 4x4 checks of (-0.25, 1, 0) and (1.5, -0.25, 0.5); opaque.
    "checker": {
        "nuke": ("-0.25 + 1.75 * " + CHECKER, "1 - 1.25 * " + CHECKER,
                 "0.5 * " + CHECKER, "1"),
        "py": _checker_image,
    },
    # 4x4 checks of 0.25 and 0.75, the same in R, G, B and A (an edge
    # detector that writes one matte into alpha gives the same edges).
    "greychecker": {
        "nuke": ("0.25 + 0.5 * " + CHECKER,) * 4,
        "py": _grey_checker,
    },
    # Merge inputs: A varies along x, B along y, so that each pixel is
    # another (A, B) pair, from -1 to 3. The "a" versions have an alpha
    # from -0.5 to 1.44 (A along y, B along x), 0 at y = 8 (A) or x = 8 (B);
    # the "a01" versions the same alpha clamped to [0, 1].
    "A": {
        "nuke": ("-1 + 4 * " + U, "2 - 3 * " + U, "0.5", "1"),
        "py": _merge_a,
    },
    "B": {
        "nuke": ("-1 + 4 * " + V, "2 - 3 * " + V, "0.25", "1"),
        "py": _merge_b,
    },
    "Aa": {
        "nuke": ("-1 + 4 * " + U, "2 - 3 * " + U, "0.5", "(y - 8) / 16"),
        "py": _merge_aa,
    },
    "Ba": {
        "nuke": ("-1 + 4 * " + V, "2 - 3 * " + V, "0.25", "(x - 8) / 16"),
        "py": _merge_ba,
    },
    "Aa01": {
        "nuke": ("-1 + 4 * " + U, "2 - 3 * " + U, "0.5",
                 "min(max((y - 8) / 16, 0), 1)"),
        "py": _merge_aa01,
    },
    "Ba01": {
        "nuke": ("-1 + 4 * " + V, "2 - 3 * " + V, "0.25",
                 "min(max((x - 8) / 16, 0), 1)"),
        "py": _merge_ba01,
    },
    # A mask: alpha from 0 (x <= 8) to 1 (x >= 24), RGB the same.
    "mask": {
        "nuke": ("min(max((x - 8) / 16, 0), 1)",) * 4,
        "py": _mask,
    },
    # Three grey columns: 0.1, 0.5, 0.9 (keyer polarity).
    "grey3": {
        "nuke": ("x < 11 ? 0.1 : (x < 22 ? 0.5 : 0.9)",) * 3 + ("1",),
        "py": _grey3,
    },
    # A uniform image: red = the frame number (hostDemo's default input,
    # view 0), green = blue = 0, opaque.
    "frame": {
        "color": ("frame", "0", "0", "1"),
        "ofx": "default",
    },
    # Two views: left (frame, 0, 0, 1), right (0, frame, frame, 1), as
    # hostDemo's default input.
    "views": {
        "views": (("frame", "0", "0", "1"), ("0", "frame", "frame", "1")),
        "ofx": "default",
    },
    # Any number of views (the case's "project_views"): hostDemo's default
    # pattern with --views, the frame times the colour of the view.
    "views_n": {
        "view_pattern": True,
        "ofx": "default",
    },
    # Greys from -0.5 (bottom left) to 1.5 (top right), row by row; opaque.
    "grey_ramp": {
        "nuke": ("-0.5 + 2 * (x + %d * y) / %d" % (WIDTH, WIDTH * HEIGHT - 1),)
        * 3 + ("1",),
        "py": _grey_ramp,
    },
    # All hues, as "hues", but within [0.06, 0.94].
    "hues01": {
        "nuke": ("0.5 + (x - 15.5) / 48",
                 "0.5 + (-0.5 * (x - 15.5) + 0.8660254 * (y - 15.5)) / 48",
                 "0.5 + (-0.5 * (x - 15.5) - 0.8660254 * (y - 15.5)) / 48",
                 "1"),
        "py": _hues01,
    },
    # IDistort: R and G are offsets in pixels (as UV), B a ramp; opaque, or
    # alpha 0.5.
    "uvwarp": {
        "nuke": ("(y - 16) / 8", "(x - 16) / 16", "1.5 - 2 * " + U, "1"),
        "py": _uvwarp,
    },
    "uvwarp_a": {
        "nuke": ("(y - 16) / 8", "(x - 16) / 16", "1.5 - 2 * " + U, "0.5"),
        "py": _uvwarp_a,
    },
    # the same, transposed: the blur varies along y, and the larger shear is
    # dy/dX
    "uvwarp_t": {
        "nuke": ("(y - 16) / 16", "(x - 16) / 8", "1.5 - 2 * " + V, "1"),
        "py": _uvwarp_t,
    },
    # STMap: R and G are normalised source positions, a zoom on the centre
    # with a twist; B and A 1.
    "stmap": {
        "nuke": ("0.25 + 0.5 * %s + 0.1 * %s" % (U, V), "0.2 + 0.6 * " + V,
                 "1", "1"),
        "py": _stmap,
    },
    # the same with V flipped (dv/dY < 0, also on the first row)
    "stmap_flip": {
        "nuke": ("0.25 + 0.5 * %s + 0.1 * %s" % (U, V), "0.8 - 0.6 * " + V,
                 "1", "1"),
        "py": _stmap_flip,
    },
    # the same, premultiplied by alpha 0.5
    "stmap_a": {
        "nuke": ("0.5 * (0.25 + 0.5 * %s + 0.1 * %s)" % (U, V),
                 "0.5 * (0.2 + 0.6 * %s)" % V, "0.5", "0.5"),
        "py": _stmap_a,
    },
    # the same, with alpha 0 (and UV 0) on the 8 left columns
    "stmap_a0": {
        "nuke": ("x < 8 ? 0 : 0.25 + 0.5 * %s + 0.1 * %s" % (U, V),
                 "x < 8 ? 0 : 0.2 + 0.6 * %s" % V, "x < 8 ? 0 : 1",
                 "x < 8 ? 0 : 1"),
        "py": _stmap_a0,
    },
    # uvwarp and stmap (whose B, 1, is a blur), premultiplied by an alpha
    # that is 0 on the 8 left columns, then from 1/7 to 27/28
    "uvwarp_pa": {
        "nuke": tuple("(%s) * %s" % (c, _ALPHA_RAMP0)
                      for c in ("(y - 16) / 8", "(x - 16) / 16",
                                "1.5 - 2 * " + U)) + (_ALPHA_RAMP0,),
        "py": _premultiplied(_uvwarp),
    },
    # STMap: positions from 8 pixels before the source to 8 pixels after it
    "stmap_wide": {
        "nuke": ("-0.25 + 1.5 * " + U, "-0.25 + 1.5 * " + V, "0", "1"),
        "py": lambda x, y: (-.25 + 1.5 * _u(x), -.25 + 1.5 * _v(y), 0., 1.),
    },
    "stmap_pa": {
        "nuke": tuple("(%s) * %s" % (c, _ALPHA_RAMP0)
                      for c in ("0.25 + 0.5 * %s + 0.1 * %s" % (U, V),
                                "0.2 + 0.6 * " + V, "1")) + (_ALPHA_RAMP0,),
        "py": _premultiplied(_stmap),
    },
    # uvwarp and stmap premultiplied by the alpha that is 0 on the right and
    # top
    "uvwarp_prt": {
        "nuke": tuple("(%s) * %s" % (c, _ALPHA_RT0)
                      for c in ("(y - 16) / 8", "(x - 16) / 16",
                                "1.5 - 2 * " + U)) + (_ALPHA_RT0,),
        "py": _premultiplied(_uvwarp, _alpha_rt0),
    },
    "stmap_prt": {
        "nuke": tuple("(%s) * %s" % (c, _ALPHA_RT0)
                      for c in ("0.25 + 0.5 * %s + 0.1 * %s" % (U, V),
                                "0.2 + 0.6 * " + V, "1")) + (_ALPHA_RT0,),
        "py": _premultiplied(_stmap, _alpha_rt0),
    },
    # STMap: an identity map shifted by a fraction of a pixel (0.3, 0.7)
    "stmap_subpixel": {
        "nuke": ("(x + 0.8) / %d" % WIDTH, "(y + 1.2) / %d" % HEIGHT, "1",
                 "1"),
        "py": _stmap_subpixel,
    },
    # the same, shifted by 0.495 and 0.505 pixel: x 0.005 pixel before a
    # pixel edge, y 0.005 pixel after one
    "stmap_edge": {
        "nuke": ("(x + 0.995) / %d" % WIDTH, "(y + 1.005) / %d" % HEIGHT,
                 "1", "1"),
        "py": _stmap_edge,
    },
    # the same, shifted by 0.4902 and 0.4898 pixel: x 0.0098 pixel and y
    # 0.0102 pixel before a pixel edge
    "stmap_edge2": {
        "nuke": ("(x + 0.9902) / %d" % WIDTH, "(y + 0.9898) / %d" % HEIGHT,
                 "1", "1"),
        "py": _stmap_edge2,
    },
    # STMap: a zoom out along x by 1.5 and 3 about x = 16.3 (the footprint is
    # 1.5 and 3 pixels wide), shifted by 0.2 pixel along y
    "stmap_minify15": {
        "nuke": ("(16.8 + 1.5 * (x - 16)) / %d" % WIDTH,
                 "(y + 0.7) / %d" % HEIGHT, "1", "1"),
        "py": _stmap_minify(1.5),
    },
    "stmap_minify3": {
        "nuke": ("(16.8 + 3 * (x - 16)) / %d" % WIDTH,
                 "(y + 0.7) / %d" % HEIGHT, "1", "1"),
        "py": _stmap_minify(3.),
    },
    # A 3x3 asymmetric kernel (Convolve's filter input), in a box.
    "kernel": {
        "nuke": ("(x - 14) + 3 * (y - 14) + 1",) * 4,
        "py": _kernel,
        "box": (14, 14, 17, 17),
    },
    # A ZDefocus Image filter of 16 x 8 pixels (its box): an asymmetric
    # alpha (a 6 x 6 square of 1 and a 6 x 3 rectangle of 0.5), a red ramp,
    # green on its right half and blue on its top half.
    "bokeh_kernel": {
        "nuke": ("(x - 8) / 16", "x >= 16 ? 1 : 0", "y >= 16 ? 1 : 0",
                 "(x >= 9 && x < 15 && y >= 13 && y < 19) ? 1 : "
                 "((x >= 17 && x < 23 && y >= 14 && y < 17) ? 0.5 : 0)"),
        "py": _bokeh_kernel,
        "box": (8, 12, 24, 20),
    },
    # The same kernel with a different colour per channel.
    "kernel_rgb": {
        "nuke": ("x == 15 && y == 15 ? 1 : 0", "x == 14 && y == 15 ? 1 : 0",
                 "x == 15 && y == 16 ? 1 : 0", "x == 15 && y == 15 ? 1 : 0"),
        "py": _kernel_rgb,
        "box": (14, 14, 17, 17),
    },
    # Uniform images.
    "grey05_a0": const(.5, .5, .5, 0.),
    "neg": const(-.5, -.25, .5, 1.),
    "red": const(.9, .1, .1, 1.),
    "orange": const(.8, .4, .2, 1.),
    "grey05": const(.5, .5, .5, 1.),
    "keymix_A": const(.2, .2, .2, .3),
    "keymix_B": const(.7, .7, .7, .9),
    "half_mask": const(0., 0., 0., .5),
    "shuffle_A": const(.1, .2, .3, .4),
    "shuffle_B": const(.6, .7, .8, .9),
    "white": const(1., 1., 1., 1.),
    "clear": const(0., 0., 0., 0.),
    "black": const(0., 0., 0., 1.),
    "depth2": const(2., 2., 2., 1.),
    "depth4": const(4., 4., 4., 1.),
    # a depth just behind a focus of 1: a blur of 0.2 at Size 20
    # (20*(1 - 1/1.010101)), in level 0
    "depth_r02": const(1.010101, 1.010101, 1.010101, 1.),
    "screen": const(.1, .2, .8, 1.),
    "screen_green": const(.2, .8, .1, 1.),
    # PIK: a screen colour with negative components, and two foregrounds.
    "screen_negative": const(-.5, -.5, .3, 1.),
    "fg_bright": const(.6, .7, .9, 1.),
    "fg_dark": const(.31, .348, .6, 1.),
    # The Roto shape of ROTO_RECT, as an OFX Roto input: white inside
    # [8, 24) x [8, 24), transparent black outside.
    "rect": {
        "nuke": ("x >= 8 && x < 24 && y >= 8 && y < 24 ? 1 : 0",) * 4,
        "py": _rect,
    },
}

# HSVTool's HMask, SMask and BMask inputs: a matte whose R, G and B go from
# -0.5 to 1 (not clamped): R left to right, G bottom to top, B right to
# left; each channel is the alpha of one input (hsv_matte).
IMAGES["hsv_matte"] = {
    "nuke": ("-0.5 + 1.5 * " + U, "-0.5 + 1.5 * " + V, "1 - 1.5 * " + U,
             "1"),
    "py": _hsv_matte,
}

# The alpha of the premult image in R, G and B; opaque.
IMAGES["premult_alpha_matte"] = {
    "nuke": ("y / %d" % (HEIGHT - 1),) * 3 + ("1",),
    "py": _premult_alpha_matte,
}

# The shape of _roto_shape(40, 40), beyond the 32x32 format (Roto Clip To).
IMAGES["rect_beyond"] = {
    "nuke": ("x >= 8 && x < 40 && y >= 8 && y < 40 ? 1 : 0",) * 4,
    "py": _rect_beyond,
    "box": (0, 0, 48, 48),
}

# The mask, defined from 3, 5 only (ErodeBlur: the alignment of its reduced
# blur).
IMAGES["mask_box35"] = dict(IMAGES["mask"], box=(3, 5, WIDTH, HEIGHT))

# The same, black outside the box on both hosts (Noise's mask).
IMAGES["mask_box35_black"] = dict(IMAGES["mask_box35"], black=True)

# The same, with the WIDTH x HEIGHT format of the reference's side (Noise's
# Clip To Format, Union and None).
IMAGES["mask_box35_fmt"] = dict(IMAGES["mask_box35"],
                                format=(0, 0, WIDTH, HEIGHT))

# Aa01 on the bottom left quarter only (Roto Clip To).
IMAGES["Aa01_box"] = dict(IMAGES["Aa01"], box=(0, 0, 16, 16))

# Infinite colours, uniform, made by the (Un)premult of the node (both hosts
# read finite inputs only): (3e38, 5e-4, 2.5e-4) at alpha 1e-3, which
# unpremultiplies to (+inf, 0.5, 0.25) (3e41 is beyond the float range), and
# (-3e38, 3e38, 2.5e-4) at alpha 1e-3, opposite infinities, (-inf, +inf, 0.25).
IMAGES["inf_red"] = {
    "nuke": ("3e38", "5e-4", "2.5e-4", "1e-3"),
    "py": lambda x, y: (3e38, 5e-4, 2.5e-4, 1e-3),
    "premult": True,
}
IMAGES["inf_opposite"] = {
    "nuke": ("-3e38", "3e38", "2.5e-4", "1e-3"),
    "py": lambda x, y: (-3e38, 3e38, 2.5e-4, 1e-3),
    "premult": True,
}

# VectorBlur, Scatter with an alpha, in 2-D: pseudo-random alphas (0,
# below 0.01, below 1 and above 1), vectors U, V from -4 to 4 and -3 to 3 premultiplied by the
# alpha up to 1, and a colour B ("vb_rand"); the same with a few opaque
# pixels among transparent ones ("vb_sparse").
_VB_RAND_ALPHAS = (0, 0, .005, .25, .5, .75, 1, 1, 1.5)

_VB_SPARSE_ALPHAS = (.5, 1, 1.5)

_VB_RAND_A = "fmod(7 * x * x + 13 * y + 5 * x * y + 3, 9)"

_VB_SPARSE_A = "fmod(7 * x + 3 * y * y + x * y, 11)"

_VB_RAND_U = "(fmod(3 * x + 11 * y * y + 7 * x * y, 9) - 4)"

_VB_RAND_V = "(fmod(5 * x * x + 3 * y + 2 * x * y + 1, 7) - 3)"

_VB_RAND_B = "fmod(17 * x * x + 5 * y + 11 * x * y, 23) / 23"


def table_expr(index, values):
    """A Nuke expression that is values[index]."""
    return "".join("%s == %d ? %r : " % (index, i, a)
                   for i, a in enumerate(values[:-1])) + repr(values[-1])


def _vb_rand_alpha(x, y, sparse):
    if sparse:
        k = (7 * x + 3 * y * y + x * y) % 11
        return _VB_SPARSE_ALPHAS[k % 3] if k < 3 else 0.
    return _VB_RAND_ALPHAS[(7 * x * x + 13 * y + 5 * x * y + 3) % 9]


def _vb_rand(x, y, sparse=False):
    a = _vb_rand_alpha(x, y, sparse)
    m = min(a, 1.)
    return (((3 * x + 11 * y * y + 7 * x * y) % 9 - 4) * m,
            ((5 * x * x + 3 * y + 2 * x * y + 1) % 7 - 3) * m,
            ((17 * x * x + 5 * y + 11 * x * y) % 23) / 23., a)


for _name, _alpha in (
        ("vb_rand", table_expr(_VB_RAND_A, _VB_RAND_ALPHAS)),
        ("vb_sparse", "(%s < 3 ? (%s) : 0)" % (
            _VB_SPARSE_A, table_expr("fmod(%s, 3)" % _VB_SPARSE_A,
                                     _VB_SPARSE_ALPHAS)))):
    _m = "min(%s, 1)" % _alpha
    IMAGES[_name] = {
        "nuke": ("%s * %s" % (_VB_RAND_U, _m), "%s * %s" % (_VB_RAND_V, _m),
                 _VB_RAND_B, _alpha),
        "py": (lambda sparse: lambda x, y: _vb_rand(x, y, sparse))(
            _name == "vb_sparse"),
    }

# "vb_rand" defined in 4,4-28,28 only (a Source inside the format)
IMAGES["vb_rand_box"] = dict(IMAGES["vb_rand"], box=(4, 4, 28, 28))

# the same in 5,4-29,28 (an odd x origin)
IMAGES["vb_rand_box5"] = dict(IMAGES["vb_rand"], box=(5, 4, 29, 28))

# "vb_rand" opaque: whole vectors, alpha 1
IMAGES["vb_rand_opaque"] = {
    "nuke": (_VB_RAND_U, _VB_RAND_V, _VB_RAND_B, "1"),
    "py": lambda x, y: (float((3 * x + 11 * y * y + 7 * x * y) % 9 - 4),
                        float((5 * x * x + 3 * y + 2 * x * y + 1) % 7 - 3),
                        _vb_rand(x, y)[2], 1.),
}

# VectorBlur, Blur UV: a block of vectors (3, -2) premultiplied by an alpha
# that falls from 1 to 0 over three pixels around it (an anti-aliased edge).
_VB_AA_A = ("max(0, 1 - max(max(10 - x, x - 21), max(max(10 - y, y - 21), 0))"
            " / 3)")


def _vb_aa_block(x, y):
    a = max(0., 1. - max(10 - x, x - 21, 10 - y, y - 21, 0) / 3.)
    return 3. * a, -2. * a, ((17 * x * x + 5 * y + 11 * x * y) % 23) / 23., a


IMAGES["vb_aa_block"] = {
    "nuke": ("3 * " + _VB_AA_A, "-2 * " + _VB_AA_A, _VB_RAND_B, _VB_AA_A),
    "py": _vb_aa_block,
}

# VectorBlur, Scatter at the edges: every other row of the four left and right
# columns moves along x, every other column of the four bottom and top rows
# along y (from -5 to 5 pixels), towards and away from the edges.
_VB_EDGE_U = ("((x < 4 || x > 27) && y >= 6 && y <= 26 && fmod(y, 2) == 0 ? "
              "fmod(7 * x + 3 * y, 11) - 5 : 0)")

_VB_EDGE_V = ("((y < 4 || y > 27) && x >= 6 && x <= 26 && fmod(x, 2) == 0 ? "
              "fmod(5 * y + 3 * x, 11) - 5 : 0)")


def _vb_edges(x, y):
    u = v = 0.
    if (x < 4 or x > 27) and 6 <= y <= 26 and y % 2 == 0:
        u = float((7 * x + 3 * y) % 11 - 5)
    if (y < 4 or y > 27) and 6 <= x <= 26 and x % 2 == 0:
        v = float((5 * y + 3 * x) % 11 - 5)
    return u, v, ((17 * x * x + 5 * y + 11 * x * y) % 23) / 23., 1.


IMAGES["vb_edges"] = {"nuke": (_VB_EDGE_U, _VB_EDGE_V, _VB_RAND_B, "1"),
                      "py": _vb_edges}

# Impulses on the edge columns and near them (VectorBlur at the edges, with
# horizontal vectors: each row has one), and the vectors (12, 0).
_VB_IMPULSES = ((0, 4), (1, 8), (2, 12), (5, 16), (31, 20), (30, 24))


def _vb_impulses(x, y):
    i = 1. if (x, y) in _VB_IMPULSES else 0.
    return i, i, i, 1.


IMAGES["vb_impulses"] = {
    "nuke": ("||".join("(x==%d&&y==%d)" % p for p in _VB_IMPULSES),) * 3
    + ("1",),
    "py": _vb_impulses}

IMAGES["vb_u12"] = {"nuke": ("12", "0", "0", "1"),
                    "py": lambda x, y: (12., 0., 0., 1.)}


# 1 in 8,5-24,27, in black with no alpha and no vector, and the vectors
# (12, 0) there
def _vb_box_one(x, y):
    i = 1. if (8 <= x < 24) and (5 <= y < 27) else 0.
    return i, i, i, i


IMAGES["vb_box_one"] = {"nuke": (("(x>=8&&x<24&&y>=5&&y<27)",) * 4),
                        "py": _vb_box_one}

IMAGES["vb_box_one_u12"] = {
    "nuke": ("12*(x>=8&&x<24&&y>=5&&y<27)", "0", "0", "1"),
    "py": lambda x, y: (12. * _vb_box_one(x, y)[0], 0., 0., 1.)}

# An element on the left of the image (Mirror).
IMAGES["element"] = dict(IMAGES["ramp"], box=(2, 4, 12, 20))

# The ramp in a small box (Blur: how far Expand RoD grows the output).
IMAGES["ramp_box44"] = dict(IMAGES["ramp"], box=(4, 4, 14, 14))

# The ramp without alpha (an RGB Source, general context in OFX).
IMAGES["ramp_rgb"] = dict(IMAGES["ramp"], rgb=True)

# "Aa" and "Ba" without colour channels (Alpha streams; Alpha inputs in OFX).
IMAGES["Aa_alpha"] = dict(IMAGES["Aa"], alpha=True)

IMAGES["Ba_alpha"] = dict(IMAGES["Ba"], alpha=True)

# The same for "Aa01" and "Ba01", whose alphas are in [0, 1] (Merge, KeyMix).
IMAGES["Aa01_alpha"] = dict(IMAGES["Aa01"], alpha=True)

IMAGES["Ba01_alpha"] = dict(IMAGES["Ba01"], alpha=True)

# "A" and "B" without alpha (RGB inputs in OFX; Merge, KeyMix, AddMix,
# #745). The two hosts give the missing alpha different values: 1 in OFX,
# where an RGB image is opaque (kOfxImageOpaque), 0 in the reference.
IMAGES["A_rgb"] = dict(IMAGES["A"], rgb=True)

IMAGES["B_rgb"] = dict(IMAGES["B"], rgb=True)


def _alpha_beyond(x, y):
    del y  # alpha varies along x
    return .3, .6, .2, -.25 + 1.5 * x / (WIDTH - 1.)


def _mask_beyond(x, y):
    del y  # along x
    return (-.5 + 2. * x / (WIDTH - 1.),) * 4


# A constant colour whose alpha goes from -0.25 (x = 0) to 1.25 (the last
# column): (un)premult with alpha outside [0, 1].
IMAGES["alpha_beyond"] = {
    "nuke": ("0.3", "0.6", "0.2", "-0.25 + 1.5 * x / %d" % (WIDTH - 1)),
    "py": _alpha_beyond,
}

# A mask from -0.5 (x = 0) to 1.5 (the last column), RGB the same.
IMAGES["mask_beyond"] = {
    "nuke": ("-0.5 + 2 * x / %d" % (WIDTH - 1),) * 4,
    "py": _mask_beyond,
}


def _mask_beyond_middle(x, y):
    del y  # along x
    return (-.5 + 2. * min(x, WIDTH - 1 - x) / (WIDTH / 2 - 1.),) * 4


# The same range, from -0.5 at both ends of the rows to 1.5 in the two middle
# columns: its values of 1 or more don't touch the ends of the rows (Fringe
# with Invert Mask, see KNOWN in cases/Grade.py).
IMAGES["mask_beyond_middle"] = {
    "nuke": ("-0.5 + 2 * min(x, %d - x) / %d" % (WIDTH - 1, WIDTH // 2 - 1),)
            * 4,
    "py": _mask_beyond_middle,
}


def _hash_holdout(x, y):
    return _hash(x, y)[:3] + (1. if (x * y + x) % 5 == 0 else 0.,)


# "hash" with an alpha of 0 or 1 (1 on one pixel in five or so, and on
# whole columns): a holdout matte.
IMAGES["hash_holdout"] = {
    "nuke": IMAGES["hash"]["nuke"][:3] + ("fmod(x * y + x, 5) == 0 ? 1 : 0",),
    "py": _hash_holdout,
}


def _hash_alpha_ramp(x, y):
    return _hash(x, y)[:3] + ((x + WIDTH * y) / (WIDTH * HEIGHT - 1.),)


# "hash" with an alpha that differs on every pixel, from 0 (bottom left) to 1
# (top right), row by row (the reference's Linear reads its left edge).
IMAGES["hash_alpha_ramp"] = {
    "nuke": IMAGES["hash"]["nuke"][:3]
    + ("(x + %d * y) / %d" % (WIDTH, WIDTH * HEIGHT - 1),),
    "py": _hash_alpha_ramp,
}

# "hash" beyond the format on every side (a Source larger than the format).
IMAGES["hash_big"] = dict(IMAGES["hash"], box=(-5, -3, WIDTH + 5, HEIGHT + 3))


def _mask_wide(x, y):
    del y  # along x
    return (-1. + 4. * x / (WIDTH - 1.),) * 4


# A mask from -1 (x = 0) to 3 (the last column), RGB the same: at Mix 0.5,
# mask x Mix is still outside [0, 1] on both sides.
IMAGES["mask_wide"] = {
    "nuke": ("-1 + 4 * x / %d" % (WIDTH - 1),) * 4,
    "py": _mask_wide,
}


# The inverse of the reference's sRGB and rec709 curves (Colorspace input
# sRGB or rec709), in Python and as a Nuke expression of v.
def _from_srgb(v):
    return v / 12.92 if v < 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def _from_rec709(v):
    return v / 4.5 if v < 0.081 else ((v + 0.099) / 1.099) ** (1 / 0.45)


_FROM_SRGB = ("(%(v)s < 0.04045 ? %(v)s / 12.92"
              " : pow((%(v)s + 0.055) / 1.055, 2.4))")

_FROM_REC709 = ("(%(v)s < 0.081 ? %(v)s / 4.5"
                " : pow((%(v)s + 0.099) / 1.099, 1 / 0.45))")


def _decoded(name, decode, expression):
    """The image `name` with its RGB decoded to linear (alpha unchanged)."""
    image = IMAGES[name]

    def pixel(x, y):
        r, g, b, a = image["py"](x, y)
        return decode(r), decode(g), decode(b), a
    return {"nuke": tuple(expression % {"v": "(%s)" % e}
                          for e in image["nuke"][:3]) + image["nuke"][3:],
            "py": pixel}


# "hues" and "hues01" as linear RGB, whose sRGB (or rec709) encoding is the
# image: with Transfer Function sRGB, the conversion of these matches the
# reference's Colorspace with an sRGB (or rec709) input on the image (#296).
IMAGES["hues_from_srgb"] = _decoded("hues", _from_srgb, _FROM_SRGB)

IMAGES["hues01_from_srgb"] = _decoded("hues01", _from_srgb, _FROM_SRGB)

IMAGES["hues01_from_rec709"] = _decoded("hues01", _from_rec709, _FROM_REC709)


def case(name, nuke, ofx, **kwargs):
    """A case with the defaults: RGB compared, tolerance 1e-5, no known."""
    result = {"name": name, "nuke": nuke, "ofx": ofx, "channels": "rgb",
              "tolerance": 1e-5, "known": None}
    result.update(kwargs)
    return result


def twin(outliers, outlier_tolerance):
    """The twin of a known difference: at its tolerance, but with up to
    `outliers` pixels past it, each within `outlier_tolerance`."""
    return {"outliers": outliers, "outlier_tolerance": outlier_tolerance}


def value_twin(tolerance):
    """The twin of a known difference where every pixel differs: a larger
    tolerance."""
    return {"tolerance": tolerance}


def quality_twin(max_tolerance, mean_tolerance):
    """The twin of a known difference of a "quality" case: larger quality
    tolerances, in max and in mean (see conftest.Renderer.check())."""
    return {"quality": (max_tolerance, mean_tolerance)}


def stats_twin(**tolerances):
    """The twin of a known difference of a "stats" case: a tolerance for
    each statistic that differs (e.g. mean=6.5), the others at the case's
    tolerance (see "stats_tolerance")."""
    return {"stats_tolerance": tolerances}


def ofx_id(name):
    """The identifier of an openfx-misc plug-in of the Misc bundle."""
    return "net.sf.openfx." + name


def rgba(*values):
    """An OFX RGBA param value: one value for all, or four."""
    return list(values) * 4 if len(values) == 1 else list(values)


# Nuke uses the mask input's alpha when it is connected (maskChannelMask
# rgba.alpha by default); maskChannelInput would take it from the source.
MASKED = {}

RGB_CHANNELS = ("red", "green", "blue")


def channel_as_alpha(image, channel):
    """The IMAGES name of an image whose four channels are one of image's.

    It is added to IMAGES the first time.

    Args:
        image: an IMAGES name.
        channel: "red", "green" or "blue".

    Returns:
        The name, e.g. "hues.red".
    """
    name = "%s.%s" % (image, channel)
    if name not in IMAGES:
        index = RGB_CHANNELS.index(channel)
        source = IMAGES[image]

        def pixel(x, y):
            return (source["py"](x, y)[index],) * 4

        IMAGES[name] = {"nuke": (source["nuke"][index],) * 4, "py": pixel}
    return name


# EdgeDetectCImg on alpha only (the reference's channels rgba.alpha).
EDGE_ALPHA_ONLY = {"NatronOfxParamProcessR": 0, "NatronOfxParamProcessG": 0,
                   "NatronOfxParamProcessB": 0, "NatronOfxParamProcessA": 1}

# The Rec. 709 luminance weights: Saturation 3 and ColorCorrect 3 use the
# reference's (0.2125, 0.7154, 0.0721), and agree to float precision; a
# weight off by 2e-4 (BT.709's 0.2126, 0.7152, 0.0722) differs by up to
# 3e-4, which 1e-4 catches.
SATURATION_TOLERANCE = 1e-4

# Compared over the PAL project, one pixel in 8x8. Nuke positions are in
# pixels, OFX ones canonical.
GEN = {"region": "project", "channels": "rgba"}

CENTRE = {"nuke": [16, 16], "ofx": [cx(16), 16]}

# Downscale Filtering Rows filters along the output rows, then across them,
# and reads the kernels from tables of 64 entries per pixel, as the reference
# does (https://github.com/NatronGitHub/openfx-supportext/pull/349). The
# cases that differ with Exact (the default) for that reason use it.
ROWS = {"downscaleFiltering": "Rows"}

# Geometry: a linear ramp, which every filter reproduces, away from the
# edges (outside the RoD, openfx-misc filters against black; the reference
# repeats the edge pixels).
INNER = (5, 5, 27, 27)

# Minification: Downscale Filtering (Exact by default, #270) widens the
# kernel by the scale-down factor; with Off, the kernel is sampled at its
# unscaled size and a hard-edged image aliases.
MINIFY = dict(input="checker", region=(9, 9, 23, 23), channels="rgba",
               tolerance=1e-3)

CIMG = "net.sf.cimg."

# DirBlur (#544): the mean of nearest-pixel samples, back along a direction
# (Linear), towards the centre (Zoom) or around it (Radial, in degrees).
# Outside of the format, Linear reads the nearest pixel of the format;
# outside of the Source, all three read black. The channels that are not
# blurred keep the Source (the reference's Linear gives them the value of the
# left edge of the format: documented, not copied).
# A negative Length blurs Zoom away from the centre and Radial clockwise.
# The reference's menu creates DirBlurWrapper, which the cases compare with
# DirBlurOFX; its inner step, the reference's DirBlur node, is compared with
# DirBlurBare, obsolete (kept out of the menus), in its Quality cases only:
# the two differ only at Quality 2 and above.
DIRBLUR = ofx_id("DirBlur")

DIRBLUR_BARE = ofx_id("DirBlurBare")

# BlurLayer: the channels to blur (R, G and B by default).
_DB_LAYERS = {
    "rgba": {"NatronOfxParamProcessA": 1},
    "rgba.red": {"NatronOfxParamProcessG": 0, "NatronOfxParamProcessB": 0},
    "rgba.green": {"NatronOfxParamProcessR": 0, "NatronOfxParamProcessB": 0},
    "rgba.blue": {"NatronOfxParamProcessR": 0, "NatronOfxParamProcessG": 0},
    "alpha": {"NatronOfxParamProcessR": 0, "NatronOfxParamProcessG": 0,
              "NatronOfxParamProcessB": 0, "NatronOfxParamProcessA": 1},
    "none": {"NatronOfxParamProcessR": 0, "NatronOfxParamProcessG": 0,
             "NatronOfxParamProcessB": 0},
}

# The reference's knobs and ours, without BlurLayer and the positions.
_DB_KNOBS = {"BlurType": "type", "holdout": "holdout", "BlurLength": "length",
             "BlurAngle": "angle", "UseTarget": "useTarget",
             "Samples": "samples", "PixelAspect": "pixelAspect",
             "Quality": "quality", "pixeloffset": "pixelOffset", "mix": "mix",
             "invert_mask": "maskInvert", "fringe": "maskFringe"}

_DB_VALUES = {"zoom": "Zoom", "radial": "Radial", "linear": "Linear",
              "rgba.red": "R", "rgba.green": "G", "rgba.blue": "B",
              "rgba.alpha": "A", True: 1, False: 0}


# Positions: the reference samples pixel (x, y) at (x, y), DirBlur at its
# centre, (x + 0.5, y + 0.5) (OFX): the reference's BlurCenter and target
# are DirBlur's minus half a pixel. At a Quality q above 1, the reference
# divides that position by q in the image q times smaller, which puts its
# centre (q - 1) / 2 pixels up and to the right of DirBlur's (documented
# below); the cases of the options at Quality 3 shift by q / 2 = 1.5 pixels
# instead, so that both blur the same image.
def _db_params(knobs, shift=.5):
    """DirBlur's params from the reference's knobs (positions in pixels).

    shift: what DirBlur's positions add to the reference's, in pixels.
    """
    params = {}
    for knob, value in knobs.items():
        if knob in ("BlurCenter", "target"):
            params["center" if knob == "BlurCenter" else "target"] = [
                cx(value[0] + shift), value[1] + shift]
        elif knob == "BlurLayer":
            params.update(_DB_LAYERS[value])
        elif knob in ("Quality", "pixeloffset"):
            # Integer params on both sides: the reference's knob takes a
            # fractional value as its whole part (rounded towards 0)
            params[_DB_KNOBS[knob]] = int(value)
        else:
            params[_DB_KNOBS[knob]] = _DB_VALUES.get(value, value)
    return params


# DirBlur with few samples (Samples up to _DB_FEW): the quality check (see
# harness.run_quality_case()). How a point-sampling blur places its few
# samples is not a feature to copy: DirBlur's render must be at most as far
# from the reference's render at Samples 100 (the converged blur) as the
# reference's own render at the same Samples, in max and in mean, give or
# take _DB_QUALITY_TOLERANCE (rounding).
# _DB_EQUAL lists the cases that are compared equal to the reference instead:
# - to pin the defaults, Length 0, the channels (BlurLayer, alpha not
#   blurred; for Linear, the twins that compare only the blurred channels,
#   since its channels that are not blurred are a documented difference),
#   the sums of ones (alpha blurred on white, also without a direction) and
#   the regions of definition;
# - Pixel Offset, which counts samples: at Samples 100 it covers another
#   distance, so that render is another blur, not the converged one;
# - the pixels closer to the centre than one step (a centre between pixels):
#   at Samples 100, a step is a hundredth of a pixel, so that the converged
#   render treats other pixels so;
# - the cases where the check could not fail (a flat image at the converged
#   render's mean passes it: Zoom with Pixel Aspect 0.01, whose converged
#   render is nearly flat), or where the render does not depend on the
#   sampling (one sample: Linear, Length 0.4);
# - the cases far from the centre, whose reference at Samples 100 would take
#   about 700000 samples per pixel.
# "holdout alpha, PixelAspect 0" and _DB_EQUAL_NAMES only choose the check
# of documented differences (Pixel Aspect 0).
_DB_FEW = 10

_DB_QUALITY_TOLERANCE = 1e-5

_DB_QUALITY = {"knob": "Samples", "samples": 100,
               "tolerance": _DB_QUALITY_TOLERANCE}

_DB_EQUAL = ("defaults", "length 0,", "BlurLayer", "not blurred",
             "Target on Center", "alpha blurred", "1100 pixels away",
             "far bottom right", "pixeloffset", "centre between pixels",
             "PixelAspect 0.01",
             "linear, length 0.4", "holdout alpha, PixelAspect 0")

# (full names: "radial, PixelAspect 0" and "linear, PixelAspect 0" are not
# in it)
_DB_EQUAL_NAMES = ("zoom, PixelAspect 0",)

# The cases of the options at Quality 3, whose positions shift by 1.5 pixels
# (see _db_params())
_DB_Q3_OPTIONS = ("zoom, holdout alpha, Quality 3",
                  "zoom, pixeloffset 2, Quality 3", "zoom, mix 0.5, Quality 3",
                  "zoom, mask, Quality 3",
                  "zoom, mask -0.5 to 1.5, Quality 3",
                  "zoom, alpha not blurred, Quality 3",
                  "zoom, alpha not blurred, Quality 3, RGB",
                  "zoom, Source smaller than the format, Quality 3")


def db(name, knobs, node="DirBlurWrapper", shift=.5, **kwargs):
    """A DirBlur case: the reference's knobs, RGBA of "hash" compared.

    With few samples, the quality criterion instead (see _DB_QUALITY).
    The reference is its node `node`, whose name starts the case name:
    DirBlurWrapper, the node of its menu, compares DirBlurOFX, and the
    reference's DirBlur node, its inner step, DirBlurBare (its Quality cases
    only).
    """
    if name in _DB_Q3_OPTIONS:
        shift = 1.5
    few = knobs.get("Samples", 1) <= _DB_FEW
    equal = (kwargs.get("compare") == "rod" or name.endswith("length 0")
             or any(e in name for e in _DB_EQUAL)
             or name in _DB_EQUAL_NAMES)
    if few and not equal:
        kwargs = dict(kwargs, quality=_DB_QUALITY)
    return case(node + " " + name, (node, knobs),
                (DIRBLUR_BARE if node == "DirBlur" else DIRBLUR,
                 _db_params(knobs, shift)),
                **dict(dict(input="hash", channels="rgba"), **kwargs))


def db_rod(name, knobs, **kwargs):
    """A DirBlur case that compares the regions of definition (bbox).

    The region may be larger than the reference's, never smaller
    ("encloses"): DirBlur grows the Source by the reach of the samples, the
    same on every side, plus one pixel, where the reference's Zoom is one
    pixel smaller than that at the bottom left, even though its samples
    read the Source there, and its Linear is rounded to its own residues
    (the maintainer's decisions of 2026-12-10 and 2026-12-11); its Radial
    box is that of the circle around its centre, half a pixel lower left
    than DirBlur's (see _db_params()). Where the reference's region holds
    pixels that cannot read the Source (Zoom with a negative Length, Radial
    with a Pixel Aspect other than 1), DirBlur's is smaller on those sides:
    a documented difference (KNOWN).
    """
    return db(name + ", RoD", knobs,
               **dict(dict(compare="rod", tolerance=1e-6, encloses=True),
                      **kwargs))


# Quality: DirBlurWrapper renders its inner DirBlur on the input made
# Quality times smaller (each pixel the mean of a box of Quality by Quality
# pixels), with Length and Center divided by Quality, and enlarges the
# result bilinearly. Its knobs are DirBlur's.
DB_LIN = {"BlurType": "linear"}

DB_RAD = {"BlurType": "radial"}

# DirBlur's default Center and Target, (320, 240) and (480, 240), are
# canonical: pixels (300, 240) and (450, 240) at the PAR of the tests, where
# the reference's defaults are pixels (320, 240) and (480, 240). The reference
# is set to ours, which stay at their defaults, minus half a pixel (see
# _db_params()); also DirBlurBare's.
DB_DEFPOS = {"nuke_post": "n['BlurCenter'].setValue([299.5, 239.5])\n"
                           "n['target'].setValue([449.5, 239.5])"}

DB_C = {"BlurCenter": [10, 20]}

# "frame" has red = the frame number; hostDemo's clips have frames 0-25.
TIME = {"input": "frame", "channels": "rgba", "tolerance": 1e-4}


def retime_post(speed):
    """A "nuke_post" that samples the node through a Retime.

    Args:
        speed: the Retime speed: Nuke frame f samples the node at the time
            f * speed (filter none, input and output ranges from 0).

    Returns:
        The Python lines, for `nuke -t`.
    """
    return "\n".join([
        "n = nuke.nodes.Retime(inputs=[n])",
        "for _k, _v in (('input.first', 0), ('input.last', 40),",
        "               ('output.first', 0), ('speed', %r),"
        % speed,
        "               ('filter', 'none')):",
        "    n[_k].setValue(_v)"])


def time_offset_post(offset):
    """A "nuke_post" that samples the node through a TimeOffset.

    Args:
        offset: the TimeOffset's offset: Nuke frame f samples the node at
            the time f - offset.

    Returns:
        The Python lines, for `nuke -t`.
    """
    return "\n".join([
        "n = nuke.nodes.TimeOffset(inputs=[n])",
        "n['time_offset'].setValue(%r)" % offset])


VIEWS = {"input": "views", "views": ["left", "right"], "frames": [4],
         "channels": "rgba", "tolerance": 1e-4}

# Three views (#311): left, right and center (hostDemo --views). Our view
# params are set by index (0 left, 1 right, 2 center).
VIEWS3 = {"input": "views_n", "project_views": ["left", "right", "center"],
          "views": ["left", "right", "center"], "frames": [4],
          "channels": "rgba", "tolerance": 1e-4}

# Three views of different sizes (#311): left 30x32, right 45x24 and
# center 15x16 pixels (their widths times PAR are whole numbers, as hostDemo
# --views needs). Outside an input's box the reference repeats its edges
# and OFX inputs are black, so the regions of definition are compared
# ("rod"), and the pixels only where every view used has pixels.
SIZES3 = dict(VIEWS3, view_sizes={"left": (30, 32), "right": (45, 24),
                                  "center": (15, 16)})

ROD3 = dict(SIZES3, compare="rod", channels="rgba", tolerance=1e-6)


def sized(name, nuke, ofx, region, **kwargs):
    """Pixel cases of SIZES3 in region (a list of regions: one case each;
    kwargs added), and the RoD case."""
    regions = region if isinstance(region, list) else [region]
    return [case(name + (", part %d" % (i + 1) if len(regions) > 1 else ""),
                 nuke, ofx, **dict(SIZES3, region=r, **kwargs))
            for i, r in enumerate(regions)] + [
                case(name + ", RoD", nuke, ofx, **ROD3)]


# The differences the runs found, with the issue that records each one
# (DOCUMENTED: differences that are intentional, accepted, or come from
# OFX, e.g. black outside the RoD where the reference repeats the edge
# pixels), as (case name, twin) (see "twin" above): each twin allows the
# measured count of pixels past the tolerance plus max(2, 1 %) (at most
# every pixel but one), each within the measured largest difference plus
# the tolerance, rounded up to two significant digits; a case where every
# pixel differs has a value twin (that bound as its tolerance) when it is
# under about a tenth of the range of the values, else no twin.
DOCUMENTED = 318

# The node classes that cases may render on the reference side although no
# item of the reference's menus creates them (menu_classes.txt, written by
# menu_classes.py), each with the module of the cases that may render it and
# the reason: class -> (module, reason). A case tests the node that the menu
# creates (a wrapper, a gizmo or the latest version): cases/__init__.py fails
# on any other class, on an entry rendered by another module, on an entry
# that the menu creates, and on an entry that its module doesn't use. The
# menu's DirBlur and EdgeDetect are wrappers (DirBlurWrapper,
# EdgeDetectWrapper) of these bare ops, and openfx-misc has a plug-in for
# each: the bare op plug-in is tested against the bare class, the wrapper
# plug-in against the wrapper (#598). Fill has no menu item (the reference
# creates it by name only) and no menu node does what it does, so FillOFX is
# tested against it (#773).
NOT_MENU_CLASSES = {
    "DirBlur": ("DirBlurBare", "the bare op of DirBlurWrapper"),
    "EdgeDetect": ("EdgeDetect", "the bare op of EdgeDetectWrapper"),
    "Fill": ("Fill", "created by name only, the node that FillOFX models"),
}

# The short titles of the issues of known differences (xfail reasons).
ISSUES = {
    318: 'Documented differences (intentional, from OFX, or accepted)',
}

# A rectangle given by bottomLeft and size is Nuke's area (or box).
PARAM_AREA = {"bottomLeft": "area", "size": "area"}

# The output channels of a shape generator are Nuke's "output".
PARAM_OUTPUT = {"NatronOfxParamProcess" + _c: "output" for _c in "RGBA"}

# DirBlurOFX and DirBlurBare (the reference's DirBlurWrapper and DirBlur
# have the same knobs)
PARAM_DIRBLUR_NAMES = dict(
    {"type": "BlurType", "center": "BlurCenter", "length": "BlurLength",
     "angle": "BlurAngle"},
    **{"NatronOfxParamProcess" + _c: "BlurLayer" for _c in "RGBA"})

# Our param name -> Nuke knob name, by plug-in (before COMMON_NAMES); None
# where the knob of the same name is not the same param.
PARAM_NOT_COLOR0 = {
    # Nuke's color0 is the colour at the start of its ramp; ours is the
    # colour outside the shape, which Nuke does not have
    "color0": None}

# The known differences are in the KNOWN of each plug-in module.
