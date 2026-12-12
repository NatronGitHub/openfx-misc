"""The cases and input images of the compatibility tests (harness.py).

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
- "premult": the OFX clip is premultiplied (#premult); "box": (x1, y1, x2,
  y2), the image is only defined there (a smaller PFM file at x1, y1 in
  OFX, whose RoD and format are the box; a Crop without black outside in
  Nuke, whose format stays WIDTH x HEIGHT).
The "noop" cases check that both sides get the same pixels.

Cases: CASES is a list of dicts with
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
  the sides inside Nuke's count, against "tolerance");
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
  make its passing twin, "<name>, bound", out of it (see README.md, twin(),
  value_twin() and quality_twin(); "quality": None compares a quality case
  equal to the reference at the same sample count).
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


def _const(r, g, b, a):
    def pixel(x, y):
        del x, y  # uniform
        return r, g, b, a
    return {"nuke": tuple(repr(float(c)) for c in (r, g, b, a)), "py": pixel}


# The pixel functions of the images (x, y: pixel indices from the bottom
# left); each one gives the same values as the image's Nuke expressions.
def _ramp(x, y):
    return -1. + 4. * _u(x), -.5 + 2.5 * _v(y), 1.5 - 2. * _u(x), 1.


def _grey_ramp(x, y):
    v = -.5 + 2. * (x + WIDTH * y) / (WIDTH * HEIGHT - 1.)
    return v, v, v, 1.


def _premult(x, y):
    a = y / (HEIGHT - 1.)
    r, g, b, _ = _ramp(x, y)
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
        "py": _ramp,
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
    # The right view of "views", in both views (JoinViews' right input).
    "frame_gb": {
        "color": ("0", "frame", "frame", "1"),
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
    "grey05_a0": _const(.5, .5, .5, 0.),
    "neg": _const(-.5, -.25, .5, 1.),
    "red": _const(.9, .1, .1, 1.),
    "orange": _const(.8, .4, .2, 1.),
    "grey05": _const(.5, .5, .5, 1.),
    "keymix_A": _const(.2, .2, .2, .3),
    "keymix_B": _const(.7, .7, .7, .9),
    "half_mask": _const(0., 0., 0., .5),
    "shuffle_A": _const(.1, .2, .3, .4),
    "shuffle_B": _const(.6, .7, .8, .9),
    "white": _const(1., 1., 1., 1.),
    "clear": _const(0., 0., 0., 0.),
    "black": _const(0., 0., 0., 1.),
    "depth2": _const(2., 2., 2., 1.),
    "depth4": _const(4., 4., 4., 1.),
    # a depth just behind a focus of 1: a blur of 0.2 at Size 20
    # (20*(1 - 1/1.010101)), in level 0
    "depth_r02": _const(1.010101, 1.010101, 1.010101, 1.),
    "screen": _const(.1, .2, .8, 1.),
    "screen_green": _const(.2, .8, .1, 1.),
    # PIK: a screen colour with negative components, and two foregrounds.
    "screen_negative": _const(-.5, -.5, .3, 1.),
    "fg_bright": _const(.6, .7, .9, 1.),
    "fg_dark": _const(.31, .348, .6, 1.),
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
# Aa01 on the bottom left quarter only (Roto Clip To).
IMAGES["Aa01_box"] = dict(IMAGES["Aa01"], box=(0, 0, 16, 16))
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


def _vb_table_expr(index, values):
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
        ("vb_rand", _vb_table_expr(_VB_RAND_A, _VB_RAND_ALPHAS)),
        ("vb_sparse", "(%s < 3 ? (%s) : 0)" % (
            _VB_SPARSE_A, _vb_table_expr("fmod(%s, 3)" % _VB_SPARSE_A,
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


def ofx_id(name):
    """The identifier of an openfx-misc plug-in of the Misc bundle."""
    return "net.sf.openfx." + name


def rgba(*values):
    """An OFX RGBA param value: one value for all, or four."""
    return list(values) * 4 if len(values) == 1 else list(values)


# Nuke uses the mask input's alpha when it is connected (maskChannelMask
# rgba.alpha by default); maskChannelInput would take it from the source.
MASKED = {}

# LensDistortion: the knobs and params of a few cases (see the cases).
LENS_K1K2C = {"distortionDenominator0": .1, "distortionDenominator1": .05,
              "centre": [.1, .2]}
OFX_LENS_K1K2C = {"k1": .1, "k2": .05, "center": [.1, .2]}
LENS_ANAMORPHIC = {"lens": "Anamorphic", "anamorphicSqueeze": 2,
                   "distortionDenominator0": .1,
                   "distortionDenominatorX00": .1,
                   "distortionDenominatorY00": .05}
OFX_LENS_ANAMORPHIC = {"lens": "Anamorphic", "k1": .1, "anamorphicSqueeze": 2,
                       "asymmetricDistortion": [.1, .05]}
# version 5: Twist and Scale too (with all the other params of the model)
LENS_TWIST = dict(LENS_ANAMORPHIC, distortionDenominator1=.05,
                  centre=[.1, .2], anamorphicTwist=20,
                  anamorphicScale=[1.2, .9])
OFX_LENS_TWIST = dict(OFX_LENS_ANAMORPHIC, k2=.05, center=[.1, .2],
                      anamorphicTwist=20, anamorphicScale=[1.2, .9])


# The exact inverse of the Nuke model with K1 = 0.1 only (center 0, pixel
# aspect ratio PAR): see the "exact inverse" case. x and y are normalised by
# the same length, WIDTH / 2: the model normalises by the larger half size of
# the format, in pixels (here WIDTH = HEIGHT).
_LENS_NORM_X = "(%r * (x + 0.5 - %g) / %g)" % (PAR, WIDTH / 2, WIDTH / 2)
_LENS_NORM_Y = "((y + 0.5 - %g) / %g)" % (HEIGHT / 2, WIDTH / 2)
_LENS_RADIUS2 = "(%s * %s + %s * %s)" % (
    _LENS_NORM_X, _LENS_NORM_X, _LENS_NORM_Y, _LENS_NORM_Y)
# the distorted radius over the undistorted one
_LENS_RATIO = "(2 / (1 + sqrt(1 - 4 * 0.1 * %s)))" % _LENS_RADIUS2
_LENS_EXACT_U = "(%s * %s * %g / %r + %g) / %d" % (
    _LENS_NORM_X, _LENS_RATIO, WIDTH / 2, PAR, WIDTH / 2, WIDTH)
_LENS_EXACT_V = "(%s * %s * %g + %g) / %d" % (
    _LENS_NORM_Y, _LENS_RATIO, WIDTH / 2, HEIGHT / 2, HEIGHT)
# The exact inverse of the model with Twist 45, Scale 2,0.5 and no radial
# terms (center 0): the linear map R(45) diag(1/2, 2) R(-45) of the
# normalised coordinates, [[1.25, -0.75], [-0.75, 1.25]].
_LENS_LINEAR_U = "((1.25 * %s - 0.75 * %s) * %g / %r + %g) / %d" % (
    _LENS_NORM_X, _LENS_NORM_Y, WIDTH / 2, PAR, WIDTH / 2, WIDTH)
_LENS_LINEAR_V = "((1.25 * %s - 0.75 * %s) * %g + %g) / %d" % (
    _LENS_NORM_Y, _LENS_NORM_X, WIDTH / 2, HEIGHT / 2, HEIGHT)


def lens_map(layer):
    """The nuke_post that copies a LensDistortion2 STMap layer to R and G.

    Args:
        layer: "backward" (the map of Redistort) or "forward" (Undistort).

    Returns:
        The Python lines (a string) that replace `n` with a Copy node.
    """
    return ("copy = nuke.nodes.Copy(inputs=[n, n])\n"
            "copy['from0'].setValue('%s.u')\n"
            "copy['to0'].setValue('rgba.red')\n"
            "copy['from1'].setValue('%s.v')\n"
            "copy['to1'].setValue('rgba.green')\n"
            "n = copy" % (layer, layer))


_RGB = ("red", "green", "blue")


def _channel_as_alpha(image, channel):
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
        index = _RGB.index(channel)
        source = IMAGES[image]

        def pixel(x, y):
            return (source["py"](x, y)[index],) * 4

        IMAGES[name] = {"nuke": (source["nuke"][index],) * 4, "py": pixel}
    return name


def hsv_matte(source, image, **knobs):
    """The kwargs of an HSVTool case whose masks read a matte image.

    Ours gets each channel of the matte as the alpha of a mask input
    (HMask, SMask, BMask). The reference node reads its masks from a layer
    of its input: the nuke_post copies the matte's R, G and B to the layer
    hsvmask of the input, then sets knobs (e.g. HMask="hsvmask.red"), which
    need the layer to exist.

    Args:
        source: the IMAGES name of the input (the reference's input, our
            Source).
        image: the IMAGES name of the matte.
        **knobs: the reference's mask channel knobs (HMask, SMask, BMask),
            which are also the names of our inputs: HMask="hsvmask.red"
            gives our HMask input the red of the matte as its alpha.

    Returns:
        The nuke_inputs, clips and nuke_post of the case.
    """
    lines = [
        "nuke.Layer('hsvmask', ['hsvmask.red', 'hsvmask.green', "
        "'hsvmask.blue'])",
        "matte = nuke.nodes.Expression(inputs=[c], expr0=%r, expr1=%r, "
        "expr2=%r, expr3=%r)" % IMAGES[image]["nuke"],
        "copy = nuke.nodes.Copy(inputs=[n.input(0), matte])",
    ]
    for i, channel in enumerate(_RGB):
        lines += ["copy['from%d'].setValue('rgba.%s')" % (i, channel),
                  "copy['to%d'].setValue('hsvmask.%s')" % (i, channel)]
    lines.append("n.setInput(0, copy)")
    lines += ["n[%r].setValue(%r)" % item for item in sorted(knobs.items())]
    clips = {"Source": source}
    for knob, layer_channel in knobs.items():
        clips[knob] = _channel_as_alpha(
            image, layer_channel.split(".")[1])
    return {"nuke_inputs": [source], "clips": clips,
            "nuke_post": "\n".join(lines)}


# HSVTool: a saturation range with rolloff and Set Saturation 0.9.
HSV_SAT_ROLLOFF = {"satsrcs": [.2, .4], "satrolloffrange": .2,
                   "setsaturation": True, "saturation": .9}
OFX_HSV_SAT_ROLLOFF = {"saturationRange": [.2, .4],
                       "saturationRangeRolloff": .2, "setSaturation": 1,
                       "saturationAdjustment": .9}
# HSVTool: the three ranges with rolloffs, a hue rotation, and Set
# Saturation and Set Brightness.
HSV_ALL_RANGES = {"huesrcs": [40., 80.], "huerolloffrange": 30.,
                  "huerotation": 60., "satsrcs": [.2, .6],
                  "satrolloffrange": .2, "setsaturation": True,
                  "saturation": .8, "brtsrcs": [.5, .8],
                  "brtrolloffrange": .2, "setbrightness": True,
                  "brightness": .7}
OFX_HSV_ALL_RANGES = {"hueRange": [40., 80.], "hueRangeRolloff": 30.,
                      "hueRotation": 60., "saturationRange": [.2, .6],
                      "saturationRangeRolloff": .2, "setSaturation": 1,
                      "saturationAdjustment": .8,
                      "brightnessRange": [.5, .8],
                      "brightnessRangeRolloff": .2, "setBrightness": 1,
                      "brightnessAdjustment": .7}
# HSVTool: saturation and brightness ranges that include the "negative"
# image, whose saturation is -2 and brightness -0.1.
HSV_NEGATIVE_RANGES = {"satsrcs": [-3., 1.], "brtsrcs": [-1., 1.]}
OFX_HSV_NEGATIVE_RANGES = {"saturationRange": [-3., 1.],
                           "brightnessRange": [-1., 1.]}

CASES = []

# Self-tests: Nuke's Expression and the PFM files give the same pixels.
for _name, _image in sorted(IMAGES.items()):
    if "py" in _image:
        CASES.append(case(
            "noop " + _name, ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
            input=_name, channels="rgba", tolerance=1e-6))
CASES += [
    case("noop frame", ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
         input="frame", frames=[0, 3, 7], channels="rgba", tolerance=1e-6),
    case("noop views", ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
         input="views", views=["left", "right"], frames=[0, 4],
         channels="rgba", tolerance=1e-6),
]

# EdgeDetectCImg on alpha only (the reference's channels rgba.alpha).
EDGE_ALPHA_ONLY = {"NatronOfxParamProcessR": 0, "NatronOfxParamProcessG": 0,
                   "NatronOfxParamProcessB": 0, "NatronOfxParamProcessA": 1}

# ---------------------------------------------------------------- Color
# Saturation outputs differ by up to 8e-4 here (the Rec. 709 luminance
# coefficients differ in the fourth decimal): tolerance 1e-3.
SATURATION_TOLERANCE = 1e-3
CASES += [
    case("Add defaults", ("Add", {}), (ofx_id("AddPlugin"), {}),
         input="Aa", channels="rgba"),
    case("Add 0.5", ("Add", {"value": 0.5}),
         (ofx_id("AddPlugin"), {"value": rgba(.5)}), input="ramp"),
    case("Add 0.1, alpha (all channels)", ("Add", {"value": .1}),
         (ofx_id("AddPlugin"), {"value": rgba(.1)}), input="Aa",
         channels="a"),
    case("Add 0.1 alpha processed", ("Add", {"value": .1}),
         (ofx_id("AddPlugin"), {"value": rgba(.1),
                                "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba"),
    case("Add 0.2 premultiplied input, (Un)premult off",
         ("Add", {"value": .2}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 0}),
         input="premult"),
    case("Add 0.2 unpremult by alpha", ("Add", {"value": .2,
                                                "unpremult": "rgba.alpha"}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 1}),
         input="premult", region=(0, 1, WIDTH, HEIGHT)),
    case("Add 0.3 masked, mix 0.5",
         ("Add", dict(MASKED, value=.3, mix=.5)),
         (ofx_id("AddPlugin"), {"value": rgba(.3), "mix": .5}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
    case("Multiply defaults", ("Multiply", {}),
         (ofx_id("MultiplyPlugin"), {}), input="Aa", channels="rgba"),
    case("Multiply 2", ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2)}), input="ramp"),
    case("Multiply 2, alpha (all channels)",
         ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2)}), input="Aa",
         channels="a"),
    case("Multiply 2, alpha processed", ("Multiply", {"value": 2}),
         (ofx_id("MultiplyPlugin"), {"value": rgba(2),
                                     "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba"),
    case("Gamma defaults", ("Gamma", {}), (ofx_id("GammaPlugin"), {}),
         input="ramp", channels="rgba"),
    case("Gamma 0.7", ("Gamma", {"value": 0.7}),
         (ofx_id("GammaPlugin"), {"value": rgba(.7)}), input="ramp",
         tolerance=1e-4),
    case("Gamma 2 (negatives)", ("Gamma", {"value": 2.}),
         (ofx_id("GammaPlugin"), {"value": rgba(2.)}), input="ramp",
         tolerance=1e-4),
    case("Gamma 0.5, alpha (all channels)",
         ("Gamma", {"value": .5}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5)}), input="Aa",
         channels="a", tolerance=1e-4),
    case("Gamma 0.5, alpha processed", ("Gamma", {"value": .5}),
         (ofx_id("GammaPlugin"), {"value": rgba(.5),
                                  "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba", tolerance=1e-4),
    case("Clamp defaults", ("Clamp", {}), (ofx_id("Clamp"), {}),
         input="Aa", channels="rgba"),
    case("Clamp -0.5..2 with clamp to 0.1..0.9",
         ("Clamp", {"minimum": -.5, "maximum": 2., "MinClampTo": .1,
                    "MinClampTo_enable": True, "MaxClampTo": .9,
                    "MaxClampTo_enable": True}),
         (ofx_id("Clamp"), {"minimum": rgba(-.5), "maximum": rgba(2.),
                            "minClampTo": rgba(.1), "minClampToEnable": 1,
                            "maxClampTo": rgba(.9),
                            "maxClampToEnable": 1}),
         input="ramp"),
    case("Grade defaults", ("Grade", {}), (ofx_id("GradePlugin"), {}),
         input="ramp"),
    case("Grade gamma 0.7", ("Grade", {"gamma": 0.7}),
         (ofx_id("GradePlugin"), {"gamma": rgba(.7)}), input="ramp",
         tolerance=1e-4),
    case("Grade gamma 2, black clamp off (negatives)",
         ("Grade", {"gamma": 2., "black_clamp": False}),
         (ofx_id("GradePlugin"), {"gamma": rgba(2.), "clampBlack": 0}),
         input="ramp", region=(0, 0, 8, HEIGHT), channels="r",
         tolerance=1e-4),
    case("Grade gamma 2 reverse, black clamp off",
         ("Grade", {"gamma": 2., "black_clamp": False, "reverse": True}),
         (ofx_id("GradePlugin"), {"gamma": rgba(2.), "clampBlack": 0,
                                  "reverse": 1}),
         input="ramp", tolerance=1e-4),
    case("Grade black/white points, lift, gain, multiply, offset",
         ("Grade", {"blackpoint": .1, "whitepoint": .9, "black": .05,
                    "white": 1.2, "multiply": 1.1, "add": -.02,
                    "black_clamp": False}),
         (ofx_id("GradePlugin"), {"blackPoint": rgba(.1),
                                  "whitePoint": rgba(.9),
                                  "black": rgba(.05), "white": rgba(1.2),
                                  "multiply": rgba(1.1),
                                  "offset": rgba(-.02), "clampBlack": 0}),
         input="ramp", tolerance=1e-4),
    case("Grade white clamp", ("Grade", {"white_clamp": True}),
         (ofx_id("GradePlugin"), {"clampWhite": 1}), input="ramp"),
    # Fringe: the effect only at the edge of the mask, 4 m (1 - m); with
    # Invert Mask, the reference's 1 - 4 m (1 - m) for m in [0, 1), 1 below
    # 0 and none where m >= 1 is a documented difference (see KNOWN): ours
    # is 1 - 4 c (1 - c), with c the mask clamped to [0, 1]
    case("Grade fringe on a mask", ("Grade", dict(MASKED, multiply=2.,
                                                  fringe=True)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
    case("Grade fringe on an inverted mask",
         ("Grade", dict(MASKED, multiply=2., fringe=True, invert_mask=True)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "maskInvert": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
    case("Grade fringe, mix 0.5, mask -0.5 to 1.5",
         ("Grade", dict(MASKED, multiply=2., fringe=True, mix=.5)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "mix": .5}),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}),
    case("Grade fringe on an inverted mask -0.5 to 1.5",
         ("Grade", dict(MASKED, multiply=2., fringe=True, invert_mask=True)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "maskFringe": 1,
                                  "maskInvert": 1}),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}),
    case("Grade multiply 2 on a mask", ("Grade", dict(MASKED, multiply=2.)),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.)}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
    case("Grade invert (un)premult (1 - alpha)",
         ("Grade", {"multiply": 2., "unpremult": "rgba.alpha",
                    "invert_unpremult": True}),
         (ofx_id("GradePlugin"), {"multiply": rgba(2.), "premult": 1,
                                  "premultInvert": 1}),
         input="Aa", region=(0, 9, WIDTH, HEIGHT)),
    # Invert (un)premult with alpha outside [0, 1]: no division where
    # 1 - alpha >= 1, and 0 where 1 - alpha <= 0 (#271)
    case("Grade gamma 0.5 invert (un)premult, alpha -0.25 to 1.25",
         ("Grade", {"gamma": .5, "black_clamp": False,
                    "unpremult": "rgba.alpha", "invert_unpremult": True}),
         (ofx_id("GradePlugin"), {"gamma": rgba(.5), "clampBlack": 0,
                                  "premult": 1, "premultInvert": 1}),
         input="alpha_beyond", channels="rgba", tolerance=1e-4),
    # Clamp Black is off by default (#272).
    case("ColorCorrect defaults (negatives)", ("ColorCorrect", {}),
         (ofx_id("ColorCorrectPlugin"), {}), input="ramp"),
    case("ColorCorrect contrast 2", ("ColorCorrect", {"contrast": 2.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(2.)}),
         input="ramp", tolerance=1e-4),
    case("ColorCorrect contrast 0.5, gamma 0.8 (negatives)",
         ("ColorCorrect", {"contrast": .5, "gamma": .8}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(.5),
                                         "MasterGamma": rgba(.8)}),
         input="ramp", tolerance=1e-4),
    # Gamma 0 gives 1 for positive values and keeps the negative ones; a
    # gamma below 0.001 is 0.001 (compared up to 1: beyond, the outputs
    # are infinite in Nuke, FLT_MAX in openfx-misc).
    case("ColorCorrect gamma 0, greys", ("ColorCorrect", {"gamma": 0.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(0.)}),
         input="grey_ramp", tolerance=1e-4),
    case("ColorCorrect gamma 1e-6, greys up to 1",
         ("ColorCorrect", {"gamma": 1e-6}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(1e-6)}),
         input="grey_ramp", region=(0, 0, WIDTH, 24), tolerance=1e-3),
    case("ColorCorrect gamma 0.01, greys up to 1",
         ("ColorCorrect", {"gamma": .01}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGamma": rgba(.01)}),
         input="grey_ramp", region=(0, 0, WIDTH, 24), tolerance=1e-4),
    case("ColorCorrect contrast 2, gamma 0, negative red",
         ("ColorCorrect", {"contrast": 2., "gamma": 0.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(2.),
                                         "MasterGamma": rgba(0.)}),
         input="ramp", region=(0, 0, 8, HEIGHT), channels="r",
         tolerance=1e-4),
    # The tone ranges are weighted by the luminance of the input; with
    # colours, the weights differ by up to 0.012 (the Rec. 709 luminance
    # coefficients differ in the fourth decimal).
    case("ColorCorrect shadows gain 2, highlights gain 4",
         ("ColorCorrect", {"shadows.gain": 2., "highlights.gain": 4.}),
         (ofx_id("ColorCorrectPlugin"), {"ShadowsGain": rgba(2.),
                                         "HighlightsGain": rgba(4.)}),
         input="ramp", tolerance=1e-4,
         known=318, twin=twin(300, 0.012)),
    case("ColorCorrect shadows, midtones and highlights offsets, greys",
         ("ColorCorrect", {"shadows.offset": Script("0.1 0 0 0"),
                           "midtones.offset": Script("0 0.1 0 0"),
                           "highlights.offset": Script("0 0 0.1 0")}),
         (ofx_id("ColorCorrectPlugin"), {
             "ShadowsOffset": [.1, 0., 0., 0.],
             "MidtonesOffset": [0., .1, 0., 0.],
             "HighlightsOffset": [0., 0., .1, 0.]}),
         input="grey_ramp", tolerance=1e-4),
    case("ColorCorrect all master knobs",
         ("ColorCorrect", {"saturation": .5, "contrast": 1.5, "gamma": 1.2,
                           "gain": 1.1, "offset": .05}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterSaturation": rgba(.5), "MasterContrast": rgba(1.5),
             "MasterGamma": rgba(1.2), "MasterGain": rgba(1.1),
             "MasterOffset": rgba(.05)}),
         input="hues01", tolerance=SATURATION_TOLERANCE),
    case("ColorCorrect all master knobs, values outside [0, 1]",
         ("ColorCorrect", {"saturation": .5, "contrast": 1.5, "gamma": 1.2,
                           "gain": 1.1, "offset": .05}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterSaturation": rgba(.5), "MasterContrast": rgba(1.5),
             "MasterGamma": rgba(1.2), "MasterGain": rgba(1.1),
             "MasterOffset": rgba(.05)}),
         input="hues", tolerance=SATURATION_TOLERANCE),
    case("ColorCorrect midtones saturation 2, gamma 0.8",
         ("ColorCorrect", {"midtones.saturation": 2., "midtones.gamma": .8}),
         (ofx_id("ColorCorrectPlugin"), {"MidtonesSaturation": rgba(2.),
                                         "MidtonesGamma": rgba(.8)}),
         input="hues", tolerance=1e-4,
         known=318, twin=twin(665, 0.014)),
    case("ColorCorrect gain 2, mix luminance 1",
         ("ColorCorrect", {"gain": 2., "mix_luminance": 1.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterGain": rgba(2.),
                                         "mixLuminance": 1.}),
         input="hues01", nuke_warmup=True, tolerance=1e-4),
    case("ColorCorrect gain 2, offset -0.1, gamma 1.5, mix luminance 0.7",
         ("ColorCorrect", {"gain": 2., "offset": -.1, "gamma": 1.5,
                           "mix_luminance": .7}),
         (ofx_id("ColorCorrectPlugin"), {
             "MasterGain": rgba(2.), "MasterOffset": rgba(-.1),
             "MasterGamma": rgba(1.5), "mixLuminance": .7}),
         input="hues01", nuke_warmup=True, tolerance=1e-4),
    case("ColorCorrect test, greys", ("ColorCorrect", {"test": True}),
         (ofx_id("ColorCorrectPlugin"), {"test": 1}), input="grey_ramp",
         tolerance=1e-4),
    case("ColorMatrix identity (negatives)",
         ("ColorMatrix", {"matrix": Script("{1 0 0} {0 1 0} {0 0 1}")}),
         (ofx_id("ColorMatrixPlugin"), {}), input="ramp"),
    case("ColorMatrix Rec.709 to XYZ",
         ("ColorMatrix", {"matrix": Script(
             "{0.4124 0.3576 0.1805} {0.2126 0.7152 0.0722}"
             " {0.0193 0.1192 0.9505}")}),
         (ofx_id("ColorMatrixPlugin"), {
             "outputRed": [.4124, .3576, .1805, 0.],
             "outputGreen": [.2126, .7152, .0722, 0.],
             "outputBlue": [.0193, .1192, .9505, 0.]}),
         input="ramp", tolerance=1e-4),
    case("ColorMatrix invert",
         ("ColorMatrix", {"matrix": Script("{2 0 0} {0 1 0} {0 0 1}"),
                          "invert": True}),
         (ofx_id("ColorMatrixPlugin"), {"outputRed": [2., 0., 0., 0.],
                                        "invert": 1}),
         input="ramp"),
    case("Saturation 0.5", ("Saturation", {"saturation": 0.5}),
         (ofx_id("SaturationPlugin"), {"saturation": 0.5}), input="ramp",
         tolerance=SATURATION_TOLERANCE),
    case("Saturation 2 on (.9, .1, .1)", ("Saturation", {"saturation": 2.}),
         (ofx_id("SaturationPlugin"), {"saturation": 2.}), input="red",
         tolerance=SATURATION_TOLERANCE),
    case("Saturation 2, hues",
         ("Saturation", {"saturation": 2.}),
         (ofx_id("SaturationPlugin"), {"saturation": 2.}),
         input="hues", tolerance=SATURATION_TOLERANCE),
    case("Saturation -1 (negative)", ("Saturation", {"saturation": -1.}),
         (ofx_id("SaturationPlugin"), {"saturation": -1.}),
         input="orange", tolerance=SATURATION_TOLERANCE),
    case("Saturation mode Maximum, 0.3",
         ("Saturation", {"saturation": .3, "mode": "Maximum"}),
         (ofx_id("SaturationPlugin"), {"saturation": .3,
                                       "luminanceMath": "Max"}),
         input="hues", tolerance=1e-4),
    case("HSVTool defaults (negatives)", ("HSVTool", {}),
         (ofx_id("HSVToolPlugin"), {}), input="ramp", channels="rgba"),
    case("HSVTool hue rotation 90, saturation -0.3, brightness 0.2",
         ("HSVTool", {"huerotation": 90., "saturation": -.3,
                      "brightness": .2}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.,
                                    "saturationAdjustment": -.3,
                                    "brightnessAdjustment": .2}),
         input="hues", tolerance=1e-4),
    case("HSVTool force saturation 0.2", ("HSVTool", {
        "setsaturation": True, "saturation": .2}),
         (ofx_id("HSVToolPlugin"), {"setSaturation": 1,
                                    "saturationAdjustment": .2}),
         input="hues", tolerance=1e-4),
    case("HSVTool force brightness 0.5", ("HSVTool", {
        "setbrightness": True, "brightness": .5}),
         (ofx_id("HSVToolPlugin"), {"setBrightness": 1,
                                    "brightnessAdjustment": .5}),
         input="hues", tolerance=1e-4),
    # The adjustments are weighted by the Output Alpha coefficient (Hue by
    # default, 1 for all hues here): the saturation and brightness rolloffs
    # only select the pixels that are adjusted.
    case("HSVTool force saturation 0.9, saturation rolloff",
         ("HSVTool", HSV_SAT_ROLLOFF),
         (ofx_id("HSVToolPlugin"), OFX_HSV_SAT_ROLLOFF),
         input="hues", channels="rgba", tolerance=1e-4),
    case("HSVTool force saturation 0.9, saturation rolloff, output "
         "saturation",
         ("HSVTool", dict(HSV_SAT_ROLLOFF, Conversion="saturation")),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_SAT_ROLLOFF, outputAlpha=2)),
         input="hues", channels="rgba", tolerance=1e-4),
    # Output Alpha = Source: the alpha is not written, and the adjustments are
    # weighted by the default (hue) coefficient.
    case("HSVTool force saturation 0.9, saturation rolloff, output source",
         ("HSVTool", dict(HSV_SAT_ROLLOFF, output="none")),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_SAT_ROLLOFF, outputAlpha=0)),
         input="hues", channels="rgba", tolerance=1e-4),
    case("HSVTool brightness 0.3, hue rotation 30, brightness rolloff, "
         "output brightness",
         ("HSVTool", {"brtsrcs": [.6, .8], "brtrolloffrange": .15,
                      "brightness": .3, "huerotation": 30.,
                      "Conversion": "brightness"}),
         (ofx_id("HSVToolPlugin"), {"brightnessRange": [.6, .8],
                                    "brightnessRangeRolloff": .15,
                                    "brightnessAdjustment": .3,
                                    "hueRotation": 30., "outputAlpha": 3}),
         input="hues", channels="rgba", tolerance=1e-4),
] + [
    case("HSVTool hue range 40-80, rotation 60, force saturation and "
         "brightness, output " + _output,
         ("HSVTool", dict(HSV_ALL_RANGES, Conversion=_conversion)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_ALL_RANGES,
                                        outputAlpha=_option)),
         input="hues", channels="rgba", tolerance=1e-4)
    for _output, _conversion, _option in (
        ("hue", "hue", 1), ("min(hue,saturation)", "min(hue,sat)", 4),
        ("min(hue,brightness)", "min(hue,brt)", 5),
        ("min(saturation,brightness)", "min(sat,brt)", 6),
        ("min(all)", "all", 7))
] + [
    # The adjusted brightness is clamped to zero: the result, not the
    # target (in the rolloff, -0.5 at weight 0.5 on 0.6 gives 0.05).
    case("HSVTool force brightness -0.5",
         ("HSVTool", {"setbrightness": True, "brightness": -.5}),
         (ofx_id("HSVToolPlugin"), {"setBrightness": 1,
                                    "brightnessAdjustment": -.5}),
         input="hues", tolerance=1e-4),
    case("HSVTool force brightness -0.5, brightness rolloff, output "
         "brightness",
         ("HSVTool", {"brtsrcs": [.9, 1.1], "brtrolloffrange": .3,
                      "setbrightness": True, "brightness": -.5,
                      "Conversion": "brightness"}),
         (ofx_id("HSVToolPlugin"), {"brightnessRange": [.9, 1.1],
                                    "brightnessRangeRolloff": .3,
                                    "setBrightness": 1,
                                    "brightnessAdjustment": -.5,
                                    "outputAlpha": 3}),
         input="hues", channels="rgba", tolerance=1e-4),
    case("HSVTool brightness -0.7",
         ("HSVTool", {"brightness": -.7}),
         (ofx_id("HSVToolPlugin"), {"brightnessAdjustment": -.7}),
         input="hues", tolerance=1e-4),
    # Negative colours: (-0.1, -0.2, -0.3) has the brightness -0.1 and the
    # saturation -2. Within the ranges, the adjusted saturation and
    # brightness are clamped to 0 (black, or grey with a brightness offset);
    # with a saturation range of (-1, 1), it is left unchanged.
    case("HSVTool negative colour, ranges include it, hue rotation 30",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, huerotation=30.)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        hueRotation=30.)),
         input="negative", tolerance=1e-5),
    case("HSVTool negative colour, ranges include it, brightness 0.5",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, brightness=.5)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        brightnessAdjustment=.5)),
         input="negative", tolerance=1e-5),
    case("HSVTool negative colour, saturation range (-1, 1), hue rotation 30",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, satsrcs=[-1., 1.],
                          huerotation=30.)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        saturationRange=[-1., 1.],
                                        hueRotation=30.)),
         input="negative", tolerance=1e-5),
    # The HMask, SMask and BMask inputs (#293, #495): the alpha of each one
    # (here a channel of the hsv_matte image, from -0.5 to 1, not clamped),
    # and a channel of a layer of the reference's input, multiply the
    # coefficient, for the weight of the adjustments and for the output
    # alpha; the unmasked ranges still select the pixels.
    case("HSVTool hue rotation 90, hue mask red",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", HMask="hsvmask.red")),
    # A matte above 1 (the R of hues, up to about 1.5) amplifies the
    # rotation and the output alpha.
    case("HSVTool hue rotation 90, hue mask red above 1",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hues", HMask="hsvmask.red")),
    # The saturation coefficient does not weight the adjustments with Output
    # Alpha = Hue: a masked coefficient of 0 or less does not unselect the
    # pixel.
    case("HSVTool hue rotation 90, saturation mask green",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90.}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", SMask="hsvmask.green")),
    # Inverted, the matte goes up to 1.5.
    case("HSVTool saturation -0.3, saturation mask green inverted, output "
         "saturation",
         ("HSVTool", {"saturation": -.3, "invert_sat_mask": True,
                      "Conversion": "saturation"}),
         (ofx_id("HSVToolPlugin"), {"saturationAdjustment": -.3,
                                    "saturationMaskInvert": 1,
                                    "outputAlpha": 2}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", SMask="hsvmask.green")),
    case("HSVTool brightness 0.3, brightness mask blue, hue mask red "
         "inverted, output min(all)",
         ("HSVTool", {"brightness": .3, "invert_hue_mask": True,
                      "Conversion": "all"}),
         (ofx_id("HSVToolPlugin"), {"brightnessAdjustment": .3,
                                    "hueMaskInvert": 1, "outputAlpha": 7}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", BMask="hsvmask.blue",
                     HMask="hsvmask.red")),
    case("HSVTool hue range 40-80, rotation 60, force saturation and "
         "brightness, all masks, output min(hue,saturation)",
         ("HSVTool", dict(HSV_ALL_RANGES, Conversion="min(hue,sat)")),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_ALL_RANGES, outputAlpha=4)),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("hues", "hsv_matte", HMask="hsvmask.red",
                     SMask="hsvmask.green", BMask="hsvmask.blue")),
    # A matte equal to the alpha of the premultiplied ramp (from 0 to 1):
    # the reference has no unpremultiply, so Premultiply is off here. Output
    # Alpha = Source keeps the alpha and still weights by the masked hue
    # coefficient.
    case("HSVTool premult input, hue rotation 90, hue mask red",
         ("HSVTool", {"huerotation": 90.}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90., "premult": 0}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("premult", "premult_alpha_matte",
                     HMask="hsvmask.red")),
    case("HSVTool premult input, hue rotation 90, hue mask red inverted, "
         "output source",
         ("HSVTool", {"huerotation": 90., "invert_hue_mask": True,
                      "output": "none"}),
         (ofx_id("HSVToolPlugin"), {"hueRotation": 90., "hueMaskInvert": 1,
                                    "outputAlpha": 0, "premult": 0}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("premult", "premult_alpha_matte",
                     HMask="hsvmask.red")),
    case("HSVTool premult input, saturation -0.3, saturation mask green, "
         "output saturation",
         ("HSVTool", {"saturation": -.3, "Conversion": "saturation"}),
         (ofx_id("HSVToolPlugin"), {"saturationAdjustment": -.3,
                                    "outputAlpha": 2, "premult": 0}),
         channels="rgba", tolerance=1e-4,
         **hsv_matte("premult", "premult_alpha_matte",
                     SMask="hsvmask.green")),
    # A mask of 0 (the inverted white matte) on a negative colour that the
    # ranges select: the saturation and brightness are still clamped to 0
    # (black), as without the mask.
    case("HSVTool negative colour, ranges include it, hue rotation 30, hue "
         "mask red inverted",
         ("HSVTool", dict(HSV_NEGATIVE_RANGES, huerotation=30.,
                          invert_hue_mask=True)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_NEGATIVE_RANGES,
                                        hueRotation=30., hueMaskInvert=1)),
         **hsv_matte("negative", "white", HMask="hsvmask.red")),
    # Invert of Output Alpha (#495): the written alpha is 1 minus the
    # coefficient; the adjustments are unchanged.
] + [
    case("HSVTool hue range 40-80, rotation 60, force saturation and "
         "brightness, output %s inverted" % _output,
         ("HSVTool", dict(HSV_ALL_RANGES, Conversion=_conversion,
                          invert_alpha_mask=True)),
         (ofx_id("HSVToolPlugin"), dict(OFX_HSV_ALL_RANGES,
                                        outputAlpha=_option,
                                        outputAlphaInvert=1)),
         input="hues", channels="rgba", tolerance=1e-4)
    for _output, _conversion, _option in (("hue", "hue", 1),
                                          ("min(all)", "all", 7))
] + [
    case("HSVTool premult input, hue range 40-80, rotation 60, output %s "
         "inverted" % _output,
         ("HSVTool", {"huesrcs": [40., 80.], "huerolloffrange": 30.,
                      "huerotation": 60., "Conversion": _conversion,
                      "invert_alpha_mask": True}),
         (ofx_id("HSVToolPlugin"), {"hueRange": [40., 80.],
                                    "hueRangeRolloff": 30.,
                                    "hueRotation": 60.,
                                    "outputAlpha": _option,
                                    "outputAlphaInvert": 1, "premult": 0}),
         input="premult", channels="rgba", tolerance=1e-4)
    for _output, _conversion, _option in (("hue", "hue", 1),
                                          ("min(all)", "all", 7))
] + [
    # TODO: hue-keyer issue (not filed yet) - add the hue range 0-40 with
    # rolloff 30 (no wrap below 0 degrees) and the inverted hue range 350-20,
    # which differ, with known=<issue>.
    case("Invert defaults", ("Invert", {}), (ofx_id("Invert"), {}),
         input="Aa", channels="rgba"),
    case("Invert clamp", ("Invert", {"clamp": True}),
         (ofx_id("Invert"), {"clamp": 1}), input="ramp"),
    case("Premult defaults", ("Premult", {}), (ofx_id("Premult"), {}),
         input="Aa01", channels="rgba"),
    case("Premult, alpha outside [0, 1]", ("Premult", {}),
         (ofx_id("Premult"), {}), input="Aa", channels="rgba"),
    case("Unpremult defaults", ("Unpremult", {}), (ofx_id("Unpremult"), {}),
         input="premult", channels="rgba"),
    case("Unpremult zero alpha", ("Unpremult", {}),
         (ofx_id("Unpremult"), {}), input="grey05_a0", channels="rgba"),
    case("Premult invert", ("Premult", {"invert": True}),
         (ofx_id("Premult"), {"invert": 1}), input="Aa"),
    # An RGB input has no alpha: the host converts it to RGBA, and Premult
    # passes it through (issue #474; DOCUMENTED below), and so does
    # Unpremult, as the reference.
    case("Premult, RGB input", ("Premult", {}), (ofx_id("Premult"), {}),
         input="ramp_rgb", channels="rgb"),
    case("Unpremult, RGB input", ("Unpremult", {}), (ofx_id("Unpremult"), {}),
         input="ramp_rgb", channels="rgb"),
    # Code values above 1023 give huge values: only up to 1.
    case("Log2Lin defaults", ("Log2Lin", {}), (ofx_id("Log2Lin"), {}),
         input="ramp", region=(0, 0, 16, 19), tolerance=1e-3),
    case("Log2Lin lin2log", ("Log2Lin", {"operation": "lin2log"}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log"}), input="ramp",
         tolerance=1e-4),
    case("Log2Lin lin2log, positive values",
         ("Log2Lin", {"operation": "lin2log"}),
         (ofx_id("Log2Lin"), {"operation": "Lin to Log"}), input="ramp",
         region=(8, 7, 24, HEIGHT), tolerance=1e-4),
    case("PLogLin defaults", ("PLogLin", {}), (ofx_id("PLogLin"), {}),
         input="ramp", region=(0, 0, 16, 19), tolerance=1e-3),
    case("PLogLin lin to log", ("PLogLin", {"operation": "lin to log"}),
         (ofx_id("PLogLin"), {"operation": "Lin to Log"}), input="ramp",
         tolerance=1e-4),
    case("Posterize (Quantize) defaults", ("Posterize", {}),
         (ofx_id("Quantize"), {}), input="ramp"),
    # RGBToHSV, RGBToHSL, the 709 Y'CbCr and Y'PbPr conversions and their
    # inverses (#296). Transfer Function sRGB gives the reference's
    # Colorspace conventions, from or to linear RGB; with an sRGB (or rec709)
    # Colorspace input, our input is the image decoded to linear
    # (*_from_srgb). HSV and HSL with Transfer Function None (the default)
    # match an sRGB input, on the same image, where the conventions agree.
    case("Colorspace linear to HSV (RGBToHSV sRGB)",
         ("Colorspace", {"colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace linear to HSL (RGBToHSL sRGB)",
         ("Colorspace", {"colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace linear to YCbCr (RGBToYCbCr709 sRGB)",
         ("Colorspace", {"colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
    case("Colorspace linear to YPbPr (RGBToYPbPr709 sRGB)",
         ("Colorspace", {"colorspace_out": "YPbPr"}),
         (ofx_id("RGBToYPbPr709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
    case("Colorspace sRGB to HSV (RGBToHSV)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {}), input="hues01", tolerance=1e-4),
    case("Colorspace sRGB to HSL (RGBToHSL)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {}), input="hues01", tolerance=1e-4),
    case("Colorspace sRGB to YCbCr (RGBToYCbCr709 sRGB)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues01"], clips={"Source": "hues01_from_srgb"},
         tolerance=1e-4),
    case("Colorspace sRGB to YPbPr (RGBToYPbPr709 sRGB)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "YPbPr"}),
         (ofx_id("RGBToYPbPr709"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues01"], clips={"Source": "hues01_from_srgb"},
         tolerance=1e-4),
    case("Colorspace rec709 to YCbCr (RGBToYCbCr709 sRGB)",
         ("Colorspace", {"colorspace_in": "rec709",
                         "colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues01"], clips={"Source": "hues01_from_rec709"},
         tolerance=1e-4),
    # values outside [0, 1], negative ones included
    case("Colorspace linear to HSV, values outside [0, 1]",
         ("Colorspace", {"colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {"transferFunction": "sRGB"}), input="hues",
         tolerance=1e-4),
    # S (green) goes up to about 150 near L = 1 (the pole of (max - min) /
    # (2 - max - min)): relative tolerance for S
    case("Colorspace linear to HSL, values outside [0, 1]",
         ("Colorspace", {"colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {"transferFunction": "sRGB"}), input="hues",
         tolerance=1e-4, relative="g"),
    case("Colorspace linear to YCbCr, values outside [0, 1]",
         ("Colorspace", {"colorspace_out": "YCbCr"}),
         (ofx_id("RGBToYCbCr709"), {"transferFunction": "sRGB"}),
         input="hues", tolerance=1e-4),
    case("Colorspace sRGB to HSV, values outside [0, 1] (RGBToHSV)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSV"}),
         (ofx_id("RGBToHSV"), {}), input="hues", tolerance=1e-4),
    # Transfer Function None takes the saturation of colours outside [0, 1]
    # from the colour clamped to [0, 1] (#399): sRGB, on the decoded image
    case("Colorspace sRGB to HSL, values outside [0, 1] (RGBToHSL sRGB)",
         ("Colorspace", {"colorspace_in": "sRGB", "colorspace_out": "HSL"}),
         (ofx_id("RGBToHSL"), {"transferFunction": "sRGB"}),
         nuke_inputs=["hues"], clips={"Source": "hues_from_srgb"},
         tolerance=1e-4, relative="g"),
    case("Colorspace HSV to linear (HSVToRGB sRGB)",
         ("Colorspace", {"colorspace_in": "HSV"}),
         (ofx_id("HSVToRGB"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace HSL to linear (HSLToRGB sRGB)",
         ("Colorspace", {"colorspace_in": "HSL"}),
         (ofx_id("HSLToRGB"), {"transferFunction": "sRGB"}), input="hues01",
         tolerance=1e-4),
    case("Colorspace YCbCr to linear (YCbCrToRGB709 sRGB)",
         ("Colorspace", {"colorspace_in": "YCbCr"}),
         (ofx_id("YCbCrToRGB709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
    case("Colorspace YPbPr to linear (YPbPrToRGB709 sRGB)",
         ("Colorspace", {"colorspace_in": "YPbPr"}),
         (ofx_id("YPbPrToRGB709"), {"transferFunction": "sRGB"}),
         input="hues01", tolerance=1e-4),
    case("Colorspace HSV to sRGB (HSVToRGB)",
         ("Colorspace", {"colorspace_in": "HSV", "colorspace_out": "sRGB"}),
         (ofx_id("HSVToRGB"), {}), input="hues01", tolerance=1e-4),
    case("Colorspace HSL to sRGB (HSLToRGB)",
         ("Colorspace", {"colorspace_in": "HSL", "colorspace_out": "sRGB"}),
         (ofx_id("HSLToRGB"), {}), input="hues01", tolerance=1e-4),
    # the Mask input and Mix (#296)
    case("Colorspace sRGB to HSV on a mask, mix 0.5 (RGBToHSV)",
         ("Colorspace", dict(MASKED, colorspace_in="sRGB",
                             colorspace_out="HSV", mix=.5)),
         (ofx_id("RGBToHSV"), {"mix": .5}),
         nuke_inputs=["hues01", "mask"],
         clips={"Source": "hues01", "Mask": "mask"}, tolerance=1e-4),
    case("Colorspace linear to CIE-XYZ (RGB709ToXYZ)",
         ("Colorspace", {"colorspace_out": "CIE-XYZ"}),
         (ofx_id("RGB709ToXYZ"), {}), input="hues", tolerance=5e-4),
    case("Colorspace linear to CIE-Lab (RGB709ToLab)",
         ("Colorspace", {"colorspace_out": "CIE-Lab"}),
         (ofx_id("RGB709ToLab"), {}), input="hues", tolerance=5e-3),
    case("Expression r, input alpha 0.5 (CImgExpression i)",
         ("Expression", {"expr0": "r", "expr1": "g", "expr2": "b"}),
         ("net.sf.cimg.CImgExpression", {}), input="keymix_A",
         channels="rgba"),
    case("Expression x/32 (CImgExpression x/32)",
         ("Expression", {"expr0": "x/32", "expr1": "x/32", "expr2": "x/32"}),
         ("net.sf.cimg.CImgExpression", {"expression": "x/32"}),
         input="ramp"),
    # CImgExpression's x and y are buffer indices from the lower-left corner of the RoD, at the render
    # scale; X and Y are the full-size pixel coordinates (#297).
    # Outside the element, Nuke's Expression fills the whole format while
    # CImgExpression's RoD is its Source's; compare the element only.
    case("Expression x/32 on an element not at 0,0 (CImgExpression X/32)",
         ("Expression", {"expr0": "x/32", "expr1": "y/32", "expr2": "0"}),
         ("net.sf.cimg.CImgExpression",
          {"expression": "c==0?X/32:c==1?Y/32:0"}),
         input="element", region=(2, 4, 12, 20)),
]

# HistEQCImg with Mode Fraction: the brightness max(R, G, B) becomes the
# fraction of the counted pixels at or below its level, the levels covering
# the brightness range of the counted pixels extended to 0; the counted
# pixels are those where the mask is above 0. The reference reads its mask
# from a channel of its input (knob mask), ours from the alpha of the Mask
# input: the same image is given to both. Inputs whose brightness is away
# from the level edges (a nearest-level rounding there would move a few
# pixels by one level). The reference counts the pixels where the mask is
# not 0, negative and NaN values included; ours, where it is above 0.
# Not cases: the reference's own defects, which ours does not copy (a NaN
# or infinite R, G or B makes the whole node fail, where ours leaves those
# pixels out and unchanged; invert_mask has no effect, where our Invert
# inverts the mask; a negative histeqbins hangs, where our NbLevels is at
# least 1).
HISTEQ = "net.sf.cimg.CImgHistEQ"
HISTEQ_FRACTION = {"mode": 1}
HISTEQ_TOLERANCE = 1e-4


def _histeq_halves(alpha_left, alpha_right):
    """An image whose two halves differ, with an alpha for each half."""
    def pixel(x, y):
        del y  # along x
        if x < WIDTH // 2:
            t = (x + .5) / (WIDTH // 2)
            return t * t, t, 0., alpha_left
        return .5 + .5 * (x - WIDTH // 2 + .5) / (WIDTH // 2), .9, 0., \
            alpha_right
    half = WIDTH // 2
    tl = "((x + 0.5) / %d)" % half
    tr = "((x - %d + 0.5) / %d)" % (half, half)
    left = "x < %d ? " % half
    return {"nuke": (left + tl + " * " + tl + " : 0.5 + 0.5 * " + tr,
                     left + tl + " : 0.9", "0",
                     left + repr(float(alpha_left)) + " : "
                     + repr(float(alpha_right))),
            "py": pixel}


for _left, _right in ((1, 0), (0, 1), (.5, 0), (.25, 1), (0, 0)):
    IMAGES["histeq_halves_%g_%g" % (_left, _right)] = _histeq_halves(
        _left, _right)


def _histeq_red(x, y):
    del y  # along x
    t = (x + .5) / WIDTH
    if x < WIDTH // 2:
        return 1., 1. + (x + .5) / (WIDTH // 2), .5 * t, 1.
    return 0., t * t, .5 * t, 1.


_T = "((x + 0.5) / %d)" % WIDTH
# a red that is 1 on the left half and 0 on the right (a binary mask), a
# green that is the brightness (from 1 to 2 on the left, t^2 on the right)
IMAGES["histeq_red"] = {
    "nuke": ("x < %d ? 1 : 0" % (WIDTH // 2),
             "x < %d ? 1 + (x + 0.5) / %d : %s * %s" % (WIDTH // 2,
                                                       WIDTH // 2, _T, _T),
             "0.5 * " + _T, "1"),
    "py": _histeq_red}
# a uniform colour whose brightness is 1.5 (it becomes 1)
IMAGES["histeq_uniform"] = _const(.3, .7, 1.5, 1.)


def _histeq_case(name, input_name, knobs=None, params=None, **kwargs):
    """A HistEQ case with Mode Fraction (knobs: the reference's)."""
    return case("HistEQ " + name, ("HistEQ", dict(knobs or {})),
                (HISTEQ, dict(HISTEQ_FRACTION, **(params or {}))),
                input=input_name, tolerance=HISTEQ_TOLERANCE, **kwargs)


def _histeq_masked(name, image, region=None, mask="rgba.alpha", clip=None):
    """A HistEQ case masked by a channel of the image (ours: Mask alpha)."""
    kwargs = {"region": region} if region else {}
    return case("HistEQ " + name, ("HistEQ", {"mask": mask}),
                (HISTEQ, dict(HISTEQ_FRACTION)), nuke_inputs=[image],
                clips={"Source": image, "Mask": clip or image},
                tolerance=HISTEQ_TOLERANCE, **kwargs)


CASES += [
    # Mode Fraction is the default; Mode Input Range has no counterpart in
    # the reference, and rendertest covers it
    case("HistEQ defaults", ("HistEQ", {}), (HISTEQ, {}),
         input="ramp", tolerance=HISTEQ_TOLERANCE),
    _histeq_case("Fraction", "ramp"),
    _histeq_case("Fraction, greys from -0.5 to 1.5", "grey_ramp"),
    _histeq_case("Fraction, hues", "hues"),
    _histeq_case("Fraction, uniform", "histeq_uniform"),
    _histeq_case("Fraction, histeqbins 4", "ramp", {"histeqbins": 4},
                 {"nb_levels": 4}),
    _histeq_case("Fraction, histeqbins 8", "hues", {"histeqbins": 8},
                 {"nb_levels": 8}),
    _histeq_case("Fraction, histeqbins 1", "ramp", {"histeqbins": 1},
                 {"nb_levels": 1}),
    # the range is that of the input's bounding box
    _histeq_case("Fraction, element", "element", region=(2, 4, 12, 20)),
    _histeq_case("Fraction, beyond the format", "rect_beyond"),
    # a brightness of 0 or less: the reference outputs a grey there, ours
    # adds the same amount to R, G and B (DOCUMENTED)
    _histeq_case("Fraction, negative", "negative"),
    # the mask selects the pixels that are equalized and counted
    _histeq_masked("Fraction, mask 1 left, 0 right", "histeq_halves_1_0"),
    _histeq_masked("Fraction, mask 0 left, 1 right", "histeq_halves_0_1"),
    _histeq_masked("Fraction, mask 0", "histeq_halves_0_0"),
    # a mask between 0 and 1 counts the pixel; there, the reference outputs
    # the equalized pixel and ours blends it with the input by the mask
    # (DOCUMENTED); where the mask is 1, the two match
    _histeq_masked("Fraction, mask 0.5 left, 0 right", "histeq_halves_0.5_0"),
    _histeq_masked("Fraction, mask 0.25 left, 1 right, where it is 1",
                   "histeq_halves_0.25_1",
                   region=(WIDTH // 2, 0, WIDTH, HEIGHT)),
    _histeq_masked("Fraction, mask from red", "histeq_red", mask="rgba.red",
                   clip=_channel_as_alpha("histeq_red", "red")),
]

# Exposure: the menu's Exposure node is EXPTool. Red, Green and Blue are in
# the unit of Adjust In (mode), the same on both sides: 90 Cineon code
# values per stop, 12.5 per printer light, 500 per density. The outputs go
# well above 1 (x47 for one density): relative tolerance in RGB.
EXPOSURE = ofx_id("ExposurePlugin")
EXPOSURE_TOL = {"relative": "rgb"}


def _rgb_knobs(red, green=None, blue=None):
    """The reference's red, green and blue knobs (one value for all, or
    three), which are also our params."""
    return {"red": red, "green": red if green is None else green,
            "blue": red if blue is None else blue}


CASES += [
    case("Exposure defaults", ("EXPTool", {}), (EXPOSURE, {}), input="Aa",
         channels="rgba"),
    # Densities is the default Adjust In
    case("Exposure densities 0.5 (default Adjust In)",
         ("EXPTool", _rgb_knobs(.5)), (EXPOSURE, _rgb_knobs(.5)),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure densities -0.3",
         ("EXPTool", dict(_rgb_knobs(-.3), mode="Densities")),
         (EXPOSURE, dict(_rgb_knobs(-.3), mode="Densities")),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure stops 1", ("EXPTool", dict(mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(1.))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure stops -1.5",
         ("EXPTool", dict(mode="Stops", **_rgb_knobs(-1.5))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(-1.5))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure lights 3", ("EXPTool", dict(mode="Lights", **_rgb_knobs(3.))),
         (EXPOSURE, dict(mode="Lights", **_rgb_knobs(3.))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure Cineon code values 45",
         ("EXPTool", dict(mode="Cineon", **_rgb_knobs(45.))),
         (EXPOSURE, dict(mode="Cineon", **_rgb_knobs(45.))), input="ramp",
         **EXPOSURE_TOL),
    # The Cineon colorspace adds code values / 1023
    case("Exposure Cineon colorspace, stops 1",
         ("EXPTool", dict(colorspace="Cineon", mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(colorspace="Cineon", mode="Stops",
                         **_rgb_knobs(1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, lights -4",
         ("EXPTool", dict(colorspace="Cineon", mode="Lights",
                          **_rgb_knobs(-4.))),
         (EXPOSURE, dict(colorspace="Cineon", mode="Lights",
                         **_rgb_knobs(-4.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, densities 0.2",
         ("EXPTool", dict(colorspace="Cineon", **_rgb_knobs(.2))),
         (EXPOSURE, dict(colorspace="Cineon", **_rgb_knobs(.2))),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, Cineon code values 30",
         ("EXPTool", dict(colorspace="Cineon", mode="Cineon",
                          **_rgb_knobs(30.))),
         (EXPOSURE, dict(colorspace="Cineon", mode="Cineon",
                         **_rgb_knobs(30.))), input="ramp", **EXPOSURE_TOL),
    # Gang off: each channel its own change (off by default here, on in the
    # reference: set explicitly on both sides)
    case("Exposure gang off, stops 1, -0.5, 0.25",
         ("EXPTool", dict(gang=False, mode="Stops",
                          **_rgb_knobs(1., -.5, .25))),
         (EXPOSURE, dict(gang=0, mode="Stops", **_rgb_knobs(1., -.5, .25))),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure gang off, Cineon colorspace, densities 0.1, -0.2, 0.3",
         ("EXPTool", dict(gang=False, colorspace="Cineon",
                          **_rgb_knobs(.1, -.2, .3))),
         (EXPOSURE, dict(gang=0, colorspace="Cineon",
                         **_rgb_knobs(.1, -.2, .3))),
         input="ramp", **EXPOSURE_TOL),
    # Black Point b: output = m * input + (m - 1) * b / (1 - b)
    case("Exposure black point 0.1, stops 1",
         ("EXPTool", dict(blackpoint=.1, mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(blackPoint=[.1] * 3, mode="Stops",
                         **_rgb_knobs(1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure black point 0.1, 0.2, -0.1, stops -1",
         ("EXPTool", dict(blackpoint=[.1, .2, -.1], mode="Stops",
                          **_rgb_knobs(-1.))),
         (EXPOSURE, dict(blackPoint=[.1, .2, -.1], mode="Stops",
                         **_rgb_knobs(-1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure black point 2, stops 2",
         ("EXPTool", dict(blackpoint=2., mode="Stops", **_rgb_knobs(2.))),
         (EXPOSURE, dict(blackPoint=[2.] * 3, mode="Stops",
                         **_rgb_knobs(2.))), input="ramp", **EXPOSURE_TOL),
    # b = 1: the zero of the light is at infinity, every output is
    # infinite (of the sign of the change)
    case("Exposure black point 1, stops 1 (infinite)",
         ("EXPTool", dict(blackpoint=1., mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(blackPoint=[1.] * 3, mode="Stops",
                         **_rgb_knobs(1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure black point 1, no change",
         ("EXPTool", {"blackpoint": 1.}),
         (EXPOSURE, {"blackPoint": [1.] * 3}), input="ramp"),
    case("Exposure black point 0.1, Cineon colorspace (not used)",
         ("EXPTool", dict(blackpoint=.1, colorspace="Cineon", mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(blackPoint=[.1] * 3, colorspace="Cineon",
                         mode="Stops", **_rgb_knobs(1.))), input="ramp",
         **EXPOSURE_TOL),
    # Alpha is never changed, even with alpha in the reference's channels
    case("Exposure stops 1, channels rgba (alpha unchanged)",
         ("EXPTool", dict(channels="rgba", mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(1.))), input="Aa",
         channels="rgba", **EXPOSURE_TOL),
    case("Exposure stops 1, red only",
         ("EXPTool", dict(channels=Script("rgba.red"), mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(NatronOfxParamProcessG=0, NatronOfxParamProcessB=0,
                         mode="Stops", **_rgb_knobs(1.))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure stops 1 on a mask",
         ("EXPTool", dict(MASKED, mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(1.))),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         **EXPOSURE_TOL),
    case("Exposure stops 1, fringe on an inverted mask",
         ("EXPTool", dict(MASKED, invert_mask=True, fringe=True, mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(maskInvert=1, maskFringe=1, mode="Stops",
                         **_rgb_knobs(1.))),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         **EXPOSURE_TOL),
    case("Exposure stops 1, mix 0.5",
         ("EXPTool", dict(mix=.5, mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mix=.5, mode="Stops", **_rgb_knobs(1.))),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure stops 1 unpremult by alpha",
         ("EXPTool", dict(unpremult="rgba.alpha", mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(premult=1, mode="Stops", **_rgb_knobs(1.))),
         input="premult", region=(0, 1, WIDTH, HEIGHT), **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, stops 1 unpremult by alpha",
         ("EXPTool", dict(unpremult="rgba.alpha", colorspace="Cineon",
                          mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(premult=1, colorspace="Cineon", mode="Stops",
                         **_rgb_knobs(1.))),
         input="premult", region=(0, 1, WIDTH, HEIGHT), **EXPOSURE_TOL),
    case("Exposure stops 1 invert (un)premult (1 - alpha)",
         ("EXPTool", dict(unpremult="rgba.alpha", invert_unpremult=True,
                          mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(premult=1, premultInvert=1, mode="Stops",
                         **_rgb_knobs(1.))),
         input="Aa", region=(0, 9, WIDTH, HEIGHT), **EXPOSURE_TOL),
]

# HueShift: both use the classic sRGB RGB to CIE XYZ matrix. The largest
# difference measured on the matrices of 21 parameter sets (inputs up to 3,
# outputs up to 11) is 1.04e-5: the reference's float arithmetic.
HUESHIFT = ofx_id("HueShift")
HUESHIFT_TOLERANCE = 1e-4
HUESHIFT_ALL = {"ingray": [.5, .25, .1], "outgray": [.1, .3, .6],
                "saturation": 1.5, "hue_rotation": 45,
                "color": [.2, .9, .4], "color_saturation": .5,
                "brightness": 1.3}
OFX_HUESHIFT_ALL = {"inGray": [.5, .25, .1], "outGray": [.1, .3, .6],
                    "saturation": 1.5, "hueRotation": 45,
                    "color": [.2, .9, .4], "colorSaturation": .5,
                    "brightness": 1.3}
CASES += [
    case("HueShift defaults", ("HueShift", {}), (HUESHIFT, {}),
         input="ramp", channels="rgba"),
    case("HueShift overall saturation 0", ("HueShift", {"saturation": 0}),
         (HUESHIFT, {"saturation": 0}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift overall saturation 2", ("HueShift", {"saturation": 2}),
         (HUESHIFT, {"saturation": 2}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90", ("HueShift", {"hue_rotation": 90}),
         (HUESHIFT, {"hueRotation": 90}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation -30, values outside [0, 1]",
         ("HueShift", {"hue_rotation": -30}),
         (HUESHIFT, {"hueRotation": -30}), input="ramp",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift input graypoint", ("HueShift", {"ingray": [.5, .25, .1]}),
         (HUESHIFT, {"inGray": [.5, .25, .1]}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift input graypoint of luminance 0",
         ("HueShift", {"ingray": [0, 0, 0]}),
         (HUESHIFT, {"inGray": [0, 0, 0]}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift output graypoint",
         ("HueShift", {"outgray": [.1, .3, .6]}),
         (HUESHIFT, {"outGray": [.1, .3, .6]}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift saturation along the default axis 2",
         ("HueShift", {"color_saturation": 2}),
         (HUESHIFT, {"colorSaturation": 2}), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift color axis green, saturation along axis 0",
         ("HueShift", {"color": [0, 1, 0], "color_saturation": 0}),
         (HUESHIFT, {"color": [0, 1, 0], "colorSaturation": 0}),
         input="hues", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift brightness 2", ("HueShift", {"brightness": 2}),
         (HUESHIFT, {"brightness": 2}), input="ramp",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift all params", ("HueShift", HUESHIFT_ALL),
         (HUESHIFT, OFX_HUESHIFT_ALL), input="hues",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift green channel only, hue rotation 90",
         ("HueShift", {"hue_rotation": 90, "channels": "rgba.green"}),
         (HUESHIFT, {"hueRotation": 90, "NatronOfxParamProcessR": 0,
                     "NatronOfxParamProcessB": 0}),
         input="hues", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask and mix 0.5",
         ("HueShift", dict(MASKED, hue_rotation=90, mix=.5)),
         (HUESHIFT, {"hueRotation": 90, "mix": .5}),
         nuke_inputs=["hues", "mask"], clips={"Source": "hues",
                                              "Mask": "mask"},
         tolerance=HUESHIFT_TOLERANCE),
    # Mask From Input: the alpha of Ba (-0.5 to 1.44 along x, clamped), over
    # the Mask input; its red (-1 to 3 along y, clamped), inverted. Inject
    # writes the mask.a layer, which these cases don't compare.
    case("HueShift hue rotation 90, mask from input alpha",
         ("HueShift", {"hue_rotation": 90, "maskChannelInput": "rgba.alpha"}),
         (HUESHIFT, {"hueRotation": 90, "maskChannelInput": "A"}),
         nuke_inputs=["Ba", "mask"], clips={"Source": "Ba", "Mask": "mask"},
         channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask from input red, inverted",
         ("HueShift", {"hue_rotation": 90, "maskChannelInput": "rgba.red",
                       "invert_mask": True}),
         (HUESHIFT, {"hueRotation": 90, "maskChannelInput": "R",
                     "maskInvert": 1}),
         input="Ba", channels="rgba", tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, unpremult by alpha",
         ("HueShift", {"hue_rotation": 90, "unpremult": "rgba.alpha"}),
         (HUESHIFT, {"hueRotation": 90, "premult": 1}),
         input="premult", region=(0, 1, WIDTH, HEIGHT), channels="rgba",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, unpremult by inverted alpha",
         ("HueShift", {"hue_rotation": 90, "unpremult": "rgba.alpha",
                       "invert_unpremult": True}),
         (HUESHIFT, {"hueRotation": 90, "premult": 1, "premultInvert": 1}),
         input="premult", region=(0, 1, WIDTH, HEIGHT), channels="rgba",
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask with fringe",
         ("HueShift", dict(MASKED, hue_rotation=90, fringe=True)),
         (HUESHIFT, {"hueRotation": 90, "maskFringe": 1}),
         nuke_inputs=["hues", "mask"], clips={"Source": "hues",
                                              "Mask": "mask"},
         tolerance=HUESHIFT_TOLERANCE),
    case("HueShift hue rotation 90, mask inverted",
         ("HueShift", dict(MASKED, hue_rotation=90, invert_mask=True)),
         (HUESHIFT, {"hueRotation": 90, "maskInvert": 1}),
         nuke_inputs=["hues", "mask"], clips={"Source": "hues",
                                              "Mask": "mask"},
         tolerance=HUESHIFT_TOLERANCE),
]

# ---------------------------------------------------------------- Merge
MERGE_OPERATORS = [
    "atop", "average", "color-burn", "color-dodge", "conjoint-over", "copy",
    "difference", "disjoint-over", "divide", "exclusion", "from",
    "geometric", "hard-light", "hypot", "in", "mask", "matte", "max", "min",
    "minus", "multiply", "out", "over", "overlay", "plus", "screen",
    "soft-light", "stencil", "under", "xor"]
# Operators that use alpha: compared with alpha outside [0, 1] too.
MERGE_ALPHA_OPERATORS = [
    "atop", "conjoint-over", "disjoint-over", "in", "mask", "matte", "out",
    "over", "stencil", "under", "xor"]
for _op in MERGE_OPERATORS:
    CASES.append(case(
        "Merge %s, opaque" % _op, ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["B", "A"], clips={"Source": "B", "A": "A"},
        channels="rgba", tolerance=1e-4))
    CASES.append(case(
        "Merge %s, alpha" % _op, ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["Ba01", "Aa01"], clips={"Source": "Ba01", "A": "Aa01"},
        channels="rgba", tolerance=1e-4))
for _op in MERGE_ALPHA_OPERATORS:
    CASES.append(case(
        "Merge %s, alpha outside [0, 1]" % _op,
        ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
        channels="rgba", tolerance=1e-4))
# Operators for which Alpha masking applies (MergeImages2D::isMaskable), and over (where it does not).
MERGE_MASKABLE_OPERATORS = [
    "average", "color-burn", "color-dodge", "difference", "divide",
    "exclusion", "from", "geometric", "hard-light", "hypot", "max", "min",
    "minus", "multiply", "overlay", "plus", "soft-light"]
# The other operators, with alpha outside [0, 1] (the alpha is processed as a color).
for _op in MERGE_OPERATORS:
    if _op in MERGE_ALPHA_OPERATORS:
        continue
    CASES.append(case(
        "Merge %s, alpha outside [0, 1]" % _op,
        ("Merge2", {"operation": _op}),
        (ofx_id("MergePlugin"), {"operation": _op}),
        nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
        channels="rgba", tolerance=1e-4))
for _op in MERGE_MASKABLE_OPERATORS:
    CASES.append(case(
        "Merge %s, alpha masking, alpha outside [0, 1]" % _op,
        ("Merge2", {"operation": _op, "screen_alpha": True}),
        (ofx_id("MergePlugin"), {"operation": _op, "screenAlpha": 1}),
        nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
        channels="rgba", tolerance=1e-4))
for _op in MERGE_MASKABLE_OPERATORS + ["over"]:
    CASES.append(case(
        "Merge %s, alpha masking" % _op,
        ("Merge2", {"operation": _op, "screen_alpha": True}),
        (ofx_id("MergePlugin"), {"operation": _op, "screenAlpha": 1}),
        nuke_inputs=["Ba01", "Aa01"], clips={"Source": "Ba01", "A": "Aa01"},
        channels="rgba", tolerance=1e-4))
# A disconnected (#328): the checked output channels are B's where B's
# checkbox is on, else 0; the unchecked output channels are B's; Mask and
# Mix apply.
_B_NONE = {"BChannelsR": 0, "BChannelsG": 0, "BChannelsB": 0, "BChannelsA": 0}
_OUT_ALPHA = {"OutputChannelsR": 0, "OutputChannelsG": 0, "OutputChannelsB": 0}
CASES += [
    case("Merge over, A disconnected, B channels none",
         ("Merge2", {"Bchannels": "none"}),
         (ofx_id("MergePlugin"), dict(_B_NONE)),
         nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
         channels="rgba"),
    case("Merge over, A disconnected, B channels rgb",
         ("Merge2", {"Bchannels": "rgb"}),
         (ofx_id("MergePlugin"), {"BChannelsA": 0}),
         nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
         channels="rgba"),
    case("Merge over, A disconnected, output alpha, B channels none",
         ("Merge2", {"Bchannels": "none", "output": "alpha"}),
         (ofx_id("MergePlugin"), dict(_B_NONE, **_OUT_ALPHA)),
         nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
         channels="rgba"),
    case("Merge over, A disconnected, B channels rgb, mask and mix 0.5",
         ("Merge2", dict(MASKED, Bchannels="rgb", mix=.5)),
         (ofx_id("MergePlugin"), {"BChannelsA": 0, "mix": .5}),
         nuke_inputs=["Ba01", None, "mask"],
         clips={"Source": "Ba01", "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Merge over, mask and mix 0.5",
         ("Merge2", dict(MASKED, mix=.5)), (ofx_id("MergePlugin"),
                                            {"mix": .5}),
         nuke_inputs=["Ba01", "Aa01", "mask"],
         clips={"Source": "Ba01", "A": "Aa01", "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Merge plus, A channels rgb only (Achannels)",
         ("Merge2", {"operation": "plus", "Achannels": "rgb"}),
         (ofx_id("MergePlugin"), {"operation": "plus", "AChannelsA": 0}),
         nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "A": "Aa"},
         channels="rgba", tolerance=1e-4),
    case("Keymix defaults (constants)", ("Keymix", {}),
         (ofx_id("KeyMix"), {}),
         nuke_inputs=["keymix_B", "keymix_A", "half_mask"],
         clips={"Source": "keymix_B", "A": "keymix_A", "Mask": "half_mask"},
         channels="rgba", tolerance=1e-5),
    case("Keymix defaults (ramps)", ("Keymix", {}), (ofx_id("KeyMix"), {}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"Source": "Ba", "A": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    case("Keymix invert mask, mix 0.7",
         ("Keymix", {"invertMask": True, "mix": .7}),
         (ofx_id("KeyMix"), {"maskInvert": 1, "mix": .7}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"Source": "Ba", "A": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 0.3", ("Dissolve", {"which": .3}),
         (ofx_id("DissolvePlugin"), {"which": .3}),
         nuke_inputs=["Ba", "Aa"], clips={"0": "Ba", "1": "Aa"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 0.6 with a mask", ("Dissolve", dict(MASKED, which=.6)),
         (ofx_id("DissolvePlugin"), {"which": .6}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"0": "Ba", "1": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 0.6 fringe on a mask",
         ("Dissolve", dict(MASKED, which=.6, fringe=True)),
         (ofx_id("DissolvePlugin"), {"which": .6, "maskFringe": 1}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"0": "Ba", "1": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    # the channels that are not dissolved are input 0's (#271)
    case("Dissolve 0.6, channels rgb",
         ("Dissolve", {"which": .6, "channels": "rgb"}),
         (ofx_id("DissolvePlugin"), {"which": .6,
                                     "NatronOfxParamProcessA": 0}),
         nuke_inputs=["Ba", "Aa"], clips={"0": "Ba", "1": "Aa"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 1, channels rgb",
         ("Dissolve", {"which": 1., "channels": "rgb"}),
         (ofx_id("DissolvePlugin"), {"which": 1.,
                                     "NatronOfxParamProcessA": 0}),
         nuke_inputs=["Ba", "Aa"], clips={"0": "Ba", "1": "Aa"},
         channels="rgba", tolerance=1e-5),
    case("Switch 1", ("Switch", {"which": 1}),
         (ofx_id("switchPlugin"), {"which": 1}),
         nuke_inputs=["Ba", "Aa"], clips={"Source": "Ba", "1": "Aa"},
         channels="rgba"),
    case("CopyRectangle area 8,8-24,20",
         ("CopyRectangle", {"area": [8, 8, 24, 20]}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(8), 8],
                                          "size": [cx(16), 12]}),
         nuke_inputs=["Ba", "Aa"], clips={"B": "Ba", "A": "Aa"},
         channels="rgba"),
    case("CopyRectangle area 6,6-26,26 softness 4",
         ("CopyRectangle", {"area": [6, 6, 26, 26], "softness": 4}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6), 6],
                                          "size": [cx(20), 20],
                                          "softness": 4}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
    case("CopyRectangle area 6,6-26,26 softness 8",
         ("CopyRectangle", {"area": [6, 6, 26, 26], "softness": 8}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6), 6],
                                          "size": [cx(20), 20],
                                          "softness": 8}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
    # Fractional edges; at the top and right edges, the last pixel of the
    # fade is A.
    case("CopyRectangle area 6.3,6.7-25.6,25.2 softness 4",
         ("CopyRectangle", {"area": [6.3, 6.7, 25.6, 25.2], "softness": 4}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6.3), 6.7],
                                          "size": [cx(19.3), 18.5],
                                          "softness": 4}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
    case("CopyRectangle area 6.3,6.7-25.6,25.2 softness 0",
         ("CopyRectangle", {"area": [6.3, 6.7, 25.6, 25.2]}),
         (ofx_id("CopyRectanglePlugin"), {"bottomLeft": [cx(6.3), 6.7],
                                          "size": [cx(19.3), 18.5]}),
         nuke_inputs=["black", "white"], clips={"B": "black", "A": "white"},
         channels="rgba", tolerance=1e-4),
    case("Shuffle2 defaults", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}), input="Aa", channels="rgba"),
    # Shuffle2's input 0 is B, input 1 is A. By default every channel comes
    # from B (Shuffle passes B through); a disconnected input reads 0, alpha
    # included (#504).
    case("Shuffle2 defaults, two inputs", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}),
         nuke_inputs=["shuffle_B", "shuffle_A"],
         clips={"A": "shuffle_A", "B": "shuffle_B"}, channels="rgba",
         context="general"),
    case("Shuffle2 defaults, B only", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}),
         nuke_inputs=["shuffle_B", None],
         clips={"B": "shuffle_B"}, channels="rgba",
         context="general"),
    case("Shuffle2 defaults, A only", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}),
         nuke_inputs=[None, "shuffle_A"],
         clips={"A": "shuffle_A"}, channels="rgba",
         context="general"),
    # Every channel from A (0 to 3: A.r to A.a on hosts without the
    # multiplane suites), B connected: the box still has B, which passes its
    # other planes through (version 4); disjoint boxes, so that the union
    # differs from both. Shuffle2 takes fromInput1 only once it has been
    # validated (n.bbox()), hence the nuke_post.
    case("Shuffle2 from A, B connected, RoD is the union",
         ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {"outputR": 0, "outputG": 1,
                                    "outputB": 2, "outputA": 3}),
         nuke_inputs=["kernel", "element"],
         nuke_post="n.bbox(); n['fromInput1'].setValue('A')",
         clips={"A": "element", "B": "kernel"}, channels="rgba",
         context="general", compare="rod", tolerance=1e-6),
    # Only constant outputs (5: 1), B connected: B's box.
    case("Shuffle2 white, B connected, RoD is B's",
         ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {"outputR": 5, "outputG": 5,
                                    "outputB": 5, "outputA": 5}),
         nuke_inputs=["kernel", "element"],
         nuke_post="n['mappings'].setValue([(-1, 'white', 'rgba.' + c)"
                   " for c in ('red', 'green', 'blue', 'alpha')])",
         clips={"A": "element", "B": "kernel"}, channels="rgba",
         context="general", compare="rod", tolerance=1e-6),
    # Only constant outputs and B disconnected: an empty box (the reference's
    # empty box is 0,0-1,1, so column 0 is left out).
    case("Shuffle2 white, B disconnected, empty",
         ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {"outputR": 5, "outputG": 5,
                                    "outputB": 5, "outputA": 5}),
         nuke_inputs=[None, "element"],
         nuke_post="n['mappings'].setValue([(-1, 'white', 'rgba.' + c)"
                   " for c in ('red', 'green', 'blue', 'alpha')])",
         clips={"A": "element"}, channels="rgba",
         context="general", region=(1, 0, WIDTH, HEIGHT)),
    case("Difference defaults", ("Difference", {}),
         (ofx_id("DifferencePlugin"), {}),
         nuke_inputs=["B", "A"], clips={"A": "A", "B": "B"},
         channels="a", tolerance=1e-4),
    case("Difference, RGB passes through", ("Difference", {}),
         (ofx_id("DifferencePlugin"), {}),
         nuke_inputs=["B", "A"], clips={"A": "A", "B": "B"},
         channels="rgb"),
    case("Difference gain 2 offset 0.01", ("Difference", {"gain": 2.,
                                                          "offset": .01}),
         (ofx_id("DifferencePlugin"), {"gain": 2., "offset": .01}),
         nuke_inputs=["B", "A"], clips={"A": "A", "B": "B"},
         channels="a", tolerance=1e-4),
]

# AddMix: A x lutA(a) + B x lutB(a), a the alpha of A clamped to [0, 1]
# (default curves a and 1 - a), alpha 1 - lutB(a) (1 - alpha of B). The "a"
# images have alphas from -0.5 to 1.44, multiples of 1/16: none of them is in
# (0, 1/1024), where Premultiplied reads the curve at 1/1024 (without
# Nonlinear, or for a negative A; with Nonlinear, a positive A gives
# lutA(a) A / (a + A), as the reference does at alpha 0 and 0.0001: rendertest
# checks both). The reference has no mask (its AddMix has no mask knobs), so
# the Mask input is checked by rendertest only. The curves are the defaults:
# hostDemo can't set the points of an OFX parametric param (#569), so other
# curves, and Nonlinear with curves that add up to more than 1 (the
# reference gives inf for finite inputs, a defect; ours the largest float),
# are untested.
ADDMIX = ofx_id("AddMix")
_ADDMIX = {"nuke_inputs": ["Ba", "Aa"], "clips": {"B": "Ba", "A": "Aa"},
           "channels": "rgba"}
CASES += [
    case("AddMix defaults", ("AddMix", {}), (ADDMIX, {}), **_ADDMIX),
    case("AddMix premultiplied", ("AddMix", {"premultiplied": True}),
         (ADDMIX, {"premultiplied": 1}), **_ADDMIX),
    case("AddMix nonlinear", ("AddMix", {"nonlinear": True}),
         (ADDMIX, {"nonlinear": 1}), **_ADDMIX),
    case("AddMix nonlinear, premultiplied",
         ("AddMix", {"nonlinear": True, "premultiplied": True}),
         (ADDMIX, {"nonlinear": 1, "premultiplied": 1}), **_ADDMIX),
    case("AddMix mix 0.5", ("AddMix", {"mix": .5}), (ADDMIX, {"mix": .5}),
         **_ADDMIX),
    case("AddMix A channels rgb", ("AddMix", {"A": "rgb"}),
         (ADDMIX, {"AChannelsA": 0}), **_ADDMIX),
    case("AddMix B channels rgb", ("AddMix", {"B": "rgb"}),
         (ADDMIX, {"BChannelsA": 0}), **_ADDMIX),
    case("AddMix B channels none", ("AddMix", {"B": "none"}),
         (ADDMIX, {"BChannels" + _c: 0 for _c in "RGBA"}), **_ADDMIX),
    case("AddMix output rgb", ("AddMix", {"output": "rgb"}),
         (ADDMIX, {"OutputChannelsA": 0}), **dict(_ADDMIX, channels="rgb")),
    # The alpha that output rgb leaves: B's here (the channels that are not
    # written are those of B); the reference writes A's alpha x lutA(a) + B's
    # alpha x lutB(a) there (DOCUMENTED, with its bound twin). The two are
    # the same where the alpha of A is at most 0 (rows 0 to 8).
    case("AddMix output rgb, alpha", ("AddMix", {"output": "rgb"}),
         (ADDMIX, {"OutputChannelsA": 0}), **dict(_ADDMIX, channels="a")),
    # A disconnected: B. The reference reads B as A there, which leaves B's
    # colors (lutA + lutB = 1) but gives the alpha 1 - (1 - b)^2, b the alpha
    # of B clamped to [0, 1] (DOCUMENTED, with its bound twin). The two
    # alphas are the same where the alpha of B is at most 0 (columns 0 to 8).
    case("AddMix A disconnected", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba", None], clips={"B": "Ba"}),
    case("AddMix A disconnected, alpha", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba", None], clips={"B": "Ba"}, channels="a"),
    case("AddMix B disconnected", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=[None, "Aa"], clips={"A": "Aa"}, channels="rgba"),
    # An Alpha A or B: its colours are 0 (with the default curves, an Alpha
    # A is a holdout of B).
    case("AddMix alpha-only A", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba", "Aa_alpha"], clips={"B": "Ba", "A": "Aa_alpha"},
         channels="rgba"),
    case("AddMix alpha-only B", ("AddMix", {}), (ADDMIX, {}),
         nuke_inputs=["Ba_alpha", "Aa"], clips={"B": "Ba_alpha", "A": "Aa"},
         channels="rgba"),
]

# ---------------------------------------------------------------- Copy
# The reference's Copy: input 0 is B, input 1 is A, input 2 the mask. B has
# an alpha from -0.5 to 1.44 along x, A one along y (see "Aa", "Ba"), so that
# the alpha (un)premult factor and the mask from B are clamped.
_COPY = {"nuke_inputs": ["Ba", "Aa"], "clips": {"B": "Ba", "A": "Aa"},
         "channels": "rgba", "context": "general"}
_COPY_MASK = dict(_COPY, nuke_inputs=["Ba", "Aa", "mask"],
                  clips={"B": "Ba", "A": "Aa", "Mask": "mask"})
_COPY_ROD = {"channels": "rgba", "context": "general", "compare": "rod",
             "tolerance": 1e-6}
# Every channel from A, by the four pairs; and the same Layer Copy (with
# the first pair, that copies alpha by default, turned off).
COPY_ALL_FROM_A = {"from%d" % _i: "rgba." + _c for _i, _c in
                   enumerate(("red", "green", "blue", "alpha"))}
COPY_ALL_FROM_A.update({"to%d" % _i: "rgba." + _c for _i, _c in
                        enumerate(("red", "green", "blue", "alpha"))})
OFX_COPY_ALL_FROM_A = {"from%d" % _i: _c for _i, _c in enumerate("RGBA")}
OFX_COPY_ALL_FROM_A.update({"to%d" % _i: _c for _i, _c in enumerate("RGBA")})
COPY_RGB = {"to0": "none", "channels": "rgb"}
OFX_COPY_RGB = {"to0": "None", "layerCopy": "RGB"}
COPY_RGBA = {"to0": "none", "channels": "rgba"}
OFX_COPY_RGBA = {"to0": "None", "layerCopy": "RGBA"}
CASES += [
    case("Copy defaults", ("Copy", {}), (ofx_id("CopyPlugin"), {}),
         **_COPY),
    # A disconnected: the channels are read from B (alpha into alpha: B).
    case("Copy defaults, A disconnected", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    # B disconnected: black RGB, with A's alpha.
    case("Copy defaults, B disconnected", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=[None, "Aa"], clips={"A": "Aa"})),
    # A without alpha: copying alpha into alpha leaves B's.
    case("Copy defaults, A without alpha", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["Ba", "ramp_rgb"],
                clips={"B": "Ba", "A": "ramp_rgb"})),
    # B without alpha: the output gets A's.
    case("Copy defaults, B without alpha", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["ramp_rgb", "Aa"],
                clips={"B": "ramp_rgb", "A": "Aa"})),
    # Each pair reads A (no chaining: red is A's green, not A's blue);
    # None writes 0.
    case("Copy four pairs",
         ("Copy", {"from0": "rgba.green", "to0": "rgba.red",
                   "from1": "rgba.blue", "to1": "rgba.green",
                   "from2": "none", "to2": "rgba.blue",
                   "from3": "rgba.red", "to3": "rgba.alpha"}),
         (ofx_id("CopyPlugin"), {"from0": "G", "to0": "R", "from1": "B",
                                 "to1": "G", "from2": "None", "to2": "B",
                                 "from3": "R", "to3": "A"}),
         **_COPY),
    # Two pairs into the same channel: the later one wins.
    case("Copy two pairs into red, the later wins",
         ("Copy", {"from0": "rgba.green", "to0": "rgba.red",
                   "from1": "rgba.blue", "to1": "rgba.red"}),
         (ofx_id("CopyPlugin"), {"from0": "G", "to0": "R", "from1": "B",
                                 "to1": "R"}),
         **_COPY),
    case("Copy all from A by pairs", ("Copy", COPY_ALL_FROM_A),
         (ofx_id("CopyPlugin"), OFX_COPY_ALL_FROM_A), **_COPY),
    case("Copy Layer Copy rgb", ("Copy", COPY_RGB),
         (ofx_id("CopyPlugin"), OFX_COPY_RGB), **_COPY),
    case("Copy Layer Copy rgba", ("Copy", COPY_RGBA),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA), **_COPY),
    # (with red into green, so that it differs from the default)
    case("Copy Layer Copy alpha, red into green",
         ("Copy", {"from0": "rgba.red", "to0": "rgba.green",
                   "channels": "alpha"}),
         (ofx_id("CopyPlugin"), {"from0": "R", "to0": "G",
                                 "layerCopy": "Alpha"}),
         **_COPY),
    # A pair wins over Layer Copy.
    case("Copy Layer Copy rgb, then alpha into red",
         ("Copy", {"from0": "rgba.alpha", "to0": "rgba.red",
                   "channels": "rgb"}),
         (ofx_id("CopyPlugin"), {"from0": "A", "to0": "R",
                                 "layerCopy": "RGB"}),
         **_COPY),
    # Layer Copy copies only the channels A has (B's alpha stays).
    case("Copy Layer Copy rgba, A without alpha", ("Copy", COPY_RGBA),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA),
         **dict(_COPY, nuke_inputs=["Ba", "ramp_rgb"],
                clips={"B": "Ba", "A": "ramp_rgb"})),
    # A disconnected: a pair reads B; None still writes 0.
    case("Copy alpha into red, A disconnected",
         ("Copy", {"to0": "rgba.red"}),
         (ofx_id("CopyPlugin"), {"to0": "R"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    case("Copy none into alpha, A disconnected",
         ("Copy", {"from0": "none"}),
         (ofx_id("CopyPlugin"), {"from0": "None"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    # B disconnected: black RGB (no alpha), A's red in red.
    case("Copy red, B disconnected",
         ("Copy", {"from0": "rgba.red", "to0": "rgba.red"}),
         (ofx_id("CopyPlugin"), {"from0": "R", "to0": "R"}),
         **dict(_COPY, nuke_inputs=[None, "Aa"], clips={"A": "Aa"},
                channels="rgb")),
    # The mask (input 2, its alpha) mixes the copy with B, as Mix does.
    case("Copy rgba on a mask", ("Copy", dict(MASKED, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA), **_COPY_MASK),
    case("Copy rgba on an inverted mask",
         ("Copy", dict(MASKED, invert_mask=True, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskInvert=1)),
         **_COPY_MASK),
    case("Copy rgba, fringe on a mask",
         ("Copy", dict(MASKED, fringe=True, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskFringe=1)),
         **_COPY_MASK),
    case("Copy rgba, fringe on an inverted mask",
         ("Copy", dict(MASKED, fringe=True, invert_mask=True, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskFringe=1,
                                     maskInvert=1)),
         **_COPY_MASK),
    # A mask from -0.5 to 1.5 is clamped to [0, 1].
    case("Copy rgba, mask -0.5 to 1.5",
         ("Copy", dict(MASKED, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA),
         **dict(_COPY_MASK, nuke_inputs=["Ba", "Aa", "mask_beyond"],
                clips={"B": "Ba", "A": "Aa", "Mask": "mask_beyond"})),
    # The reference's maskChannelMask none: no mask (an OFX Mask input
    # left disconnected).
    case("Copy rgba, mask channel none",
         ("Copy", dict(COPY_RGBA, maskChannelMask="none")),
         (ofx_id("CopyPlugin"), OFX_COPY_RGBA),
         **dict(_COPY_MASK, clips={"B": "Ba", "A": "Aa"})),
    # The mask from B's alpha (-0.5 to 1.44, clamped), over the Mask input.
    case("Copy rgba, mask from B's alpha",
         ("Copy", dict(COPY_RGBA, maskChannelInput="rgba.alpha")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskChannelInput="A")),
         **_COPY_MASK),
    case("Copy rgba, mask from B's red, inverted",
         ("Copy", dict(COPY_RGBA, maskChannelInput="rgba.red",
                       invert_mask=True)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, maskChannelInput="R",
                                     maskInvert=1)),
         **_COPY),
    case("Copy rgba, mix 0.5", ("Copy", dict(COPY_RGBA, mix=.5)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=.5)), **_COPY),
    case("Copy rgba, mix 0.5 on a mask",
         ("Copy", dict(MASKED, mix=.5, **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=.5)),
         **_COPY_MASK),
    # Mix outside [0, 1] is clamped.
    case("Copy rgba, mix 1.5", ("Copy", dict(COPY_RGBA, mix=1.5)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=1.5)), **_COPY),
    case("Copy rgba, mix -1", ("Copy", dict(COPY_RGBA, mix=-1.)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, mix=-1.)), **_COPY),
    # Unpremult by B's alpha: the copied channels are multiplied by it,
    # clamped to [0, 1] (B's alpha goes from -0.5 to 1.44).
    case("Copy rgb, unpremult by alpha",
         ("Copy", dict(COPY_RGB, unpremult="rgba.alpha")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGB, unpremult="A")), **_COPY),
    case("Copy rgb, unpremult by alpha, inverted",
         ("Copy", dict(COPY_RGB, unpremult="rgba.alpha",
                       invert_unpremult=True)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGB, unpremult="A",
                                     premultInvert=1)), **_COPY),
    # By green (B's green goes from -1 to 2), which is not copied.
    case("Copy rgba, unpremult by green",
         ("Copy", dict(COPY_RGBA, unpremult="rgba.green")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, unpremult="G")), **_COPY),
    case("Copy rgba, unpremult by alpha, mask and mix 0.5",
         ("Copy", dict(MASKED, unpremult="rgba.alpha", mix=.5,
                       **COPY_RGBA)),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGBA, unpremult="A", mix=.5)),
         **_COPY_MASK),
    # A disconnected: what is read from B is unchanged.
    case("Copy alpha into red, unpremult by green, A disconnected",
         ("Copy", {"to0": "rgba.red", "unpremult": "rgba.green"}),
         (ofx_id("CopyPlugin"), {"to0": "R", "unpremult": "G"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    # A disconnected and unpremult: B's alpha is 0 or less for x <= 8, where
    # B's red is not 0.
    case("Copy red into red, unpremult by alpha, A disconnected",
         ("Copy", {"from0": "rgba.red", "to0": "rgba.red",
                   "unpremult": "rgba.alpha"}),
         (ofx_id("CopyPlugin"), {"from0": "R", "to0": "R", "unpremult": "A"}),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    case("Copy Layer Copy rgb, unpremult by alpha, A disconnected",
         ("Copy", dict(COPY_RGB, unpremult="rgba.alpha")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_RGB, unpremult="A")),
         **dict(_COPY, nuke_inputs=["Ba", None], clips={"B": "Ba"})),
    case("Copy defaults, A disconnected, B without alpha", ("Copy", {}),
         (ofx_id("CopyPlugin"), {}),
         **dict(_COPY, nuke_inputs=["ramp_rgb", None],
                clips={"B": "ramp_rgb"})),
    # ShuffleCopy's input 0 is "2" (B), input 1 is "1" (A). Its defaults (B's color, A's
    # alpha) are CopyOFX's defaults; Shuffle follows Shuffle2 (every channel from B).
    case("Copy defaults as ShuffleCopy's", ("ShuffleCopy", {}),
         (ofx_id("CopyPlugin"), {}),
         nuke_inputs=["shuffle_B", "shuffle_A"],
         clips={"A": "shuffle_A", "B": "shuffle_B"}, channels="rgba",
         context="general"),
    # Set BBox to (B is the 3x3 box of "kernel", A the whole format): the
    # union by default, also when nothing is copied (from0 none writes 0
    # into alpha: rgb compared).
    case("Copy nothing, RoD is the union of A and B",
         ("Copy", {"from0": "none"}),
         (ofx_id("CopyPlugin"), {"from0": "None"}),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, **_COPY_ROD),
    # B and A: the bounding box of that input, and what is read from the
    # other one outside it is clipped.
    case("Copy alpha, bbox B, RoD is B's",
         ("Copy", {"bbox": "B"}), (ofx_id("CopyPlugin"), {"bbox": "B"}),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, **_COPY_ROD),
    case("Copy alpha, bbox B, A clipped",
         ("Copy", {"bbox": "B"}), (ofx_id("CopyPlugin"), {"bbox": "B"}),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, channels="rgba",
         context="general"),
    case("Copy nothing, bbox A, RoD is A's",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["checker", "kernel"],
         clips={"A": "kernel", "B": "checker"}, **_COPY_ROD),
    case("Copy nothing, bbox A, B clipped",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["checker", "kernel"],
         clips={"A": "kernel", "B": "checker"}, channels="rgb",
         context="general"),
    # Every channel from A: still the union (not A's box).
    case("Copy all from A, RoD is the union",
         ("Copy", COPY_ALL_FROM_A),
         (ofx_id("CopyPlugin"), OFX_COPY_ALL_FROM_A),
         nuke_inputs=["checker", "kernel"],
         clips={"A": "kernel", "B": "checker"}, **_COPY_ROD),
    case("Copy all from A, bbox B, RoD is B's",
         ("Copy", dict(COPY_ALL_FROM_A, bbox="B")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_ALL_FROM_A, bbox="B")),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, **_COPY_ROD),
    case("Copy all from A, bbox B, A clipped",
         ("Copy", dict(COPY_ALL_FROM_A, bbox="B")),
         (ofx_id("CopyPlugin"), dict(OFX_COPY_ALL_FROM_A, bbox="B")),
         nuke_inputs=["kernel", "checker"],
         clips={"A": "checker", "B": "kernel"}, channels="rgba",
         context="general"),
    # Disjoint boxes: the union differs from both.
    case("Copy alpha, disjoint boxes, RoD is the union",
         ("Copy", {}), (ofx_id("CopyPlugin"), {}),
         nuke_inputs=["kernel", "element"],
         clips={"A": "element", "B": "kernel"}, **_COPY_ROD),
    # A disconnected: B's box (bbox A and Union); B disconnected: bbox B is
    # empty (the reference's empty box is 0,0-1,1, so column 0 is left out)
    # and Union is A's.
    case("Copy nothing, bbox A, A disconnected, RoD is B's",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["kernel", None], clips={"B": "kernel"}, **_COPY_ROD),
    case("Copy nothing, bbox A, A disconnected, B passed through",
         ("Copy", {"from0": "none", "bbox": "A"}),
         (ofx_id("CopyPlugin"), {"from0": "None", "bbox": "A"}),
         nuke_inputs=["kernel", None], clips={"B": "kernel"},
         channels="rgb", context="general"),
    case("Copy alpha, bbox B, B disconnected, empty",
         ("Copy", {"bbox": "B"}), (ofx_id("CopyPlugin"), {"bbox": "B"}),
         nuke_inputs=[None, "checker"], clips={"A": "checker"},
         channels="rgba", context="general", region=(1, 0, WIDTH, HEIGHT)),
    case("Copy alpha, B disconnected, RoD is A's",
         ("Copy", {}), (ofx_id("CopyPlugin"), {}),
         nuke_inputs=[None, "kernel"], clips={"A": "kernel"}, **_COPY_ROD),
]

# ---------------------------------------------------------------- Keyers
# Nuke's range A, B, C, D = 0.2, 0.4, 0.6, 0.8, with the conversion of
# openfx-misc's Keyer description.
KEYER_ABCD = {"softnessLower": -.2, "toleranceLower": -.1, "center": .5,
              "toleranceUpper": .1, "softnessUpper": .2}
# A, B, C, D = 0.1, 0.3, 0.5, 0.9 (not symmetric about 0.5, unlike KEYER_ABCD).
KEYER_ABCD_ASYM = {"softnessLower": -.2, "toleranceLower": -.1, "center": .4,
                   "toleranceUpper": .1, "softnessUpper": .4}
# The default A, B, C, D = 0, 1, 1, 1 (setting the key color changes them).
KEYER_DEFAULT_ABCD = {"softnessLower": -1., "toleranceLower": 0.,
                      "center": 1., "toleranceUpper": 0., "softnessUpper": 0.}
# Keyer's luminance (Rec. 709) differs from the reference by up to 3e-3 on
# non-grey colours: tolerance 5e-3.
KEYER_LUMINANCE_TOLERANCE = 5e-3
CASES += [
    # Nuke's knob default Keyer.keyer luminance (knobdefaults.py; keyer is
    # an obsolete knob that sets operation) makes it the luminance key. The
    # harness applies it too; it is pinned so that the case states it.
    case("Keyer defaults", ("Keyer", {"operation": "luminance key"}),
         (ofx_id("KeyerPlugin"), {}), input="ramp", channels="rgba",
         tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer luminance key, same A, B, C, D (polarity)",
         ("Keyer", {"operation": "luminance key",
                    "range": [.2, .4, .6, .8]}),
         (ofx_id("KeyerPlugin"), {**KEYER_ABCD, "show": "Unpremultiplied"}),
         input="grey3", channels="a", tolerance=1e-4),
    case("Keyer luminance key, inverted",
         ("Keyer", {"operation": "luminance key", "invert": True,
                    "range": [.2, .4, .6, .8]}),
         (ofx_id("KeyerPlugin"), {**KEYER_ABCD, "show": "Unpremultiplied",
                                  "invert": 1}),
         input="ramp", channels="a", tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer saturation key", ("Keyer", {"operation": "saturation key"}),
         (ofx_id("KeyerPlugin"), {"mode": "Saturation"}), input="ramp",
         channels="a", tolerance=1e-5),
    # The mode first: params are set in order.
    case("Keyer min keyer, range 0.2, 0.4, 0.6, 0.8",
         ("Keyer", {"operation": "min keyer", "range": [.2, .4, .6, .8]}),
         (ofx_id("KeyerPlugin"), {"mode": "Min", **KEYER_ABCD}),
         input="hues01", channels="a", tolerance=1e-5),
    case("Keyer max keyer", ("Keyer", {"operation": "max keyer"}),
         (ofx_id("KeyerPlugin"), {"mode": "Max"}), input="ramp",
         channels="a", tolerance=1e-5),
    # Setting the key color makes it transparent (alpha 1 - r here, while
    # the reference's red keyer gives r): A, B, C, D back to the defaults.
    case("Keyer red keyer (Color, key color red)",
         ("Keyer", {"operation": "red keyer"}),
         (ofx_id("KeyerPlugin"), {"mode": "Color", "keyColor": [1., 0., 0.],
                                  **KEYER_DEFAULT_ABCD}),
         input="ramp", channels="a", tolerance=1e-5),
    # The screen keys are 1 - (c - max(the other two)): the screen colour is
    # transparent with the default range.
    case("Keyer greenscreen", ("Keyer", {"operation": "greenscreen"}),
         (ofx_id("KeyerPlugin"), {"mode": "Green Screen"}), input="hues01",
         channels="a", tolerance=1e-5),
    case("Keyer bluescreen, range 0.1, 0.3, 0.5, 0.9",
         ("Keyer", {"operation": "bluescreen", "range": [.1, .3, .5, .9]}),
         (ofx_id("KeyerPlugin"), {"mode": "Blue Screen", **KEYER_ABCD_ASYM}),
         input="hues01", channels="a", tolerance=1e-5),
    case("Keyer redscreen", ("Keyer", {"operation": "redscreen"}),
         (ofx_id("KeyerPlugin"), {"mode": "Red Screen"}), input="ramp",
         channels="a", tolerance=1e-5),
    # At or below A, the key is 0, even if B <= 0 (above A, it is 1 for the
    # values <= 0): greys from -0.5 to 1.5.
    case("Keyer max keyer, range 0, 0, 0, 0.5",
         ("Keyer", {"operation": "max keyer", "range": [0., 0., 0., .5]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": 0.,
                                  "toleranceLower": 0., "center": 0.,
                                  "toleranceUpper": 0., "softnessUpper": .5}),
         input="grey_ramp", channels="a", tolerance=1e-5),
    case("Keyer max keyer, range -0.3, 0, 0.3, 1.2",
         ("Keyer", {"operation": "max keyer", "range": [-.3, 0., .3, 1.2]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": -.3,
                                  "toleranceLower": -.15, "center": .15,
                                  "toleranceUpper": .15, "softnessUpper": .9}),
         input="grey_ramp", channels="a", tolerance=1e-5),
    # Exactly at A: 0, also when B <= 0 (A = B = C = 0) and when A = B > 0.
    case("Keyer max keyer at A, black, range 0, 0, 0, 0.5",
         ("Keyer", {"operation": "max keyer", "range": [0., 0., 0., .5]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": 0.,
                                  "toleranceLower": 0., "center": 0.,
                                  "toleranceUpper": 0., "softnessUpper": .5}),
         input="black", channels="a", tolerance=1e-6),
    case("Keyer max keyer at A, grey 0.5, range 0.5, 0.5, 0.7, 0.9",
         ("Keyer", {"operation": "max keyer", "range": [.5, .5, .7, .9]}),
         (ofx_id("KeyerPlugin"), {"mode": "Max", "softnessLower": 0.,
                                  "toleranceLower": -.1, "center": .6,
                                  "toleranceUpper": .1, "softnessUpper": .2}),
         input="grey05", channels="a", tolerance=1e-6),
    # Combine with the input alpha (0 at the bottom, 1 at the top).
    case("Keyer combine intersect",
         ("Keyer", {"operation": "luminance key", "combine": "intersect"}),
         (ofx_id("KeyerPlugin"), {"combine": "Intersect"}), input="premult",
         channels="a", tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer combine union, inverted",
         ("Keyer", {"operation": "luminance key", "combine": "union",
                    "invert": True, "range": [.1, .3, .5, .9]}),
         (ofx_id("KeyerPlugin"), {"combine": "Union", "invert": 1,
                                  **KEYER_ABCD_ASYM}),
         input="premult", channels="a", tolerance=KEYER_LUMINANCE_TOLERANCE),
    # An RGB Source has no alpha: 0 for Combine (Intersect 0, Union the matte).
    case("Keyer combine intersect, RGB source",
         ("Keyer", {"operation": "luminance key", "combine": "intersect"}),
         (ofx_id("KeyerPlugin"), {"combine": "Intersect"}), input="ramp_rgb",
         context="general", channels="a",
         tolerance=KEYER_LUMINANCE_TOLERANCE),
    case("Keyer combine union, RGB source",
         ("Keyer", {"operation": "luminance key", "combine": "union"}),
         (ofx_id("KeyerPlugin"), {"combine": "Union"}), input="ramp_rgb",
         context="general", channels="a",
         tolerance=KEYER_LUMINANCE_TOLERANCE),
]

# ------------------------------------------------------------------- PIK
# The IBKGizmoV3 gizmo, with its inputs fg and c; PIK's Fg is Source.
PIK_INPUTS = {"nuke_inputs": ["hues01", "screen"],
              "clips": {"Source": "hues01", "C": "screen"},
              "channels": "rgba", "tolerance": 1e-3}
PIK_GREEN_INPUTS = {**PIK_INPUTS, "nuke_inputs": ["hues01", "screen_green"],
                    "clips": {"Source": "hues01", "C": "screen_green"}}
PIK_BLUE = {"screenType": "C-Blue", "show": "Premultiplied"}
PIK_GREEN = {"screenType": "C-Green", "show": "Premultiplied"}
CASES += [
    case("PIK C-blue on IBK (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_BLUE),
         **PIK_INPUTS),
    # RGBA Legal is on in the gizmo's IBK node, without a knob of its own.
    case("PIK C-blue, RGBA legal off (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_BLUE, "rgbal": 0}),
         nuke_post="n.node('IBK1')['rgbal'].setValue(False)", **PIK_INPUTS),
    case("PIK C-green (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green"}), (ofx_id("PIK"), PIK_GREEN),
         **PIK_GREEN_INPUTS),
    case("PIK C-blue, no screen subtraction (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_BLUE, "ss": 0}), **PIK_INPUTS),
    case("PIK C-blue, luminance match (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1}), **PIK_INPUTS),
    case("PIK C-blue, luminance match, screen range 0.5 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": .5}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": .5}),
         **PIK_INPUTS),
    case("PIK C-blue, luminance level 0.5 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "luma": .5,
                         "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "luma": .5,
                          "llEnable": 1}), **PIK_INPUTS),
    # The gizmo's default luminance level, 0, with its Enable.
    case("PIK C-blue, luminance level 0 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "luma": 0.,
                         "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "luma": 0.,
                          "llEnable": 1}), **PIK_INPUTS),
    case("PIK C-green, luminance level 0.3 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "lm_enable": True, "luma": .3,
                         "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_GREEN, "lmEnable": 1, "luma": .3,
                          "llEnable": 1}), **PIK_GREEN_INPUTS),
    # Screen range 2: the screen excess of the screen colour times the
    # screen range is above 1, where it is clamped.
    case("PIK C-blue, luminance level 1, screen range 2 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": 2.,
                         "luma": 1., "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": 2.,
                          "luma": 1., "llEnable": 1}), **PIK_INPUTS),
    # Negative screen colour components count as 0 in the key, not in the
    # screen subtraction (RGB above 1, alpha raised to 1 by RGBA Legal).
    case("PIK C-blue, negative screen colour, bright Fg (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_BLUE),
         **{**PIK_INPUTS, "nuke_inputs": ["fg_bright", "screen_negative"],
            "clips": {"Source": "fg_bright", "C": "screen_negative"}}),
    case("PIK C-blue, negative screen colour, dark Fg (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_BLUE),
         **{**PIK_INPUTS, "nuke_inputs": ["fg_dark", "screen_negative"],
            "clips": {"Source": "fg_dark", "C": "screen_negative"}}),
    # A screen range of 0: opaque, without screen subtraction.
    case("PIK C-blue, luminance match, screen range 0 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": 0.}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": 0.}),
         **PIK_INPUTS),
    case("PIK C-blue, autolevels (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "autolevels": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "autolevels": 1}), **PIK_INPUTS),
    case("PIK C-blue, autolevels, cyan and magenta (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "autolevels": True, "cyan": True,
                         "magenta": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "autolevels": 1, "cyan": 1,
                          "magenta": 1}), **PIK_INPUTS),
    case("PIK C-green, autolevels (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "autolevels": True}),
         (ofx_id("PIK"), {**PIK_GREEN, "autolevels": 1}),
         **PIK_GREEN_INPUTS),
    case("PIK C-green, autolevels, yellow and cyan (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "autolevels": True,
                         "yellow": True, "cyan": True}),
         (ofx_id("PIK"), {**PIK_GREEN, "autolevels": 1, "yellow": 1,
                          "cyan": 1}), **PIK_GREEN_INPUTS),
    # Weights below 0.5: the two other channels are limited to the screen
    # channel where it is not the largest.
    case("PIK C-blue, autolevels, weights 0.2 and 0.3 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "autolevels": True,
                         "red_weight": .2, "blue_green_weight": .3}),
         (ofx_id("PIK"), {**PIK_BLUE, "autolevels": 1, "redWeight": .2,
                          "blueGreenWeight": .3}), **PIK_INPUTS),
    case("PIK C-green, autolevels, yellow, weights 0.2 and 0.3 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "autolevels": True, "yellow": True,
                         "red_weight": .2, "blue_green_weight": .3}),
         (ofx_id("PIK"), {**PIK_GREEN, "autolevels": 1, "yellow": 1,
                          "redWeight": .2, "blueGreenWeight": .3}),
         **PIK_GREEN_INPUTS),
    case("PIK C-blue, luminance match and autolevels (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": .7,
                         "autolevels": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": .7,
                          "autolevels": 1}), **PIK_INPUTS),
]


# Screen Subtraction off, with Clip Black/White and an outside mask. The
# reference's IBK keyer has a Screen Subtraction switch but no clip, masks
# or replace colours; its other keyer (Keylight) has those but always
# subtracts the screen. Measured on Keylight (Final Result, screen colour
# (0.2, 0.3, 0.9), Source (0.35, 0.3, 0.4, 0.7): matte a = 0.884615,
# colour P = (0.326923, 0.265385, 0.296154)):
# - Clip Black 0.5, Hard Colour: a' = 0.769231, colour (0.284281, 0.230769,
#   0.257525) = P a'/a (the premultiplied colour is scaled by a'/a).
# - Clip White 0.6, Hard Colour red: a' = 1, red 0.442308 = 0.326923 +
#   0.115385 (P plus (a' - a) times the replace colour).
# - Outside mask 0.4 (None or Hard Colour): a' = 0.530769 = 0.6 a, colour
#   (0.196154, 0.159231, 0.177692) = 0.6 P = P a'/a.
# - Inside mask 0.4, Hard Colour green: a' = 0.930769, green 0.311538 =
#   0.265385 + 0.046154 (P plus (a' - a) times the replace colour).
# So the colour follows the same two rules for the clip and both masks.
# How the masks set the matte differs: Keylight multiplies it by 1 - mask
# (outside) or takes a + mask - a mask (inside), where PIK takes
# min(a, 1 - mask) and max(a, mask); PIK.md lists this as a known
# difference. The reference here is therefore the IBK gizmo without screen
# subtraction (its colour is Fg times the matte), followed by an
# Expression that applies the clip, then PIK's outside-mask matte
# min(a, 1 - mask), with the two colour rules. PIK must give the same: Fg
# times the new matte, plus the replace colour times the raise.
def _pik_refine(clip_min, clip_max, replace, mask):
    """nuke_post: the clip, Hard Colour replace and outside mask after n."""
    a1 = ("a <= %g ? 0 : (a >= %g ? 1 : (a - %g) / %g)"
          % (clip_min, clip_max, clip_min, clip_max - clip_min))
    m = "min(max((x - 8) / 16, 0), 1)" if mask else "0"
    knobs = {"temp_name0": "a1", "temp_expr0": a1,
             "temp_name1": "m", "temp_expr1": m,
             "temp_name2": "a2", "temp_expr2": "a1 > 1 - m ? 1 - m : a1",
             "temp_name3": "k", "temp_expr3": "a1 > 0 ? a2 / a1 : 1",
             "expr3": "a2"}
    for i, ch in enumerate("rgb"):
        knobs["expr%d" % i] = ("(a1 >= a ? %s + (a1 - a) * %g : %s * a1 / a)"
                               " * k" % (ch, replace[i], ch))
    return "\n".join(["e = nuke.nodes.Expression(inputs=[n])"]
                     + ["e[%r].setValue(%r)" % kv for kv in knobs.items()]
                     + ["n = e"])


PIK_REPLACE = [.2, .6, .4]
PIK_NO_SS = {**PIK_BLUE, "ss": 0, "screenReplace": "Hard Color",
             "screenReplaceColor": PIK_REPLACE}
PIK_MASK_INPUTS = {**PIK_INPUTS, "clips": {**PIK_INPUTS["clips"],
                                           "OutM": "mask"}}
CASES += [
    case("PIK C-blue, no screen subtraction, clip 0.2-0.8"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_NO_SS, "screenClipMin": .2,
                          "screenClipMax": .8}),
         nuke_post=_pik_refine(.2, .8, PIK_REPLACE, False), **PIK_INPUTS),
    case("PIK C-blue, no screen subtraction, outside mask"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), PIK_NO_SS),
         nuke_post=_pik_refine(0., 1., PIK_REPLACE, True), **PIK_MASK_INPUTS),
    case("PIK C-blue, no screen subtraction, clip 0.2-0.8 and outside mask"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_NO_SS, "screenClipMin": .2,
                          "screenClipMax": .8}),
         nuke_post=_pik_refine(.2, .8, PIK_REPLACE, True), **PIK_MASK_INPUTS),
]

# ------------------------------------------------------------------ Roto
# A Roto shape on [8, 24) x [8, 24) (exact pixel coverage); the OFX Roto
# input is the "rect" image. Nuke's knob default output is alpha
# (knobdefaults.py; the built-in default is rgba): the harness applies it
# too, and it is pinned so that the cases state it. Nuke's Clip To default
# is format; Roto's is No Clip (Natron's RotoPaint uses it internally):
# Format is set explicitly.
def _roto_shape(x2, y2):
    return "\n".join([
        "import nuke.rotopaint as rp",
        "shape = rp.Shape(n['curves'])",
        "for px, py in ((8, 8), (%d, 8), (%d, %d), (8, %d)):" % (x2, x2, y2,
                                                                  y2),
        "    shape.append([px, py])",
        "n['curves'].rootLayer.append(shape)"])


ROTO = {"nuke_inputs": ["Aa01"], "clips": {"Source": "Aa01", "Roto": "rect"},
        "nuke_post": _roto_shape(24, 24), "channels": "rgba"}
ROTO_BOX = {**ROTO, "nuke_inputs": ["Aa01_box"],
            "clips": {"Source": "Aa01_box", "Roto": "rect"}}
# A shape beyond the 32x32 format, up to (40, 40), compared up to 48.
ROTO_BEYOND = {**ROTO, "clips": {"Source": "Aa01", "Roto": "rect_beyond"},
               "nuke_post": _roto_shape(40, 40), "region": (0, 0, 48, 48)}
ROTO_FORMAT = {"clipType": "Format"}
CASES += [
    case("Roto defaults, clip to format", ("Roto", {"output": "alpha"}),
         (ofx_id("RotoPlugin"), ROTO_FORMAT), **ROTO),
    case("Roto output rgba", ("Roto", {"output": "rgba"}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "NatronOfxParamProcessR": 1,
                                 "NatronOfxParamProcessG": 1,
                                 "NatronOfxParamProcessB": 1}), **ROTO),
    case("Roto premultiply rgb",
         ("Roto", {"output": "alpha", "premultiply": "rgb"}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "premultiply": 1}), **ROTO),
    case("Roto replace", ("Roto", {"output": "alpha", "replace": True}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "replace": 1}), **ROTO),
    case("Roto premultiply rgb and replace",
         ("Roto", {"output": "alpha", "premultiply": "rgb",
                   "replace": True}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "premultiply": 1,
                                 "replace": 1}), **ROTO),
    # Format and No Clip differ beyond the format.
    case("Roto clip to format, shape beyond the format",
         ("Roto", {"output": "alpha"}),
         (ofx_id("RotoPlugin"), ROTO_FORMAT), **ROTO_BEYOND),
    case("Roto clip to bbox, Source in a box",
         ("Roto", {"output": "alpha", "cliptype": "bbox"}),
         (ofx_id("RotoPlugin"), {"clipType": "BBox"}), **ROTO_BOX),
    case("Roto clip to intersect bbox+format, Source in a box",
         ("Roto", {"output": "alpha", "cliptype": "intersect bbox+format"}),
         (ofx_id("RotoPlugin"), {"clipType": "Intersect BBox+Format"}),
         **ROTO_BOX),
    case("Roto no clip, Source in a box",
         ("Roto", {"output": "alpha", "cliptype": "none"}),
         (ofx_id("RotoPlugin"), {"clipType": "No Clip"}), **ROTO_BOX),
]

# ------------------------------------------------------------ Generators
# Compared over the PAL project, one pixel in 8x8. Nuke positions are in
# pixels, OFX ones canonical.
GEN = {"region": "project", "channels": "rgba"}
# ColorWheel's area (#287), the reference node's and ours: fill format off
# and an area, Extent = Size with the same rectangle (canonical in x).
_COLORWHEEL_AREA = (
    ("ColorWheel", {"fillFormat": False, "area": [100, 100, 600, 476]}),
    (ofx_id("ColorWheel"), {"extent": "Size", "bottomLeft": [cx(100), 100],
                            "size": [cx(500), 376]}))
CASES += [
    # Nuke's channels rgb leaves alpha out, and Nuke treats it as 0. Constant
    # keeps RGBA output with default alpha 0, which gives the same result
    # downstream in every host, also in those that fill alpha 1 when they
    # convert RGB images to RGBA (Natron).
    case("Constant defaults", ("Constant", {}),
         (ofx_id("ConstantPlugin"), {}), **GEN),
    # With the default channels, Nuke ignores the colour's alpha, while the
    # RGBA output has it: compare rgb only. The next case sets our alpha to 0
    # and compares rgba.
    case("Constant (0.25, -0.5, 1.5, 0.75), default channels",
         ("Constant", {"color": [.25, -.5, 1.5, .75]}),
         (ofx_id("ConstantPlugin"), {"color": [.25, -.5, 1.5, .75]}),
         **dict(GEN, channels="rgb")),
    # Nuke drops the colour's 0.75 alpha; our colour with alpha 0 matches it.
    case("Constant (0.25, -0.5, 1.5, 0.75), default channels, our alpha 0",
         ("Constant", {"color": [.25, -.5, 1.5, .75]}),
         (ofx_id("ConstantPlugin"), {"color": [.25, -.5, 1.5, 0.]}), **GEN),
    case("Constant rgba (0.25, -0.5, 1.5, 0.75)",
         ("Constant", {"channels": "rgba", "color": [.25, -.5, 1.5, .75]}),
         (ofx_id("ConstantPlugin"), {"color": [.25, -.5, 1.5, .75]}), **GEN),
    # With channels alpha, the colour knob has one value, the alpha.
    case("Constant alpha 0.75",
         ("Constant", {"channels": "alpha", "color": .75}),
         (ofx_id("ConstantPlugin"), {"outputComponents": "Alpha",
                                     "color": [.25, -.5, 1.5, .75]}), **GEN),
    case("ColorBars defaults", ("ColorBars", {}), (ofx_id("ColorBars"), {}),
         **GEN),
    case("ColorBars PAL", ("ColorBars", {"PAL": True}),
         (ofx_id("ColorBars"), {"PAL": 1}), **GEN),
    case("ColorBars intensity 1", ("ColorBars", {"barintensity": 1.}),
         (ofx_id("ColorBars"), {"barIntensity": 1.}), **GEN),
    case("ColorBars PAL, intensity 0.75",
         ("ColorBars", {"PAL": True, "barintensity": .75}),
         (ofx_id("ColorBars"), {"PAL": 1, "barIntensity": .75}), **GEN),
    # Inside the disc (its anti-aliased edge differs, see the whole disc
    # cases). With the knob defaults, both gammas are 0.45.
    case("ColorWheel defaults", ("ColorWheel", {}),
         (ofx_id("ColorWheel"), {}),
         **dict(GEN, region=(232, 160, 488, 416, 8), tolerance=5e-3)),
    # Inside the disc too.
    case("ColorWheel gamma 1", ("ColorWheel", {"gamma": 1.}),
         (ofx_id("ColorWheel"), {"gamma": 1.}),
         **dict(GEN, region=(232, 160, 488, 416, 8), tolerance=5e-3)),
    # Inside the disc too.
    case("ColorWheel gamma 0.45", ("ColorWheel", {"gamma": .45}),
         (ofx_id("ColorWheel"), {"gamma": .45}),
         **dict(GEN, region=(232, 160, 488, 416, 8), tolerance=5e-3)),
    case("ColorWheel defaults, whole disc", ("ColorWheel", {}),
         (ofx_id("ColorWheel"), {}), **dict(GEN, tolerance=5e-3)),
    case("ColorWheel gamma 1, whole disc", ("ColorWheel", {"gamma": 1.}),
         (ofx_id("ColorWheel"), {"gamma": 1.}), **dict(GEN, tolerance=5e-3)),
    # The area (_COLORWHEEL_AREA): inside the disc, then the whole project
    # (black outside the area; the disc edge differs, as in the whole disc
    # cases).
    case("ColorWheel area 100,100-600,476",
         *_COLORWHEEL_AREA,
         **dict(GEN, region=(248, 192, 448, 384, 8), tolerance=5e-3)),
    # Outside the area, both are black and transparent: left of it, and
    # above it.
] + [
    case("ColorWheel area 100,100-600,476, outside %s" % _where,
         *_COLORWHEEL_AREA,
         **dict(GEN, region=_region, tolerance=1e-6))
    for _where, _region in (("left", (0, 0, 96, 576, 8)),
                            ("above", (0, 480, 720, 576, 8)))
] + [
    case("ColorWheel area 100,100-600,476, whole project",
         *_COLORWHEEL_AREA,
         **dict(GEN, tolerance=5e-3)),
    case("Ramp defaults", ("Ramp", {}), (ofx_id("Ramp"), {}),
         **dict(GEN, tolerance=1e-4)),
]
# CheckerBoard: every pixel around the centre and in the bottom-left
# corner (lines are thinner than the 8-pixel steps). Both box sizes are
# in square pixels (divided by the PAR in x).
CHECKER_REGIONS = {"centre": (328, 256, 392, 320), "corner": (0, 0, 64, 64)}
for _where, _region in sorted(CHECKER_REGIONS.items()):
    CASES += [
        case("CheckerBoard defaults, %s" % _where, ("CheckerBoard2", {}),
             (ofx_id("CheckerBoardPlugin"), {}), region=_region,
             channels="rgba"),
        case("CheckerBoard centerline 1, %s" % _where,
             ("CheckerBoard2", {"centerlinewidth": 1}),
             (ofx_id("CheckerBoardPlugin"), {"centerlineWidth": 1}),
             region=_region, channels="rgba"),
        case("CheckerBoard box 10, no centerline, four colours, %s" % _where,
             ("CheckerBoard2", {"boxsize": 10, "centerlinewidth": 0,
                                "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                                "color2": [0, 0, 1, 1],
                                "color3": [1, 1, 0, 1]}),
             (ofx_id("CheckerBoardPlugin"), {
                 "boxSize": [10, 10], "centerlineWidth": 0,
                 "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                 "color2": [0, 0, 1, 1], "color3": [1, 1, 0, 1]}),
             region=_region, channels="rgba"),
    ]
    CASES += [
        # The boxes (45x48 pixels) tile each half of the frame an even
        # number of times, so a grid from the bottom-left corner is the same
        # as from the centre.
        case("CheckerBoard box 48, four colours, grid origin %s, %s"
             % (_origin_name, _where),
             ("CheckerBoard2", {"boxsize": 48, "centerlinewidth": 0,
                                "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                                "color2": [0, 0, 1, 1],
                                "color3": [1, 1, 0, 1]}),
             (ofx_id("CheckerBoardPlugin"), {
                 "boxSize": [48, 48], "centerlineWidth": 0,
                 "gridOrigin": _origin,
                 "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                 "color2": [0, 0, 1, 1], "color3": [1, 1, 0, 1]}),
             region=_region, channels="rgba")
        for _origin, _origin_name in ((0, "centre"), (1, "bottom left"))
    ]
for _nuke_type, _ofx_type in (("linear", "Linear"), ("plinear", "PLinear"),
                              ("smooth0", "Ease-in"), ("smooth1", "Ease-out"),
                              ("smooth", "Smooth")):
    CASES.append(case(
        "Ramp %s, horizontal" % _nuke_type,
        ("Ramp", {"type": _nuke_type, "p0": [100, 288], "p1": [600, 288]}),
        (ofx_id("Ramp"), {"type": _ofx_type, "point0": [cx(100), 288],
                          "point1": [cx(600), 288]}),
        **dict(GEN, tolerance=1e-4)))
CASES += [
    case("Radial area 100,100-600,476 softness 1",
         ("Radial", {"area": [100, 100, 600, 476]}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376]}),
         **dict(GEN, tolerance=1e-4)),
    case("Radial softness 0.3, plinear",
         ("Radial", {"area": [100, 100, 600, 476], "softness": .3,
                     "plinear": True}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376], "softness": .3,
                             "plinear": 1}),
         **dict(GEN, tolerance=1e-4)),
    case("Rectangle area 100,100-600,476",
         ("Rectangle", {"area": [100, 100, 600, 476]}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(100), 100],
                                "size": [cx(500), 376]}),
         **dict(GEN, tolerance=1e-4)),
    # Softness is canonical: 40 is 37.5 pixels in x.
    case("Rectangle softness 40",
         ("Rectangle", {"area": [100, 100, 600, 476], "softness": 40}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(100), 100],
                                "size": [cx(500), 376], "softness": 40}),
         **dict(GEN, tolerance=1e-4)),
]
# Radial and Rectangle 3 (#288): Smooth, the default Falloff, is the curve
# of the reference (the cases above). Below: a tiny Softness, and the RoD.
CASES += [
    case("Radial softness 0.001",
         ("Radial", {"area": [100, 100, 600, 476], "softness": .001}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376], "softness": .001}),
         **dict(GEN, tolerance=1e-4)),
    # Over a connected input (#533), as the Rectangle case below.
    case("Radial area 16,0-32,24 over the input, RoD",
         ("Radial", {"area": [16, 0, 32, 24]}),
         (ofx_id("Radial"), {"bottomLeft": [cx(16), 0],
                             "size": [cx(16), 24]}),
         input="checker", compare="rod", channels="rgba", tolerance=1e-6),
    # Over a connected input (#533): the RoD is the input's, with no border where the area reaches its edges (right
    # and bottom; the input is the format, and the reference crops to the format by default).
    case("Rectangle area 16,0-32,24 over the input, RoD",
         ("Rectangle", {"area": [16, 0, 32, 24]}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(16), 0],
                                "size": [cx(16), 24]}),
         input="checker", compare="rod", channels="rgba", tolerance=1e-6),
]
# ------------------------------------------------------------- Transform
TRANSFORM = ofx_id("TransformPlugin")
CENTRE = {"nuke": [16, 16], "ofx": [cx(16), 16]}
# Downscale Filtering Rows filters along the output rows, then across them,
# and reads the kernels from tables of 64 entries per pixel, as the reference
# does (https://github.com/NatronGitHub/openfx-supportext/pull/349). The
# cases that differ with Exact (the default) for that reason use it.
ROWS = {"downscaleFiltering": "Rows"}
CASES += [
    case("Transform defaults", ("Transform", {"center": CENTRE["nuke"]}),
         (TRANSFORM, {"center": CENTRE["ofx"]}), input="checker",
         channels="rgba"),
    case("Transform translate 3,-2 impulse",
         ("Transform", {"translate": [3, -2], "filter": "impulse"}),
         (TRANSFORM, {"translate": [cx(3), -2], "filter": "Impulse"}),
         input="checker", channels="rgba"),
    case("Transform translate 0.5,0.25 cubic, edges",
         ("Transform", {"translate": [.5, .25]}),
         (TRANSFORM, {"translate": [cx(.5), .25]}), input="ramp",
         channels="rgba", tolerance=1e-3),
]
# Geometry: a linear ramp, which every filter reproduces, away from the
# edges (outside the RoD, openfx-misc filters against black; the reference
# repeats the edge pixels).
INNER = (5, 5, 27, 27)
for _name, _nuke, _ofx in (
        ("translate 0.5,0.25", {"translate": [.5, .25]},
         {"translate": [cx(.5), .25]}),
        ("rotate 30", {"rotate": 30}, dict(ROWS, rotate=30)),
        ("scale 1.5,0.8", {"scale": [1.5, .8]}, {"scale": [1.5, .8]}),
        ("skewX 0.3", {"skewX": .3}, {"skewX": .3}),
        ("skewY 0.3", {"skewY": .3}, {"skewY": .3}),
        ("translate, scale, skew, rotate (order)",
         {"translate": [3, -2], "scale": [1.5, .8], "skewX": .3,
          "rotate": 30},
         dict(ROWS, translate=[cx(3), -2], scale=[1.5, .8], skewX=.3,
              rotate=30))):
    CASES.append(case(
        "Transform %s" % _name,
        ("Transform", dict(_nuke, center=CENTRE["nuke"])),
        (TRANSFORM, dict(_ofx, center=CENTRE["ofx"])), input="ramp",
        region=INNER, channels="rgba", tolerance=1e-3))
# Quarter turns about the centre with Impulse (#473): the rotations are
# exact (https://github.com/NatronGitHub/openfx-supportext/issues/296). By
# 180 degrees, each output pixel is exactly a source pixel, as in the
# reference; by 90, the non-square pixels put some samples exactly on a
# source pixel edge, which is taken as on the edge: this matches the
# tests/nuke reference renders (#492).
for _angle in (90, 180):
    CASES.append(case(
        "Transform rotate %d impulse (exact quarter turn)" % _angle,
        ("Transform", {"rotate": _angle, "center": CENTRE["nuke"],
                       "filter": "impulse"}),
        (TRANSFORM, {"rotate": _angle, "center": CENTRE["ofx"],
                     "filter": "Impulse"}),
        input="ramp", channels="rgba", tolerance=0.))
# Filters: a translation by a fraction of a pixel of the checker (no
# minification), away from the edges: 0.3,0.6 and 0.3125,0.59375 (20/64 and
# 38/64: sample phases that are multiples of 1/64 pixel). The reference
# reads its kernels at phases rounded to 1/64 pixel: the impulse responses of
# Transform cubic, translated by k/80 pixel and scaled by 0.4 or 0.7 about
# several centres, match that model to 4e-8. Exact samples the kernel at the
# exact phase and widens it by the exact scale, as a brute-force filter does
# (maintainer's decision, 2026-12-05), so off that grid it differs by design
# (0.005-0.016 on these translations). On the grid it matches, except for
# Mitchell (the reference's table is the cubic of B = C = 0.33, which Rows no
# longer copies: it uses 1/3, a documented difference) and the sinc filters
# (their tables are corrected so that entries one pixel apart sum to 1),
# which Rows reproduces (SupportExt/doc/filtering.md). Rows is used off the
# grid, and on it for those four filters.
for _nuke_filter, _ofx_filter in (("linear", "Bilinear"), ("cubic", "Cubic"),
                                  ("Keys", "Keys"), ("Simon", "Simon"),
                                  ("Rifman", "Rifman"),
                                  ("Mitchell", "Mitchell"),
                                  ("Parzen", "Parzen"), ("notch", "Notch"),
                                  ("Lanczos4", "Lanczos4"),
                                  ("Lanczos6", "Lanczos6"),
                                  ("Sinc4", "Sinc4")):
    for _t in ((.3, .6), (.3125, .59375)):
        CASES.append(case(
            "Transform filter %s, translate %g,%g" % ((_ofx_filter,) + _t),
            ("Transform", {"translate": list(_t), "filter": _nuke_filter}),
            (TRANSFORM, dict(
                ROWS if _t == (.3, .6) or _ofx_filter in (
                    "Mitchell", "Lanczos4", "Lanczos6", "Sinc4") else {},
                translate=[cx(_t[0]), _t[1]], filter=_ofx_filter)),
            input="checker", region=INNER, channels="rgba", tolerance=1e-3))
# Clamp in version 2 sets the negative values to 0 and keeps the overshoot
# above 1 of a sharp filter (#571): Rifman rings on both sides of the
# checker's edges, whose red and green also go below 0. With Downscale
# Filtering Rows, which also sets to 0 the negative results of its first
# pass, it matches the reference; with the default, Exact, only the negative
# output values are set to 0
# (DOCUMENTED, https://github.com/NatronGitHub/openfx-supportext/issues/402).
for _plugin, _kwargs in (
        ("Transform", {}),
        # its Mask clip is mandatory in hostDemo's general context
        ("TransformMasked", dict(clips={"Source": "checker",
                                        "Mask": "white"}))):
    for _suffix, _downscale in ((", Rows", ROWS), (" (Exact)", {})):
        CASES.append(case(
            "%s filter Rifman, translate 0.3125,0.59375, clamp%s"
            % (_plugin, _suffix),
            (_plugin, {"translate": [.3125, .59375], "filter": "Rifman",
                       "clamp": True}),
            (ofx_id(_plugin + "Plugin"), dict(
                _downscale, translate=[cx(.3125), .59375], filter="Rifman",
                clamp=1)),
            input="checker", region=INNER, channels="rgba", tolerance=1e-3,
            **_kwargs))
CASES.append(case(
    "Transform cubic, scale 0.5 (minification)",
    ("Transform", {"scale": .5, "center": CENTRE["nuke"]}),
    (TRANSFORM, {"scale": [.5, .5], "center": CENTRE["ofx"]}),
    input="checker", region=(9, 9, 23, 23), channels="rgba",
    tolerance=1e-3))
# Minification: Downscale Filtering (Exact by default, #270) widens the
# kernel by the scale-down factor; with Off, the kernel is sampled at its
# unscaled size and a hard-edged image aliases.
_MINIFY = dict(input="checker", region=(9, 9, 23, 23), channels="rgba",
               tolerance=1e-3)
# The scales 0.375,0.6875 and 1.6,0.8125 make the kernel scale and the
# sample phases in output pixels (the source phase times the kernel scale)
# multiples of 1/64, where Exact matches the reference; 0.4,0.7 and 1.5,0.8
# do not (Exact differs by 0.022 and 0.014, see the filters above), and use
# Rows.
# At the scale 0.375 about x = 16, the image covers pixels 10-21: pixel 9 is
# outside our RoD (black, as at the other RoD edges, see INNER), and the
# kernel of pixels 10 and 21 reaches past that edge, so that case compares
# pixels 11-20.
for _name, _nuke, _ofx, _region in (
        ("scale 0.4,0.7", {"scale": [.4, .7]}, dict(ROWS, scale=[.4, .7]),
         None),
        ("scale 1.5,0.8", {"scale": [1.5, .8]}, dict(ROWS, scale=[1.5, .8]),
         None),
        ("scale 0.375,0.6875", {"scale": [.375, .6875]},
         {"scale": [.375, .6875]}, (11, 9, 21, 23)),
        ("scale 1.6,0.8125", {"scale": [1.6, .8125]},
         {"scale": [1.6, .8125]}, None),
        ("Lanczos4 scale 0.5", {"scale": .5, "filter": "Lanczos4"},
         dict(ROWS, scale=[.5, .5], filter="Lanczos4"), None),
        ("Mitchell scale 0.5", {"scale": .5, "filter": "Mitchell"},
         {"scale": [.5, .5], "filter": "Mitchell"}, None)):
    CASES.append(case(
        "Transform %s, checker (minification)" % _name,
        ("Transform", dict(_nuke, center=CENTRE["nuke"])),
        (TRANSFORM, dict(_ofx, center=CENTRE["ofx"])),
        **dict(_MINIFY, region=_region or _MINIFY["region"])))
# A shear on a hard-edged image (Downscale Filtering widens the kernel,
# see DOCUMENTED).
CASES.append(case(
    "Transform skewX 1, checker",
    ("Transform", {"skewX": 1, "center": CENTRE["nuke"]}),
    (TRANSFORM, {"skewX": 1, "center": CENTRE["ofx"]}), **_MINIFY))
# The same shears with the other Downscale Filtering options: Supersampling
# and Rows match the reference; Feline, which filters them
# along the directions they stretch and shrink the image
# (NatronGitHub/openfx-supportext#292), differs by design (DOCUMENTED).
for _name, _knobs, _kwargs in (
        ("skewX 0.3", {"skewX": .3},
         dict(input="ramp", region=INNER, channels="rgba", tolerance=1e-3)),
        ("skewY 0.3", {"skewY": .3},
         dict(input="ramp", region=INNER, channels="rgba", tolerance=1e-3)),
        ("skewX 1, checker", {"skewX": 1}, _MINIFY)):
    for _option in ("Supersampling", "Feline", "Rows"):
        CASES.append(case(
            "Transform %s, %s" % (_name, _option),
            ("Transform", dict(_knobs, center=CENTRE["nuke"])),
            (TRANSFORM, dict(_knobs, center=CENTRE["ofx"],
                             downscaleFiltering=_option)), **_kwargs))
CASES += [
    # a perspective that shrinks the image
    case("CornerPin2D shrink, checker",
         ("CornerPin2D", {"from1": [0, 0], "from2": [32, 0],
                          "from3": [32, 32], "from4": [0, 32],
                          "to1": [8, 9], "to2": [22, 8], "to3": [24, 23],
                          "to4": [9, 21]}),
         (ofx_id("CornerPinPlugin"), dict(
             ROWS, from1=[0, 0], from2=[cx(32), 0], from3=[cx(32), 32],
             from4=[0, 32], to1=[cx(8), 9], to2=[cx(22), 8],
             to3=[cx(24), 23], to4=[cx(9), 21])),
         input="checker", region=(10, 10, 21, 20), channels="rgba",
         tolerance=1e-3),
    case("Card3D scale 0.5",
         ("Card3D", {"scaling": [.5, .5, 1]}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardScaling": [.5, .5, 1]}),
         **_MINIFY),
]
CASES += [
    case("TransformMasked translate 3,-2 with a mask",
         ("TransformMasked", dict(MASKED, translate=[3, -2],
                                  filter="impulse")),
         (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                            "filter": "Impulse"}),
         nuke_inputs=["checker", "mask"],
         clips={"Source": "checker", "Mask": "mask"}, channels="rgba"),
    case("TransformMasked translate 3,-2 fringe on a mask",
         ("TransformMasked", dict(MASKED, translate=[3, -2],
                                  filter="impulse", fringe=True)),
         (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                            "filter": "Impulse",
                                            "maskFringe": 1}),
         nuke_inputs=["checker", "mask"],
         clips={"Source": "checker", "Mask": "mask"}, channels="rgba"),
    # version 2 scales down with Exact by default, as Transform 2
    case("TransformMasked scale 0.5 with a mask (minification)",
         ("TransformMasked", dict(MASKED, scale=.5, center=CENTRE["nuke"])),
         (ofx_id("TransformMaskedPlugin"), {"scale": [.5, .5],
                                            "center": CENTRE["ofx"]}),
         nuke_inputs=["checker", "mask"],
         clips={"Source": "checker", "Mask": "mask"}, region=(9, 9, 23, 23),
         channels="rgba", tolerance=1e-3),
]
# Version 2 weights the transformed image by mask x Mix clamped to [0, 1], at
# every Mix (#573): a mask from -1 to 3 transforms nothing where mask x Mix
# is 0 or less, and fully where it is 1 or more.
for _mix in (1, .5, 1.5):
    CASES.append(case(
        "TransformMasked translate 3,-2 on a mask -1 to 3, mix %g" % _mix,
        ("TransformMasked", dict(MASKED, translate=[3, -2], filter="impulse",
                                 mix=_mix)),
        (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                           "filter": "Impulse",
                                           "mix": _mix}),
        nuke_inputs=["checker", "mask_wide"],
        clips={"Source": "checker", "Mask": "mask_wide"}, channels="rgba"))
CASES += [
    # the channels that are not transformed are the source's (#271)
    case("TransformMasked translate 3,-2, channels rgb",
         ("TransformMasked", {"translate": [3, -2], "filter": "impulse",
                              "channels": "rgb"}),
         (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                            "filter": "Impulse",
                                            "NatronOfxParamProcessA": 0}),
         input="ramp", clips={"Source": "ramp", "Mask": "white"},
         channels="rgba"),
    case("CornerPin2D four pins",
         ("CornerPin2D", {"from1": [0, 0], "from2": [32, 0],
                          "from3": [32, 32], "from4": [0, 32],
                          "to1": [2, 1], "to2": [30, 3], "to3": [29, 31],
                          "to4": [1, 30]}),
         (ofx_id("CornerPinPlugin"), {
             "from1": [0, 0], "from2": [cx(32), 0], "from3": [cx(32), 32],
             "from4": [0, 32], "to1": [cx(2), 1], "to2": [cx(30), 3],
             "to3": [cx(29), 31], "to4": [cx(1), 30]}),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
]
# Two pins, geometry only: a rotation by 90 degrees of the pixel grid, with
# Impulse (pixel centres map to pixel centres): the similarity is computed
# on the pixel grid, as the reference.
_TWO_PINS_90 = {"enable3": False, "enable4": False,
                "from1": [0, 0], "from2": [32, 0],
                "to1": [32, 0], "to2": [32, 32]}
_TWO_PINS_90_OFX = {"enable3": 0, "enable4": 0, "filter": "Impulse",
                    "from1": [0, 0], "from2": [cx(32), 0],
                    "to1": [cx(32), 0], "to2": [cx(32), 32]}
CASES += [
    case("CornerPin2D two pins rotate 90 impulse",
         ("CornerPin2D", dict(_TWO_PINS_90, filter="impulse")),
         (ofx_id("CornerPinPlugin"), _TWO_PINS_90_OFX),
         input="ramp", channels="rgba"),
]
for _pins in (1, 2, 3):
    _enables = {"enable%d" % i: i <= _pins for i in range(1, 5)}
    CASES.append(case(
        "CornerPin2D %d pin(s) enabled" % _pins,
        ("CornerPin2D", dict(_enables, **{
            "from1": [0, 0], "from2": [32, 0], "from3": [32, 32],
            "from4": [0, 32], "to1": [2, 1], "to2": [30, 3],
            "to3": [29, 31], "to4": [1, 30]})),
        (ofx_id("CornerPinPlugin"), dict(
            {k: int(v) for k, v in _enables.items()}, **{
                "from1": [0, 0], "from2": [cx(32), 0], "from3": [cx(32), 32],
                "from4": [0, 32], "to1": [cx(2), 1], "to2": [cx(30), 3],
                "to3": [cx(29), 31], "to4": [cx(1), 30]})),
        input="ramp", region=INNER, channels="rgba", tolerance=1e-3))


def _stmap_inputs(source, uv, ofx_uv=None):
    """Returns the STMap inputs of a case, with RGBA compared.

    Args:
      source: the Source image, of both nodes.
      uv: the UV image of the reference node, and of ours unless ofx_uv.
      ofx_uv: another UV image for ours.

    Returns:
      The "nuke_inputs", "clips" and "channels" entries of the case.
    """
    return {"nuke_inputs": [source, uv],
            "clips": {"Source": source, "UV": ofx_uv or uv},
            "channels": "rgba"}


def _idistort_inputs(uv, ofx_uv=None):
    """Returns the IDistort inputs of a case, with RGBA compared.

    The reference node reads UV from its only image input (its second input
    is the mask), so the UV image is our Source too.

    Args:
      uv: the image input of the reference node, and our Source and UV
        (unless ofx_uv).
      ofx_uv: another UV image for ours.

    Returns:
      The "nuke_inputs", "clips" and "channels" entries of the case.
    """
    return {"nuke_inputs": [uv],
            "clips": {"Source": uv, "UV": ofx_uv or uv},
            "channels": "rgba"}


CASES += [
    case("Crop 8,8-24,20 defaults",
         ("Crop", {"box": [8, 8, 24, 20]}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(8), 8],
                                 "size": [cx(16), 12]}),
         input="ramp", channels="rgba"),
    case("Crop 8,8-24,20, edges seen downstream",
         ("Crop", {"box": [8, 8, 24, 20]}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(8), 8],
                                 "size": [cx(16), 12]}),
         input="ramp", channels="rgba", nuke_edges=True),
    # Softness is canonical: 4 is 3.75 pixels in x.
    case("Crop softness 4", ("Crop", {"box": [4, 4, 28, 28], "softness": 4}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 4}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Crop softness 8", ("Crop", {"box": [4, 4, 28, 28], "softness": 8}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 8}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Crop softness 1", ("Crop", {"box": [4, 4, 28, 28], "softness": 1}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 1}),
         input="ramp", channels="rgba", tolerance=1e-3),
    # Fractional edges: the fade starts half a pixel outside the box.
    case("Crop 4.3,4.7-27.6,27.2 softness 4",
         ("Crop", {"box": [4.3, 4.7, 27.6, 27.2], "softness": 4}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4.3), 4.7],
                                 "size": [cx(23.3), 22.5], "softness": 4}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Crop softness 4, no black outside",
         ("Crop", {"box": [4, 4, 28, 28], "softness": 4, "crop": False}),
         (ofx_id("CropPlugin"), {"bottomLeft": [cx(4), 4],
                                 "size": [cx(24), 24], "softness": 4,
                                 "blackOutside": 0}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Reformat scale 0.5 defaults",
         ("Reformat", {"type": "scale", "scale": .5}),
         (ofx_id("Reformat"), {"reformatType": "Scale",
                               "reformatScale": [.5, .5]}),
         input="checker", channels="rgba", tolerance=1e-3),
    case("Reformat scale 0.5, black outside",
         ("Reformat", {"type": "scale", "scale": .5, "black_outside": True}),
         (ofx_id("Reformat"), {"reformatType": "Scale",
                               "reformatScale": [.5, .5],
                               "black_outside": 1}),
         input="checker", channels="rgba", tolerance=1e-3),
    case("Reformat scale 0.5 impulse",
         ("Reformat", {"type": "scale", "scale": .5, "filter": "impulse"}),
         (ofx_id("Reformat"), {"reformatType": "Scale",
                               "reformatScale": [.5, .5],
                               "filter": "Impulse"}),
         input="checker", channels="rgba", tolerance=1e-3),
    case("Reformat to box 20x12 fit, box PAR = PAR",
         ("Reformat", {"type": "to box", "box_width": 20, "box_height": 12,
                       "box_fixed": True, "resize": "fit",
                       "box_pixel_aspect": PAR}),
         (ofx_id("Reformat"), {"reformatType": "To Box",
                               "boxSize": [20, 12], "boxFixed": 1,
                               "boxPar": PAR, "resize": "Fit"}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("Reformat to box 20x12 fit, reference black outside",
         ("Reformat", {"type": "to box", "box_width": 20, "box_height": 12,
                       "box_fixed": True, "resize": "fit",
                       "box_pixel_aspect": PAR, "black_outside": True}),
         (ofx_id("Reformat"), {"reformatType": "To Box",
                               "boxSize": [20, 12], "boxFixed": 1,
                               "boxPar": PAR, "resize": "Fit"}),
         input="ramp", channels="rgba", tolerance=1e-3),
    case("AdjBBox defaults (AdjustRoD)", ("AdjBBox", {}),
         (ofx_id("AdjustRoDPlugin"), {}), input="ramp", channels="rgba",
         region=(0, 0, 64, 64), nuke_edges=False),
    # Shrinking: whole pixels, truncated toward zero (-4 / PAR: 3 in x).
    case("AdjBBox -4 (AdjustRoD -4)", ("AdjBBox", {"numpixels": -4}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [-4, -4]}),
         input="ramp", channels="rgba", nuke_edges=False),
    case("AdjBBox -16 (AdjustRoD -16)", ("AdjBBox", {"numpixels": -16}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [-16, -16]}),
         input="ramp", channels="rgba", nuke_edges=False),
    case("AdjBBox -5.6 (AdjustRoD -5.6)", ("AdjBBox", {"numpixels": -5.6}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [-5.6, -5.6]}),
         input="ramp", channels="rgba", nuke_edges=False),
    # Both amounts are in square pixels: 16 / (768 / 720) = 15 pixels in
    # x; the renders differ by one column there, which x < 26 avoids.
    case("AdjBBox 16, AdjustRoD 16 (both divided by the PAR in x)",
         ("AdjBBox", {"numpixels": 16}),
         (ofx_id("AdjustRoDPlugin"), {"addPixels": [16, 16]}),
         input="element", channels="rgba", region=(0, 0, 26, 32)),
    case("Position 3,-2", ("Position", {"translate": [3, -2]}),
         (ofx_id("Position"), {"translate": [cx(3), -2]}), input="ramp",
         channels="rgba"),
    case("Position 3,4 on an element, edges seen downstream",
         ("Position", {"translate": [3, 4]}),
         (ofx_id("Position"), {"translate": [cx(3), 4]}), input="element",
         channels="rgba", nuke_edges=True),
    case("Mirror2 flip", ("Mirror2", {"flip": True}),
         (ofx_id("Mirror"), {"flip": 1}), input="ramp", channels="rgba"),
    case("Mirror2 flop", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="ramp", channels="rgba"),
    case("Mirror2 flop on an element (axis)", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="element", channels="rgba",
         known=318, twin=twin(445, 1.4)),
    # Mirror Around Format (#301) is not compared: hostDemo gives a file input (the element) the format of its
    # box, so that the format and the RoD are the same.
    case("Card3D defaults", ("Card3D", {}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32]}),
         input="checker", channels="rgba", tolerance=1e-3),
    # quarter turns (#473): Card3D's rotations are exact at multiples of 90
    # degrees (the 90-degree pixel-edge tie: #492)
    case("Card3D rotate z 90 impulse (exact quarter turn)",
         ("Card3D", {"rotate": [0, 0, 90], "filter": "impulse"}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardRotate": [0, 0, 90], "filter": "Impulse"}),
         input="ramp", channels="rgba", tolerance=0.),
    case("Card3D rotate z 180 impulse (exact quarter turn)",
         ("Card3D", {"rotate": [0, 0, 180], "filter": "impulse"}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardRotate": [0, 0, 180], "filter": "Impulse"}),
         input="ramp", channels="rgba", tolerance=0.),
    case("Card3D rotate z 30",
         ("Card3D", {"rotate": [0, 0, 30]}),
         (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                                 cardRotate=[0, 0, 30])),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
    case("Card3D rotate y 20, z 30",
         ("Card3D", {"rotate": [0, 20, 30]}),
         (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                                 cardRotate=[0, 20, 30])),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
    case("Card3D skew x 20, rotate z 30",
         ("Card3D", {"skew": [20, 0, 0], "rotate": [0, 0, 30]}),
         (ofx_id("Card3D"), dict(ROWS, format="Size", size=[cx(32), 32],
                                 cardSkew=[20, 0, 0], cardRotate=[0, 0, 30])),
         input="ramp", region=INNER, channels="rgba", tolerance=1e-3),
    # the card's depth (#436): Translate Z -2 and -1.6 scale the card by 0.5
    # and 0.625 (on the 1/64 grid of the Transform minification cases)
    case("Card3D translate z -2 (depth)",
         ("Card3D", {"translate": [0, 0, -2]}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardTranslate": [0, 0, -2]}),
         **_MINIFY),
    case("Card3D translate z -1.6 (depth)",
         ("Card3D", {"translate": [0, 0, -1.6]}),
         (ofx_id("Card3D"), {"format": "Size", "size": [cx(32), 32],
                             "cardTranslate": [0, 0, -1.6]}),
         **_MINIFY),
    # IDistort and STMap: 2e-3, as the reference rounds the sample positions and the kernel arguments to
    # 1/64 steps, which ours keep exact; one 1/64 step where the Cubic filter is steepest (midway between two
    # pixels: 1.5 times the ramp's 1/16 per pixel) is 3/2048 = 1.46e-3 (no bit-exact parity: maintainer, 2026-12-10).
    # Where a blur or a minification stretches the kernel, the rounding of each tap's argument adds up, and the
    # reference also rounds the kernel's scale 1/w to m/64 for widths up to 64/3 (a relative width error of up
    # to w/128, which ours keeps exact): 3e-3 to 8e-3 on the UV ramp (measured: 2.15e-3 to 7.1e-3), and 2e-2 on
    # a checker (measured: 1.81e-2, about 1.5% of its contrast)
    case("IDistort uv = rgb",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv = rgb, uv scale 2, impulse",
         ("IDistort", {"uv": "rgb", "uv_scale": 2, "filter": "impulse"}),
         (ofx_id("IDistort"), {"uvScale": [2, 2], "filter": "Impulse"}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    # values outside the sliders: a large UV offset (most samples far outside the source)
    case("IDistort uv offset -10",
         ("IDistort", {"uv": "rgb", "uv_offset": -10}),
         (ofx_id("IDistort"), {"uvOffset": [-10, -10]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv offset 11",
         ("IDistort", {"uv": "rgb", "uv_offset": 11}),
         (ofx_id("IDistort"), {"uvOffset": [11, 11]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    # extreme minification (a footprint of 69 to 128 pixels, wider than the kernel's cap of 16): the reference
    # renders steps every second row there, ours is smooth (known, below)
    case("IDistort uv scale -1000",
         ("IDistort", {"uv": "rgb", "uv_scale": -1000}),
         (ofx_id("IDistort"), {"uvScale": [-1000, -1000]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv scale 1100",
         ("IDistort", {"uv": "rgb", "uv_scale": 1100}),
         (ofx_id("IDistort"), {"uvScale": [1100, 1100]}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort, alpha 0.5",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp_a"), tolerance=2e-3),
    case("STMap uv = rgb", ("STMap", {"uv": "rgb"}),
         (ofx_id("STMap"), {}),
         **_stmap_inputs("ramp", "stmap"), tolerance=2e-3),
    # Impulse takes the pixel that contains the position (plus a 1e-4 pixel
    # tie-break for float UV maps aimed at pixel edges, #467). x is 0.005
    # pixel before an edge, y 0.005 after one; then 0.0098 and 0.0102 pixel
    # before an edge. The reference takes the pixel at the position plus
    # 0.01 pixel (DOCUMENTED)
    case("STMap shift 0.495,0.505, impulse, checker",
         ("STMap", {"uv": "rgb", "filter": "impulse"}),
         (ofx_id("STMap"), {"filter": "Impulse"}),
         **_stmap_inputs("checker", "stmap_edge"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    case("STMap shift 0.4902,0.4898, impulse, checker",
         ("STMap", {"uv": "rgb", "filter": "impulse"}),
         (ofx_id("STMap"), {"filter": "Impulse"}),
         **_stmap_inputs("checker", "stmap_edge2"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    # Box where the map magnifies: the shift by 0.3,0.7 and the positions
    # near pixel edges above, on the checker (the reference renders Box as
    # Cubic there: DOCUMENTED)
    case("STMap shift 0.3,0.7, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap_subpixel"), region=(0, 0, 30, 30),
         tolerance=2e-3),
    case("STMap shift 0.4902,0.4898, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap_edge2"), region=(0, 0, 30, 30),
         tolerance=2e-3),
    # the zoom by 2 with a twist (magnifies); then IDistort's uvwarp with UV
    # Scale 2 (minifies), and its shear (a footprint of 1.0078 pixel, within
    # the 1 + 1/127 that counts as one pixel, so it magnifies). Box is the mean over the footprint (the
    # reference's Box is Cubic without a blur: DOCUMENTED)
    case("STMap uv = rgb, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap"), tolerance=2e-3),
    case("IDistort uv = rgb, uv scale 2, box (minifies)",
         ("IDistort", {"uv": "rgb", "uv_scale": 2, "filter": "box"}),
         (ofx_id("IDistort"), {"uvScale": [2, 2], "filter": "Box"}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    case("IDistort uv = rgb, box",
         ("IDistort", {"uv": "rgb", "filter": "box"}),
         (ofx_id("IDistort"), {"filter": "Box"}),
         **_idistort_inputs("uvwarp"), tolerance=2e-3),
    # where the map minifies (footprints of 1.5 and 3 pixels), the kernel
    # is stretched over the footprint (#302); the columns whose footprint
    # stays inside the image
    case("STMap minify 1.5, bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_minify15"), region=(7, 0, 25, 31),
         tolerance=2e-2),
    case("STMap minify 1.5, checker",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("checker", "stmap_minify15"), region=(7, 0, 25, 31),
         tolerance=2e-2),
    case("STMap minify 3, bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_minify3"), region=(12, 0, 21, 31),
         tolerance=2e-2),
    case("STMap minify 3, checker",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("checker", "stmap_minify3"), region=(12, 0, 21, 31),
         tolerance=2e-2),
    # UV premultiplied by alpha 0.5 (Premultiplied): the offsets are doubled
    case("IDistort, alpha 0.5, premultiplied",
         ("IDistort", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("IDistort"), {"unpremultUV": 1}),
         **_idistort_inputs("uvwarp_a"), tolerance=2e-3),
    case("STMap uv = rgb, premultiplied, alpha 0.5",
         ("STMap", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("STMap"), {"unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap_a"), tolerance=2e-3),
    case("STMap uv = rgb, premultiplied, alpha 0 on the left",
         ("STMap", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("STMap"), {"unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap_a0"), tolerance=2e-3),
    # Outside the source, STMap 3 repeats the edge pixels (Black Outside is
    # off by default), as the reference renders do: positions up to 8 pixels
    # outside, and U = V = 0 (the corner of the source), where black outside
    # took a quarter of the corner pixel.
    case("STMap uv = rgb, outside the source",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("ramp", "stmap_wide"), tolerance=2e-3),
    # Not compared: the last alpha-0 column (x = 7), where U and V jump to
    # the next column's; the reference renders there are not blurred along x,
    # and ours is (over 8.6 pixels).
    case("STMap uv = rgb, alpha 0 on the left",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("ramp", "stmap_a0"), region=(0, 0, 7, HEIGHT),
         tolerance=2e-3),
    # UV (and, for STMap, a blur) premultiplied by an alpha that is 0 on the
    # 8 left columns, then fractional, with Premultiplied off and on (on: a
    # documented difference, the tests/nuke reference renders show no effect
    # from its premultiplied knob, #470). STMap: the columns where alpha is
    # not 0 (the alpha-0 case above has the others). IDistort, with the
    # checkbox off: a documented difference too (the reference's forward
    # differences, KNOWN below).
    case("IDistort uv = rgb, alpha ramp from 0",
         ("IDistort", {"uv": "rgb"}), (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp_pa"), tolerance=2e-3),
    case("IDistort uv = rgb, premultiplied, alpha ramp from 0",
         ("IDistort", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("IDistort"), {"unpremultUV": 1}),
         **_idistort_inputs("uvwarp_pa"), tolerance=2e-3),
    case("STMap uv = rgb, blur = blue, alpha ramp from 0",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue"}),
         (ofx_id("STMap"), {"channelBlur": 2}),
         **_stmap_inputs("ramp", "stmap_pa"), region=(8, 0, WIDTH, HEIGHT),
         tolerance=4e-3),
    case("STMap uv = rgb, blur = blue, premultiplied, alpha ramp from 0",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "premultiplied": True}),
         (ofx_id("STMap"), {"channelBlur": 2, "unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap_pa"), region=(8, 0, WIDTH, HEIGHT),
         tolerance=2e-3),
    # Premultiplied on a UV pass whose alpha is 0 on the right and top (an
    # object over a transparent background), against the reference with the
    # same UV map not premultiplied: where alpha is not 0 they match. On the
    # last column and row before alpha 0, a neighbour with a zero alpha has no
    # UV (version 3); taking its UV of 0 gave a footprint as wide as the UV
    # value (a blurred edge).
    case("IDistort premultiplied, alpha 0 on the right and top",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {"unpremultUV": 1}),
         **_idistort_inputs("uvwarp", ofx_uv="uvwarp_prt"),
         region=(0, 0, 24, 24), tolerance=2e-3),
    case("STMap premultiplied, alpha 0 on the right and top",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {"unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap", ofx_uv="stmap_prt"),
         region=(0, 0, 24, 24), tolerance=2e-3),
    # Blur channel: B of uvwarp goes from 1.47 (left) to -0.47 (right)
    case("IDistort uv = rgb, blur = blue",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue"}),
         (ofx_id("IDistort"), {"channelBlur": 2}),
         **_idistort_inputs("uvwarp"), tolerance=3e-3),
    case("IDistort uv = rgb, blur = blue, blur scale 4",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4}),
         **_idistort_inputs("uvwarp"), tolerance=8e-3),
    # the whole frame: the blurred rows (B > 0 below y = 24) and the
    # unblurred rows above (the ordinary filter at the exact position)
    case("IDistort uv = rgb, blur = blue, blur scale 4, transposed, full frame",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4}),
         **_idistort_inputs("uvwarp_t"), tolerance=8e-3),
    # a radius-2 filter (Keys), whose kernels are wider: the whole frame,
    # with the blurred columns (x < 24) (#467)
    case("IDistort uv = rgb, blur = blue, blur scale 4, keys, full frame",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4,
                       "filter": "Keys"}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4,
                               "filter": "Keys"}),
         **_idistort_inputs("uvwarp"), tolerance=8e-3),
    # V flipped, on the checker: dv/dY is negative (a flipped footprint), and
    # the kernel near the first UV row reads a source that is not linear
    # in y. The reference sets du/dY to 0 on that row, and its derivatives
    # are forward differences, 0 on the last row and column: DOCUMENTED
    case("STMap uv = rgb, V flipped, blur = blue (1), blur scale 3, checker",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 3}),
         (ofx_id("STMap"), {"channelBlur": 2, "blurScale": 3}),
         **_stmap_inputs("checker", "stmap_flip"), tolerance=2e-2),
    case("STMap uv = rgb, blur = blue (1), blur scale 3",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 3}),
         (ofx_id("STMap"), {"channelBlur": 2, "blurScale": 3}),
         **_stmap_inputs("ramp", "stmap"), tolerance=4e-3),
    # LensDistortion, Nuke model: K1 and K2 are the first and second
    # radial denominator coefficients of the reference's NukeX Classic model
    # (distortionDenominator0, 1), Center its centre, Squeeze and Asymmetric
    # its anamorphic squeeze and X00, Y00 denominator coefficients (with the
    # Anamorphic lens type). Undistort is the reference's Mode when it is
    # created from the menu (nuke.nodes gives STMap, so the cases set it).
    # Redistort: tolerance 2e-3, as STMap.
    # Undistort: ours is the exact inverse of our Redistort; the reference
    # host's inversion is approximate (its tooltip: "not an exact process"),
    # and ours differs from it by up to 0.0117 and 0.0059.
    case("LensDistortion k1 0.1 (default: undistort)",
         ("LensDistortion2", {"output": "Undistort",
                              "distortionDenominator0": .1}),
         (ofx_id("LensDistortion"), {"k1": .1}),
         input="ramp", region=INNER, channels="rgba", tolerance=0.0125),
    case("LensDistortion k1 -0.1, undistort",
         ("LensDistortion2", {"output": "Undistort",
                              "distortionDenominator0": -0.1}),
         (ofx_id("LensDistortion"), {"k1": -0.1, "direction": "Undistort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=0.0065),
    case("LensDistortion k1 0.1, redistort (distort)",
         ("LensDistortion2", {"output": "Redistort",
                              "distortionDenominator0": .1}),
         (ofx_id("LensDistortion"), {"k1": .1, "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    case("LensDistortion k1 0.1, k2 0.05, center 0.1,0.2, redistort",
         ("LensDistortion2", dict(LENS_K1K2C, output="Redistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_K1K2C,
                                         direction="Distort")),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    case("LensDistortion squeeze 2, asymmetric 0.1,0.05, redistort",
         ("LensDistortion2", dict(LENS_ANAMORPHIC, output="Redistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_ANAMORPHIC,
                                         direction="Distort")),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    # A spherical lens (the default) ignores the anamorphic params (Undistort:
    # the tolerance of the first case)
    case("LensDistortion spherical lens, squeeze 2, twist 20, scale 1.5, asymmetric 0.1,0.05",
         ("LensDistortion2", {"output": "Undistort", "distortionDenominator0": .1,
                              "anamorphicSqueeze": 2, "anamorphicTwist": 20,
                              "anamorphicScale": [1.5, 1.5],
                              "distortionDenominatorX00": .1,
                              "distortionDenominatorY00": .05}),
         (ofx_id("LensDistortion"), {"k1": .1, "anamorphicSqueeze": 2, "anamorphicTwist": 20,
                                     "anamorphicScale": [1.5, 1.5],
                                     "asymmetricDistortion": [.1, .05]}),
         input="ramp", region=INNER, channels="rgba", tolerance=0.0125),
    # The STMap output mode against the reference's backward (Distort) and
    # forward (Undistort) maps, copied to red and green: the model itself,
    # without the filter. The reference's forward map is not the exact
    # inverse of its backward map (see KNOWN).
    case("LensDistortion STMap distort, k1 0.1, k2 0.05, center 0.1,0.2",
         ("LensDistortion2", dict(LENS_K1K2C, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_K1K2C, direction="Distort",
                                         outputMode="STMap")),
         nuke_post=lens_map("backward"),
         input="ramp", region=INNER, channels="rg", tolerance=1e-5),
    # Undistort: ours is the exact inverse of our Redistort; the reference
    # host's inversion is approximate (its tooltip: "not an exact process"),
    # and ours differs from it by up to 0.0067 in u, v (0.2 pixel) in the
    # compared region. Where the model has no inverse (the bottom-left corner
    # and the pixel 26,5), ours is transparent black: no source position maps
    # there, which only happens with extreme parameters (beyond a fold of the
    # model). The compared region (x from 8, y from 10) leaves out those
    # pixels and the ones next to them.
    case("LensDistortion STMap undistort, k1 0.1, k2 0.05, center 0.1,0.2",
         ("LensDistortion2", dict(LENS_K1K2C, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_K1K2C,
                                         direction="Undistort",
                                         outputMode="STMap")),
         nuke_post=lens_map("forward"),
         input="ramp", region=(8, 10, 27, 27), channels="rg", tolerance=0.0075),
    # Our own exactness: with K1 only, the inverse has a closed form (with r
    # the normalised radius of the output pixel, the source is at r times
    # 2 / (1 + sqrt(1 - 4 K1 r^2))); the reference host only evaluates it,
    # with an Expression node. Our Undistort STMap matches it to 3e-5 in u,
    # v (1e-3 pixel: our Newton solver stops at a step of 1e-4 pixel, with a
    # finite-difference Jacobian; it differs by up to 2.3e-5, in the
    # corners), on the whole inner region (the model has an inverse
    # everywhere there).
    case("LensDistortion STMap undistort k1 0.1, exact inverse",
         ("Expression", {"expr0": _LENS_EXACT_U, "expr1": _LENS_EXACT_V,
                         "expr2": "1", "expr3": "1"}),
         (ofx_id("LensDistortion"), {"k1": .1, "direction": "Undistort",
                                     "outputMode": "STMap"}),
         input="ramp", region=INNER, channels="rg", tolerance=3e-5),
    case("LensDistortion STMap distort, squeeze 2, asymmetric 0.1,0.05",
         ("LensDistortion2", dict(LENS_ANAMORPHIC, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_ANAMORPHIC,
                                         direction="Distort",
                                         outputMode="STMap")),
         nuke_post=lens_map("backward"),
         input="ramp", region=INNER, channels="rg", tolerance=1e-5),
    case("LensDistortion STMap distort, twist 20, scale 1.2,0.9",
         ("LensDistortion2", dict(LENS_TWIST, output="STMap")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST, direction="Distort",
                                         outputMode="STMap")),
         nuke_post=lens_map("backward"),
         input="ramp", region=INNER, channels="rg", tolerance=1e-5),
    # Undistort (the default) with Twist 45 and Scale 2,0.5 (DOCUMENTED,
    # below: a defect of the reference host). Ours is the exact inverse of
    # the model: its Undistort STMap matches an independent inverse to 0.01
    # pixel, and its Redistort matches the reference host to 1e-5, so both
    # use the same model. The reference host's inversion is approximate (its
    # tooltip: "not an exact process"): here it is off by a median of 0.33
    # pixel and up to 15 pixels. Of the 484 compared pixels, 444 differ by
    # more than the tolerance (2e-3) in a channel: 359 of the 360 where the
    # model has an inverse, and 85 of the 124 where it has none (a diagonal
    # band beyond its fold), where ours is transparent black and the
    # reference gives an opaque value; on the other 39, both are black.
    # The error comes from the anisotropic Scale, not from the radial
    # terms: with no radial distortion (the inverse is linear), Twist 45
    # and Scale 2,0.5, the reference host's map has no value (-1) over 346
    # of the 484 pixels, the centre included, and it renders them black.
    # "LensDistortion STMap undistort twist 45, scale 2,0.5, exact inverse"
    # below checks our exactness there.
    case("LensDistortion twist 45, scale 2,0.5, undistort",
         ("LensDistortion2", dict(LENS_TWIST, output="Undistort",
                                  anamorphicTwist=45,
                                  anamorphicScale=[2, .5])),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST, anamorphicTwist=45,
                                         anamorphicScale=[2, .5])),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    # Our own exactness where the reference host's inversion fails (above):
    # with no radial terms, Twist 45 and Scale 2,0.5, the inverse is the
    # linear map of _LENS_LINEAR_U and _LENS_LINEAR_V, which the reference
    # host only evaluates, with an Expression node. Our Undistort STMap
    # matches it to 3e-5 in u, v on the whole inner region.
    case("LensDistortion STMap undistort twist 45, scale 2,0.5, exact inverse",
         ("Expression", {"expr0": _LENS_LINEAR_U, "expr1": _LENS_LINEAR_V,
                         "expr2": "1", "expr3": "1"}),
         (ofx_id("LensDistortion"), {"lens": "Anamorphic",
                                     "anamorphicTwist": 45,
                                     "anamorphicScale": [2, .5],
                                     "direction": "Undistort",
                                     "outputMode": "STMap"}),
         input="ramp", region=INNER, channels="rg", tolerance=3e-5),
    # Undistort: ours is the exact inverse of our Redistort; the reference
    # host's inversion is approximate (its tooltip: "not an exact process"),
    # and ours differs from it by up to 0.025 (0.2 to 0.4 pixel on the ramp)
    # in the compared region. Where the model has no inverse (the bottom-right
    # corner, rows 5 to 7), ours is transparent black, as above: the compared
    # region (x 7 to 25, y from 10) leaves out those pixels and the ones next
    # to them.
    case("LensDistortion twist 20, scale 1.2,0.9, undistort",
         ("LensDistortion2", dict(LENS_TWIST, output="Undistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST)),
         input="ramp", region=(7, 10, 26, 27), channels="rgba", tolerance=0.027),
    # Where the model minifies (Scale above 1, or a negative K1, with
    # Redistort), ours stretches the filter's kernel over the footprint of
    # the output pixel in the source (with the one-pixel kernel, these three
    # cases differ by 0.013 to 0.017). "twist 20, scale 1.2,0.9, redistort"
    # and "k1 -0.1, redistort" differ by 1.97e-3 and 1.99e-3 (the shape of
    # the stretched kernel): tolerance 2.5e-3, for a margin.
    case("LensDistortion twist 20, scale 1.2,0.9, redistort",
         ("LensDistortion2", dict(LENS_TWIST, output="Redistort")),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST, direction="Distort")),
         input="ramp", region=INNER, channels="rgba", tolerance=2.5e-3),
    case("LensDistortion scale 1.5,1.5, redistort",
         ("LensDistortion2", {"output": "Redistort", "lens": "Anamorphic",
                              "anamorphicScale": [1.5, 1.5]}),
         (ofx_id("LensDistortion"), {"lens": "Anamorphic", "anamorphicScale": [1.5, 1.5],
                                     "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    case("LensDistortion k1 -0.1, redistort",
         ("LensDistortion2", {"output": "Redistort",
                              "distortionDenominator0": -0.1}),
         (ofx_id("LensDistortion"), {"k1": -0.1, "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2.5e-3),
]
# GodRays 2 evaluates each pass's filter kernel at the exact width and tap distance. The reference reads its
# filters from a table of 1/64 pixel: a tap's distance is rounded to the nearest entry (a tie toward -inf), a filter
# widened by w reads round(64 / w) entries per pixel (an effective width of 64 / round(64 / w)), and its Mitchell is
# the cubic of B = C = 0.33 (0.89 at 0 and 0.055 at one pixel; 1/3 gives 8/9 and 1/18). Those precision limits are
# not copied (SupportExt's Rows option copies the table and its widths for Transform, but not that Mitchell). The
# tolerances are set just above the measured differences they give (on the ramp, from 7.8e-4 to 2.1e-3 for the
# Scales above 1, Max included, and 5.7e-3 where Scale 0.5 widens the filters; times the colors above 1).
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
CASES.append(case(
    "GodRays scale 2, steps 3, masked",
    ("GodRays", dict(MASKED, scale=2, steps=3, center=[16, 16])),
    (ofx_id("GodRays"), {"scale": [2, 2], "steps": 3, "center": [cx(16), 16]}),
    nuke_inputs=["ramp", "mask"], channels="rgba", tolerance=1e-3,
    clips={"Source": "ramp", "Mask": "mask"}))
# Translate: each intermediate image is a fractional power of the whole transform (probed on the reference with
# a one-pixel dot), so the translation follows the scale and the rotation; alone, it grows linearly. Where the rays
# leave the image, the reference renders treat the edges of the passes differently along x and y, a defect of the
# reference, documented and not matched (maintainer, 2026-12-10): ours has one rule at every edge (black beyond the
# box of each transformed copy, with Black Outside). Each case compares the frame without that strip (the first
# columns and the top rows: 4 and 2 for the translation alone), and its full-frame twin is a documented difference
# (DOCUMENTED). With a rotation, a ray that enters through the top strip still differs inside (1.57e-3 at (5, 28),
# with the exact filter taps); with a skew, the frame without the strip matches at 1e-3; with a scale, the exact
# taps differ by 7.8e-4.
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
        # a Steps of 0 or less: one image, the source times From Color (the reference passes the source
        # through: DOCUMENTED)
        ("from 2, steps -1", {"from_color": [2] * 4, "steps": -1}, {"fromColor": [2] * 4, "steps": -1}, 1e-3)):
    CASES.append(case(
        "GodRays %s" % _name,
        ("GodRays", dict({"scale": 2, "steps": 3, "center": [16, 16]}, **_nuke)),
        (ofx_id("GodRays"), dict({"scale": [2, 2], "steps": 3, "center": [cx(16), 16]}, **_ofx)),
        input="ramp", channels="rgba", tolerance=_tolerance,
        clips={"Source": "ramp", "Mask": "white"}))

# ---------------------------------------------------------------- Filter
CIMG = "net.sf.cimg."
# the plug-in compared with the reference's weighted-structuring-element erode
FILTER_ERODE = CIMG + "CImgFilterErode"
CASES += [
    case("Blur defaults (size 0)", ("Blur", {}), (CIMG + "CImgBlur", {}),
         input="ramp", channels="rgba"),
    # The impulse response peaks at about 0.01: a tight tolerance.
    case("Blur size 10, impulse (BlurCImg size 10)",
         ("Blur", {"size": 10}), (CIMG + "CImgBlur", {"size": [10, 10]}),
         input="impulse", tolerance=1e-4),
    case("Blur size 3, impulse (BlurCImg size 3)",
         ("Blur", {"size": 3}), (CIMG + "CImgBlur", {"size": [3, 3]}),
         input="impulse", tolerance=1e-5),
    case("Blur size 1, impulse (BlurCImg size 1)",
         ("Blur", {"size": 1}), (CIMG + "CImgBlur", {"size": [1, 1]}),
         input="impulse", tolerance=1e-5),
    # Both sizes are canonical: the x size in pixels is the size / PAR.
    case("Blur size 4 on the ramp (edges)", ("Blur", {"size": 4}),
         (CIMG + "CImgBlur", {"size": [4, 4]}),
         input="ramp", channels="rgba", tolerance=2e-3),
    case("Blur size 4 on the ramp, BlurCImg boundary Nearest",
         ("Blur", {"size": 4}),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=2e-3),
    # the mask, Mix and the channels (Boundary Nearest, as above)
    case("Blur size 4, mix 0.5 on a mask, BlurCImg boundary Nearest",
         ("Blur", dict(MASKED, size=4, mix=.5)),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest",
                              "mix": .5}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba", tolerance=2e-3),
    case("Blur size 4 on an inverted mask, BlurCImg boundary Nearest",
         ("Blur", dict(MASKED, size=4, invert_mask=True)),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest",
                              "maskInvert": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba", tolerance=2e-3),
    case("Blur size 4, fringe on a mask, BlurCImg boundary Nearest",
         ("Blur", dict(MASKED, size=4, fringe=True)),
         (CIMG + "CImgBlur", {"size": [4, 4], "boundary": "Nearest",
                              "maskFringe": 1}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         channels="rgba", tolerance=2e-3),
    case("Blur size 4, alpha only, BlurCImg boundary Nearest",
         ("Blur", {"size": 4, "channels": "alpha"}),
         (CIMG + "CImgBlur", dict(EDGE_ALPHA_ONLY, size=[4, 4],
                                  boundary="Nearest")),
         input="ramp", channels="rgba", tolerance=2e-3),
    # Quality (#543): above a size of Quality pixels, the image is reduced by
    # ceil(size / Quality), blurred and enlarged (size 12 with Quality 4: by
    # 3; size 5: by 2); Box, Triangle and Quadratic are the continuous
    # filters sampled at the pixels.
    # The reference crops its output to the format, which is the picture
    # here: Expand RoD is off, for the lines to end at the same pixel.
    case("Blur size 12, Quality 4, gaussian",
         ("Blur", {"size": 12, "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # Quality 0 (the strongest reduction, as Quality 1: by 12) and 2 (box
    # size 7: by 4), and two sizes (12 and 4: by 3 along x, none along y;
    # Uniform off)
    case("Blur size 12, Quality 0, gaussian",
         ("Blur", {"size": 12, "quality": 0, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 0,
                              "expandRoD": 0, "filter": "FIR Gaussian",
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 7, Quality 2, box",
         ("Blur", {"size": 7, "quality": 2, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [7, 7], "quality": 2,
                              "expandRoD": 0, "filter": "Box",
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12,4, Quality 4, gaussian",
         ("Blur", {"size": [12, 4], "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [12, 4], "uniform": 0, "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian",
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, Quality 4, box",
         ("Blur", {"size": 12, "quality": 4, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "Box", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 5, Quality 4, box",
         ("Blur", {"size": 5, "quality": 4, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [5, 5], "quality": 4,
                              "expandRoD": 0, "filter": "Box", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, Quality 4, triangle",
         ("Blur", {"size": 12, "quality": 4, "filter": "triangle"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "Triangle", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 5, Quality 4, triangle",
         ("Blur", {"size": 5, "quality": 4, "filter": "triangle"}),
         (CIMG + "CImgBlur", {"size": [5, 5], "quality": 4,
                              "expandRoD": 0, "filter": "Triangle", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, Quality 4, quadratic",
         ("Blur", {"size": 12, "quality": 4, "filter": "quadratic"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "expandRoD": 0, "filter": "Quadratic", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 5, Quality 4, quadratic",
         ("Blur", {"size": 5, "quality": 4, "filter": "quadratic"}),
         (CIMG + "CImgBlur", {"size": [5, 5], "quality": 4,
                              "expandRoD": 0, "filter": "Quadratic", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # even factors (2 and 4)
    case("Blur size 7, Quality 4, gaussian",
         ("Blur", {"size": 7, "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [7, 7], "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 16, Quality 4, gaussian",
         ("Blur", {"size": 16, "quality": 4, "filter": "gaussian"}),
         (CIMG + "CImgBlur", {"size": [16, 16], "quality": 4,
                              "expandRoD": 0, "filter": "FIR Gaussian", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # the default Quality (15, as the reference's): Triangle sampled at the
    # pixels (size 12: no reduction), and reduced by 2 (sizes 24 and 30)
    case("Blur size 12, default Quality, triangle",
         ("Blur", {"size": 12, "filter": "triangle"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "expandRoD": 0,
                              "filter": "Triangle", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 12, default Quality, gaussian (not reduced)",
         ("Blur", {"size": 12}),
         (CIMG + "CImgBlur", {"size": [12, 12], "expandRoD": 0,
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 30, default Quality, box",
         ("Blur", {"size": 30, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [30, 30], "expandRoD": 0,
                              "filter": "Box", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 24, default Quality, gaussian",
         ("Blur", {"size": 24}),
         (CIMG + "CImgBlur", {"size": [24, 24], "expandRoD": 0,
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    case("Blur size 30, default Quality, quadratic",
         ("Blur", {"size": 30, "filter": "quadratic"}),
         (CIMG + "CImgBlur", {"size": [30, 30], "expandRoD": 0,
                              "filter": "Quadratic", "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # the default (Black) boundary on the impulse (its edges are black: both
    # boundaries give the reference)
    case("Blur size 12, Quality 4, box, impulse, Black boundary",
         ("Blur", {"size": 12, "quality": 4, "filter": "box"}),
         (CIMG + "CImgBlur", {"size": [12, 12], "quality": 4,
                              "filter": "Box"}),
         input="impulse", tolerance=1e-5),
    # Expand RoD (the default) is the reference's crop off: the output
    # grows (even factor 4)
    case("Blur size 16, Quality 4, gaussian, Expand RoD (crop off)",
         ("Blur", {"size": 16, "quality": 4, "crop": False}),
         (CIMG + "CImgBlur", {"size": [16, 16], "quality": 4,
                              "boundary": "Nearest"}),
         input="ramp", channels="rgba", tolerance=1e-5),
    # On the ramp defined in a box only, Expand RoD grows the output by the
    # reach of the blur: floor(1.5 size) at size 7 (not reduced), the reach
    # of the reduced blur at size 17 (by 2). With Boundary Nearest, a larger
    # RoD would show the repeated edges of the box beyond that reach.
    case("Blur size 7, ramp in a box, Expand RoD (crop off), BlurCImg "
         "boundary Nearest",
         ("Blur", {"size": 7, "crop": False}),
         (CIMG + "CImgBlur", {"size": [7, 7], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", tolerance=1e-5),
    case("Blur size 17, ramp in a box, Expand RoD (crop off), BlurCImg "
         "boundary Nearest",
         ("Blur", {"size": 17, "crop": False}),
         (CIMG + "CImgBlur", {"size": [17, 17], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", tolerance=1e-5),
    case("Blur size 7, ramp in a box, Expand RoD (crop off), RoD",
         ("Blur", {"size": 7, "crop": False}),
         (CIMG + "CImgBlur", {"size": [7, 7], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", compare="rod", tolerance=1e-6),
    case("Blur size 17, ramp in a box, Expand RoD (crop off), RoD",
         ("Blur", {"size": 17, "crop": False}),
         (CIMG + "CImgBlur", {"size": [17, 17], "boundary": "Nearest"}),
         input="ramp_box44", channels="rgba", compare="rod", tolerance=1e-6),
    case("Laplacian size 3, tail", ("Laplacian", {"size": 3}),
         (CIMG + "CImgLaplacian", {"size": [3, 3]}),
         input="impulse", tolerance=1e-5),
    case("Laplacian defaults on the checker", ("Laplacian", {}),
         (CIMG + "CImgLaplacian", {}), input="checker", channels="rgb",
         tolerance=1e-5),
    # Sharpen and Soften: RGB (SharpenCImg and SoftenCImg leave alpha
    # alone by default); the edges are repeated on both sides.
    case("Sharpen defaults on the checker", ("Sharpen", {}),
         (CIMG + "CImgSharpen", {}), input="checker", channels="rgb",
         tolerance=1e-5),
    case("Sharpen defaults, values in [0, 1]", ("Sharpen", {}),
         (CIMG + "CImgSharpen", {}), input="mask", channels="rgb",
         tolerance=1e-5),
    # The difference is 0 away from the impulse: with a negative Minimum,
    # a flat area whose difference rounds to +-1e-8 would get +-10.
    case("Sharpen minimum -10, maximum 10",
         ("Sharpen", {"minimum": -10, "maximum": 10}),
         (CIMG + "CImgSharpen", {"minimum": -10, "maximum": 10}),
         input="impulse", channels="rgb", tolerance=1e-5),
    case("Sharpen minimum 0.2, maximum 0.7",
         ("Sharpen", {"minimum": .2, "maximum": .7}),
         (CIMG + "CImgSharpen", {"minimum": .2, "maximum": .7}),
         input="checker", channels="rgb", tolerance=1e-5),
    # A negative Maximum gives a change of -Maximum against the sign of the
    # difference; a negative Minimum adds -Minimum to its magnitude.
    case("Sharpen maximum -0.2", ("Sharpen", {"maximum": -.2}),
         (CIMG + "CImgSharpen", {"maximum": -.2}), input="hash",
         channels="rgb", tolerance=1e-5),
    case("Sharpen minimum -0.1, maximum 0.3",
         ("Sharpen", {"minimum": -.1, "maximum": .3}),
         (CIMG + "CImgSharpen", {"minimum": -.1, "maximum": .3}),
         input="hash", channels="rgb", tolerance=1e-5),
    case("Sharpen maximum 0", ("Sharpen", {"maximum": 0}),
         (CIMG + "CImgSharpen", {"maximum": 0}), input="hash",
         channels="rgb", tolerance=1e-5),
    case("Sharpen amount 2, size 6",
         ("Sharpen", {"amount": 2, "size": 6}),
         (CIMG + "CImgSharpen", {"amount": 2, "size": [6, 6]}),
         input="checker", channels="rgb", tolerance=1e-5),
    case("Soften defaults on the checker", ("Soften", {}),
         (CIMG + "CImgSoften", {}), input="checker", channels="rgb",
         tolerance=1e-5),
    case("Soften minimum -10, maximum 10",
         ("Soften", {"minimum": -10, "maximum": 10}),
         (CIMG + "CImgSoften", {"minimum": -10, "maximum": 10}),
         input="impulse", channels="rgb", tolerance=1e-5),
    case("Soften minimum 0.2, maximum 0.7",
         ("Soften", {"minimum": .2, "maximum": .7}),
         (CIMG + "CImgSoften", {"minimum": .2, "maximum": .7}),
         input="checker", channels="rgb", tolerance=1e-5),
    # EdgeDetectCImg version 5 writes one edge matte into alpha and keeps
    # RGB by default, as the reference: the sum, over the processed
    # channels, of |gx| + |gy| (Sobel and Prewitt kernels not normalized).
    case("EdgeDetect defaults", ("EdgeDetect", {}),
         ("eu.cimg.EdgeDetect", {}), input="checker", channels="rgba",
         tolerance=1e-4),
    case("EdgeDetect sobel", ("EdgeDetect", {"edgedetector": "sobel"}),
         ("eu.cimg.EdgeDetect", {"filter": "Sobel"}), input="checker",
         channels="rgba", tolerance=1e-4),
    case("EdgeDetect prewitt", ("EdgeDetect", {"edgedetector": "prewitt"}),
         ("eu.cimg.EdgeDetect", {"filter": "Prewitt"}), input="checker",
         channels="rgba", tolerance=1e-4),
    case("EdgeDetect defaults on hues", ("EdgeDetect", {}),
         ("eu.cimg.EdgeDetect", {}), input="hues", channels="rgba",
         tolerance=1e-4),
    # on the hues, 1.87 inside and 0.93 on the borders: the borders go
    case("EdgeDetect sobel, threshold 1.5 on hues",
         ("EdgeDetect", {"edgedetector": "sobel", "threshold": 1.5}),
         ("eu.cimg.EdgeDetect", {"filter": "Sobel", "threshold": 1.5}),
         input="hues", channels="rgba", tolerance=1e-4),
    # Sum on a single channel (red), into alpha
    case("EdgeDetect sobel, red only",
         ("EdgeDetect", {"edgedetector": "sobel", "channels": "rgba.red"}),
         ("eu.cimg.EdgeDetect", {"NatronOfxParamProcessR": 1,
                                 "NatronOfxParamProcessG": 0,
                                 "NatronOfxParamProcessB": 0,
                                 "NatronOfxParamProcessA": 0,
                                 "filter": "Sobel"}),
         input="hues", channels="rgba", tolerance=1e-4),
    # TODO: a "simple" case, known=<the follow-up issue for a Laplacian
    # detector> once it is filed
    case("EdgeDetect sobel, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "sobel", "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Sobel")),
         input="greychecker", channels="rgba", tolerance=1e-4),
    case("EdgeDetect prewitt, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "prewitt",
                         "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Prewitt")),
         input="greychecker", channels="rgba", tolerance=1e-4),
    # the edges are 2: an edge equal to the threshold is kept
    case("EdgeDetect sobel, threshold 2, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "sobel", "threshold": 2,
                         "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Sobel",
                                     threshold=2)),
         input="greychecker", channels="rgba", tolerance=1e-4),
    case("EdgeDetect sobel, threshold 2.5, grey checker, alpha",
         ("EdgeDetect", {"edgedetector": "sobel", "threshold": 2.5,
                         "channels": "rgba.alpha"}),
         ("eu.cimg.EdgeDetect", dict(EDGE_ALPHA_ONLY, filter="Sobel",
                                     threshold=2.5)),
         input="greychecker", channels="rgba", tolerance=1e-4),
    case("Dilate size 1 (DilateCImg 1)", ("Dilate", {"size": 1}),
         (CIMG + "CImgDilate", {"size": [1, 1]}), input="impulse",
         channels="rgba"),
    case("Dilate size -1 (ErodeCImg 1)", ("Dilate", {"size": -1}),
         (CIMG + "CImgErode", {"size": [1, 1]}), input="checker",
         channels="rgba"),
    # Version 3: fractional sizes in canonical units, as in the reference:
    # each radius is the size (x: divided by the PAR) rounded half away from
    # 0, e.g. 1.5 is a radius of 1 in x (1.5 / PAR = 1.41) and 2 in y, and
    # 0.5 is 0 in x and 1 in y.
    case("Dilate size 1.5 (DilateCImg 1.5)", ("Dilate", {"size": 1.5}),
         (CIMG + "CImgDilate", {"size": [1.5, 1.5]}), input="impulse",
         channels="rgba"),
    case("Dilate size 2.5 (DilateCImg 2.5)", ("Dilate", {"size": 2.5}),
         (CIMG + "CImgDilate", {"size": [2.5, 2.5]}), input="impulse",
         channels="rgba"),
    case("Dilate size 0.5 (DilateCImg 0.5)", ("Dilate", {"size": .5}),
         (CIMG + "CImgDilate", {"size": [.5, .5]}), input="impulse",
         channels="rgba"),
    case("Dilate size -0.5 (ErodeCImg 0.5)", ("Dilate", {"size": -.5}),
         (CIMG + "CImgErode", {"size": [.5, .5]}), input="hash",
         channels="rgba"),
    case("Dilate size -1.5 (ErodeCImg 1.5)", ("Dilate", {"size": -1.5}),
         (CIMG + "CImgErode", {"size": [1.5, 1.5]}), input="hash",
         channels="rgba"),
    case("Dilate size 2, 0.75 (DilateCImg 2, 0.75)",
         ("Dilate", {"size": [2, .75]}),
         (CIMG + "CImgDilate", {"size": [2, .75]}), input="hash",
         channels="rgba"),
    case("Dilate size -1, 2 (DilateCImg -1, 2)",
         ("Dilate", {"size": [-1, 2]}),
         (CIMG + "CImgDilate", {"size": [-1, 2]}), input="hash",
         channels="rgba"),
    # Version 3 filters premultiplied inputs as they are (no unpremult).
    case("Dilate size 1.5 on premultiplied input (DilateCImg 1.5)",
         ("Dilate", {"size": 1.5}),
         (CIMG + "CImgDilate", {"size": [1.5, 1.5]}), input="premult",
         channels="rgba"),
    case("Dilate defaults (DilateCImg defaults)", ("Dilate", {}),
         (CIMG + "CImgDilate", {}), input="impulse", channels="rgba"),
    # The reference's "Erode (fast)" menu entry creates a Dilate with its
    # defaults (size 0): ErodeCImg's default is 0 too.
    case("ErodeCImg defaults (Erode (fast): Dilate defaults)", ("Dilate", {}),
         (CIMG + "CImgErode", {}), input="checker", channels="rgba"),
    # ErodeBlurCImg 5 (#433): a FIR Gaussian blur of width r+max(r,1) per
    # axis (x: the size divided by the PAR), the edge pixels repeated, then
    # a remap between thresholds that depend on the geometric mean of the x
    # and y sizes and on Blur; Size is per axis (#491), and above a blur
    # width of about Quality pixels the blur is computed on a reduced image
    # (#490).
    case("Erode (blur) defaults (ErodeBlur)", ("Erode", {}),
         ("eu.cimg.ErodeBlur", {}), input="mask", channels="rgba",
         tolerance=1e-4),
    case("Erode (blur) size -3, blur 0.5 (ErodeBlur -3)",
         ("Erode", {"size": -3, "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [-3, -3], "blur": .5}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 3, blur 0.5", ("Erode", {"size": 3,
                                                     "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [3, 3], "blur": .5}), input="mask",
         channels="rgba", tolerance=1e-4),
    # the mask, Mix and the channels (by default, alpha only)
    case("Erode (blur) size 2, blur 0.5, mix 0.5 on a mask, square",
         ("Erode", dict(MASKED, size=2, blur=.5, mix=.5)),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "blur": .5, "mix": .5}),
         nuke_inputs=["rect", "mask"], clips={"Source": "rect",
                                              "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2 on an inverted mask, square",
         ("Erode", dict(MASKED, size=2, invert_mask=True)),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "maskInvert": 1}),
         nuke_inputs=["rect", "mask"], clips={"Source": "rect",
                                              "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2, fringe on a mask, square",
         ("Erode", dict(MASKED, size=2, fringe=True)),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "maskFringe": 1}),
         nuke_inputs=["rect", "mask"], clips={"Source": "rect",
                                              "Mask": "mask"},
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2, all channels, square",
         ("Erode", {"size": 2, "channels": "rgba"}),
         ("eu.cimg.ErodeBlur", {"size": [2, 2], "NatronOfxParamProcessR": 1,
                                "NatronOfxParamProcessG": 1,
                                "NatronOfxParamProcessB": 1}),
         input="rect", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 1.5, blur -0.3 (ErodeBlur 1.5)",
         ("Erode", {"size": 1.5, "blur": -.3}),
         ("eu.cimg.ErodeBlur", {"size": [1.5, 1.5], "blur": -.3}), input="mask",
         channels="rgba", tolerance=1e-4),
    # sizes below 1 pixel: a partial erosion or dilation of the edge pixels
    case("Erode (blur) size 0.5, square (ErodeBlur 0.5)",
         ("Erode", {"size": .5}), ("eu.cimg.ErodeBlur", {"size": [.5, .5]}),
         input="rect", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -0.3, blur 1, square (ErodeBlur -0.3)",
         ("Erode", {"size": -.3, "blur": 1}),
         ("eu.cimg.ErodeBlur", {"size": [-.3, -.3], "blur": 1}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2, square (ErodeBlur 2)",
         ("Erode", {"size": 2}), ("eu.cimg.ErodeBlur", {"size": [2, 2]}),
         input="rect", channels="rgba", tolerance=1e-4),
    # the edge pixels are repeated outside the image (the mask is 1 at the
    # right edge, and constant along y up to the top and bottom edges)
    case("Erode (blur) size -5, blur 0.25, image edges",
         ("Erode", {"size": -5, "blur": .25}),
         ("eu.cimg.ErodeBlur", {"size": [-5, -5], "blur": .25}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 5, image edges", ("Erode", {"size": 5}),
         ("eu.cimg.ErodeBlur", {"size": [5, 5]}), input="mask",
         channels="rgba", tolerance=1e-4),
    # The source goes beyond the format (its RoD is 0..48, the square 8..40):
    # the edge is repeated at the RoD, not at the format; the whole RoD is
    # compared
    case("Erode (blur) size -5, blur 0.25, square beyond the image",
         ("Erode", {"size": -5, "blur": .25}),
         ("eu.cimg.ErodeBlur", {"size": [-5, -5], "blur": .25}),
         input="rect_beyond", region=(0, 0, 48, 48), channels="rgba",
         tolerance=1e-4),
    # Quality on a source whose RoD starts at 3, 5 (not a multiple of the
    # reduction factors, 2 at size 12 and 3 at size 20): the blocks of the
    # reduced blur are aligned on the pixel coordinates, not on the RoD
    case("Erode (blur) size 12, source at 3,5", ("Erode", {"size": 12}),
         ("eu.cimg.ErodeBlur", {"size": [12, 12]}), input="mask_box35",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -20, source at 3,5", ("Erode", {"size": -20}),
         ("eu.cimg.ErodeBlur", {"size": [-20, -20]}), input="mask_box35",
         channels="rgba", tolerance=1e-4),
    # tiny sizes: the blur of width 1 still moves the edge pixels (only size
    # 0 is an identity)
    case("Erode (blur) size 0.05, square", ("Erode", {"size": .05}),
         ("eu.cimg.ErodeBlur", {"size": [.05, .05]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -0.05, square", ("Erode", {"size": -.05}),
         ("eu.cimg.ErodeBlur", {"size": [-.05, -.05]}), input="rect",
         channels="rgba", tolerance=1e-4),
    # just above a radius of 1 (the geometric mean of 1.2/PAR and 1.2): the
    # other branch of the thresholds
    case("Erode (blur) size 1.2, square", ("Erode", {"size": 1.2}),
         ("eu.cimg.ErodeBlur", {"size": [1.2, 1.2]}), input="rect",
         channels="rgba", tolerance=1e-4),
    # Blur 3: the far threshold stops at 1 (dilation) or 0 (erosion), so the
    # inside or the background of the mask stays 1 or 0
    case("Erode (blur) size 3, blur 3", ("Erode", {"size": 3, "blur": 3}),
         ("eu.cimg.ErodeBlur", {"size": [3, 3], "blur": 3}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -3, blur 3", ("Erode", {"size": -3, "blur": 3}),
         ("eu.cimg.ErodeBlur", {"size": [-3, -3], "blur": 3}), input="mask",
         channels="rgba", tolerance=1e-4),
    # a negative Blur past the crossing of the thresholds: a step at the
    # first threshold (the erosion removes the whole mask)
    case("Erode (blur) size 7, blur -0.5", ("Erode", {"size": 7,
                                                      "blur": -.5}),
         ("eu.cimg.ErodeBlur", {"size": [7, 7], "blur": -.5}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -7, blur -0.5", ("Erode", {"size": -7,
                                                       "blur": -.5}),
         ("eu.cimg.ErodeBlur", {"size": [-7, -7], "blur": -.5}), input="mask",
         channels="rgba", tolerance=1e-4),
    # Quality (#490): blur widths above about Quality pixels (default 15),
    # at sizes 8 (x: 15 pixels wide, not reduced; y: 16), 12 and 20
    case("Erode (blur) size 8, Quality 15", ("Erode", {"size": 8}),
         ("eu.cimg.ErodeBlur", {"size": [8, 8]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 12, Quality 15", ("Erode", {"size": 12}),
         ("eu.cimg.ErodeBlur", {"size": [12, 12]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 20, Quality 15", ("Erode", {"size": 20}),
         ("eu.cimg.ErodeBlur", {"size": [20, 20]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 8, Quality 15, square", ("Erode", {"size": 8}),
         ("eu.cimg.ErodeBlur", {"size": [8, 8]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -12, blur 0.5, Quality 15",
         ("Erode", {"size": -12, "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [-12, -12], "blur": .5}),
         input="mask", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -20, square", ("Erode", {"size": -20}),
         ("eu.cimg.ErodeBlur", {"size": [-20, -20]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 4, Quality 5", ("Erode", {"size": 4,
                                                      "quality": 5}),
         ("eu.cimg.ErodeBlur", {"size": [4, 4], "quality": 5}),
         input="mask", channels="rgba", tolerance=1e-4),
    # an odd factor (5) at Quality 4 (#565)
    case("Erode (blur) size 9, Quality 4", ("Erode", {"size": 9,
                                                      "quality": 4}),
         ("eu.cimg.ErodeBlur", {"size": [9, 9], "quality": 4}),
         input="mask", channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -6, blur 0.3, Quality 4, square",
         ("Erode", {"size": -6, "blur": .3, "quality": 4}),
         ("eu.cimg.ErodeBlur", {"size": [-6, -6], "blur": .3,
                                "quality": 4}),
         input="rect", channels="rgba", tolerance=1e-4),
    # per-axis sizes (#491); with different signs, only the larger size (in
    # pixels: x is divided by the PAR) is applied
    case("Erode (blur) size 3,1, square", ("Erode", {"size": [3, 1]}),
         ("eu.cimg.ErodeBlur", {"size": [3, 1]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -1,-3, square", ("Erode", {"size": [-1, -3]}),
         ("eu.cimg.ErodeBlur", {"size": [-1, -3]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 0,4", ("Erode", {"size": [0, 4]}),
         ("eu.cimg.ErodeBlur", {"size": [0, 4]}), input="mask",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -2,1, square", ("Erode", {"size": [-2, 1]}),
         ("eu.cimg.ErodeBlur", {"size": [-2, 1]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 2,-3, blur 0.5, square",
         ("Erode", {"size": [2, -3], "blur": .5}),
         ("eu.cimg.ErodeBlur", {"size": [2, -3], "blur": .5}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 4,-0.5, square", ("Erode", {"size": [4, -.5]}),
         ("eu.cimg.ErodeBlur", {"size": [4, -.5]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size -3,3, square (y is larger in pixels)",
         ("Erode", {"size": [-3, 3]}),
         ("eu.cimg.ErodeBlur", {"size": [-3, 3]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 12,-2, square", ("Erode", {"size": [12, -2]}),
         ("eu.cimg.ErodeBlur", {"size": [12, -2]}), input="rect",
         channels="rgba", tolerance=1e-4),
    case("Erode (blur) size 0 (ErodeBlur 0: no change)",
         ("Erode", {"size": 0, "blur": 1}),
         ("eu.cimg.ErodeBlur", {"size": [0, 0], "blur": 1}), input="mask",
         channels="rgba"),
    # MedianCImg 3: the size is a radius per axis, rounded half up, default
    # 3 (a 7x7 box), with the edge pixels repeated, as in the reference.
    case("Median defaults (MedianCImg defaults)", ("Median", {}),
         (CIMG + "CImgMedian", {}), input="hash", channels="rgba",
         nuke_par=1),
    case("Median size 1 (MedianCImg 1)", ("Median", {"size": 1}),
         (CIMG + "CImgMedian", {"size": [1, 1]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 5 (MedianCImg 5)", ("Median", {"size": 5}),
         (CIMG + "CImgMedian", {"size": [5, 5]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 2.5 (MedianCImg 2.5)", ("Median", {"size": 2.5}),
         (CIMG + "CImgMedian", {"size": [2.5, 2.5]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 3, 1 (MedianCImg 3, 1)", ("Median", {"size": [3, 1]}),
         (CIMG + "CImgMedian", {"size": [3, 1]}), input="hash",
         channels="rgb", nuke_par=1),
    case("Median size 0 (MedianCImg 0)", ("Median", {"size": 0}),
         (CIMG + "CImgMedian", {"size": [0, 0]}), input="hash",
         channels="rgb", nuke_par=1),
    # With non-square pixels too, the radius is in pixels, in x and y.
    case("Median size 3, PAR 1.07 (MedianCImg 3)", ("Median", {}),
         (CIMG + "CImgMedian", {}), input="hash", channels="rgb"),
    case("Median size 2.5, PAR 1.07 (MedianCImg 2.5)",
         ("Median", {"size": 2.5}),
         (CIMG + "CImgMedian", {"size": [2.5, 2.5]}), input="hash",
         channels="rgb"),
    case("Median defaults on premultiplied input (MedianCImg defaults)",
         ("Median", {"channels": "rgba"}),
         (CIMG + "CImgMedian", {"NatronOfxParamProcessA": 1}),
         input="premult", channels="rgba"),
    case("Convolve2 3x3 kernel, edges", ("Convolve2", {}),
         (CIMG + "CImgConvolve", {}), nuke_inputs=["ramp", "kernel"],
         clips={"Source": "ramp", "Filter": "kernel"}, channels="rgba",
         tolerance=1e-3),
    case("Convolve2 3x3 kernel (ConvolveCImg)", ("Convolve2", {}),
         (CIMG + "CImgConvolve", {}), nuke_inputs=["ramp", "kernel"],
         clips={"Source": "ramp", "Filter": "kernel"}, channels="rgba",
         region=(2, 2, 30, 30), tolerance=1e-3),
    # The reference's default filter channel is rgba.alpha: a single kernel
    # for all channels, as ConvolveCImg's default Filter Channel (Alpha).
    case("Convolve2 coloured kernel (Filter Channel Alpha by default)",
         ("Convolve2", {}), (CIMG + "CImgConvolve", {}),
         nuke_inputs=["checker", "kernel_rgb"],
         clips={"Source": "checker", "Filter": "kernel_rgb"},
         channels="rgba",
         region=(2, 2, 30, 30), tolerance=1e-3),
    case("Matrix defaults (MatrixCImg 3x3)", ("Matrix", {}),
         ("eu.cimg.CImgMatrix3x3", {}), input="ramp", channels="rgba"),
    # The first matrix row of the reference is MatrixCImg's matrix3x.
    case("Matrix element 0 = 1 (matrix31)",
         ("Matrix", {"matrix": Script("{1 0 0} {0 0 0} {0 0 0}")}),
         ("eu.cimg.CImgMatrix3x3", {"matrix31": 1}), input="impulse",
         channels="rgba"),
    case("Matrix Laplacian, normalize off",
         ("Matrix", {"matrix": Script("{0 -1 0} {-1 4 -1} {0 -1 0}")}),
         ("eu.cimg.CImgMatrix3x3", {"matrix12": -1, "matrix21": -1,
                                    "matrix22": 4, "matrix23": -1,
                                    "matrix32": -1}),
         input="ramp", channels="rgba", tolerance=1e-4),
    # The reference's default math (far = 0) behaves as Disparity: at a focus
    # of 1, the disparity 4 gets Size*|1 - 4| = 15 (Depth: 3.75), clamped to
    # Maximum Size, the last kernel level (radius 9.15).
    case("ZDefocus2 far = 0, focus 1, disparity 4 (ZDefocusCImg defaults)",
         ("ZDefocus2", {"center": 1.}),
         (CIMG + "CImgZDefocus", {"focus": 1., "useFocusPoint": 0}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "depth4"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='4')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-3),
    # Blur Inside: an in-focus impulse (depth 1 at focus 1) gets the fixed
    # 3x3 in-focus kernel.
    case("ZDefocus2 blur inside, in focus (ZDefocusCImg Blur Inside)",
         ("ZDefocus2", {"math": "depth", "center": 1.}),
         (CIMG + "CImgZDefocus", {"depthType": "Depth", "focus": 1.,
                                  "useFocusPoint": 0}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "white"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='1')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-5),
    # ZDefocusCImg's Disc against the reference's disc: zdefocus_case(),
    # below.
    case("ZDefocus2 defaults, depth 2 (ZDefocusCImg defaults)",
         ("ZDefocus2", {}), (CIMG + "CImgZDefocus", {}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "depth2"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='2')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-3),
]

# VectorBlur (#542) is the reference's VectorBlur2 (labelled VectorBlur in
# its menu). The vectors are R and G of an image, copied to the forward
# layer in the reference.
#
# Rules of the legacy node, as measured. The reference's legacy VectorBlur node
# (method backward, "Gather", and method forward) was matched by the plug-in
# from "VectorBlur: a new plug-in that blurs each pixel along its motion
# vector" to "VectorBlur: Gather mirrors about the outer edges on all four
# sides"; Gather was removed in "VectorBlur: Scatter only, the Gather method
# removed" with its cases (27, "VectorBlur ..."), so its rules are kept here:
# - Gather: each pixel is the sum of the Source along its own segment, the
#   weights summing to 1 (no normalize). A segment shorter than one pixel
#   is read as one pixel long, about its middle. When the segment is on two
#   pixels of the axis it follows most, or on three with more of it in the
#   first one than in the last one, the first pixel weighs as a whole one
#   (cover 1 instead of its length in the pixel).
# - The alpha of the legacy node (the plug-in's Gather): at 0.01 or below,
#   the pixel does not move; between 0.01 and 1, the vectors are divided by
#   it; at 1 or above, they are used as they are (not divided). Vectors divided by
#   an alpha near 0.01 differed by up to 5e-4 between single and double
#   precision.
# - Outside the Source, Gather reads the Source's nearest pixel. Beyond the
#   bounding box of the Source and the format, the reference mirrors the
#   picture below the bottom edge about the middle of the first row (the edge
#   row is not repeated) and above the top edge about the outer edge of the
#   last row (it is repeated); the plug-in mirrored about the outer edges on
#   all four sides ("VectorBlur: Gather mirrors about the outer edges on all
#   four sides"), which differed by up to 0.24 in rows 1 to 3 (with the earlier
#   mirror about the middle of the first row, the whole-frame case matched
#   within 1e-5).
# - The plug-in's Black Outside (taps outside the Source left out, not
#   renormalised) and Lock Border (the outermost columns and rows of the
#   output's region of definition blurred only along themselves: u = 0 at
#   x1 and x2 - 1, v = 0 at y1 and y2 - 1) are not in the reference.
# - The region of definition of a side beyond the format grew (Gather), and
#   a Source entirely outside the format gave the column of the format next
#   to it, or the Source where the mix lets it through (as VectorBlur2 does,
#   DOCUMENTED below).
VECTORBLUR = ofx_id("VectorBlur")
_VB_BLOCK = {"nuke_inputs": ["uvblock"],
             "clips": {"Source": "uvblock", "UV": "uvblock"},
             "channels": "rgb", "tolerance": 1e-4}
_VB_PREMULT = {"nuke_inputs": ["uvblock_premult"],
               "clips": {"Source": "uvblock_premult",
                         "UV": "uvblock_premult"},
               "channels": "rgb", "tolerance": 1e-4}
# Scatter on a picture of pseudo-random vectors and alphas, compared 6 pixels
# away from the edges: the reference weighs the segments that cross them
# differently
_VB_RAND_INSIDE = dict(_VB_PREMULT, nuke_inputs=["vb_rand"],
                       clips={"Source": "vb_rand", "UV": "vb_rand"},
                       region=(6, 6, WIDTH - 6, HEIGHT - 6))
# the regions of definition
_VB_ROD = {"compare": "rod", "channels": "rgba", "tolerance": 1e-6}


def _vb_forward(image):
    """The nuke_post that copies R and G of image to the forward layer."""
    return ("m = nuke.nodes.Expression(inputs=[images[%r]],"
            " expr0='r', expr1='g')\n"
            "m['channel0'].fromScript('forward.u')\n"
            "m['channel1'].fromScript('forward.v')\n"
            "n.setInput(0, m)\n"
            "n['uv'].setValue('forward')" % image)

def _vb_forward_expr(image, u, v):
    """The nuke_post that sets the forward layer of image to the expressions
    u and v (the OFX UV clip is an image with these in R and G)."""
    return ("m = nuke.nodes.Expression(inputs=[images[%r]],"
            " expr0=%r, expr1=%r)\n"
            "m['channel0'].fromScript('forward.u')\n"
            "m['channel1'].fromScript('forward.v')\n"
            "n.setInput(0, m)\n"
            "n['uv'].setValue('forward')" % (image, u, v))


CASES += [
    # the defaults (Motion Amount 0): the Source
    case("VectorBlur2 defaults", ("VectorBlur2", {}), (VECTORBLUR, {}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, uniform",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, gaussian, falloff 0.5, scale 2",
         ("VectorBlur2", {"scale": 2, "motion_falloff": .5}),
         (VECTORBLUR, {"motionFalloff": .5, "motionAmount": [2, 2]}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, gaussian, falloff 0.08",
         ("VectorBlur2", {"scale": 1, "motion_falloff": .08}),
         (VECTORBLUR, {"motionAmount": [1, 1], "motionFalloff": .08}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur2 uv = forward, offset 0, not normalized",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform",
                          "offset": 0, "normalize": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "shutterOffset": 0, "normalize": 0}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    # invert_uv changes nothing without blur_uv
    case("VectorBlur2 uv = forward, invert_uv, offset 0",
         ("VectorBlur2", {"scale": 1, "invert_uv": True, "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    # output uvs: (u + uv_offset) / alpha in red and green, 0 in blue and
    # alpha, whatever the motion amount
    case("VectorBlur2 output uvs",
         ("VectorBlur2", {"scale": 2, "output": "uvs",
                          "uv_offset": [.5, -.25]}),
         (VECTORBLUR, {"motionAmount": [2, 2], "output": "UVs",
                       "uvOffset": [.5, -.25]}),
         nuke_post=_vb_forward("uvblock"),
         **dict(_VB_BLOCK, channels="rgba")),
    case("VectorBlur2 output uvs, alpha",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "alpha": "rgba.alpha",
                          "uv_offset": [.5, -.25]}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs", "alpha": 3,
                       "uvOffset": [.5, -.25]}),
         nuke_post=_vb_forward("uvblock_premult"),
         **dict(_VB_PREMULT, channels="rgba")),
    # on the three bottom rows, the reference weighs the segments that cross
    # the bottom edge asymmetrically; the plug-in treats the four edges alike
    # and does not copy it (the maintainer's decision, 2026-12-10), so those
    # rows are not compared
    case("VectorBlur2 uv = forward, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(6, 6, WIDTH - 6, HEIGHT - 6))),
    # V Channel: vectors along x only (V Channel 0; in the reference, a
    # forward.v of 0)
    case("VectorBlur2 uv = forward, vectors along x, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "channelV": 4}),
         nuke_post=_vb_forward_expr("vb_rand", "r", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(6, 6, WIDTH - 6, HEIGHT - 6))),
    # V Channel from another channel of the UV input: B (vb_rand's blue, in
    # [0, 1]; in the reference, a forward.v of b)
    case("VectorBlur2 uv = forward, V Channel blue, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "channelV": 2}),
         nuke_post=_vb_forward_expr("vb_rand", "r", "b"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(6, 6, WIDTH - 6, HEIGHT - 6))),
] + [
    # the alpha (uv alpha): every pixel of alpha above 0 moves along its
    # vector (plus uv_offset) divided by its alpha, above 1 too, and a pixel
    # of alpha 0 does not move; the reference also weighs the colours by the
    # alpha, the plug-in does not (DOCUMENTED below)
    case("VectorBlur2 alpha, uvblock_premult",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3}),
         nuke_post=_vb_forward("uvblock_premult"), **_VB_PREMULT),
    case("VectorBlur2 alpha, uniform, vb_rand",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha",
                          "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3,
                       "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # (on vb_sparse, whose alphas are 0 or at least 0.5: a small alpha
    # divides uv_offset into a segment that crosses the edges)
    case("VectorBlur2 alpha, uv_offset 1 -0.5, vb_sparse",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha",
                          "uv_offset": [1, -.5]}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3,
                       "uvOffset": [1, -.5]}),
         nuke_post=_vb_forward("vb_sparse"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_sparse"],
                clips={"Source": "vb_sparse", "UV": "vb_sparse"})),
    case("VectorBlur2 alpha, not normalized, vb_sparse",
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha",
                          "normalize": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3, "normalize": 0}),
         nuke_post=_vb_forward("vb_sparse"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_sparse"],
                clips={"Source": "vb_sparse", "UV": "vb_sparse"})),
    # with no motion, the reference multiplies the pixels by their alpha,
    # the plug-in gives the Source back (DOCUMENTED below)
    case("VectorBlur2 alpha, scale 0, vb_rand",
         ("VectorBlur2", {"alpha": "rgba.alpha"}),
         (VECTORBLUR, {"alpha": 3}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
] + [
    # the shutter offset and the motion falloff
    case("VectorBlur2 offset %g, falloff %g, scale %g, vb_rand"
         % (_off, _fall, _scale),
         ("VectorBlur2", {"scale": _scale, "offset": _off,
                          "motion_falloff": _fall}),
         (VECTORBLUR, {"motionAmount": [_scale, _scale],
                       "shutterOffset": _off, "motionFalloff": _fall}),
         nuke_post=_vb_forward("vb_rand"),
         # (a pixel that receives only far tails of gaussians, e.g. (20, 15)
         # at offset -1 with weights 3.6e-3 and 1.5e-6, differs by up to
         # 1.1e-4: the reference's tail weights are rounded to 1e-7 and are
         # not those of the gaussian there, which is not decoded)
         **dict(_VB_RAND_INSIDE, tolerance=2e-4))
    for _off, _fall, _scale in ((0, .33, 1), (-1, .33, 1), (-.25, .33, 1.5),
                                (-.5, 1, 1), (-.5, .08, 2))
] + [
    # Source inside the format, at an odd origin
    case("VectorBlur2 alpha, %s" % _image,
         ("VectorBlur2", {"scale": 1, "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "alpha": 3}),
         nuke_post=_vb_forward(_image),
         **dict(_VB_RAND_INSIDE, nuke_inputs=[_image],
                clips={"Source": _image, "UV": _image},
                region=(10, 10, 22, 22)))
    for _image in ("vb_rand_box", "vb_rand_box5")
] + [
    # values beyond the slider ranges: a negative motion amount
    case("VectorBlur2 scale -1 2, vb_rand",
         ("VectorBlur2", {"scale": [-1, 2]}),
         (VECTORBLUR, {"motionAmount": [-1, 2]}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # a shutter offset beyond -1 and 0: the segment moves past the pixel
    # (both differ, DOCUMENTED below: where a pixel receives only far tails
    # of gaussians, less than 1e-3 of weight in all, the reference weighs
    # them differently, which is not decoded, and the holes differ)
    case("VectorBlur2 offset 0.5, vb_rand",
         ("VectorBlur2", {"scale": 1, "offset": .5}),
         (VECTORBLUR, {"motionAmount": [1, 1], "shutterOffset": .5}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 offset -1.5, uv_offset 2 -1.5, vb_rand",
         ("VectorBlur2", {"scale": 1, "offset": -1.5,
                          "uv_offset": [2, -1.5]}),
         (VECTORBLUR, {"motionAmount": [1, 1], "shutterOffset": -1.5,
                       "uvOffset": [2, -1.5]}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # blur_uv: the vectors spread along themselves first (seen in the uvs
    # output, then in the result)
    case("VectorBlur2 blur_uv uniform, output uvs, vb_rand",
         ("VectorBlur2", {"scale": 2, "output": "uvs", "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "output": "UVs",
                       "blurUV": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, channels="rgba")),
    # the same with vectors along y only (U Channel 0; in the reference, a
    # forward.u of 0): the pixel aspect ratio changes only U, so both sides
    # spread the vectors alike and the UVs output is compared (the cases
    # above are DOCUMENTED at the tests' aspect ratio)
    case("VectorBlur2 blur_uv uniform, output uvs, vectors along y, vb_rand",
         ("VectorBlur2", {"scale": 2, "output": "uvs", "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "output": "UVs",
                       "blurUV": "Uniform", "channelU": 4}),
         nuke_post=_vb_forward_expr("vb_rand", "0", "g"),
         **dict(_VB_RAND_INSIDE, channels="rgba")),
    # (Linear on vb_rand_opaque: vb_rand's small alphas make vectors shorter
    # than a pixel, a DOCUMENTED difference of Linear)
    case("VectorBlur2 blur_uv linear, output uvs, vectors along y, "
         "vb_rand_opaque",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear", "channelU": 4}),
         nuke_post=_vb_forward_expr("vb_rand_opaque", "0", "g"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_rand_opaque"],
                clips={"Source": "vb_rand_opaque", "UV": "vb_rand_opaque"},
                channels="rgba", tolerance=6e-3)),
    # (linear, on whole vectors: the end pixels of the segments weigh up to 3%
    # differently in the reference, which is not decoded: up to 5.5e-3 on
    # vectors up to 4)
    case("VectorBlur2 blur_uv linear, output uvs, vb_rand_opaque",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear"}),
         nuke_post=_vb_forward("vb_rand_opaque"),
         **dict(_VB_RAND_INSIDE, nuke_inputs=["vb_rand_opaque"],
                clips={"Source": "vb_rand_opaque", "UV": "vb_rand_opaque"},
                channels="rgba", tolerance=6e-3)),
    # (in the result, the vectors spread in square pixels, but in pixels in
    # the uvs output; two pixels differ by up to 1.8e-4, not decoded)
    case("VectorBlur2 blur_uv uniform, uniform, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "uniform",
                          "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, tolerance=2e-4)),
    # soft_lines: each pixel's segment over 3 by 3 pixels, still pixels too,
    # so it blurs at Motion Amount 0 as well
    case("VectorBlur2 soft_lines, scale 0, vb_rand",
         ("VectorBlur2", {"soft_lines": True}),
         (VECTORBLUR, {"softLines": 1}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, scale 0, uv_offset 2 1, vb_rand",
         ("VectorBlur2", {"soft_lines": True, "uv_offset": [2, 1]}),
         (VECTORBLUR, {"softLines": 1, "uvOffset": [2, 1]}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, vb_rand",
         ("VectorBlur2", {"scale": 1, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, uniform, alpha, vb_rand",
         ("VectorBlur2", {"scale": 1, "soft_lines": True,
                          "blur_type": "uniform", "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1,
                       "blurType": "Uniform", "alpha": 3}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # blur_inside changes nothing without soft_lines
    case("VectorBlur2 blur_inside off, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # blur_inside off with soft_lines: the still pixels are not spread, the
    # moving ones are
    case("VectorBlur2 soft_lines, blur_inside off, scale 0, vb_rand",
         ("VectorBlur2", {"soft_lines": True, "blur_inside": False}),
         (VECTORBLUR, {"softLines": 1, "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 soft_lines, blur_inside off, vb_rand",
         ("VectorBlur2", {"scale": 1, "soft_lines": True,
                          "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1,
                       "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 uv = forward, soft_lines, blur_inside off",
         ("VectorBlur2", {"scale": 1, "soft_lines": True,
                          "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1,
                       "blurInside": 0}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    # blur_uv with soft_lines and blur_inside off: blur_inside applies to the
    # colours only, the still pixels' vectors are spread
    case("VectorBlur2 blur_uv uniform, soft_lines, blur_inside off, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "uniform",
                          "soft_lines": True, "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "softLines": 1, "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # invert_uv with blur_uv: at the default offset, the segments are centred
    # on their pixels, so spreading them the other way changes nothing
    case("VectorBlur2 invert_uv, blur_uv uniform, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "blurUV": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 blur_uv uniform, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "uniform", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 blur_uv linear, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_uv": "linear", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Linear",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # (the reference with invert_uv blurs along the vectors, as the plug-in
    # does with and without it: see the DOCUMENTED note on Blur UV's
    # direction; each vector is spread over the shutter's part of it. The
    # strict case is DOCUMENTED: up to 0.063 next to the region's right
    # edge, 9.1e-4 inside, not decoded)
    case("VectorBlur2 blur_uv uniform, offset 0, vb_rand, against invert_uv",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "uniform", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Uniform",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 blur_uv linear, offset 0, vb_rand, against invert_uv",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "linear", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurUV": "Linear",
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 invert_uv, blur_uv uniform, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "uniform", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "blurUV": "Uniform", "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 invert_uv, blur_uv linear, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True,
                          "blur_uv": "linear", "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "blurUV": "Linear", "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    case("VectorBlur2 invert_uv, offset 0, vb_rand",
         ("VectorBlur2", {"scale": 1, "invert_uv": True, "offset": 0}),
         (VECTORBLUR, {"motionAmount": [1, 1], "invertUV": 1,
                       "shutterOffset": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # the edges: a segment is cut at them, and its weights sum to 1 over
    # what is left; the reference weighs the segments that cross
    # the left and bottom edges asymmetrically, and the plug-in treats the
    # four edges alike and does not copy it (the maintainer's decision,
    # 2026-12-10), so the default is compared 5 pixels away from those two
    # edges
    case("VectorBlur2 uniform, vb_edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    # (at Motion Amount 2, the segments go beyond the right and top edges,
    # and those of the left edge reach x = 8)
    case("VectorBlur2 uniform, scale 2, vb_edges",
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 5, WIDTH, HEIGHT))),
    # (at Motion Amount 1.3 the reference's asymmetric bottom band reaches
    # row 5, so this case is compared from row 6; the reference's defect is
    # documented, not copied)
    case("VectorBlur2 uniform, scale 1.3, vb_edges",
         ("VectorBlur2", {"scale": 1.3, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 6, WIDTH, HEIGHT))),
    # Impulses on and near the left and right edges, vectors (12, 0): a
    # segment that goes beyond an edge is cut there, its weights summing to 1
    # over what is left
    # (from x = 12: at the left edge the reference differs, and the plug-in
    # does not copy it: the maintainer's decision, 2026-12-10)
    case("VectorBlur2 uniform, impulses at the edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward_expr("vb_impulses", "12", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_impulses"],
                clips={"Source": "vb_impulses", "UV": "vb_u12"},
                region=(12, 0, WIDTH, HEIGHT))),
    # a block of 1 in a black surround of alpha 0 and no vector, within the
    # Source: the segments that leave it land on pixels that bring their
    # weight but no colour (a guard of that rule, which passes without the
    # still pixels outside the Source: here there are none)
    case("VectorBlur2 uniform, vb_box_one",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward_expr("vb_box_one", "12*r", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_box_one"],
                clips={"Source": "vb_box_one", "UV": "vb_box_one_u12"},
                channels="rgba")),
    # the gaussian (the default) at the edges: cut at them as the uniform
    # weights are, each tap weighing by its part within the cut
    # (from 5 and 9 pixels: along the left and bottom edges the reference
    # differs, and the plug-in does not copy it: the maintainer's decision,
    # 2026-12-10)
    case("VectorBlur2 vb_edges",
         ("VectorBlur2", {"scale": 1}),
         (VECTORBLUR, {"motionAmount": [1, 1]}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    case("VectorBlur2 scale 2, vb_edges",
         ("VectorBlur2", {"scale": 2}),
         (VECTORBLUR, {"motionAmount": [2, 2]}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 9, WIDTH, HEIGHT))),
    # (a fractional Motion Amount puts the ends of the segments between the
    # whole and half pixels at the right and top edges)
    case("VectorBlur2 scale 1.3, vb_edges",
         ("VectorBlur2", {"scale": 1.3}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3]}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 9, WIDTH, HEIGHT))),
    case("VectorBlur2 soft_lines, vb_edges",
         ("VectorBlur2", {"scale": 1, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    # (Soft Lines at a fractional Motion Amount differs from the reference
    # by up to 1.05e-3 at the top rows and up to 1.5e-4 inside, which is not
    # decoded: accepted and documented, hence the 1.2e-3 tolerance)
    case("VectorBlur2 soft_lines, scale 1.3, vb_edges",
         ("VectorBlur2", {"scale": 1.3, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3], "softLines": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT), tolerance=1.2e-3)),
    # Blur UV on premultiplied, anti-aliased edges (with and without UV Alpha)
    case("VectorBlur2 blur_uv uniform, output uvs, alpha, vb_aa_block",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "uniform",
                          "alpha": "rgba.alpha"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Uniform", "alpha": 3}),
         nuke_post=_vb_forward("vb_aa_block"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_aa_block"],
                clips={"Source": "vb_aa_block", "UV": "vb_aa_block"},
                channels="rgba")),
    case("VectorBlur2 blur_uv uniform, output uvs, vb_aa_block",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Uniform"}),
         nuke_post=_vb_forward("vb_aa_block"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_aa_block"],
                clips={"Source": "vb_aa_block", "UV": "vb_aa_block"},
                channels="rgba")),
    case("VectorBlur2 blur_uv linear, output uvs, vb_aa_block",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear"}),
         nuke_post=_vb_forward("vb_aa_block"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_aa_block"],
                clips={"Source": "vb_aa_block", "UV": "vb_aa_block"},
                channels="rgba", tolerance=6e-3)),
    # (vectors shorter than a pixel, from small alphas: DOCUMENTED)
    case("VectorBlur2 blur_uv linear, output uvs, vb_rand",
         ("VectorBlur2", {"scale": 1, "output": "uvs", "blur_uv": "linear"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "output": "UVs",
                       "blurUV": "Linear"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, channels="rgba", tolerance=6e-3)),
    # a negative grow_bbox shrinks the region of definition
    case("VectorBlur2 grow_bbox -3, RoD",
         ("VectorBlur2", {"scale": 1, "grow_bbox": -3}),
         (VECTORBLUR, {"motionAmount": [1, 1], "growBbox": [-3, -3]}),
         **dict(_VB_ROD, input=None, nuke_inputs=["uvblock"],
                clips={"Source": "uvblock", "UV": "uvblock"},
                nuke_post=_vb_forward("uvblock"))),
]
# VectorBlur2 with one vector for every pixel (uv none, UV Offset with no
# UV input), at Motion Amount 1: the region of definition (grown by half
# the vector on each side, moved by Shutter Offset, and by grow_bbox; a side
# on the edge of the format does not grow beyond it; the output stays within
# the format unless the mix lets the Source through).
_VB_CONST = ({"uv": "none", "uv_offset": [3, 1], "scale": 1},
             {"uvOffset": [3, 1], "motionAmount": [1, 1]})


def _vb_const(label, nuke=None, ofx=None, **kwargs):
    """A VectorBlur2 case with the vector (3, 1) for every pixel."""
    return case("VectorBlur2 uv_offset 3 1" + label,
                ("VectorBlur2", dict(_VB_CONST[0], **(nuke or {}))),
                (VECTORBLUR, dict(_VB_CONST[1], **(ofx or {}))), **kwargs)


CASES += [
    _vb_const(", RoD", **dict(_VB_ROD, input="vb_box")),
    _vb_const(", offset 0, grow_bbox 2.4 1, RoD",
              {"offset": 0, "grow_bbox": [2.4, 1]},
              {"shutterOffset": 0, "growBbox": [2.4, 1]},
              **dict(_VB_ROD, input="vb_box")),
    _vb_const(", grow_bbox 2.4, RoD", {"grow_bbox": 2.4},
              {"growBbox": [2.4, 2.4]}, **dict(_VB_ROD, input="vb_box")),
    _vb_const(", Source on the left edge, RoD",
              **dict(_VB_ROD, input="vb_box_left")),
    _vb_const(", grow_bbox 2.4, Source beyond the left edge, RoD",
              {"grow_bbox": 2.4}, {"growBbox": [2.4, 2.4]},
              **dict(_VB_ROD, input="vb_box_beyond")),
    _vb_const(", grow_bbox 2.4, mix 0.5, Source beyond the left edge, RoD",
              {"grow_bbox": 2.4, "mix": .5}, {"growBbox": [2.4, 2.4], "mix": .5},
              **dict(_VB_ROD, input="vb_box_beyond")),
    _vb_const(", grow_bbox 2.4, Source outside the format, RoD",
              {"grow_bbox": 2.4}, {"growBbox": [2.4, 2.4]},
              **dict(_VB_ROD, input="vb_box_outside")),
    _vb_const(", grow_bbox 2.4, mix 0.5, Source outside the format, RoD",
              {"grow_bbox": 2.4, "mix": .5}, {"growBbox": [2.4, 2.4], "mix": .5},
              **dict(_VB_ROD, input="vb_box_outside")),
    # a Source that is the format does not grow
    _vb_const(", grow_bbox 3, on the format, RoD", {"grow_bbox": 3},
              {"growBbox": [3, 3]}, **dict(_VB_ROD, input="hash")),
]
# The same vector from a forward layer (the reference renders black with uv
# none): the mask and the mix, and the channels (alpha not processed),
# compared 4 pixels away from the edges, where the reference keeps the edge
# pixels in place.
IMAGES["vb_const_3_1"] = {"nuke": ("3", "1", "0", "1"),
                          "py": lambda x, y: (3., 1., 0., 1.)}
CASES += [
    case("VectorBlur2 constant 3 1, masked, mix 0.5",
         ("VectorBlur2", dict(MASKED, scale=1, mix=.5)),
         (VECTORBLUR, {"motionAmount": [1, 1], "mix": .5}),
         nuke_inputs=["hash", "mask"],
         nuke_post=_vb_forward_expr("hash", "3", "1"),
         clips={"Source": "hash", "UV": "vb_const_3_1", "Mask": "mask"},
         region=(4, 4, WIDTH - 4, HEIGHT - 4)),
    case("VectorBlur2 constant 3 1, channels rgb",
         ("VectorBlur2", {"scale": 1, "channels": "rgb"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "NatronOfxParamProcessA": 0}),
         nuke_inputs=["Aa"], nuke_post=_vb_forward_expr("Aa", "3", "1"),
         clips={"Source": "Aa", "UV": "vb_const_3_1"}, channels="rgba",
         region=(4, 4, WIDTH - 4, HEIGHT - 4)),
]
# VectorBlur2, one vector for the whole frame (as a camera move gives), on
# vb_rand: diagonal vectors at the edges. These cases compare the edges, where
# the reference keeps the edge pixels of the Source in place and cuts the
# segments 1.5 pixels beyond the format, and the plug-in moves every pixel
# and cuts them at the format's edges: they are strict DOCUMENTED expected
# failures (see their note), each with its bound twin. Their "inside"
# variants compare the pixels away from the bands that those rules change
# (the largest region where both sides match, measured) at the strict
# tolerance, and pass; the cut itself is checked by rendertest.
for _n, _uv in (("5_3", (5., 3.)), ("m5_m3", (-5., -3.)), ("12_6", (12., 6.)),
                ("5_0", (5., 0.)), ("0_3", (0., 3.))):
    IMAGES["vb_const_" + _n] = {
        "nuke": ("%g" % _uv[0], "%g" % _uv[1], "0", "1"),
        "py": (lambda u, v: (lambda x, y: (u, v, 0., 1.)))(*_uv)}
CASES += [
    case("VectorBlur2 %s, constant %s, vb_rand" % (_label, _n.replace("_", " ").replace("m", "-")),
         ("VectorBlur2", _nk), (VECTORBLUR, _ofx),
         nuke_post=_vb_forward_expr("vb_rand", *("%g" % _c for _c in _uv)),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_const_" + _n},
                region=_region))
    for _n, _uv, _label, _nk, _ofx, _region in (
        # segments that start at their pixel and go up and right
        ("5_3", (5, 3), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         None),
        # the same segments, from a vector of the other sign
        ("m5_m3", (-5, -3), "uniform, offset -1",
         {"scale": 1, "blur_type": "uniform", "offset": -1},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": -1},
         None),
        # the default offset and weights (from 4 pixels of the left and
        # bottom edges)
        ("5_3", (5, 3), "gaussian", {"scale": 1}, {"motionAmount": [1, 1]},
         (4, 4, WIDTH, HEIGHT)),
        # beyond the top edge, along the other axis (up to x = 28)
        ("12_6", (12, 6), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         (0, 0, 28, HEIGHT)),
        ("12_6", (12, 6), "gaussian, scale 2", {"scale": 2},
         {"motionAmount": [2, 2]}, (22, 12, WIDTH, HEIGHT)),
        # a vertical vector: beyond the top edge along its own axis
        ("0_3", (0, 3), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, None),
        # a horizontal one, with and without the last three columns
        ("5_0", (5, 0), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, None),
        ("5_0", (5, 0), "gaussian, scale 2, offset 0, before x = 29",
         {"scale": 2, "offset": 0}, {"motionAmount": [2, 2], "shutterOffset": 0},
         (0, 0, 29, HEIGHT)))
] + [
    case("VectorBlur2 %s, constant %s, vb_rand, inside"
         % (_label, _n.replace("_", " ").replace("m", "-")),
         ("VectorBlur2", _nk), (VECTORBLUR, _ofx),
         nuke_post=_vb_forward_expr("vb_rand", *("%g" % _c for _c in _uv)),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_const_" + _n},
                region=_region))
    for _n, _uv, _label, _nk, _ofx, _region in (
        ("5_3", (5, 3), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         (6, 5, 27, 29)),
        ("m5_m3", (-5, -3), "uniform, offset -1",
         {"scale": 1, "blur_type": "uniform", "offset": -1},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": -1},
         (6, 5, 27, 29)),
        ("5_3", (5, 3), "gaussian", {"scale": 1}, {"motionAmount": [1, 1]},
         (4, 4, 28, 29)),
        ("12_6", (12, 6), "uniform, offset 0",
         {"scale": 1, "blur_type": "uniform", "offset": 0},
         {"motionAmount": [1, 1], "blurType": "Uniform", "shutterOffset": 0},
         (12, 7, 21, 26)),
        ("0_3", (0, 3), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, (0, 7, WIDTH, 27)),
        ("5_0", (5, 0), "gaussian, scale 2, offset 0", {"scale": 2, "offset": 0},
         {"motionAmount": [2, 2], "shutterOffset": 0}, (10, 0, 24, HEIGHT)))
]
# VectorBlur2's mv_presets, as the reference's panel applies them (a new
# node shows the first preset but keeps the defaults): each sets blur_uv,
# uv_offset (the reference: both values while they are equal, as on a new
# node, else the second; the plug-in: both), soft_lines and normalize, and
# turns blur_inside on. The plug-in's MV Presets sets the same params when
# it is changed.
_VB_PRESETS = [
    # (option, blur_uv, v offset, soft_lines, normalize)
    ("Scanline Renderer", "none", 0., True, False),
    ("PRMan", "uniform", 0., True, True),
    ("V-Ray Velocity Clamped", "uniform", -.5, True, True),
    ("V-Ray Velocity", "none", -.5, True, False),
    ("Arnold", "uniform", 0., False, False),
    ("Modo", "none", 0., True, False),
    ("Modo Remap", "uniform", -.5, True, False),
    ("MentalRay", "none", 0., True, False),
]
CASES += [
    case("VectorBlur2 mv_presets %s, vb_rand" % _option,
         ("VectorBlur2", {"scale": 1, "blur_uv": _blur_uv,
                          "uv_offset": _v, "soft_lines": _soft,
                          "normalize": _normalize, "blur_inside": True}),
         (VECTORBLUR, {"mvPresets": _option, "motionAmount": [1, 1]}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, tolerance=2e-4))
    for _option, _blur_uv, _v, _soft, _normalize in _VB_PRESETS
] + [
    # from unequal offsets: the reference keeps the first one, the plug-in
    # sets both (DOCUMENTED)
    case("VectorBlur2 mv_presets %s, uv_offset 0.3 -0.2, vb_rand" % _option,
         ("VectorBlur2", {"scale": 1, "blur_uv": _blur_uv,
                          "uv_offset": [.3, _v], "soft_lines": _soft,
                          "normalize": _normalize, "blur_inside": True}),
         (VECTORBLUR, {"uvOffset": [.3, -.2], "mvPresets": _option,
                       "motionAmount": [1, 1]}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_RAND_INSIDE, tolerance=2e-4))
    for _option, _blur_uv, _v, _soft, _normalize in _VB_PRESETS
    if _option in ("V-Ray Velocity", "Arnold")
]


def zdefocus_case(image, size, max_size=40., gaussian=False):
    """ZDefocus2's disc (or Gaussian) against ZDefocusCImg's, at depth 2.

    The Depth input is 2 everywhere (depth.Z in the reference) and the focus
    is 1, so the blur radius is Size/2 everywhere. The checks: the output
    near the image edges (edge repeat), the ellipse of the non-square pixels
    (Size is canonical) and the profile of the disc (the area coverage of
    the disc of radius r - 0.5, with r the kernel radius of its level; the
    ramp and impulse cases are documented differences, each with its
    passing twin, see KNOWN).

    The white cases are guards: a constant image stays constant with any
    normalized kernel, and they fail if the edge mode darkens or brightens
    the image edges (zero or mirrored pixels). On master they fail only
    because its parameters differ.

    The blur radius goes in steps (the kernel levels of ZDefocusCImg), as
    in the reference: at Maximum Size 40, the radii 5 and 4 (sizes 10 and 8)
    get the kernels of radius 4.89 and 3.90, the middles of their steps. The
    cases at Maximum Sizes 7.3 and 60 check the number of levels (2*7.3
    rounded up, 15; at most 50) and their spacing. The Gaussian case (the
    reference's shape 0) is a guard that the Gaussian aperture gets the same
    kernel levels.

    Args:
        image: the Source input (white, ramp or impulse).
        size: the Size (and size) of both nodes.
        max_size: the Maximum Size (and max_size) of both nodes.
        gaussian: compare the Gaussian apertures (shape 0) instead of the
            discs.

    Returns:
        The case.
    """
    name = "size %g" % size
    if max_size != 40.:
        name += ", maximum %g" % max_size
    nuke_params = {"math": "depth", "center": 1., "size": size,
                   "max_size": max_size}
    if gaussian:
        nuke_params["shape"] = 0.
    return case("ZDefocus2 depth 2, focus 1, %s, %s (ZDefocusCImg %s)"
                % (name, image, "Gaussian" if gaussian else "disc"),
                ("ZDefocus2", nuke_params),
                (CIMG + "CImgZDefocus", {"depthType": "Depth", "focus": 1.,
                                         "size": size, "maxSize": max_size,
                                         "useFocusPoint": 0,
                                         "filterShape": (0. if gaussian
                                                         else 1.)}),
                nuke_inputs=[image],
                clips={"Source": image, "Depth": "depth2"},
                nuke_post=("d = nuke.nodes.Expression("
                           "inputs=[images['%s']], expr0='2')\n"
                           "d['channel0'].fromScript('depth.Z')\n"
                           "n.setInput(0, d)" % image),
                channels="rgb", tolerance=1e-3)


CASES += [zdefocus_case(_image, _size) for _size in (20., 10., 8.)
          for _image in ("white", "ramp", "impulse")]
CASES += [zdefocus_case(_image, _size, _max) for _size, _max in
          ((9., 7.3), (14., 60.)) for _image in ("ramp", "impulse")]
CASES += [zdefocus_case("impulse", 20., gaussian=True)]


def _split_depth(near, far):
    """A Depth map: near on the left half (x < 16), far on the right."""
    def pixel(x, y):
        del y  # columns
        v = near if x < WIDTH // 2 else far
        return v, v, v, 1.
    return {"nuke": ("x < %d ? %r : %r" % (WIDTH // 2, near, far),) * 3
            + ("1",), "py": pixel}


# The Depth maps of the ZDefocus cases: uniform (zdepth<value>), the
# ramp's red (-1 to 3, left to right), and split in two halves.
for _z in (-1., -.5, -.25, .25, .5, .75):
    IMAGES["zdepth%g" % _z] = _const(_z, _z, _z, 1.)
IMAGES["zdepth_ramp"] = {"nuke": (IMAGES["ramp"]["nuke"][0],) * 3 + ("1",),
                         "py": lambda x, y: (_ramp(x, y)[0],) * 3 + (1.,)}
IMAGES["zdepth_split"] = _split_depth(.5, 1.)
IMAGES["zdepth_split_far1"] = _split_depth(.5, .75)


def zdefocus_param_case(name, nuke_params, ofx_params, depth,
                        image="impulse", filter=None, mask=None, **kwargs):
    """ZDefocus2 against ZDefocusCImg with these params, Size 20, Maximum 40.

    Args:
        name: what the case checks (the case name is "ZDefocus2 " + name).
        nuke_params: the knobs of ZDefocus2 (beyond size and max_size).
        ofx_params: the params of ZDefocusCImg (beyond size and maxSize).
        depth: the Depth image (its red, in depth.Z for the reference).
        image: the Source input.
        filter: the Filter input, if any.
        mask: the Mask input, if any (the reference's mask input is its
            third).
        **kwargs: more case() arguments (channels, tolerance).

    Returns:
        The case.
    """
    kwargs.setdefault("tolerance", 1e-3)
    nuke_expr = IMAGES[depth]["nuke"][0]
    return case("ZDefocus2 " + name,
                ("ZDefocus2", dict({"size": 20., "max_size": 40.},
                                   **nuke_params)),
                (CIMG + "CImgZDefocus", dict({"size": 20., "maxSize": 40.,
                                              "useFocusPoint": 0},
                                             **ofx_params)),
                nuke_inputs=([image, filter] if filter or mask else [image])
                + ([mask] if mask else []),
                clips=dict({"Source": image, "Depth": depth},
                           **({"Filter": filter} if filter else {}),
                           **({"Mask": mask} if mask else {})),
                nuke_post=("d = nuke.nodes.Expression("
                           "inputs=[images['%s']], expr0=%r)\n"
                           "d['channel0'].fromScript('depth.Z')\n"
                           "n.setInput(0, d)" % (image, nuke_expr)),
                **kwargs)


# The tolerance of the Bladed filter at a blur radius of 10 (see its cases).
_BLADED_TOLERANCE = 2.5e-3
_DEPTH1 = ({"math": "depth", "center": 1.},
           {"depthType": "Depth", "focus": 1.})
CASES += [
    # Math: each one gives the blur radius Size*0.5 = 10 here (Direct is a
    # guard: master has it, under another parameter name).
    zdefocus_param_case("direct, C 0, Z 0.5 (ZDefocusCImg Direct)",
                        {"math": "direct", "center": 0.},
                        {"depthType": "Direct", "focus": 0.}, "zdepth0.5"),
    zdefocus_param_case("-direct, C 0, Z -0.5 (ZDefocusCImg -Direct)",
                        {"math": "-direct", "center": 0.},
                        {"depthType": "-Direct", "focus": 0.},
                        "zdepth-0.5"),
    zdefocus_param_case("far=1, C 0.5, Z 0.25 (ZDefocusCImg Far = 1)",
                        {"math": "far=1", "center": .5},
                        {"depthType": "Far = 1", "focus": .5}, "zdepth0.25"),
    zdefocus_param_case("-depth, C -0.5, Z -1 (ZDefocusCImg -Depth)",
                        {"math": "-depth", "center": -.5},
                        {"depthType": "-Depth", "focus": -.5}, "zdepth-1"),
    zdefocus_param_case("far=-0, C -0.5, Z -0.25 (ZDefocusCImg Far = -0)",
                        {"math": "far=-0", "center": -.5},
                        {"depthType": "Far = -0", "focus": -.5},
                        "zdepth-0.25"),
    zdefocus_param_case("far=-1, C -0.5, Z -0.25 (ZDefocusCImg Far = -1)",
                        {"math": "far=-1", "center": -.5},
                        {"depthType": "Far = -1", "focus": -.5},
                        "zdepth-0.25"),
    # Reference defects (DOCUMENTED): -depth with C > 0 gives the blur
    # 2 - 0.5 (|C| = 0.5 is the distance in focus), and far=1 puts the
    # farther half (Z 0.75, the far plane is 1) in front of the half in
    # focus, so its blur covers it.
    zdefocus_param_case("-depth, C 0.5, Z -1 (ZDefocusCImg -Depth)",
                        {"math": "-depth", "center": .5},
                        {"depthType": "-Depth", "focus": .5}, "zdepth-1"),
    zdefocus_param_case("far=1, C 0.5, split depth (ZDefocusCImg Far = 1)",
                        {"math": "far=1", "center": .5, "blur_dof": False},
                        {"depthType": "Far = 1", "focus": .5,
                         "blurInside": 0}, "zdepth_split_far1",
                        image="ramp"),
    # Output: the setup views, on the depth ramp (-1 to 3, focus 1, so the
    # pixels Z <= 0 are at infinity).
    zdefocus_param_case("focal plane setup (ZDefocusCImg Focal Plane Setup)",
                        dict(_DEPTH1[0], output="focal plane setup"),
                        dict(_DEPTH1[1], output="Focal Plane Setup"),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    zdefocus_param_case("focal plane setup, no image "
                        "(ZDefocusCImg Show Image off)",
                        dict(_DEPTH1[0], output="focal plane setup",
                             show_image=False),
                        dict(_DEPTH1[1], output="Focal Plane Setup",
                             showImage=0),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    zdefocus_param_case("layer setup (ZDefocusCImg Layer Setup)",
                        dict(_DEPTH1[0], output="layer setup"),
                        dict(_DEPTH1[1], output="Layer Setup"),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    # Depth layers: 10 layers, evenly spaced (curve 0), blended (0.5), in
    # the square root of the radius (1, as the automatic spacing), and
    # concentrated near Maximum Size (negative curves).
    zdefocus_param_case("10 layers, curve 0 (ZDefocusCImg Depth Layers)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=0.),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=0.), "depth2"),
    zdefocus_param_case("10 layers, curve 0.5 (ZDefocusCImg Layer Curve)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=.5),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=.5), "depth2"),
    zdefocus_param_case("10 layers, curve -1 (ZDefocusCImg Layer Curve)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=-1.),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=-1.), "depth2"),
    # Curve -1 gives level 0 a radius of about 6 pixels, which blurs the
    # out-of-focus pixels of level 0 (above), but not the in-focus ones
    # (focus 2, Blur Inside off): the impulse passes through.
    zdefocus_param_case("10 layers, curve -1, in focus, blur inside off "
                        "(ZDefocusCImg Layer Curve, Blur Inside)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10,
                             layerCurve=-1., center=2., blur_dof=False),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10,
                             layerCurve=-1., focus=2., blurInside=0),
                        "depth2"),
    zdefocus_param_case("10 layers (ZDefocusCImg Automatic Layer Spacing "
                        "off)",
                        dict(_DEPTH1[0], autoLayerSpacing=False, layers=10),
                        dict(_DEPTH1[1], autoLayerSpacing=0, layers=10),
                        "depth2"),
    zdefocus_param_case("layer setup, 10 layers, curve 0.5 "
                        "(ZDefocusCImg Layer Setup, Layer Curve)",
                        dict(_DEPTH1[0], output="layer setup",
                             autoLayerSpacing=False, layers=10,
                             layerCurve=.5),
                        dict(_DEPTH1[1], output="Layer Setup",
                             autoLayerSpacing=0, layers=10, layerCurve=.5),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    zdefocus_param_case("layer setup, 10 layers, curve -0.5 "
                        "(ZDefocusCImg Layer Setup, Layer Curve)",
                        dict(_DEPTH1[0], output="layer setup",
                             autoLayerSpacing=False, layers=10,
                             layerCurve=-.5),
                        dict(_DEPTH1[1], output="Layer Setup",
                             autoLayerSpacing=0, layers=10, layerCurve=-.5),
                        "zdepth_ramp", image="ramp", channels="rgba"),
    # The filter: shape 0.5 (flat, then the Gaussian's falloff), and the
    # aspect ratio (width over height) of the disc.
    zdefocus_param_case("filter shape 0.5 (ZDefocusCImg Filter Shape)",
                        dict(_DEPTH1[0], shape=.5),
                        dict(_DEPTH1[1], filterShape=.5), "depth2"),
    # With non-square pixels (the cases' PAR 1.0667) and aspect 2, the
    # disc is 0.13 pixel wider than the reference's (1.7e-3 at its edge).
    zdefocus_param_case("aspect 2 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], aspect=2.),
                        dict(_DEPTH1[1], aspectRatio=2.), "depth2",
                        tolerance=2e-3),
    zdefocus_param_case("aspect 0.5 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], aspect=.5),
                        dict(_DEPTH1[1], aspectRatio=.5), "depth2"),
    # The Bladed filter on the impulse (a blur radius of 10, the level
    # radius 10.09, 9.46 pixels along x at the PAR 1.0667: corners at 11.09
    # and 10.46, the reference's at 11.5 and 10.5): its defaults (5 blades,
    # roundness 0.2, an inner polygon at 0.8 of brightness 0.8), each
    # control, and the aspect ratio. Tolerance 2.5e-3 (up to 2.2e-3 at the
    # edge pixels): the maintainer chose a size that follows the blur radius
    # continuously (corners at r + 1), and the reference's goes in steps of
    # one pixel (corners at ceil(r) + 1/2), up to half a pixel apart.
    zdefocus_param_case("bladed (ZDefocusCImg Bladed)",
                        dict(_DEPTH1[0], filter_type="bladed"),
                        dict(_DEPTH1[1], filterType="Bladed"), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, 6 blades, roundness 0, rotation 90 "
                        "(ZDefocusCImg Blades, Roundness, Rotation)",
                        dict(_DEPTH1[0], filter_type="bladed", blades=6,
                             roundness=0., rotation=90.),
                        dict(_DEPTH1[1], filterType="Bladed", blades=6,
                             roundness=0., rotation=90.), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, roundness -0.5 (ZDefocusCImg Roundness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             roundness=-.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             roundness=-.5), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, inner size 0.5, feather 0.2, brightness "
                        "0.3 (ZDefocusCImg Inner Size, Inner Feather, "
                        "Inner Brightness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             inner_size=.5, inner_feather=.2,
                             inner_brightness=.3),
                        dict(_DEPTH1[1], filterType="Bladed",
                             innerSize=.5, innerFeather=.2,
                             innerBrightness=.3), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, catadioptric 0.5 (ZDefocusCImg "
                        "Catadioptric, Catadioptric Size)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             catadioptric=True, catadioptric_size=.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             catadioptric=1, catadioptricSize=.5), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    zdefocus_param_case("bladed, aspect 0.5 (ZDefocusCImg Aspect Ratio)",
                        dict(_DEPTH1[0], filter_type="bladed", aspect=.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             aspectRatio=.5), "depth2",
                        tolerance=_BLADED_TOLERANCE),
    # A fractional blur radius (3.5, the level radius 3.46, 3.24 pixels
    # along x: corners at 4.46 and 4.24, the reference's at 4.5 and 4.5),
    # where the sizes differ most for this small kernel: tolerance 6e-3
    # (5.5e-3 at an edge pixel), for the same reason as above. The interior
    # (the 5 x 5 pixels at the center, away from the edge pixels) is
    # checked within 2e-3: it is 1.6e-3 brighter, as the filter's area is
    # 9% smaller.
    zdefocus_param_case("bladed, Size 7 (ZDefocusCImg Bladed: a fractional "
                        "blur radius)",
                        dict(_DEPTH1[0], filter_type="bladed", size=7.),
                        dict(_DEPTH1[1], filterType="Bladed", size=7.),
                        "depth2", tolerance=6e-3),
    zdefocus_param_case("bladed, Size 7, interior (ZDefocusCImg Bladed: a "
                        "fractional blur radius)",
                        dict(_DEPTH1[0], filter_type="bladed", size=7.),
                        dict(_DEPTH1[1], filterType="Bladed", size=7.),
                        "depth2", region=(14, 14, 19, 19), tolerance=2e-3),
    # The interior (13 x 13 pixels at the center) of two of the cases above,
    # within 1e-3 (2.8e-4 and 8.2e-4), where their controls move the
    # reference by 2.1e-3 and 3.3e-3 (the edge pixels differ by up to
    # 2.2e-3, because of the size, so the whole image does not show them).
    zdefocus_param_case("bladed, inner size 0.5, feather 0.2, brightness "
                        "0.3, interior (ZDefocusCImg Inner Size, Inner "
                        "Feather, Inner Brightness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             inner_size=.5, inner_feather=.2,
                             inner_brightness=.3),
                        dict(_DEPTH1[1], filterType="Bladed",
                             innerSize=.5, innerFeather=.2,
                             innerBrightness=.3), "depth2",
                        region=(10, 10, 23, 23)),
    zdefocus_param_case("bladed, roundness -0.5, interior (ZDefocusCImg "
                        "Roundness)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             roundness=-.5),
                        dict(_DEPTH1[1], filterType="Bladed",
                             roundness=-.5), "depth2",
                        region=(10, 10, 23, 23)),
    # In focus, without Blur Inside: level 0 is not blurred, whatever the
    # filter (the image passes through).
    zdefocus_param_case("bladed, in focus, blur inside off (ZDefocusCImg "
                        "Bladed: level 0)",
                        dict(_DEPTH1[0], filter_type="bladed", center=2.,
                             blur_dof=False),
                        dict(_DEPTH1[1], filterType="Bladed", focus=2.,
                             blurInside=0), "depth2"),
    # The Filter Shape Setup of the Bladed filter with an inner polygon
    # (255 x 255 pixels, peak 1), one pixel in 4x4 over its center (a box of
    # 121 pixels, within the polygon), where the inner controls move the
    # reference by 0.5. Tolerance 5e-3 (3.8e-3 near the end of the feather):
    # the polygon of the setup has its corners at 127.5 pixels, the
    # reference's at about 128 (the continuous size, as above).
    zdefocus_param_case("bladed, filter shape setup, inner size 0.5, "
                        "feather 0.2, brightness 0.3 (ZDefocusCImg Filter "
                        "Shape Setup)",
                        dict(_DEPTH1[0], filter_type="bladed",
                             output="filter shape setup", inner_size=.5,
                             inner_feather=.2, inner_brightness=.3),
                        dict(_DEPTH1[1], filterType="Bladed",
                             output="Filter Shape Setup", innerSize=.5,
                             innerFeather=.2, innerBrightness=.3), "depth2",
                        region=(67, 67, 188, 188, 4), nuke_par=1.,
                        tolerance=5e-3),
    # The Image filter on the impulse (the Filter is bokeh_kernel, 16 x 8),
    # with the Cubic (the default) and Impulse filters, its Filter Channel
    # and Use Input Channels: the reference's kernel is half a pixel off its
    # center (a documented difference). The reference's Legacy Resize Mode
    # (on its new nodes, a mode for older scripts) is off: ZDefocusCImg does
    # not have it.
    zdefocus_param_case("image, cubic (ZDefocusCImg Image Filter)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False),
                        dict(_DEPTH1[1], filterType="Image"),
                        "depth2", filter="bokeh_kernel"),
    zdefocus_param_case("image, impulse (ZDefocusCImg Image Filter)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             image_filter="impulse"),
                        dict(_DEPTH1[1], filterType="Image",
                             imageFilter="Impulse"),
                        "depth2", filter="bokeh_kernel"),
    zdefocus_param_case("image, filter channel red (ZDefocusCImg Filter "
                        "Channel)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             filter_channel=Script("rgba.red")),
                        dict(_DEPTH1[1], filterType="Image",
                             filterChannel="R"),
                        "depth2", filter="bokeh_kernel"),
    # The red of the Filter goes from -0.5 to 1.44: Clamp Image Filter
    # clamps it to [0, 1].
    zdefocus_param_case("image, filter channel red, clamp (ZDefocusCImg "
                        "Clamp Image Filter)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             filter_channel=Script("rgba.red"),
                             clamp_image_filter=True),
                        dict(_DEPTH1[1], filterType="Image",
                             filterChannel="R", clampImageFilter=1),
                        "depth2", filter="bokeh_kernel"),
    zdefocus_param_case("image, use input channels (ZDefocusCImg Use Input "
                        "Channels)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False,
                             use_input_channels=True),
                        dict(_DEPTH1[1], filterType="Image",
                             useInputChannels=1),
                        "depth2", filter="bokeh_kernel"),
    # In focus, without Blur Inside: level 0 is not blurred, whatever the
    # filter (the image passes through).
    zdefocus_param_case("image, in focus, blur inside off (ZDefocusCImg "
                        "Image: level 0)",
                        dict(_DEPTH1[0], filter_type="image",
                             legacy_resize_mode=False, center=2.,
                             blur_dof=False),
                        dict(_DEPTH1[1], filterType="Image", focus=2.,
                             blurInside=0),
                        "depth2", filter="bokeh_kernel"),
    # Gamma correction (2.2 between 0 and 1), on the ramp.
    zdefocus_param_case("gamma correction (ZDefocusCImg Gamma Correction)",
                        dict(_DEPTH1[0], bloom_gamma=True),
                        dict(_DEPTH1[1], bloomGamma=1), "depth2",
                        image="ramp"),
    # Bloom: the highlights (luminance above the threshold) are multiplied
    # by 1 + (gain - 1)*R/Rmax before the blur, R the radius of their kernel
    # level and Rmax that of the last level (the reference divides by
    # Maximum Size, see KNOWN). The defaults (threshold 0.8, gain 2), on the
    # ramp, where the reference's Rec. 601 luma and our Rec. 709 luminance
    # select other pixels (see KNOWN); then threshold 0.5 and gain 4 on the
    # grey ramp (R = G = B, the same luminance with any weights) at a blur
    # of 10 at Maximum Size 20, 40 and 80 (R = 10.20, 10.09 and 9.70, Rmax =
    # 19.14, 39.14 and 79.13: the boost 2.60, 1.77 and 1.37, the
    # reference's 2.53, 1.76 and 1.36). The tolerance of these three is
    # relative above 1 (up to 5.7 here): the differences grow with the
    # boosted values. From x = 5: the leftmost 5 columns differ a little
    # more than the rest. The default bloom case covers the whole image.
    zdefocus_param_case("bloom (ZDefocusCImg Bloom)",
                        dict(_DEPTH1[0], bloom=True),
                        dict(_DEPTH1[1], bloom=1), "depth2", image="ramp"),
] + [
    zdefocus_param_case("bloom threshold 0.5, gain 4, maximum %g "
                        "(ZDefocusCImg Bloom Threshold, Bloom Gain)" % m,
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., max_size=m),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., maxSize=m), "depth2",
                        image="grey_ramp", region=(5, 0, 32, 32),
                        relative="rgb")
    for m in (20., 40., 80.)
] + [
    # The out-of-focus pixels of level 0 (a blur of 0.2, not blurred) are
    # not boosted (the reference boosts them, see KNOWN); without Blur
    # Inside, which the reference does not apply to them. At square
    # pixels, and at the cases' PAR (1.0667), where the reference boosts
    # them by another amount.
    zdefocus_param_case("bloom, level 0, gain 4 (ZDefocusCImg Bloom)",
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., blur_dof=False),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., blurInside=0), "depth_r02",
                        image="grey_ramp", nuke_par=1.),
    zdefocus_param_case("bloom, level 0, gain 4, PAR 1.0667 (ZDefocusCImg "
                        "Bloom)",
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., blur_dof=False),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., blurInside=0), "depth_r02",
                        image="grey_ramp"),
    # The Bloom leaves the in-focus pixels unchanged (focus 2, Blur Inside
    # off): the ramp passes through.
    zdefocus_param_case("bloom, in focus (ZDefocusCImg Bloom)",
                        dict(_DEPTH1[0], bloom=True, bloom_threshold=.5,
                             bloom_gain=4., center=2., blur_dof=False),
                        dict(_DEPTH1[1], bloom=1, bloomThreshold=.5,
                             bloomGain=4., focus=2., blurInside=0),
                        "depth2", image="ramp"),
    # Blur Inside on level 0 (a blur of 0.2, which the defocus does not
    # blur): the impulse gets the 3x3 Blur Inside kernel, as in focus.
    zdefocus_param_case("blur inside, level 0 (ZDefocusCImg Blur Inside)",
                        dict(_DEPTH1[0]), dict(_DEPTH1[1]), "depth_r02",
                        tolerance=1e-5),
    # Depth of Field 0.4: the blur radius is Size*(|1 - C/Z| - 0.2) = 6.
    zdefocus_param_case("depth of field 0.4 (ZDefocusCImg Depth of Field)",
                        dict(_DEPTH1[0], dof=.4),
                        dict(_DEPTH1[1], depthOfFocus=.4), "depth2"),
    # Fill Foreground off: the blurred near half (Z 0.5) over the half in
    # focus.
    zdefocus_param_case("fill foreground off (ZDefocusCImg Fill Foreground)",
                        dict(_DEPTH1[0], fill_foreground=False,
                             blur_dof=False),
                        dict(_DEPTH1[1], fillForeground=0, blurInside=0),
                        "zdepth_split", image="ramp"),
    # Mix and the channels (alpha not processed: the premultiplied
    # image's alpha passes through).
    zdefocus_param_case("mix 0.5 (ZDefocusCImg Mix)",
                        dict(_DEPTH1[0], mix=.5),
                        dict(_DEPTH1[1], mix=.5), "depth2", image="ramp"),
    # The Mask (0 on the left, 1 on the right, a ramp between), and with
    # Invert Mask and Fringe.
    zdefocus_param_case("mask (ZDefocusCImg Mask)", dict(_DEPTH1[0], **MASKED),
                        dict(_DEPTH1[1]), "depth2", image="ramp",
                        mask="mask"),
    zdefocus_param_case("mask, inverted, fringe (ZDefocusCImg Invert Mask, "
                        "Fringe)",
                        dict(_DEPTH1[0], invert_mask=True, fringe=True,
                             **MASKED),
                        dict(_DEPTH1[1], maskInvert=1, maskFringe=1),
                        "depth2", image="ramp", mask="mask"),
    zdefocus_param_case("channels rgb (ZDefocusCImg Process A off)",
                        dict(_DEPTH1[0], channels=Script("rgb")),
                        dict(_DEPTH1[1], NatronOfxParamProcessA=0), "depth2",
                        image="premult", channels="rgba"),
]

# DirBlur2 (#544): the mean of nearest-pixel samples, back along a direction
# (Linear), towards the centre (Zoom) or around it (Radial, in degrees).
# Outside of the format, Linear reads the nearest pixel of the format;
# outside of the Source, all three read black. The channels that are not
# blurred keep the Source (the reference's Linear gives them the value of the
# left edge of the format: documented, not copied).
# A negative Length blurs Zoom away from the centre and Radial clockwise.
# The reference's menu creates DirBlurWrapper, which the cases compare with
# DirBlur2; its inner step, DirBlur, is compared with DirBlur2Bare, obsolete
# (kept out of the menus), in its Quality cases only: the two differ only at
# Quality 2 and above.
DIRBLUR2 = ofx_id("DirBlur2")
DIRBLUR2_BARE = ofx_id("DirBlur2Bare")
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
             "invert_mask": "maskInvert"}
_DB_VALUES = {"zoom": "Zoom", "radial": "Radial", "linear": "Linear",
              "rgba.red": "R", "rgba.green": "G", "rgba.blue": "B",
              "rgba.alpha": "A", True: 1, False: 0}


# Positions: the reference samples pixel (x, y) at (x, y), DirBlur2 at its
# centre, (x + 0.5, y + 0.5) (OFX): the reference's BlurCenter and target
# are DirBlur2's minus half a pixel. At a Quality q above 1, the reference
# divides that position by q in the image q times smaller, which puts its
# centre (q - 1) / 2 pixels up and to the right of DirBlur2's (documented
# below); the cases of the options at Quality 3 shift by q / 2 = 1.5 pixels
# instead, so that both blur the same image.
def _db_params(knobs, shift=.5):
    """DirBlur2's params from the reference's knobs (positions in pixels).

    shift: what DirBlur2's positions add to the reference's, in pixels.
    """
    params = {}
    for knob, value in knobs.items():
        if knob in ("BlurCenter", "target"):
            params["center" if knob == "BlurCenter" else "target"] = [
                cx(value[0] + shift), value[1] + shift]
        elif knob == "BlurLayer":
            params.update(_DB_LAYERS[value])
        else:
            params[_DB_KNOBS[knob]] = _DB_VALUES.get(value, value)
    return params


# DirBlur2 with few samples (Samples up to _DB_FEW): the quality check (see
# harness.run_quality_case()). How a point-sampling blur places its few
# samples is not a feature to copy: DirBlur2's render must be at most as far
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
                  "zoom, alpha not blurred, Quality 3",
                  "zoom, alpha not blurred, Quality 3, RGB",
                  "zoom, Source smaller than the format, Quality 3")


def _db(name, knobs, node="DirBlurWrapper", shift=.5, **kwargs):
    """A DirBlur2 case: the reference's knobs, RGBA of "hash" compared.

    With few samples, the quality criterion instead (see _DB_QUALITY).
    The reference is its node `node`, whose name starts the case name:
    DirBlurWrapper, the node of its menu, compares DirBlur2, and DirBlur,
    its inner step, DirBlur2Bare (its Quality cases only).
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
                (DIRBLUR2_BARE if node == "DirBlur" else DIRBLUR2,
                 _db_params(knobs, shift)),
                **dict(dict(input="hash", channels="rgba"), **kwargs))


def _db_rod(name, knobs, **kwargs):
    """A DirBlur2 case that compares the regions of definition (bbox).

    The region may be larger than the reference's, never smaller
    ("encloses"): DirBlur2 grows the Source by the reach of the samples, the
    same on every side, plus one pixel, where the reference's Zoom is one
    pixel smaller than that at the bottom left, even though its samples
    read the Source there, and its Linear is rounded to its own residues
    (the maintainer's decisions of 2026-12-10 and 2026-12-11); its Radial
    box is that of the circle around its centre, half a pixel lower left
    than DirBlur2's (see _db_params()). Where the reference's region holds
    pixels that cannot read the Source (Zoom with a negative Length, Radial
    with a Pixel Aspect other than 1), DirBlur2's is smaller on those sides:
    a documented difference (KNOWN).
    """
    return _db(name + ", RoD", knobs,
               **dict(dict(compare="rod", tolerance=1e-6, encloses=True),
                      **kwargs))


# Quality: DirBlurWrapper renders its inner DirBlur on the input made
# Quality times smaller (each pixel the mean of a box of Quality by Quality
# pixels), with Length and Center divided by Quality, and enlarges the
# result bilinearly. Its knobs are DirBlur's.


_DB_LIN = {"BlurType": "linear"}
# DirBlur2's default Center and Target, (320, 240) and (480, 240), are
# canonical: pixels (300, 240) and (450, 240) at the PAR of the tests, where
# the reference's defaults are pixels (320, 240) and (480, 240). The reference
# is set to ours, which stay at their defaults, minus half a pixel (see
# _db_params()).
_DB_DEFPOS = {"nuke_post": "n['BlurCenter'].setValue([299.5, 239.5])\n"
                           "n['target'].setValue([449.5, 239.5])"}
_DB_RAD = {"BlurType": "radial"}
_DB_C = {"BlurCenter": [10, 20]}
# A Source larger than the format: the reference's input grown by AdjBBox 6
# and 3 (5 and 3 pixels at the PAR), ours a Source on that box.
_DB_BIG = {"input": None, "nuke_inputs": ["hash"],
           "clips": {"Source": "hash_big"},
           "nuke_post": "a = nuke.nodes.AdjBBox(inputs=[n.input(0)])\n"
                        "a['numpixels'].setValue([6, 3])\nn.setInput(0, a)"}
CASES += [
    # --- Zoom (the default Type)
    # The defaults: Zoom, Length 5, centre (320, 240), R, G and B blurred,
    # alpha kept.
    _db("defaults", {}, input="hash_holdout", **_DB_DEFPOS),
    _db("zoom, length 6", dict(_DB_C, BlurLength=6)),
    _db("zoom, length 4, samples 3",
        {"BlurLength": 4, "Samples": 3, "BlurCenter": [16, 16]},
        input="ramp"),
    # Samples 3 and 5: one sample less than length * samples, but not at
    # the length exactly from the centre
    _db("zoom, length 4, samples 5",
        dict(_DB_C, BlurLength=4, Samples=5)),
    _db("zoom, length 3.5", {"BlurLength": 3.5, "BlurCenter": [16.5, 16.5]}),
    _db("zoom, length 0", dict(_DB_C, BlurLength=0)),
    _db("zoom, length 100", dict(_DB_C, BlurLength=100)),
    # (centre (-6.3, -9.6), outside of the image, not (10, 20): from a centre
    # on a whole pixel, some samples fall exactly half-way between two
    # pixels, whose rounding is not compared, the maintainer's decision of
    # 2026-12-10; and a centre in the image between pixels shows the row of
    # the centre, documented below)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match: 1 of the 256 samples of a pixel falls on the other
    # side of a pixel edge)
    _db("zoom, samples 64",
        {"BlurLength": 4, "Samples": 64, "BlurCenter": [-6.3, -9.6]},
        tolerance=2.5e-3),
    # A centre outside of the image: Zoom reads black below and left of it
    # too
    _db("zoom, centre bottom left",
        {"BlurLength": 6, "BlurCenter": [-200, -100]}),
    _db("zoom, centre right", {"BlurLength": 10, "BlurCenter": [40, 8]}),
    _db("zoom, BlurLayer rgba", dict(_DB_C, BlurLayer="rgba", BlurLength=6),
        input="hash_holdout"),
    _db("zoom, BlurLayer rgba.red",
        dict(_DB_C, BlurLayer="rgba.red", BlurLength=6),
        input="hash_alpha_ramp"),
    # holdout: the held samples are left out and the walk goes on, up to
    # the centre (rounded to a pixel); the divisor stays the same
    _db("zoom, holdout alpha", dict(_DB_C, BlurLength=6, holdout="rgba.alpha"),
        input="hash_holdout"),
    _db("zoom, holdout red, samples 3",
        {"BlurLength": 6, "BlurCenter": [10.4, 19.7], "Samples": 3,
         "holdout": "rgba.red"}, input="hash_holdout"),
    _db("zoom, holdout alpha, length 20",
        {"BlurLength": 20, "BlurCenter": [12.6, 14.5],
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    _db("zoom, UseTarget", dict(_DB_C, BlurLength=6, UseTarget=True)),
    _db("zoom, PixelAspect 2", dict(_DB_C, BlurLength=6, PixelAspect=2)),
    # Quality: the blur of the Source made Quality times smaller (its whole
    # part), with Length and Center divided by it, enlarged; an odd Quality
    # on both axes and with a centre (an even one is a documented difference)
    _db("zoom, length 13, Quality 2.7",
        dict(_DB_C, BlurLength=13, Quality=2.7)),
    # DirBlur2Bare: its whole part divides Length (Linear, Zoom) and the
    # centre (Zoom, Radial), at full resolution
    _db("zoom, length 13, Quality 2.7",
        dict(_DB_C, BlurLength=13, Quality=2.7), node="DirBlur"),
    _db("zoom, length 13, Quality 3", dict(_DB_C, BlurLength=13, Quality=3)),
    _db("zoom, length -6, Quality 3.5",
        dict(_DB_C, BlurLength=-6, Quality=3.5)),
    _db("zoom, length 0, Quality 3", dict(_DB_C, BlurLength=0, Quality=3)),
    _db("radial, length 20, Quality 3",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[21, 41], Quality=3)),
    _db("linear, Quality 3, samples 2",
        dict(_DB_LIN, BlurAngle=30, Quality=3, Samples=2)),
    _db("linear, length 9, angle 100, Quality 3",
        dict(_DB_LIN, BlurLength=9, BlurAngle=100, Quality=3)),
    # Quality 3 with each option: Holdout, Pixel Offset, mix and mask, a
    # channel that is not blurred, a Source smaller than the format (the
    # centre shifted by 1.5 pixels, see _db_params())
    # (RGB only: the alpha, not blurred, is the other documented difference)
    _db("zoom, holdout alpha, Quality 3",
        dict(_DB_C, BlurLength=6, holdout="rgba.alpha", Quality=3),
        input="hash_holdout", channels="rgb"),
    _db("zoom, pixeloffset 2, Quality 3",
        dict(_DB_C, BlurLength=6, pixeloffset=2, Quality=3)),
    _db("zoom, mix 0.5, Quality 3",
        dict(_DB_C, BlurLength=6, Quality=3, mix=.5)),
    _db("zoom, mask, Quality 3", dict(_DB_C, BlurLength=6, Quality=3),
        input=None, nuke_inputs=["hash", "mask"],
        clips={"Source": "hash", "Mask": "mask"}),
    _db("zoom, mask inverted", dict(_DB_C, BlurLength=6, invert_mask=True),
        input=None, nuke_inputs=["hash", "mask"],
        clips={"Source": "hash", "Mask": "mask"}),
    _db("zoom, alpha not blurred, Quality 3",
        dict(_DB_C, BlurLength=6, Quality=3), input="hash_alpha_ramp"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    _db("zoom, alpha not blurred, Quality 3, RGB",
        dict(_DB_C, BlurLength=6, Quality=3), input="hash_alpha_ramp",
        channels="rgb"),
    # (the pixels in the reference's region of definition: DirBlur2's is
    # larger, the maintainer's decision of 2026-12-11, and outside of it the
    # blur of the boxes beyond the Source shows, where the reference's is cut)
    _db("zoom, Source smaller than the format, Quality 3",
        {"BlurCenter": [16, 16], "Quality": 3}, input="element",
        channels="rgb", region=(1, 1, 20, 29)),
    # pixeloffset: the first samples count as black
    _db("zoom, pixeloffset 1", dict(_DB_C, BlurLength=6, pixeloffset=1)),
    # (centre (-6.3, -9.6), not (10, 20): ties and the row of the centre, as
    # for "zoom, samples 64")
    _db("zoom, pixeloffset 2.5, samples 2",
        {"BlurLength": 6, "pixeloffset": 2.5, "Samples": 2,
         "BlurCenter": [-6.3, -9.6]}),
    # a pixel closer to the centre than one step is its own first sample, as
    # any pixel: black with Pixel Offset 1 (the centre between pixels), but
    # kept at the centre, which has no direction
    _db("zoom, pixeloffset 1, centre between pixels",
        {"BlurCenter": [10.5, 20.5], "BlurLength": 6, "pixeloffset": 1}),
    # (one step is a third of a pixel: only (10, 20) is that close)
    _db("zoom, pixeloffset 1, samples 3, centre between pixels",
        {"BlurCenter": [10.2, 20.1], "BlurLength": 6, "pixeloffset": 1,
         "Samples": 3}, region=(9, 19, 12, 22)),
    # and a negative Pixel Offset adds its samples to it (the reference adds
    # none: documented below), on row 20, a horizontal ray
    _db("zoom, pixeloffset -2, centre between pixels",
        {"BlurCenter": [10.5, 20], "BlurLength": 6, "pixeloffset": -2},
        region=(8, 20, 14, 21)),
    # with a negative Length, the pixels near the centre are blurred like the
    # others: Pixel Offset 1 does not make them black, -2 adds samples (the
    # four pixels around the centre)
    _db("zoom, length -6, pixeloffset 1, centre between pixels",
        {"BlurCenter": [10.5, 20.5], "BlurLength": -6, "pixeloffset": 1},
        region=(10, 20, 12, 22)),
    _db("zoom, length -6, pixeloffset -2, centre between pixels",
        {"BlurCenter": [10.5, 20.5], "BlurLength": -6, "pixeloffset": -2},
        region=(10, 20, 12, 22)),
    # and the pixel at the centre is kept
    _db("zoom, length -6, pixeloffset 1, at the centre",
        dict(_DB_C, BlurLength=-6, pixeloffset=1), region=(9, 19, 12, 22)),
    # on a vertical ray, Pixel Offset 1 makes both pixels near the centre
    # black
    _db("zoom, pixeloffset 1, centre between pixels on its column",
        {"BlurCenter": [10, 20.5], "BlurLength": 6, "pixeloffset": 1},
        region=(9, 19, 12, 23)),
    # (on the row of the centre, the reference gives the pixel just left of
    # the centre the value of the pixel nearest the centre: documented below)
    _db("zoom, length -6, centre between pixels on its row",
        {"BlurCenter": [10.5, 20], "BlurLength": -6}, region=(8, 20, 14, 21)),
    _db("zoom, pixeloffset 1, centre between pixels on its row",
        {"BlurCenter": [10.5, 20], "BlurLength": 6, "pixeloffset": 1},
        region=(8, 20, 14, 21)),
    _db("zoom, centre between pixels on its row, past the middle",
        {"BlurCenter": [10.6, 20], "BlurLength": 6}, region=(8, 20, 14, 21)),
    # Outside of its box, the reference's Source repeats its edges, which the
    # channels that are not blurred keep: RGB only
    _db("zoom, Source smaller than the format",
        {"BlurCenter": [16, 16]}, input="element", channels="rgb"),
    # --- Radial
    _db("radial, defaults", dict(_DB_RAD, BlurCenter=[10.5, 20.5]),
        input="hash_holdout"),
    _db("radial, length 20", dict(_DB_RAD, BlurLength=20,
                                  BlurCenter=[10.5, 20.5])),
    _db("radial, length 8, samples 3",
        dict(_DB_RAD, BlurLength=8, Samples=3, BlurCenter=[16.5, 16.5]),
        input="ramp"),
    # The vertical line through a centre on a whole pixel (#560; the
    # reference's turn of it is documented below, not copied)
    _db("radial, centre on a whole pixel",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[16, 16])),
    _db("radial, centre on a whole pixel, length 2, PixelAspect 2",
        dict(_DB_RAD, BlurLength=2, BlurCenter=[16, 16], PixelAspect=2)),
    # Centres on whole and quarter pixels, where many samples are ties (the
    # nearest pixel is half-way between two)
    _db("radial, centre on a whole pixel, length 30, samples 2",
        dict(_DB_RAD, BlurLength=30, BlurCenter=[16, 12], Samples=2)),
    _db("radial, centre on quarter pixels, length 180",
        dict(_DB_RAD, BlurLength=180, BlurCenter=[16.25, 16.75])),
    _db("radial, centre on quarter pixels, length 90",
        dict(_DB_RAD, BlurLength=90, BlurCenter=[15.75, 16.75])),
    _db("radial, length 0", dict(_DB_RAD, BlurLength=0,
                                 BlurCenter=[10.5, 20.5])),
    # beyond a turn: the samples go on turning
    _db("radial, length 400",
        dict(_DB_RAD, BlurLength=400, BlurCenter=[16.5, 16.5])),
    _db("radial, samples 64",
        dict(_DB_RAD, BlurLength=5, Samples=64, BlurCenter=[16.5, 16.5])),
    # Far from the centre, the samples are asin(1 / distance) apart
    _db("radial, centre top left",
        dict(_DB_RAD, BlurLength=10, BlurCenter=[-20.2, 50.6])),
    _db("radial, centre bottom left, length 20, samples 2",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[-30, -30], Samples=2)),
    _db("radial, BlurLayer rgba.red",
        dict(_DB_RAD, BlurLayer="rgba.red", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    _db("radial, holdout alpha",
        dict(_DB_RAD, BlurLength=10, BlurCenter=[10.5, 20.5],
             holdout="rgba.alpha"), input="hash_holdout"),
    _db("radial, UseTarget",
        dict(_DB_RAD, BlurLength=10, BlurCenter=[10.5, 20.5],
             UseTarget=True)),
    _db("radial, pixeloffset 2",
        dict(_DB_RAD, BlurLength=10, BlurCenter=[10.5, 20.5],
             pixeloffset=2)),
    _db("radial, length 20, PixelAspect 1.5",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[10.5, 20.5],
             PixelAspect=1.5)),
    _db("radial, length 20, Quality 2",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[21, 41], Quality=2)),
    _db("radial, length 20, Quality 2",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[21, 41], Quality=2),
        node="DirBlur"),
    _db("radial, Source smaller than the format",
        dict(_DB_RAD, BlurLength=10, BlurCenter=[16, 16]), input="element",
        channels="rgb"),
    # --- Linear
    _db("linear, defaults", _DB_LIN, input="hash_holdout"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    _db("linear, defaults, RGB", _DB_LIN, input="hash_holdout",
        channels="rgb"),
    _db("linear, length 5, angle 45",
        dict(_DB_LIN, BlurLength=5, BlurAngle=45)),
    _db("linear, length 3.5, angle 0, samples 2",
        dict(_DB_LIN, BlurLength=3.5, BlurAngle=0, Samples=2)),
    _db("linear, length 6, angle -110",
        dict(_DB_LIN, BlurLength=6, BlurAngle=-110), input="ramp"),
    _db("linear, angle 270", dict(_DB_LIN, BlurAngle=270)),
    _db("linear, length 0", dict(_DB_LIN, BlurLength=0),
        input="hash_alpha_ramp"),
    _db("linear, length 0.4", dict(_DB_LIN, BlurLength=.4),
        input="hash_alpha_ramp"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    _db("linear, length 0.4, RGB", dict(_DB_LIN, BlurLength=.4),
        input="hash_alpha_ramp", channels="rgb"),
    # (angle 30.3, not 30: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    _db("linear, length 100", dict(_DB_LIN, BlurLength=100, BlurAngle=30.3)),
    _db("linear, samples 64", dict(_DB_LIN, BlurLength=3, Samples=64)),
    # The channels that are not blurred keep the Source (the reference's: the
    # left edge of the format, documented below)
    _db("linear, alpha not blurred", _DB_LIN, input="hash_alpha_ramp"),
    # (the blurred channels only, here and below: the channels that are not
    # blurred are a documented difference)
    _db("linear, alpha not blurred, RGB", _DB_LIN, input="hash_alpha_ramp",
        channels="rgb"),
    # (angle 120.3, not 120: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    _db("linear, alpha not blurred, length 10, angle 120.3",
        dict(_DB_LIN, BlurLength=10, BlurAngle=120.3), input="hash_alpha_ramp"),
    _db("linear, alpha not blurred, length 10, angle 120.3, RGB",
        dict(_DB_LIN, BlurLength=10, BlurAngle=120.3), input="hash_alpha_ramp",
        channels="rgb"),
    _db("linear, BlurLayer rgba", dict(_DB_LIN, BlurLayer="rgba"),
        input="hash_alpha_ramp"),
    _db("linear, BlurLayer rgba.red", dict(_DB_LIN, BlurLayer="rgba.red"),
        input="hash_alpha_ramp"),
    _db("linear, BlurLayer rgba.red, R", dict(_DB_LIN, BlurLayer="rgba.red"),
        input="hash_alpha_ramp", channels="r"),
    _db("linear, BlurLayer alpha", dict(_DB_LIN, BlurLayer="alpha"),
        input="hash_alpha_ramp"),
    _db("linear, BlurLayer alpha, A", dict(_DB_LIN, BlurLayer="alpha"),
        input="hash_alpha_ramp", channels="a"),
    _db("linear, BlurLayer none", dict(_DB_LIN, BlurLayer="none"),
        input="hash_alpha_ramp"),
    _db("linear, holdout alpha", dict(_DB_LIN, holdout="rgba.alpha"),
        input="hash_holdout"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    _db("linear, holdout alpha, RGB", dict(_DB_LIN, holdout="rgba.alpha"),
        input="hash_holdout", channels="rgb"),
    _db("linear, pixeloffset 2", dict(_DB_LIN, pixeloffset=2)),
    # UseTarget: the direction from the centre to the target
    _db("linear, UseTarget",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[20, 10], target=[3, 30])),
    # The default centre and target, (320, 240) and (480, 240): to the right
    # (#561)
    _db("linear, UseTarget, defaults", dict(_DB_LIN, UseTarget=True),
        **_DB_DEFPOS),
    # Target on Center: no direction, no blur (the reference's: every channel
    # is the left edge of the format, documented below)
    _db("linear, UseTarget, Target on Center",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[16, 16], target=[16, 16]),
        input="hash_alpha_ramp"),
    _db("linear, UseTarget, Target on Center, samples 4, Quality 2, "
        "PixelAspect 2",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[5, 25], target=[5, 25],
             Samples=4, Quality=2, PixelAspect=2), input="hash_alpha_ramp"),
    _db("linear, UseTarget, Target on Center, samples 4, Quality 2, "
        "PixelAspect 2",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[5, 25], target=[5, 25],
             Samples=4, Quality=2, PixelAspect=2), input="hash_alpha_ramp",
        node="DirBlur"),
    # PixelAspect: the blur is done with pixels this many times wider
    _db("linear, UseTarget, PixelAspect 2",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[10, 20], target=[25, 3],
             PixelAspect=2)),
    _db("linear, PixelAspect 0.5",
        dict(_DB_LIN, BlurAngle=30, PixelAspect=.5)),
    _db("linear, Quality 2, samples 2",
        dict(_DB_LIN, BlurAngle=30, Quality=2, Samples=2)),
    _db("linear, Quality 2, samples 2",
        dict(_DB_LIN, BlurAngle=30, Quality=2, Samples=2), node="DirBlur"),
    # --- The region of definition (bbox) of each Type: the Source grown
    # by the blur, for Length 0, 5 and 100, Use Target, Quality, centres
    # inside and outside, and Sources smaller and larger than the format
    _db_rod("zoom, defaults", {}, **_DB_DEFPOS),
    _db_rod("zoom, length 0", {"BlurLength": 0}),
    _db_rod("zoom, length 100", {"BlurLength": 100}, **_DB_DEFPOS),
    _db_rod("zoom, centre bottom left, length 10.7",
            {"BlurLength": 10.7, "BlurCenter": [-50, -30]}),
    _db_rod("zoom, centre 320.6,240.4",
            {"BlurCenter": [320.6, 240.4]}),
    _db_rod("zoom, centre 100,80, length 10, Quality 2",
            {"BlurLength": 10, "BlurCenter": [100, 80], "Quality": 2}),
    _db_rod("zoom, centre 100,80, length 10, Quality 2",
            {"BlurLength": 10, "BlurCenter": [100, 80], "Quality": 2},
            node="DirBlur"),
    _db_rod("zoom, centre 100,80, length 10, Quality 3",
            {"BlurLength": 10, "BlurCenter": [100, 80], "Quality": 3}),
    _db_rod("zoom, length 0, Quality 4", {"BlurLength": 0, "Quality": 4}),
    _db_rod("zoom, Source smaller than the format, Quality 3",
            {"BlurCenter": [16, 16], "Quality": 3}, input="element"),
    _db_rod("zoom, length 0.4", {"BlurLength": .4, "BlurCenter": [40, 8]}),
    _db_rod("zoom, Source smaller than the format",
            {"BlurCenter": [16, 16]}, input="element"),
    _db_rod("zoom, Source smaller than the format, centre 0.5,1.4",
            {"BlurCenter": [.5, 1.4]}, input="element"),
    _db_rod("zoom, Source larger than the format", {"BlurCenter": [16, 16]},
            **_DB_BIG),
    _db_rod("radial, defaults", _DB_RAD, **_DB_DEFPOS),
    _db_rod("radial, length 0", dict(_DB_RAD, BlurLength=0)),
    _db_rod("radial, length 100, centre 100.3,7.8",
            dict(_DB_RAD, BlurLength=100, BlurCenter=[100.3, 7.8])),
    _db_rod("radial, Quality 3.5",
            dict(_DB_RAD, BlurCenter=[16, 16], Quality=3.5)),
    _db_rod("radial, Quality 3.5",
            dict(_DB_RAD, BlurCenter=[16, 16], Quality=3.5), node="DirBlur"),
    _db_rod("radial, Source smaller than the format",
            dict(_DB_RAD, BlurCenter=[16, 16]), input="element"),
    _db_rod("radial, Source larger than the format",
            dict(_DB_RAD, BlurCenter=[16, 16]), **_DB_BIG),
    _db_rod("linear, defaults", _DB_LIN),
    _db_rod("linear, length 0", dict(_DB_LIN, BlurLength=0)),
    _db_rod("linear, length 100, angle 30",
            dict(_DB_LIN, BlurLength=100, BlurAngle=30)),
    _db_rod("linear, angle 0", dict(_DB_LIN, BlurAngle=0)),
    _db_rod("linear, angle 90", dict(_DB_LIN, BlurAngle=90)),
    _db_rod("linear, angle 270", dict(_DB_LIN, BlurAngle=270)),
    _db_rod("linear, angle -110, length 7.5",
            dict(_DB_LIN, BlurAngle=-110, BlurLength=7.5)),
    _db_rod("linear, length 100, Quality 2",
            dict(_DB_LIN, BlurLength=100, Quality=2)),
    _db_rod("linear, length 100, Quality 2",
            dict(_DB_LIN, BlurLength=100, Quality=2), node="DirBlur"),
    _db_rod("linear, PixelAspect 0.5", dict(_DB_LIN, PixelAspect=.5)),
    _db_rod("linear, UseTarget, defaults", dict(_DB_LIN, UseTarget=True),
            **_DB_DEFPOS),
    _db_rod("linear, UseTarget, length 100",
            dict(_DB_LIN, UseTarget=True, BlurLength=100,
                 BlurCenter=[10, 20], target=[25, 3])),
    _db_rod("linear, UseTarget, Target on Center",
            dict(_DB_LIN, UseTarget=True, BlurCenter=[16, 16],
                 target=[16, 16])),
    _db_rod("linear, Source smaller than the format", _DB_LIN,
            input="element"),
    _db_rod("linear, Source larger than the format", _DB_LIN, **_DB_BIG),
    # --- Negative Length: Zoom away from the centre, Radial clockwise,
    # Linear as with the positive length
    _db("zoom, length -5", dict(_DB_C, BlurLength=-5)),
    _db("zoom, length -2.5, samples 2",
        {"BlurLength": -2.5, "BlurCenter": [16.5, 16.5], "Samples": 2}),
    # with a holdout: not more than Length rows above the pixel (rounded
    # down) and below it (rounded up)
    _db("zoom, length -5.5, holdout alpha",
        {"BlurLength": -5.5, "BlurCenter": [16.3, 15.6],
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    # a negative Length with a holdout and Samples 2 (centre x 16.31, not
    # 16.3, where a few samples of the walk fall exactly half-way between two
    # pixels, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    _db("zoom, length -6, holdout alpha, samples 2",
        {"BlurLength": -6, "BlurCenter": [16.31, 15.6], "Samples": 2,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    _db("radial, length -20", dict(_DB_RAD, BlurLength=-20,
                                   BlurCenter=[10.5, 20.5])),
    _db("radial, length -10, centre top left",
        dict(_DB_RAD, BlurLength=-10, BlurCenter=[-20.2, 50.6])),
    # (angle 30.3, not 30: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    _db("linear, length -5, angle 30.3",
        dict(_DB_LIN, BlurLength=-5, BlurAngle=30.3)),
    _db("linear, length -5, UseTarget, Target on Center",
        dict(_DB_LIN, BlurLength=-5, UseTarget=True, BlurCenter=[16, 16],
             target=[16, 16]), input="hash_alpha_ramp"),
    _db_rod("zoom, length -5", {"BlurLength": -5, "BlurCenter": [16, 16]}),
    _db_rod("zoom, length -10.7, centre bottom left",
            {"BlurLength": -10.7, "BlurCenter": [-50.5, -30.7]}),
    _db_rod("zoom, length -5, centre 320.6,240.4",
            {"BlurLength": -5, "BlurCenter": [320.6, 240.4]}),
    _db_rod("zoom, length -10, centre 100,80, Quality 2",
            {"BlurLength": -10, "BlurCenter": [100, 80], "Quality": 2}),
    _db_rod("zoom, length -10, centre 100,80, Quality 2",
            {"BlurLength": -10, "BlurCenter": [100, 80], "Quality": 2},
            node="DirBlur"),
    _db_rod("radial, length -20", dict(_DB_RAD, BlurLength=-20,
                                       BlurCenter=[40, 8])),
    _db_rod("linear, length -12, angle 120",
            dict(_DB_LIN, BlurLength=-12, BlurAngle=120)),
    # --- Lengths and Samples beyond the sliders, fractional Samples (the
    # samples are 1 / Samples apart; below 1, one per pixel)
    _db("linear, length 2000", dict(_DB_LIN, BlurLength=2000, BlurAngle=30)),
    _db_rod("linear, length 2000, angle 30",
            dict(_DB_LIN, BlurLength=2000, BlurAngle=30)),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("linear, samples 100", dict(_DB_LIN, BlurLength=2, Samples=100),
        tolerance=1.8e-3),
    _db("zoom, samples 2.5", dict(_DB_C, BlurLength=5, Samples=2.5)),
    _db("zoom, samples 0.5", dict(_DB_C, BlurLength=5, Samples=.5)),
    _db("radial, samples 1.5",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[16.5, 16.5], Samples=1.5)),
    # far from the centre, the samples are one pixel of arc apart only where
    # that is less than a degree
    _db("radial, centre top left, samples 1.01",
        dict(_DB_RAD, BlurLength=10, BlurCenter=[-20.2, 50.6], Samples=1.01)),
    _db("linear, samples 1.5", dict(_DB_LIN, BlurAngle=30, Samples=1.5)),
    # --- Pixel Aspect: negative mirrors the blur horizontally
    _db("zoom, PixelAspect -2", dict(_DB_C, BlurLength=6, PixelAspect=-2)),
    _db("radial, PixelAspect -0.5",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[16.5, 16.5],
             PixelAspect=-.5)),
    # (angle 30.3, not 30: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    _db("linear, PixelAspect -1",
        dict(_DB_LIN, BlurAngle=30.3, PixelAspect=-1)),
    _db("linear, UseTarget, PixelAspect -2",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[20, 10], target=[3, 30],
             PixelAspect=-2)),
    # --- Quality below 1 is 1
    _db("zoom, Quality 0.5", dict(_DB_C, BlurLength=6, Quality=.5)),
    # --- pixeloffset: negative adds samples before the pixel (not on a row
    # past it), as many as or more than the samples blacks them all
    _db("zoom, pixeloffset -1", {"BlurLength": 5, "BlurCenter": [16, 16],
                                 "pixeloffset": -1}),
    _db("zoom, pixeloffset -5.5", {"BlurLength": 5, "BlurCenter": [16.3, 15.6],
                                   "pixeloffset": -5.5}),
    _db("zoom, pixeloffset 10", dict(_DB_C, BlurLength=5, pixeloffset=10)),
    # --- Length 0 keeps the pixel, whatever pixeloffset and holdout are;
    # shorter than one step, Zoom takes one sample, the pixel
    _db("zoom, length 0, pixeloffset 1", dict(_DB_C, BlurLength=0,
                                              pixeloffset=1)),
    _db("zoom, length 0.5, holdout alpha",
        dict(_DB_C, BlurLength=.5, holdout="rgba.alpha"),
        input="hash_holdout"),
    _db("zoom, length 1, pixeloffset 1", dict(_DB_C, BlurLength=1,
                                              pixeloffset=1)),
    # --- The other holdout channels and BlurLayer options
    _db("zoom, holdout green", dict(_DB_C, BlurLength=6, holdout="rgba.green")),
    _db("zoom, holdout blue", dict(_DB_C, BlurLength=6, holdout="rgba.blue")),
    _db("zoom, BlurLayer alpha", dict(_DB_C, BlurLayer="alpha", BlurLength=6),
        input="hash_alpha_ramp"),
    _db("zoom, BlurLayer none", dict(_DB_C, BlurLayer="none", BlurLength=6),
        input="hash_alpha_ramp"),
    _db("zoom, BlurLayer rgba.green",
        dict(_DB_C, BlurLayer="rgba.green", BlurLength=6),
        input="hash_alpha_ramp"),
    _db("radial, BlurLayer rgba",
        dict(_DB_RAD, BlurLayer="rgba", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    _db("radial, BlurLayer alpha",
        dict(_DB_RAD, BlurLayer="alpha", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    _db("radial, BlurLayer none",
        dict(_DB_RAD, BlurLayer="none", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    _db("linear, BlurLayer rgba.blue", dict(_DB_LIN, BlurLayer="rgba.blue"),
        input="hash_alpha_ramp"),
    _db("linear, BlurLayer rgba.blue, B",
        dict(_DB_LIN, BlurLayer="rgba.blue"), input="hash_alpha_ramp",
        channels="b"),
    # --- The region of definition does not depend on PixelAspect, holdout,
    # pixeloffset or Samples; Radial grows with any Length above 0
    _db_rod("zoom, PixelAspect 2, holdout, pixeloffset 2, samples 3",
            {"BlurCenter": [16, 16], "PixelAspect": 2,
             "holdout": "rgba.alpha", "pixeloffset": 2, "Samples": 3}),
    _db_rod("radial, PixelAspect 2, pixeloffset 2, samples 3",
            dict(_DB_RAD, BlurCenter=[16, 16], PixelAspect=2, pixeloffset=2,
                 Samples=3)),
    _db_rod("radial, length 0.5", dict(_DB_RAD, BlurLength=.5,
                                       BlurCenter=[16, 16])),
    # --- holdout with a negative Length and pixeloffset: the samples before
    # the pixel count (as many more are taken); the holdout does not stop
    # the walk on them
    _db("zoom, length -5, holdout alpha, pixeloffset -8",
        {"BlurLength": -5, "BlurCenter": [16.3, 15.6], "pixeloffset": -8,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    _db("zoom, length -2, holdout alpha, pixeloffset -3",
        {"BlurLength": -2, "BlurCenter": [10.4, 19.7], "pixeloffset": -3,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    # --- negative Length and pixeloffset: the samples before the pixel go
    # towards the centre, not past the row Length - 1 beyond it
    _db("zoom, length -5, pixeloffset -10",
        {"BlurLength": -5, "BlurCenter": [16.3, 15.6], "pixeloffset": -10}),
    _db("zoom, length -2, pixeloffset -10",
        {"BlurLength": -2, "BlurCenter": [10.4, 19.7], "pixeloffset": -10}),
    # --- PixelAspect 0 is 1e-6 (the reference's samples read column 0:
    # documented below)
    _db("zoom, PixelAspect 0",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "PixelAspect": 0}),
    _db("zoom, length -5, PixelAspect 0",
        {"BlurLength": -5, "BlurCenter": [16.3, 15.6], "PixelAspect": 0}),
    _db("zoom, holdout alpha, PixelAspect 0",
        dict(_DB_C, BlurLength=6, PixelAspect=0, holdout="rgba.alpha"),
        input="hash_holdout"),
    _db("radial, PixelAspect 0",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[16.3, 15.6], PixelAspect=0)),
    _db("radial, centre on a pixel, PixelAspect 0",
        dict(_DB_RAD, BlurLength=20, BlurCenter=[16, 16], PixelAspect=0)),
    _db("linear, PixelAspect 0", dict(_DB_LIN, BlurAngle=30, PixelAspect=0)),
    # --- holdout: the walk goes on past the centre, and stops on the first
    # row one pixel or more past it (a centre between two rows), also with a
    # negative PixelAspect or pixeloffset
    _db("zoom, holdout alpha, centre between rows",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "holdout": "rgba.alpha"},
        input="hash_holdout"),
    _db("zoom, holdout alpha, PixelAspect -1",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "PixelAspect": -1,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    _db("zoom, holdout alpha, PixelAspect -0.5",
        {"BlurLength": 6, "BlurCenter": [10.4, 19.7], "PixelAspect": -.5,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    _db("zoom, holdout alpha, pixeloffset -3",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "pixeloffset": -3,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    # (Length 6.1, not 6: Length times Samples is not a whole number, where
    # the reference takes one sample fewer)
    _db("zoom, holdout red, length 6.1, pixeloffset -1, samples 3",
        {"BlurLength": 6.1, "BlurCenter": [10.4, 19.7], "pixeloffset": -1,
         "Samples": 3, "holdout": "rgba.red"}, input="hash_holdout"),
    # a pixel closer to the centre than one step is its own first sample, as
    # any pixel: a held one is replaced by the walk (the reference keeps it:
    # documented below), on the four pixels around the centre
    _db("zoom, holdout alpha, centre between pixels",
        {"BlurLength": 6, "BlurCenter": [10.5, 20.5],
         "holdout": "rgba.alpha"}, input="hash_holdout",
        region=(10, 20, 12, 22)),
    _db("zoom, holdout alpha, pixeloffset -2, centre between pixels",
        {"BlurLength": 6, "BlurCenter": [10.5, 20.5], "pixeloffset": -2,
         "holdout": "rgba.alpha"}, input="hash_holdout",
        region=(10, 20, 12, 22)),
    # (and black with Pixel Offset 1, held or not)
    _db("zoom, holdout alpha, pixeloffset 1, centre between pixels",
        {"BlurLength": 6, "BlurCenter": [10.5, 20.5], "pixeloffset": 1,
         "holdout": "rgba.alpha"}, input="hash_holdout",
        region=(10, 20, 12, 22)),
    # --- Up to the limit of 32768 samples per pixel (above it, the samples
    # are spread, by design; the reference has no limit)
    # Radial far from the centre: about 28000 and 30000 samples per pixel,
    # one pixel of arc apart divided by Samples
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("radial, length 360, samples 4, centre 1100 pixels away",
        dict(_DB_RAD, BlurLength=360, Samples=4, BlurCenter=[-1100, 16]),
        tolerance=3.2e-5),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("radial, length 360, samples 3, centre far bottom right",
        dict(_DB_RAD, BlurLength=360, Samples=3,
             BlurCenter=[1131.7, -1090.2]),
        tolerance=3.3e-5),
    # Many samples, just under the limit: Zoom 32000 per pixel, Radial 10000
    # and 32401
    _db("zoom, length 1000, samples 32, centre far away",
        {"BlurLength": 1000, "Samples": 32, "BlurCenter": [-5000, -5000]}),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("radial, length 360, samples 27.775",
        dict(_DB_RAD, BlurLength=360, Samples=27.775, BlurCenter=[16.3, 15.6]),
        tolerance=1.5e-4),
    # (tolerance: rounding of sums of about 32000 samples per pixel, as for
    # Samples 27.775 above; formerly an accepted difference, #579)
    _db("radial, length 360, samples 90",
        dict(_DB_RAD, BlurLength=360, Samples=90, BlurCenter=[16.3, 15.6]),
        tolerance=1.5e-4),
    # Linear with alpha blurred, on opaque white, at the end of the sliders
    # (20000 samples) and just under the limit (32000): here the mean of ones
    # is 1, where the reference's differs from 1 by up to 1.5e-4 (the
    # tolerances below)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("linear, length 200, samples 10, alpha blurred",
        dict(_DB_LIN, BlurLength=200, Samples=10, BlurLayer="rgba"), input="white",
        tolerance=1.6e-5),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("linear, length 200, samples 27.775, alpha blurred",
        dict(_DB_LIN, BlurLength=200, Samples=27.775, BlurLayer="rgba"), input="white",
        tolerance=6.5e-5),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("linear, length 200, samples 100, alpha blurred",
        dict(_DB_LIN, BlurLength=200, Samples=100, BlurLayer="rgba"), input="white",
        tolerance=1.6e-4),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("linear, length 1000, samples 10, alpha blurred",
        dict(_DB_LIN, BlurLength=1000, Samples=10, BlurLayer="rgba"), input="white",
        tolerance=9.8e-5),
    _db("linear, length 1000, samples 32, alpha blurred",
        dict(_DB_LIN, BlurLength=1000, Samples=32, BlurLayer="rgba"), input="white"),
    # (and without a direction, Target on Center: no blur; the reference's
    # left edge is white too)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("linear, UseTarget, Target on Center, length 200, samples 10, "
        "alpha blurred",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[16, 16], target=[16, 16],
             BlurLength=200, Samples=10, BlurLayer="rgba"), input="white",
        tolerance=1.6e-5),
    # (on orange)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    _db("linear, UseTarget, Target on Center, length 200, samples 100, "
        "alpha blurred, orange",
        dict(_DB_LIN, UseTarget=True, BlurCenter=[16, 16], target=[16, 16],
             BlurLength=200, Samples=100, BlurLayer="rgba"), input="orange",
        tolerance=1.6e-4),
    # --- Zoom with a Pixel Aspect of 0.01
    _db("zoom, PixelAspect 0.01",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "PixelAspect": .01}),
    # --- The region of definition: a negative Length shorter than 1, a
    # negative pixeloffset, PixelAspect 0
    _db_rod("zoom, length -0.7", {"BlurLength": -.7,
                                  "BlurCenter": [-3.5, -2.5]}),
    _db_rod("zoom, length -0.4", {"BlurLength": -.4,
                                  "BlurCenter": [40.7, 8.2]}),
    _db_rod("zoom, length -5, pixeloffset -60",
            {"BlurLength": -5, "BlurCenter": [16, 16], "pixeloffset": -60}),
    _db_rod("linear, PixelAspect 0", dict(_DB_LIN, PixelAspect=0)),
]

# ------------------------------------------------------------------ Time
# "frame" has red = the frame number; hostDemo's clips have frames 0-25.
TIME = {"input": "frame", "channels": "rgba", "tolerance": 1e-4}


def timewarp_case(name, lookup, filter_="box", length=None, frames=(0, 3),
                  ofx_extra=None):
    """Retime with Timing: Input frame against the reference's TimeWarp.

    Args:
        name: the case name, after "TimeWarp lookup ".
        lookup: the lookup, or (value at frame 0, value at frame 6) for an
            animated one (linear keys on both sides).
        filter_: the TimeWarp filter (none, nearest or box).
        length: the TimeWarp length (Retime's Shutter), None for the default.
        frames: the compared frames.
        ofx_extra: more Retime params.

    Returns:
        The case.
    """
    nuke = {"filter": filter_}
    # Input frame is set before Timing: setting Timing to Input frame keys
    # an Input frame that was never set (see menu_timewarp_post).
    ofx = {}
    if isinstance(lookup, tuple):
        nuke["lookup"] = Script("{curve L x0 %r x6 %r}" % lookup)
        ofx["lookup@0"], ofx["lookup@6"] = lookup
    else:
        nuke["lookup"] = lookup
        ofx["lookup"] = lookup
    ofx.update({"timing": "Input frame", "filter": filter_.capitalize()})
    if length is not None:
        nuke["length"] = length
        ofx["shutter"] = length
    ofx.update(ofx_extra or {})
    return case("TimeWarp lookup " + name, ("TimeWarp", nuke),
                (ofx_id("Retime"), ofx), frames=list(frames), **TIME)


def menu_timewarp_post(knobs=None, post=None):
    """A "nuke_post" that makes n the node of the reference's Time menu.

    The menu's TimeWarp entry runs a helper that creates a TimeWarp after
    the selected node and keys its lookup to the identity over that node's
    frame range (the project's if it has a single frame): here the input,
    "frame", frames 0 to 25. The node of the case (n) is replaced by it.

    Args:
        knobs: the knobs set after the helper, e.g. the filter.
        post: more Python lines, run after that (e.g. retime_post).

    Returns:
        The Python lines, for `nuke -t`.
    """
    lines = [
        "from nukescripts.toolbars import create_time_warp",
        "_src = n.input(0)",
        "nuke.delete(n)",
        # (no nuke.allNodes(): a Non-Commercial session allows only 10
        # node objects)
        "nuke.selectAll()",
        "nuke.invertSelection()",
        "_src.setSelected(True)",
        "create_time_warp()",
        "n = nuke.selectedNode()",
        "assert n.Class() == 'TimeWarp' and n.input(0) is _src",
        "_keys = [(k.x, k.y) for k in n['lookup'].animation(0).keys()]",
        "assert _keys == [(0., 0.), (25., 25.)], _keys",
    ]
    lines += ["n[%r].setValue(%r)" % item for item in (knobs or {}).items()]
    if post:
        lines.append(post)
    return "\n".join(lines)


def menu_timewarp_case(name, filter_=None, frames=(0, 3, 12, 25),
                       **kwargs):
    """Retime, Timing set to Input frame, against the menu's TimeWarp.

    Args:
        name: the case name, after "TimeWarp (menu) ".
        filter_: the filter (none, nearest or box), None for the default.
        frames: the compared frames.
        **kwargs: more case keys (e.g. a "nuke_post" for menu_timewarp_post
            and "ofx_times").

    Returns:
        The case.
    """
    knobs, ofx = {}, {"timing": "Input frame"}
    if filter_ is not None:
        knobs["filter"] = filter_
        ofx["filter"] = filter_.capitalize()
    post = kwargs.pop("post", None)
    return case("TimeWarp (menu) " + name, ("TimeWarp", {}),
                (ofx_id("Retime"), ofx),
                nuke_post=menu_timewarp_post(knobs, post),
                frames=list(frames), **dict(TIME, **kwargs))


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

CASES += [
    case("TimeOffset 5", ("TimeOffset", {"time_offset": 5}),
         (ofx_id("timeOffset"), {"timeOffset": 5}),
         frames=[0, 3, 10, 25], **TIME),
    # A fractional offset: Whole Frames (the default) truncates it toward
    # zero; Fractional Time uses it (the frame range uses the truncated one).
    case("TimeOffset 5.5, whole frames", ("TimeOffset", {"time_offset": 5.5}),
         (ofx_id("timeOffset"), {"timeOffset": 5.5}),
         frames=[0, 3, 10, 25], **TIME),
    case("TimeOffset -5.5, fractional time",
         ("TimeOffset", {"time_offset": -5.5,
                         "rounding_mode": "Fractional time"}),
         (ofx_id("timeOffset"), {"timeOffset": -5.5,
                                 "roundingMode": "Fractional Time"}),
         frames=[0, 3, 10, 19], **TIME),
    # Fractional output times (motion blur, a retime downstream): a Retime
    # with the None filter samples the node at frame * speed.
    case("TimeOffset 5 at fractional times, whole frames",
         ("TimeOffset", {"time_offset": 5}),
         (ofx_id("timeOffset"), {"timeOffset": 5}),
         nuke_post=retime_post(0.25),
         frames=[41, 42, 43], ofx_times=[10.25, 10.5, 10.75],
         **TIME),
    case("TimeOffset 5.5 at fractional times, whole frames",
         ("TimeOffset", {"time_offset": 5.5}),
         (ofx_id("timeOffset"), {"timeOffset": 5.5}),
         nuke_post=retime_post(0.5),
         frames=[21, 23], ofx_times=[10.5, 11.5], **TIME),
    case("TimeOffset 5.5 at fractional times, fractional time",
         ("TimeOffset", {"time_offset": 5.5,
                         "rounding_mode": "Fractional time"}),
         (ofx_id("timeOffset"), {"timeOffset": 5.5,
                                 "roundingMode": "Fractional Time"}),
         nuke_post=retime_post(0.5),
         frames=[21, 23], ofx_times=[10.5, 11.5], **TIME),
    case("TimeOffset 5, reverse input",
         ("TimeOffset", {"time_offset": 5, "reverse_input": True}),
         (ofx_id("timeOffset"), {"timeOffset": 5, "reverseInput": 1}),
         frames=[0, 4, 10, 17, 25], **TIME),
    # FrameHold is not compared: in `nuke -t`, sampling FrameHold returns
    # its input unchanged, so the reference cannot be rendered.
    case("FrameRange 10-20", ("FrameRange", {"first_frame": 10,
                                             "last_frame": 20}),
         (ofx_id("FrameRange"), {"frameRange": [10, 20]}),
         frames=[5, 15, 25], **dict(
             TIME, known=318, twin=twin(2069, 26.0))),
    case("FrameRange 10-20, before/after Original",
         ("FrameRange", {"first_frame": 10, "last_frame": 20}),
         (ofx_id("FrameRange"), {"frameRange": [10, 20],
                                 "before": "Original",
                                 "after": "Original"}),
         frames=[5, 15, 25], **TIME),
    case("Retime speed 0.5, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "filter": "none"}),
         (ofx_id("Retime"), {"speed": .5, "filter": "None"}),
         frames=[0, 1, 3, 7, 10], **TIME),
    case("Retime speed 0.5, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": .5, "filter": "Nearest"}),
         frames=[0, 1, 3, 7, 10], **TIME),
    case("Retime speed 2, default filters (box vs linear)",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2.}),
         (ofx_id("Retime"), {"speed": 2.}),
         frames=[0, 1, 3, 7, 10], **TIME),
    # Box averages the input frames from the output time to Shutter frames
    # after it, mapped to the input (input frame n covers n to n+1);
    # Nearest takes the frame at the middle of that interval.
    case("Retime speed 0.5, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5}),
         (ofx_id("Retime"), {"speed": .5}),
         frames=[0, 1, 2, 3, 7, 10], **TIME),
    case("Retime speed 0.4, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .4}),
         (ofx_id("Retime"), {"speed": .4}),
         frames=[0, 2, 3, 7, 12], **TIME),
    case("Retime speed 1.5, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1.5}),
         (ofx_id("Retime"), {"speed": 1.5}),
         frames=[0, 2, 3, 9, 10], **TIME),
    # frame 8 covers input frames 24 to 26: frame 26 is after the input,
    # and After Hold reads frame 25 instead
    case("Retime speed 3, box, last frames",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 3.}),
         (ofx_id("Retime"), {"speed": 3.}),
         frames=[0, 2, 7, 8], **TIME),
    case("Retime speed 2, shutter 2",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "shutter": 2.}),
         (ofx_id("Retime"), {"speed": 2., "shutter": 2.}),
         frames=[0, 2, 5, 12], **TIME),
    case("Retime speed 2, shutter 0.5",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "shutter": .5}),
         (ofx_id("Retime"), {"speed": 2., "shutter": .5}),
         frames=[0, 2, 5], **TIME),
    case("Retime speed 0.5, shutter 2",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "shutter": 2.}),
         (ofx_id("Retime"), {"speed": .5, "shutter": 2.}),
         frames=[2, 3, 4, 9], **TIME),
    # A negative shutter: the interval goes back from the output time (at
    # frame 0, before the input range: Before, Hold on both sides).
    case("Retime speed 2, shutter -1",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "shutter": -1.}),
         (ofx_id("Retime"), {"speed": 2., "shutter": -1.}),
         frames=[0, 2, 3, 5], **TIME),
    case("Retime speed 1, shutter -1, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": -1., "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 1., "shutter": -1., "filter": "Nearest"}),
         frames=[0, 2, 3, 5], **TIME),
    # Long shutters: every frame of the interval is averaged (past the last
    # input frame, Hold).
    case("Retime speed 1, shutter 100",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": 100.}),
         (ofx_id("Retime"), {"speed": 1., "shutter": 100.}),
         frames=[0, 3, 5, 20], **TIME),
    case("Retime speed 1, shutter 200",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": 200.}),
         (ofx_id("Retime"), {"speed": 1., "shutter": 200.}),
         frames=[0, 3, 5, 20], **TIME),
    case("Retime speed 1, shutter -100",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": -100.}),
         (ofx_id("Retime"), {"speed": 1., "shutter": -100.}),
         frames=[0, 3, 5, 20], **TIME),
    # Timing: Input frame: the Input frame parameter (lookup) is the input
    # frame shown, as the reference's TimeWarp lookup (see timewarp_case).
    timewarp_case("7", 7.),
    timewarp_case("7.5, box", 7.5),
    timewarp_case("7.25, length 2, box", 7.25, length=2.),
    timewarp_case("7.75, nearest", 7.75, "nearest"),
    timewarp_case("7.75, none", 7.75, "none"),
    # Nearest takes the frame that contains the middle of the interval:
    # lookup 7.25, middle 7.75, frame 7 (a rounding would give 8).
    timewarp_case("7.25, nearest", 7.25, "nearest"),
    # Lengths 0 (an empty interval: the frame at the lookup), 0.5 and 3.5.
    timewarp_case("7.25, length 0, box", 7.25, length=0.),
    timewarp_case("7.25, length 0, nearest", 7.25, "nearest", length=0.),
    # A negative length goes back from the lookup: 6.25 to 7.25 (Box 6.25),
    # middle 6.75 (Nearest 6).
    timewarp_case("7.25, length -1, box", 7.25, length=-1.),
    timewarp_case("7.25, length -1, nearest", 7.25, "nearest", length=-1.),
    # Long lengths: the whole interval is averaged.
    timewarp_case("7.25, length 100, box", 7.25, length=100.),
    timewarp_case("7.25, length 200, box", 7.25, length=200.),
    timewarp_case("7.25, length -100, box", 7.25, length=-100.),
    timewarp_case("7.25, length 0.5, box", 7.25, length=.5),
    timewarp_case("7.25, length 3.5, box", 7.25, length=3.5),
    # The menu's TimeWarp (its lookup keyed to the identity over the input,
    # frames 0 to 25), and Retime with Timing set to Input frame (keyed the
    # same way): the input plays as it is, through the default filter, Box,
    # with a length (Shutter) of 1, and through Nearest and None.
    menu_timewarp_case("defaults, Retime Timing: Input frame"),
    menu_timewarp_case("filter nearest", "nearest"),
    menu_timewarp_case("filter none", "none"),
    # At fractional times (a Retime downstream, filter none, samples the node
    # at frame * speed): 10.25 to 10.75; Box averages 10.25 to 11.25.
    menu_timewarp_case("at fractional times", frames=(41, 42, 43),
                       ofx_times=[10.25, 10.5, 10.75],
                       post=retime_post(.25)),
    menu_timewarp_case("at fractional times, filter nearest", "nearest",
                       frames=(41, 42, 43), ofx_times=[10.25, 10.5, 10.75],
                       post=retime_post(.25)),
    menu_timewarp_case("at fractional times, filter none", "none",
                       frames=(41, 42, 43), ofx_times=[10.25, 10.5, 10.75],
                       post=retime_post(.25)),
    # Before the first and after the last key (DOCUMENTED below).
    menu_timewarp_case("outside the input range", frames=(-3, 30)),
    # An animated lookup (linear keys at frames 0 and 6): the source interval
    # goes from the lookup to Shutter input frames after it, not to the lookup
    # at the output time + Shutter (Speed's rule): the slopes 0.25, 0.5, 2 and
    # 3 tell them apart; decreasing curves too.
    timewarp_case("curve 3 to 9, box", (3., 9.), frames=[0, 2, 5]),
    timewarp_case("curve 3 to 6, box", (3., 6.), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 6, length 2, box", (3., 6.), length=2.,
                  frames=[1, 2, 5]),
    timewarp_case("curve 3 to 15, nearest", (3., 15.), "nearest",
                  frames=[1, 2, 5]),
    timewarp_case("curve 3 to 15, box", (3., 15.), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 21, box", (3., 21.), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 4.5, box", (3., 4.5), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 4.5, nearest", (3., 4.5), "nearest",
                  frames=[1, 2, 5]),
    timewarp_case("curve 9 to 3, box", (9., 3.), frames=[0, 1, 2, 5]),
    timewarp_case("curve 9 to 3, none", (9., 3.), "none",
                  frames=[0, 1, 2, 5]),
    timewarp_case("curve 9.5 to 3.5, box", (9.5, 3.5), frames=[0, 1, 2, 5]),
    # Outside the input frame range (0 to 25), the lookup reaches the input as
    # it is (no Before/After hold); 24.5 is inside it.
    timewarp_case("-2.5, box", -2.5),
    timewarp_case("-0.5, box", -.5),
    timewarp_case("-3, nearest", -3., "nearest"),
    timewarp_case("-3, none", -3., "none"),
    timewarp_case("24.5, box", 24.5),
    timewarp_case("25.5, box", 25.5),
    timewarp_case("40.5, box", 40.5),
    # Speed and Reverse input are not used.
    timewarp_case("7.25, Retime speed 2, reverse", 7.25,
                  ofx_extra={"speed": 2., "reverseInput": 1}),
    case("Retime speed 2, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 2., "filter": "Nearest"}),
         frames=[0, 2, 3, 12], **TIME),
    case("Retime speed 1.5, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1.5, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 1.5, "filter": "Nearest"}),
         frames=[2, 3, 4, 5], **TIME),
    case("Retime speed 0.4, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .4, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": .4, "filter": "Nearest"}),
         frames=[2, 3, 4, 7, 9], **TIME),
    # Reverse input: the input reversed as whole frames (output time 0 is
    # the end of input frame 25); None reads the start of the reversed
    # interval of the output frame, Box and Nearest cover it.
    case("Retime speed 0.5, reverse, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "reverse": True, "filter": "none"}),
         (ofx_id("Retime"), {"speed": .5, "reverseInput": 1,
                             "filter": "None"}),
         frames=[0, 1, 2, 3, 40, 41, 42], **TIME),
    case("Retime speed 1, reverse, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "reverse": True, "filter": "none"}),
         (ofx_id("Retime"), {"speed": 1., "reverseInput": 1,
                             "filter": "None"}),
         frames=[0, 1, 24, 25, 26], **TIME),
    case("Retime speed 2, reverse, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "reverse": True, "filter": "none"}),
         (ofx_id("Retime"), {"speed": 2., "reverseInput": 1,
                             "filter": "None"}),
         frames=[0, 1, 11, 12, 13], **TIME),
    case("Retime speed 0.5, reverse, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "reverse": True}),
         (ofx_id("Retime"), {"speed": .5, "reverseInput": 1}),
         frames=[0, 1, 2, 3, 41, 42], **TIME),
    case("Retime speed 1, reverse, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "reverse": True}),
         (ofx_id("Retime"), {"speed": 1., "reverseInput": 1}),
         frames=[0, 1, 24, 25, 26], **TIME),
    case("Retime speed 2, reverse, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "reverse": True}),
         (ofx_id("Retime"), {"speed": 2., "reverseInput": 1}),
         frames=[0, 1, 2, 12, 13], **TIME),
    case("Retime speed 0.5, reverse, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "reverse": True, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": .5, "reverseInput": 1,
                             "filter": "Nearest"}),
         frames=[0, 1, 2, 3, 41, 42], **TIME),
    case("Retime speed 2, reverse, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "reverse": True, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 2., "reverseInput": 1,
                             "filter": "Nearest"}),
         frames=[0, 1, 12, 13], **TIME),
    # a negative speed plays backwards from the first frame: Before Hold
    case("Retime speed -1, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": -1.}),
         (ofx_id("Retime"), {"speed": -1.}),
         frames=[0, 2, 5], **TIME),
    case("Retime speed 2, shutter 2, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "filter": "nearest", "shutter": 2.}),
         (ofx_id("Retime"), {"speed": 2., "filter": "Nearest",
                             "shutter": 2.}),
         frames=[2, 5, 9], **TIME),
    # FrameBlend's defaults: ours blends 6 frames (Frame Range -5 to 0, kept
    # by design, #624), the reference's 5, so the reference is set to ours
    case("FrameBlend defaults",
         ("FrameBlend", {"numframes": 6}), (ofx_id("FrameBlend"), {}),
         frames=[10], **TIME),
    # Nuke's knob defaults (knobdefaults.py) are shutteroffset start and
    # shuttercustomoffset 0 (the built-in ones: custom, -0.25). The harness
    # applies them too; they are pinned so that the cases state them.
    case("TimeBlur defaults",
         ("TimeBlur", {"shutteroffset": "start", "shuttercustomoffset": 0.}),
         (ofx_id("TimeBlur"), {}), frames=[10], **TIME),
    case("TimeBlur defaults at fractional times",
         ("TimeBlur", {"shutteroffset": "start", "shuttercustomoffset": 0.}),
         (ofx_id("TimeBlur"), {}), nuke_post=retime_post(0.5),
         frames=[21, 23], ofx_times=[10.5, 11.5], **TIME),
    case("TimeBlur divisions 4, shutter 1, centred",
         ("TimeBlur", {"divisions": 4, "shutter": 1.,
                       "shutteroffset": "centred"}),
         (ofx_id("TimeBlur"), {"division": 4, "shutter": 1.,
                               "shutterOffset": "Centered"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 3, shutter 1, end",
         ("TimeBlur", {"divisions": 3, "shutter": 1.,
                       "shutteroffset": "end"}),
         (ofx_id("TimeBlur"), {"division": 3, "shutter": 1.,
                               "shutterOffset": "End"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 4, shutter 2, custom offset -0.3",
         ("TimeBlur", {"divisions": 4, "shutter": 2.,
                       "shutteroffset": "custom",
                       "shuttercustomoffset": -.3}),
         (ofx_id("TimeBlur"), {"division": 4, "shutter": 2.,
                               "shutterOffset": "Custom",
                               "shutterCustomOffset": -.3}),
         frames=[10], **TIME),
    # one division: the input at the current time, whatever the shutter
    case("TimeBlur divisions 1, centred",
         ("TimeBlur", {"divisions": 1, "shutter": 1.,
                       "shutteroffset": "centred"}),
         (ofx_id("TimeBlur"), {"division": 1, "shutter": 1.,
                               "shutterOffset": "Centered"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 1, end",
         ("TimeBlur", {"divisions": 1, "shutter": 1.,
                       "shutteroffset": "end"}),
         (ofx_id("TimeBlur"), {"division": 1, "shutter": 1.,
                               "shutterOffset": "End"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 2, shutter 1, start",
         ("TimeBlur", {"divisions": 2, "shutter": 1.,
                       "shutteroffset": "start"}),
         (ofx_id("TimeBlur"), {"division": 2, "shutter": 1.,
                               "shutterOffset": "Start"}),
         frames=[10], **TIME),
    case("TimeBlur shutter 3",
         ("TimeBlur", {"divisions": 4, "shutter": 3.,
                       "shutteroffset": "start"}),
         (ofx_id("TimeBlur"), {"division": 4, "shutter": 3.,
                               "shutterOffset": "Start"}),
         frames=[10], **TIME),  # hostDemo does not enforce the maximum
    case("TimeDissolve in 1, out 10",
         ("TimeDissolve", {"in": 1, "out": 10}),
         (ofx_id("TimeDissolvePlugin"), {}),
         nuke_inputs=["black", "white"],
         clips={"Source": "black", "A": "white"},
         frames=[0, 1, 2, 5, 9, 10, 11], channels="rgba", tolerance=1e-4),
    case("TimeDissolve in 5, out 5",
         ("TimeDissolve", {"in": 5, "out": 5}),
         (ofx_id("TimeDissolvePlugin"), {"dissolveIn": 5, "dissolveOut": 5}),
         nuke_inputs=["black", "white"],
         clips={"Source": "black", "A": "white"},
         frames=[4, 5, 6], channels="rgba", tolerance=1e-4),
    case("TimeDissolve in 1, out 10, at fractional times",
         ("TimeDissolve", {"in": 1, "out": 10}),
         (ofx_id("TimeDissolvePlugin"), {}),
         nuke_inputs=["black", "white"],
         clips={"Source": "black", "A": "white"},
         nuke_post=retime_post(0.5),
         frames=[1, 3, 13, 21], ofx_times=[0.5, 1.5, 6.5, 10.5],
         channels="rgba", tolerance=1e-4),
    case("AppendClip defaults", ("AppendClip", {}),
         (ofx_id("AppendClip"), {}), nuke_inputs=["frame", "white"],
         clips={"1": "frame", "2": "white"},
         frames=[0, 1, 25, 26, 27, 40], channels="rgba", tolerance=1e-4),
    case("AppendClip fade in 3", ("AppendClip", {"fadeIn": 3}),
         (ofx_id("AppendClip"), {"fadeIn": 3}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[0, 1, 2, 3, 4, 5], channels="rgba", tolerance=1e-4),
    case("AppendClip dissolve 4", ("AppendClip", {"dissolve": 4}),
         (ofx_id("AppendClip"), {"crossDissolve": 4}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[20, 22, 24, 25, 26, 28], channels="rgba", tolerance=1e-4),
    # Fades are quadratic ((k/(N+1))^2), the cross-dissolve is a smoothstep
    # of k/(N+1); fades only apply at the start and at the end of the whole
    # sequence (two clips of 26 frames: output frames 1 to 52).
    case("AppendClip fade out 3", ("AppendClip", {"fadeOut": 3}),
         (ofx_id("AppendClip"), {"fadeOut": 3}),
         nuke_inputs=["white", "white"], clips={"1": "white", "2": "white"},
         frames=[26, 27, 49, 50, 51, 52, 53], channels="rgba",
         tolerance=1e-4),
    case("AppendClip fade in 4, fade out 4",
         ("AppendClip", {"fadeIn": 4, "fadeOut": 4}),
         (ofx_id("AppendClip"), {"fadeIn": 4, "fadeOut": 4}),
         nuke_inputs=["white", "white"], clips={"1": "white", "2": "white"},
         frames=[0, 1, 4, 5, 26, 27, 48, 49, 52, 53], channels="rgba",
         tolerance=1e-4),
    case("AppendClip dissolve 4, black to white",
         ("AppendClip", {"dissolve": 4}),
         (ofx_id("AppendClip"), {"crossDissolve": 4}),
         nuke_inputs=["black", "white"], clips={"1": "black", "2": "white"},
         frames=[22, 23, 24, 25, 26, 27], channels="rgba", tolerance=1e-4),
    case("AppendClip dissolve 1, black to white",
         ("AppendClip", {"dissolve": 1}),
         (ofx_id("AppendClip"), {"crossDissolve": 1}),
         nuke_inputs=["black", "white"], clips={"1": "black", "2": "white"},
         frames=[25, 26, 27], channels="rgba", tolerance=1e-4),
    case("AppendClip first frame 0", ("AppendClip", {"firstFrame": 0}),
         (ofx_id("AppendClip"), {"firstFrame": 0}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[0, 1, 25, 26, 51], channels="rgba", tolerance=1e-4),
    case("AppendClip dissolve 4, fade in 2, fade out 2",
         ("AppendClip", {"dissolve": 4, "fadeIn": 2, "fadeOut": 2}),
         (ofx_id("AppendClip"), {"crossDissolve": 4, "fadeIn": 2,
                                 "fadeOut": 2}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[1, 2, 3, 24, 47, 48, 49], channels="rgba", tolerance=1e-4),
]

# ----------------------------------------------------------------- Views
VIEWS = {"input": "views", "views": ["left", "right"], "frames": [4],
         "channels": "rgba", "tolerance": 1e-4}
CASES += [
    # Outputs differ by up to 4e-4 here: tolerance 1e-3.
    case("Anaglyph defaults", ("Anaglyph", {}),
         (ofx_id("anaglyphPlugin"), {}),
         **dict(VIEWS, views=["left"], tolerance=1e-3)),
    case("Anaglyph amount of colour 0.5", ("Anaglyph", {"amtcolour": .5}),
         (ofx_id("anaglyphPlugin"), {"amtcolor": .5}),
         **dict(VIEWS, views=["left"], tolerance=1e-3)),
    case("MixViews 0.3", ("MixViews", {"mix": .3}),
         (ofx_id("mixViewsPlugin"), {"mix": .3}), **VIEWS),
    case("Anaglyph swap", ("Anaglyph", {"swap": True}),
         (ofx_id("anaglyphPlugin"), {"swap": 1}),
         **dict(VIEWS, views=["left"], tolerance=1e-3)),
    case("Anaglyph horizontal offset 6", ("Anaglyph", {"offset": 6}),
         (ofx_id("anaglyphPlugin"), {"offset": 6}),
         **dict(VIEWS, views=["left"], tolerance=1e-3)),
    # The views (#311), set by view index on our side (0 is left, 1 right):
    # the right view for the left eye, the left view for the right eye, or
    # the same view twice.
    case("Anaglyph views right left",
         ("Anaglyph", {"views": Script("right left")}),
         (ofx_id("anaglyphPlugin"), {"views": [1, 0]}),
         **dict(VIEWS, views=["left"], tolerance=1e-3)),
    case("Anaglyph views right right",
         ("Anaglyph", {"views": Script("right right")}),
         (ofx_id("anaglyphPlugin"), {"views": [1, 1]}),
         **dict(VIEWS, views=["left"], tolerance=1e-3)),
    case("MixViews views right left 0.3",
         ("MixViews", {"views": Script("right left"), "mix": .3}),
         (ofx_id("mixViewsPlugin"), {"views": [1, 0], "mix": .3}),
         **VIEWS),
    case("MixViews views left left 0.7",
         ("MixViews", {"views": Script("left left"), "mix": .7}),
         (ofx_id("mixViewsPlugin"), {"views": [0, 0], "mix": .7}),
         **VIEWS),
    # OneView: the view taken, in both output views.
    case("OneView defaults", ("OneView", {}),
         (ofx_id("oneViewPlugin"), {}), **VIEWS),
    case("OneView view right", ("OneView", {"view": "right"}),
         (ofx_id("oneViewPlugin"), {"view": 1}), **VIEWS),
    # SideBySide: the inputs have different sizes (Nuke WIDTH x HEIGHT,
    # hostDemo the PAL project), so the second view starts at a different
    # x: the compared WIDTH x HEIGHT region shows View 1 (on the left), or
    # View 2 (at the bottom) when vertical.
    case("SideBySide defaults", ("SideBySide", {}),
         (ofx_id("sideBySidePlugin"), {}), **VIEWS),
    case("SideBySide view1 right view2 left",
         ("SideBySide", {"view1": "right", "view2": "left"}),
         (ofx_id("sideBySidePlugin"), {"view1": 1, "view2": 0}), **VIEWS),
    # The reference's swap button can't be pressed in `nuke -t` (execute()
    # does nothing there): its side sets the swapped views instead.
    case("SideBySide swap",
         ("SideBySide", {"view1": "right", "view2": "left"}),
         (ofx_id("sideBySidePlugin"), {"swap": None}), **VIEWS),
    case("SideBySide vertical view2 at the bottom",
         ("SideBySide", {"vertical": True, "view1": "left",
                         "view2": "right"}),
         (ofx_id("sideBySidePlugin"), {"vertical": 1}), **VIEWS),
    # PFM inputs are the same in both views.
    case("JoinViews", ("JoinViews", {}), (ofx_id("joinViewsPlugin"), {}),
         nuke_inputs=["keymix_A", "keymix_B"],
         clips={"Left": "keymix_A", "Right": "keymix_B"},
         **dict(VIEWS, input=None)),
]

# Three views (#311): left, right and center (hostDemo --views). Our view
# params are set by index (0 left, 1 right, 2 center).
VIEWS3 = {"input": "views_n", "project_views": ["left", "right", "center"],
          "views": ["left", "right", "center"], "frames": [4],
          "channels": "rgba", "tolerance": 1e-4}
CASES += [
    case("Anaglyph 3 views, defaults", ("Anaglyph", {}),
         (ofx_id("anaglyphPlugin"), {}),
         **dict(VIEWS3, views=["left"], tolerance=1e-3)),
    case("Anaglyph 3 views, center right",
         ("Anaglyph", {"views": Script("center right")}),
         (ofx_id("anaglyphPlugin"), {"views": [2, 1]}),
         **dict(VIEWS3, views=["left"], tolerance=1e-3)),
    case("MixViews 3 views, center left 0.3",
         ("MixViews", {"views": Script("center left"), "mix": .3}),
         (ofx_id("mixViewsPlugin"), {"views": [2, 0], "mix": .3}),
         **VIEWS3),
    case("OneView 3 views, center", ("OneView", {"view": "center"}),
         (ofx_id("oneViewPlugin"), {"view": 2}), **VIEWS3),
    case("SideBySide 3 views, center right",
         ("SideBySide", {"view1": "center", "view2": "right"}),
         (ofx_id("sideBySidePlugin"), {"view1": 2, "view2": 1}),
         **VIEWS3),
    case("SideBySide 3 views, vertical, left center",
         ("SideBySide", {"vertical": True, "view1": "left",
                         "view2": "center"}),
         (ofx_id("sideBySidePlugin"), {"vertical": 1, "view1": 0,
                                       "view2": 2}),
         **VIEWS3),
    # JoinViews: the reference has one input per view; ours gives its Right
    # input to every view but the first.
    case("JoinViews 3 views", ("JoinViews", {}),
         (ofx_id("joinViewsPlugin"), {}),
         nuke_inputs=["keymix_A", "keymix_B", "keymix_B"],
         clips={"Left": "keymix_A", "Right": "keymix_B"},
         **dict(VIEWS3, input=None)),
]

# Three views of different sizes (#311): left 30x32, right 45x24 and
# center 15x16 pixels (their widths times PAR are whole numbers, as hostDemo
# --views needs). Outside an input's box the reference repeats its edges
# and OFX inputs are black, so the regions of definition are compared
# ("rod"), and the pixels only where every view used has pixels.
SIZES3 = dict(VIEWS3, view_sizes={"left": (30, 32), "right": (45, 24),
                                  "center": (15, 16)})
ROD3 = dict(SIZES3, compare="rod", channels="rgba", tolerance=1e-6)


def _sized(name, nuke, ofx, region, **kwargs):
    """Pixel cases of SIZES3 in region (a list of regions: one case each;
    kwargs added), and the RoD case."""
    regions = region if isinstance(region, list) else [region]
    return [case(name + (", part %d" % (i + 1) if len(regions) > 1 else ""),
                 nuke, ofx, **dict(SIZES3, region=r, **kwargs))
            for i, r in enumerate(regions)] + [
                case(name + ", RoD", nuke, ofx, **ROD3)]


CASES += (
    # Anaglyph: the union of the two views
    _sized("Anaglyph sizes, center right",
           ("Anaglyph", {"views": Script("center right")}),
           (ofx_id("anaglyphPlugin"), {"views": [2, 1]}), (0, 0, 15, 16),
           views=["left"], tolerance=1e-3)
    + _sized("Anaglyph sizes, left right",
             ("Anaglyph", {"views": Script("left right")}),
             (ofx_id("anaglyphPlugin"), {"views": [0, 1]}), (0, 0, 30, 24),
             views=["left"], tolerance=1e-3)
    # MixViews: the left view (Mix 0), whatever the mix
    + _sized("MixViews sizes, center left 0.7",
             ("MixViews", {"views": Script("center left"), "mix": .7}),
             (ofx_id("mixViewsPlugin"), {"views": [2, 0], "mix": .7}),
             (0, 0, 15, 16))
    + _sized("MixViews sizes, left center 0.3",
             ("MixViews", {"views": Script("left center"), "mix": .3}),
             (ofx_id("mixViewsPlugin"), {"views": [0, 2], "mix": .3}),
             (0, 0, 15, 16))
    # SideBySide: twice View 1's box along the stacking axis; View 2 next to
    # View 1, cut to that box; vertically, View 1 starts one row above the
    # top of View 2 (that row, outside View 2's box, is not compared)
    + _sized("SideBySide sizes, center right",
             ("SideBySide", {"view1": "center", "view2": "right"}),
             (ofx_id("sideBySidePlugin"), {"view1": 2, "view2": 1}),
             (0, 0, 30, 16))
    + _sized("SideBySide sizes, right center",
             ("SideBySide", {"view1": "right", "view2": "center"}),
             (ofx_id("sideBySidePlugin"), {"view1": 1, "view2": 2}),
             (0, 0, 60, 16))
    + _sized("SideBySide sizes, vertical, center right",
             ("SideBySide", {"vertical": True, "view1": "center",
                             "view2": "right"}),
             (ofx_id("sideBySidePlugin"), {"vertical": 1, "view1": 2,
                                           "view2": 1}),
             [(0, 0, 15, 24), (0, 25, 15, 32)])
    + _sized("SideBySide sizes, vertical, right center",
             ("SideBySide", {"vertical": True, "view1": "right",
                             "view2": "center"}),
             (ofx_id("sideBySidePlugin"), {"vertical": 1, "view1": 1,
                                           "view2": 2}),
             [(0, 0, 15, 16), (0, 17, 45, 41)])
)

# The clean plate without a C input is transparent black (#328). (After the
# IBKGizmoV3 cases: the first case of a plug-in gives the node whose knob
# order test_param_order.py compares.)
CASES.append(case(
    "PIK Clean Plate, C disconnected (IBKColourV3, no input)",
    ("IBKColourV3", {"screen_type": "blue"}),
    (ofx_id("PIK"), {"screenType": "C-Blue", "show": "Clean Plate"}),
    nuke_inputs=[None], clips={"Source": "hues01"}, channels="rgba"))

# ---------------------------------------------------------- ContactSheet
# ContactSheet 2 makes square output pixels where the host supports multiple
# clip PARs; hostDemo does not, and gives the output the PAR of the inputs:
# the Nuke side uses square pixels (nuke_par), so that both sides fit the
# same pixels in the same cells. The cells are a whole number of pixels,
# (size - gap) / count rounded, with the gap on their left and bottom sides.
def _contact_sheet(name, width, height, rows, columns, inputs, gap=0,
                   center=False, row_order="BottomTop",
                   column_order="LeftRight", **kwargs):
    """A ContactSheet case: inputs is the image of each input (or None)."""
    clips = {("Source" if i == 0 else str(i)): image
             for i, image in enumerate(inputs) if image}
    return case(
        "ContactSheet " + name,
        ("ContactSheet", {"width": width, "height": height, "rows": rows,
                          "columns": columns, "gap": gap, "center": center,
                          "roworder": row_order, "colorder": column_order}),
        (ofx_id("ContactSheetOFX"), {
            "resolution": [width, height], "rowsColumns": [rows, columns],
            "gap": gap, "center": int(center), "rowOrder": row_order,
            "colOrder": column_order}),
        nuke_inputs=list(inputs), clips=clips,
        channels="rgba", tolerance=1e-4, nuke_par=1.,
        **dict({"region": (0, 0, width, height)}, **kwargs))


for _center in (False, True):
    CASES.append(_contact_sheet(
        "2 inputs, 2x2 cells of 32x32, center %s" % ("on" if _center else "off"),
        64, 64, 2, 2, ["ramp", "checker"], center=_center,
        row_order="TopBottom"))
CASES += [
    # cells of 20x20 with a gap of 4: the 32x32 images are scaled by 0.5.
    # The columns are 21.33 pixels wide (64 / 3): the last one shows the
    # start of its cell again in the right margin (x 60 to 64), the gap and
    # the left edge of the filtered image; the rows are 20 pixels high
    # ((44 - 4) / 2), and the top margin stays black (#562).
    _contact_sheet("2x3 cells, gap 4, scale 0.5", 64, 44, 2, 3,
                   ["ramp", None, "checker", "checker", "ramp"], gap=4),
    _contact_sheet("2x3 cells, gap 4, Snake, top to bottom", 64, 44, 2, 3,
                   ["ramp", "checker", None, "ramp", "checker"], gap=4,
                   row_order="TopBottom", column_order="Snake"),
    # cells of 23x20 (69 / 3 rounded): with Center, the images are 4.5
    # pixels from the left of the area after the gap
    _contact_sheet("2x3 cells of 23x20, gap 4, center", 73, 44, 2, 3,
                   ["ramp", "checker", "ramp"], gap=4, center=True),
    # magnification: the 32x32 images fill cells of 64x64, scaled by 2
    _contact_sheet("1x2 cells, scale 2", 128, 64, 1, 2,
                   ["checker", "ramp"]),
    # cells of 64x70: centred vertically, 3 pixels from the bottom
    _contact_sheet("1x2 cells, scale 2, center", 128, 70, 1, 2,
                   ["ramp", "checker"], center=True),
    _contact_sheet("1x1 cell, scale 29/32", 29, 29, 1, 1, ["checker"]),
    # magnifications other than by 2: the filter phase is rounded to 1/64
    # of an input pixel (#305)
    _contact_sheet("1x1 cell, scale 2.4", 77, 77, 1, 1, ["checker"]),
    _contact_sheet("1x1 cell, scale 1.25", 40, 40, 1, 1, ["checker"]),
    _contact_sheet("1x2 cells, scale 1.59, center", 102, 60, 1, 2,
                   ["ramp", "checker"], center=True),
    # columns that don't divide the width (#562): the cells are 33 (130 / 4
    # rounded) or 32 (129 / 4) pixels wide, but the columns 32.5 or 32.25;
    # each column shows its cell repeated with a period of one cell, the
    # columns counted from the right with Right to Left (in the Snake case,
    # in its second row), and the rows of 32.5 pixels from the bottom
    _contact_sheet("1x4 cells, right to left, 130 wide", 130, 32, 1, 4,
                   ["ramp", "checker", "ramp", "checker"],
                   column_order="RightLeft"),
    _contact_sheet("1x4 cells, 129 wide", 129, 32, 1, 4,
                   ["ramp", "checker", "ramp", "checker"]),
    _contact_sheet("2x4 cells, gap 2, Snake, 133x65", 133, 65, 2, 4,
                   ["ramp", "checker", "ramp", "checker", "checker",
                    "ramp"], gap=2, row_order="TopBottom",
                   column_order="Snake"),
    # a gap of 4: the last column (33.25 pixels) also shows the gap and the
    # left edge of its image again; rows of (134 - 4) / 4 = 32.5 pixels
    _contact_sheet("1x4 cells, gap 4, 133 wide", 133, 36, 1, 4,
                   ["ramp", "checker", "ramp", "checker"], gap=4),
    _contact_sheet("4x1 cells, gap 4, 134 high, from the top", 36, 134, 4, 1,
                   ["ramp", "checker", "ramp", "checker"], gap=4,
                   row_order="TopBottom"),
    # the other row and column orders, in sheets that the cells don't divide
    _contact_sheet("2x4 cells, gap 2, right to left, from the top, 131x67",
                   131, 67, 2, 4, ["ramp", "checker", "ramp", "checker",
                                   "checker", "ramp"], gap=2,
                   row_order="TopBottom", column_order="RightLeft"),
    _contact_sheet("2x4 cells, gap 3, Snake, from the bottom, 130x70",
                   130, 70, 2, 4, ["ramp", "checker", "ramp", "checker",
                                   "checker", "ramp"], gap=3,
                   column_order="Snake"),
]

# ------------------------------------------------------ LayerContactSheet
# LayerContactSheet 2 lays the layers out in the cells of ContactSheet 2 (#547).
# The one-layer cases cover the defaults, the cells, the gap, Center, the row
# order, Right to Left and Automatic Rows/Columns (the smallest number of
# columns such that a row of cells of the shape of the Source fits in the
# height of the sheet). The cases with "planes" (hostDemo --multiplane) have
# five layers, so that they also cover Snake: the colour one, then the motion
# vectors and the disparities, which both sides put in that order, whatever
# the order of the input (hostDemo lists them backward first; Nuke, in the
# order of the Expression). Their two channels are drawn in red and green.
LAYER_PLANES = [("StereoDisparityRight", "disparityR", .2),
                ("BackMotionVector", "backward", .3),
                ("ForwardMotionVector", "forward", .4),
                ("StereoDisparityLeft", "disparityL", .5)]


def _layer_contact_sheet(name, width, height, rows=1, columns=1, auto=False,
                         gap=0, center=False, row_order="TopBottom",
                         col_order="LeftRight", image="checker", **kwargs):
    """A LayerContactSheet case (one layer, unless kwargs has planes)."""
    return case(
        "LayerContactSheet " + name,
        ("LayerContactSheet", {
            "width": width, "height": height, "rows": rows,
            "columns": columns, "autodims": auto, "gap": gap,
            "center": center, "roworder": row_order, "colorder": col_order}),
        (ofx_id("LayerContactSheetOFX"), {
            "resolution": [width, height], "rowsColumns": [rows, columns],
            "autoDims": int(auto), "gap": gap, "center": int(center),
            "rowOrder": row_order, "colOrder": col_order}),
        input=image, channels="rgba", tolerance=1e-4, nuke_par=1.,
        **dict({"region": (0, 0, width, height)}, **kwargs))


CASES += [
    # the defaults: a 3072x2048 sheet, Automatic (2 columns of 1536x2048
    # cells, the layer scaled to 1536x1536), one pixel in 16x16
    case("LayerContactSheet defaults", ("LayerContactSheet", {}),
         (ofx_id("LayerContactSheetOFX"), {}), input="checker",
         channels="rgba", tolerance=1e-4, nuke_par=1.,
         region=(0, 0, 3072, 2048, 16)),
    _layer_contact_sheet("1x1 cell of 32x32", 32, 32),
    _layer_contact_sheet("1x1 cell, scale 2", 64, 64, image="ramp"),
    _layer_contact_sheet("2x2 cells of 32x32, from the top", 64, 64, 2, 2),
    _layer_contact_sheet("2x2 cells of 32x32, from the bottom", 64, 64, 2, 2,
                         row_order="BottomTop"),
    # cells of 32x32 with a gap of 4 on their left and bottom sides: the
    # layer, scaled by 0.875, is in the top right one. The columns are 33
    # pixels wide (132 / 4): the last one also shows the start of the cell
    # again, the gap and the left edge of the filtered layer (#562).
    _layer_contact_sheet("3x4 cells, gap 4, right to left", 132, 100, 3, 4,
                         gap=4, col_order="RightLeft"),
    # cells of 33 pixels (130 / 4 rounded) in columns of 32.5, counted from
    # the right: the column of the layer starts 2 pixels before its cell
    # and shows the right edge of the layer there (#562)
    _layer_contact_sheet("1x4 cells, right to left, 130 wide", 130, 32, 1, 4,
                         col_order="RightLeft"),
    # 32.25-pixel columns of 32-pixel cells: the first column ends with the
    # first pixel of its cell again
    _layer_contact_sheet("1x4 cells, 129 wide", 129, 32, 1, 4),
    # the layer in the top right cell of 33x33, in a column of 32.5 pixels
    # counted from the right and a row of (134 - 4) / 4 from the bottom
    _layer_contact_sheet("4x4 cells, gap 4, center, right to left, 134x134",
                         134, 134, 4, 4, gap=4, center=True,
                         col_order="RightLeft", image="ramp"),
    # 3 columns of 11 pixels: a scale of 11/32, about 1/3
    _layer_contact_sheet("1x3 cells, scale 11/32", 33, 11, 1, 3),
    _layer_contact_sheet("1x1 cell, scale 11/32", 11, 11, image="ramp"),
    # one-pixel lines at scales other than 1/2 (#562), with Center for
    # positions between pixels
    _layer_contact_sheet("1x1 cell, lines, scale 11/32", 11, 11,
                         image="lines"),
    _layer_contact_sheet("1x1 cell, lines, scale 21/32", 21, 21,
                         image="lines"),
    _layer_contact_sheet("1x3 cells, lines, gap 3, center, 70x30", 70, 30,
                         1, 3, gap=3, center=True, image="lines"),
    _layer_contact_sheet("1x1 cell, lines, scale 1.59", 51, 51,
                         image="lines"),
    _layer_contact_sheet("1x1 cell, lines, scale 2.4, center", 77, 80,
                         center=True, image="lines"),
    # cells of 20x20 with a gap of 4: the layer is scaled by 0.5
    _layer_contact_sheet("2x3 cells, gap 4, scale 0.5", 64, 44, 2, 3, gap=4),
    # cells of 23x20 (69 / 3 rounded): with Center, the layer is in the
    # middle of the area after the gap
    _layer_contact_sheet("2x3 cells of 23x20, gap 4, center", 73, 44, 2, 3,
                         gap=4, center=True),
    # Automatic: one column is enough in a sheet of the shape of the layer;
    # a sheet four times as wide needs four columns for one row to fit
    _layer_contact_sheet("automatic, 64x64", 64, 64, 3, 4, auto=True),
    _layer_contact_sheet("automatic, 128x32", 128, 32, 3, 4, auto=True),
    _layer_contact_sheet("automatic, 96x40, gap 2", 96, 40, 3, 4, auto=True,
                         gap=2),
    # a sheet lower than a cell of one column: one row of 16 columns, the
    # first column such that a cell fits in the height
    _layer_contact_sheet("automatic, 128x8", 128, 8, 3, 4, auto=True),
    # five layers
    _layer_contact_sheet("5 layers, 2x3 cells", 96, 64, 2, 3,
                         planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, snake from the bottom", 96, 64,
                         2, 3, row_order="BottomTop", col_order="Snake",
                         planes=LAYER_PLANES),
    # Automatic: 3 columns of 32x32 cells (2 columns have room for one row)
    _layer_contact_sheet("5 layers, automatic, 96x64", 96, 64, 3, 4,
                         auto=True, planes=LAYER_PLANES),
    # the other row and column orders, with columns and rows that the cells
    # don't divide (#562)
    _layer_contact_sheet("5 layers, 2x3 cells, right to left, 98x67", 98, 67,
                         2, 3, col_order="RightLeft", planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, right to left from the bottom,"
                         " gap 3, 98x67", 98, 67, 2, 3, gap=3,
                         row_order="BottomTop", col_order="RightLeft",
                         planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, snake, gap 3, 97x69", 97, 69,
                         2, 3, gap=3, col_order="Snake",
                         planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, from the bottom, center, "
                         "gap 2, 100x61", 100, 61, 2, 3, gap=2, center=True,
                         row_order="BottomTop", planes=LAYER_PLANES),
    # Automatic with 2, 3 and 4 layers (1 and 5 above)
    _layer_contact_sheet("2 layers, automatic, 64x32", 64, 32, 3, 4,
                         auto=True, planes=LAYER_PLANES[:1]),
    _layer_contact_sheet("3 layers, automatic, 64x64", 64, 64, 3, 4,
                         auto=True, planes=LAYER_PLANES[1:3]),
    _layer_contact_sheet("4 layers, automatic, 64x64, gap 2", 64, 64, 3, 4,
                         auto=True, gap=2, planes=LAYER_PLANES[1:]),
]

# ------------------------------------------------------------ ReConverge
# The cases cover the convergence modes (shift right, left, both), the
# offset, converge points inside and outside the image, no disparity, and
# non-integer shifts (see #267 for the expected behaviour). Only the
# Source channels are compared. Not compared: three views (hostDemo renders
# two) and proxy scale.

# The disparity (disparityR.x in the reference, red of the OFX Disparity
# clip), the same in both views, non-integer: d(13, 9) = 4.75, d(20, 3) = 6.75.
_DISP_EXPR = "(x - 8) * 0.5 + y * 0.25"


def _disparity(x, y):
    return (x - 8) * .5 + y * .25, 0., 0., 1.


IMAGES["disparity"] = {
    "nuke": (_DISP_EXPR, "0", "0", "1"),  # unused: see _RECONVERGE_DISP
    "py": _disparity,
}
# The reference node has one input: the disparity goes in its disparityR.x.
_RECONVERGE_DISP = (
    "d = nuke.nodes.Expression(inputs=[n.input(0)],"
    " channel0='disparityR.x', expr0=%r)\n"
    "for _i in (1, 2, 3):\n"
    "    d['channel%%d' %% _i].setValue('none')\n"
    "n.setInput(0, d)" % _DISP_EXPR)


def _reconverge(name, knobs, params, disparity=True):
    """A ReConverge case: both views, RGBA; params are the OFX ones."""
    extra = ({"nuke_post": _RECONVERGE_DISP,
              "clips": {"Source": "ramp", "Disparity": "disparity"}}
             if disparity else {})
    return case(name, ("ReConverge", knobs),
                (ofx_id("reConvergePlugin"), params), input="ramp",
                context="general", views=["left", "right"], channels="rgba",
                tolerance=1e-6, **extra)


def _point(x, y):
    """The converge point knobs: Nuke's in pixels, OFX's canonical."""
    return {"convergepoint": [x, y]}, {"convergePoint": [cx(x), y]}


# (name, x, y, Nuke knobs, OFX params, disparity); convergeMode is the
# index (0 shift right, 1 shift left, 2 shift both).
_RECONVERGE = [
    ("shift right", 13.5, 9.5, {"convergemode": "shift right"},
     {"convergeMode": 0}, True),
    ("shift left", 13.5, 9.5, {"convergemode": "shift left"},
     {"convergeMode": 1}, True),
    ("shift both", 13.5, 9.5, {"convergemode": "shift both"},
     {"convergeMode": 2}, True),
    ("offset 2.6", 13.5, 9.5, {"offset": 2.6}, {"offset": 2.6}, True),
    ("shift both offset 3", 13.5, 9.5,
     {"offset": 3, "convergemode": "shift both"},
     {"offset": 3, "convergeMode": 2}, True),
    ("converge point 20.9,3.2", 20.9, 3.2, {}, {}, True),
    ("converge point outside", -5, 40, {}, {}, True),
    ("no disparity, offset -3", None, None, {"offset": -3},
     {"offset": -3}, False),
    ("no disparity, shift left, offset 5.9", None, None,
     {"offset": 5.9, "convergemode": "shift left"},
     {"offset": 5.9, "convergeMode": 1}, False),
    # Truncation: d(30, 0) = 11, d(10, 0) = 1, d(2, 1) = -2.75.
    ("shift both d=11 o=3", 30.5, .5,
     {"offset": 3, "convergemode": "shift both"},
     {"offset": 3, "convergeMode": 2}, True),
    ("shift both d=1 o=1", 10.5, .5,
     {"offset": 1, "convergemode": "shift both"},
     {"offset": 1, "convergeMode": 2}, True),
    ("shift right d=-2.75 o=2.6", 2.5, 1.5, {"offset": 2.6},
     {"offset": 2.6}, True),
    ("shift both d=-2.75 o=-3", 2.5, 1.5,
     {"offset": -3, "convergemode": "shift both"},
     {"offset": -3, "convergeMode": 2}, True),
]
for _name, _x, _y, _knobs, _params, _disparity in _RECONVERGE:
    _nuke_point, _ofx_point = _point(_x, _y) if _x is not None else ({}, {})
    CASES.append(_reconverge("ReConverge " + _name,
                             dict(_nuke_point, **_knobs),
                             dict(_ofx_point, **_params), _disparity))


# ------------------------------------------------------- FilterErodeCImg
# A minimum (erode, positive size) or maximum (dilate) over a weighted
# structuring element of width 2|size|+1 per axis; the alpha channel only by
# default (the "defaults" cases), all four channels in the others.
_FE_RGBA = {"NatronOfxParamProcessR": 1, "NatronOfxParamProcessG": 1,
            "NatronOfxParamProcessB": 1}


def _filter_erode(name, size, image, nuke_filter=None):
    """A FilterErodeCImg case on all channels (size: one value or (x, y))."""
    knobs = {"channels": "rgba", "size": list(size)
             if isinstance(size, tuple) else size}
    params = dict(_FE_RGBA, size=list(size) if isinstance(size, tuple)
                  else [size, size])
    if nuke_filter:
        knobs["filter"] = nuke_filter
        params["filter"] = nuke_filter.capitalize()
    return case(name, ("FilterErode", knobs), (FILTER_ERODE, params),
                input=image, channels="rgba")


CASES += [
    case("FilterErode defaults (FilterErodeCImg defaults)",
         ("FilterErode", {}), (FILTER_ERODE, {}), input="mask",
         channels="rgba"),
    case("FilterErode defaults on a checker (FilterErodeCImg defaults)",
         ("FilterErode", {}), (FILTER_ERODE, {}), input="checker",
         channels="rgba"),
] + [
    _filter_erode("FilterErode %s size %s (FilterErodeCImg)" % (_f, _s), _s,
                  "hash", _f)
    for _f in ("box", "triangle", "quadratic", "gaussian")
    for _s in (1, -1.5, .5)
] + [
    _filter_erode("FilterErode box size -2.5 on the impulse", -2.5,
                  "impulse"),
    _filter_erode("FilterErode gaussian size 3 on the mask", 3, "mask",
                  "gaussian"),
    # values outside [0, 1]
    _filter_erode("FilterErode quadratic size 1 on the checker", 1,
                  "checker", "quadratic"),
    _filter_erode("FilterErode triangle size -1 on the checker", -1,
                  "checker", "triangle"),
    _filter_erode("FilterErode size 1, 2 (FilterErodeCImg 1, 2)", (1, 2),
                  "hash"),
    # different signs: the y pass first
    _filter_erode("FilterErode dilate x 1, erode y 2", (-1, 2), "hash"),
    _filter_erode("FilterErode gaussian size 2, -0.5", (2, -.5), "hash",
                  "gaussian"),
    # a size of 0 erodes with a width of 1 (Quadratic, Gaussian: not nothing)
    _filter_erode("FilterErode gaussian size 0", 0, "hash", "gaussian"),
    _filter_erode("FilterErode quadratic size 0, 1", (0, 1), "hash",
                  "quadratic"),
    _filter_erode("FilterErode size 1 on premultiplied input", 1,
                  "premult"),
]

# ---------------------------------------------- More common-use cases
CASES += [
    case("FilterErode size 0 (FilterErodeCImg size 0)",
         ("FilterErode", {"size": 0}),
         (FILTER_ERODE, {"size": [0, 0]}), input="mask", channels="rgba"),
    case("Radial softness 0",
         ("Radial", {"area": [100, 100, 600, 476], "softness": 0}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376], "softness": 0}),
         **dict(GEN, tolerance=1e-4)),
]


# ----------------------------------------------- Known divergences, by case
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
KNOWN = {
    581: [
        # IDistort with a UV Scale of -1000 or 1100: where the footprint is
        # far wider than the kernel's cap (16 pixels), the reference's values
        # step every second row (0.06 at most); no model found (neither a
        # sample centre clamped to the source nor a narrower cap)
        ("IDistort uv scale -1000", twin(89, 0.069)),
        ("IDistort uv scale 1100", twin(69, 0.064))],
    # ErodeBlur size 9, Quality 4 (factor 5 along both axes): two columns
    # (x = 26, 27: 64 of 1024 pixels) differ, by up to 0.374, the edge of
    # ours about 0.6 pixel to the left. It differed already with the
    # fitted factor, block clamp and half-pixel shift of the PR (factor 5
    # too), and it does not come from the boundary: the reduced pixels
    # outside the source now repeat its edge pixels, as the reference's.
    # The twin allows those pixels, each within 0.38.
    565: [("Erode (blur) size 9, Quality 4", twin(66, 0.38))],
    DOCUMENTED: [
        # Exposure with Black Point 1 and no exposure change (red, green and
        # blue 0): the reference outputs NaN in every processed channel (on
        # the ramp, from -1 to 3), where ours leaves the image unchanged. No
        # change must be no change; with a change, both sides give the same
        # infinite values ("Exposure black point 1, stops 1 (infinite)"), as
        # (m - 1) * b / (1 - b) is infinite at b = 1. All 1024 compared
        # pixels differ, by a NaN, so no twin.
        ("Exposure black point 1, no change", None),
        # where the output is RGB only, the reference writes A's alpha times
        # the A curve plus B's alpha times the B curve into alpha, which it
        # was not asked to write; ours keeps B's (see the case): 713 of 1024
        # pixels, by up to 1.94
        ("AddMix output rgb, alpha", twin(721, 2.)),
        # where A is disconnected, the reference reads B as A, so its alpha
        # is 1 - (1 - b)^2 (b the alpha of B); ours is B's (see the case):
        # 704 of 1024 pixels, by up to 0.44
        ("AddMix A disconnected, alpha", twin(712, 0.44)),
        # shears with Exact (the default) widen the filter on purpose; Off and Rows match
        ("Transform skewX 0.3", twin(400, 0.0041)),
        ("Transform skewY 0.3", twin(400, 0.004)),
        ("Transform skewX 1, checker", twin(88, 0.32)),
        # Downscale Filtering Feline, an option the reference doesn't have,
        # filters shears with an elliptical Gaussian along their footprint
        # (NatronGitHub/openfx-supportext#292), so it differs by design: by
        # 0.001 and 0.0012 for the skews of 0.3, and by 0.41 for the skew of
        # 1 on the checker, where the reference rings (-0.035) and Feline
        # is 0.37
        ("Transform skewX 0.3, Feline", twin(46, 0.0021)),
        ("Transform skewY 0.3, Feline", twin(46, 0.0023)),
        ("Transform skewX 1, checker, Feline", twin(160, 0.41)),
        # Accepted differences (maintainer's decision on #270, 2026-12-07).
        # CornerPin with two and three pins (a similarity and an affine
        # transform), with Exact (the default): by 0.0013 and 0.0012 on the
        # ramp (Rows: 0.0022 and 0.0023). Rows, which matches the
        # reference's Transform on the rotation, skew, scale and filter cases
        # above, does not help, so the difference is probably in the matrix
        # CornerPin builds from the pins, not in the filter.
        ("CornerPin2D 2 pin(s) enabled", twin(78, 0.0023)),
        ("CornerPin2D 3 pin(s) enabled", twin(58, 0.0023)),
        # Perspectives: by 0.0016 with Exact (the default, kept; 0.0025 with
        # Rows) for CornerPin with four pins on the ramp, 0.037 with Rows
        # (0.059 with Exact) for the CornerPin shrink on the hard-edged
        # checker, 0.0025 with Rows (0.2 with Exact) for the Card3D rotation
        # out of the image plane. There, the measured width of the
        # reference's filter across the rows differs from Rows' by a few
        # percent, by no rule found (SupportExt/doc/filtering.md, "What
        # still differs").
        ("CornerPin2D four pins", twin(88, 0.0026)),
        ("CornerPin2D shrink, checker", twin(96, 0.039)),
        ("Card3D rotate y 20, z 30", twin(11, 0.0036)),
        # A Card3D skew with a rotation about z (affine), by 0.0027 with
        # Rows (0.0087 with Exact), probably comes from the matrix Card3D
        # builds, as for CornerPin.
        ("Card3D skew x 20, rotate z 30", twin(8, 0.0038)),
        # Process A is off by default on Multiply, which leaves alpha
        # unchanged (its description says how to process it); the reference
        # processes all channels by default (#271). Multiply's next major
        # processes alpha by default (maintainer's decision, 2026-12-11).
        ("Multiply 2, alpha (all channels)", twin(1002, 1.5)),
        # Add and Gamma: a different default by design (maintainer's
        # decision, 2026-12-11). The reference host's rule: both process R,
        # G, B and A by default, so Add 0.1 adds 0.1 to alpha and Gamma 0.5
        # applies to alpha. Ours leave alpha unchanged by default: on a
        # premultiplied image, scaling all four channels together (Multiply)
        # is a fade, but adding to alpha or bending it with a gamma changes
        # the coverage, which is rarely what compositing wants. Process A
        # does it ("Add 0.1 alpha processed", "Gamma 0.5, alpha processed"
        # pass). Add: all 1024 compared pixels differ, by 0.1 on alphas from
        # -0.5 to 1.54, so its twin bounds the value only.
        # Gamma: 704 of the 1024 differ, every one whose alpha the gamma
        # changes; the other 320 have an alpha of 1 or of 0 or less, which
        # both leave unchanged.
        ("Add 0.1, alpha (all channels)", value_twin(0.11)),
        ("Gamma 0.5, alpha (all channels)", twin(712, 0.63)),
        # Lin to Log of 0 or less: the reference gives -inf, ours a finite
        # value (608 of the 1024 compared pixels). The twin counts those as
        # equal ("nuke_inf_finite"), so a NaN or an infinite value of ours
        # still fails, and the other pixels match at the tolerance (to 6e-8;
        # "Log2Lin lin2log, positive values"). On those 608 pixels the twin
        # checks only that ours is finite, not its value.
        ("Log2Lin lin2log", {"nuke_inf_finite": True}),
        # ColorWheel: the disc's edge. Ours anti-aliases it (#318); 38 of
        # the 6480 compared pixels (one in 8x8 of the project), all on the
        # edge, differ by up to 0.16, where the reference is darker or black
        # (e.g. at 224,536: 0 for the reference, an alpha of 0.16 for ours).
        # Inside the disc both match ("ColorWheel defaults", "ColorWheel
        # area 100,100-600,476").
        ("ColorWheel defaults, whole disc", twin(40, 0.17)),
        ("ColorWheel gamma 1, whole disc", twin(40, 0.17)),
        ("ColorWheel area 100,100-600,476, whole project", twin(21, 0.18)),
        # Ramp: pixel centres. OFX pixel (i, j) covers [i, i+1) x [j, j+1),
        # and ours evaluates the ramp at the pixel centre (x + 0.5, y + 0.5);
        # the reference's values match the ramp at the pixel corner (x, y),
        # half a pixel earlier (#318): 0.84 for the reference and
        # 0.845 for ours at 0,184 with the defaults, by 0.001 to 0.003 along
        # the 500-pixel horizontal ramps. Only the pixels on the ramp
        # differ; both are flat outside it.
        ("Ramp defaults", twin(1091, 0.0052)),
        ("Ramp linear, horizontal", twin(4509, 0.0012)),
        ("Ramp plinear, horizontal", twin(3709, 0.0031)),
        ("Ramp smooth0, horizontal", twin(4364, 0.0015)),
        ("Ramp smooth1, horizontal", twin(4436, 0.0015)),
        ("Ramp smooth, horizontal", twin(4364, 0.0016)),
        # Edges: outside an input's region of definition, OFX images are
        # black and transparent (ofxRendering.rst), so ours filters the edge
        # pixels against black. The reference host repeats the edge pixels
        # of a node's input outside its bounding box (its AdjustBBox
        # documentation: "the edge pixels of the bounding box area get
        # replicated towards the edges of the image"), so its edge pixels
        # keep their values (#318). Transform: the left column only (32
        # pixels; at 0,31, alpha 1 for the reference, 0.5 for ours). Blur
        # and Convolve2: the pixels within the kernel of the edges (540 and
        # 124 pixels; at 31,0, alpha 1 for the reference, 0.39 and 0.36 for
        # ours); BlurCImg's Boundary Nearest repeats the edges ("Blur size 4
        # on the ramp, BlurCImg boundary Nearest" passes) and the inner
        # region of Convolve2 matches. Roto with No Clip, its Source in the
        # 16x16 bottom-left box: the reference shows the box's edge pixels
        # repeated over the rest of the frame, ours is black there (473
        # pixels).
        # Transform with Black Outside: black beyond the RoD along both axes.
        # The reference renders of this case match, exactly inside the frame,
        # a filter whose taps beyond the source repeat its edge pixels along x
        # and are black along y (and a whole-pixel translation along x is
        # black beyond the source, as along y): an edge rule that depends on
        # the axis, a defect of the reference, not matched (maintainer,
        # 2026-12-10)
        ("Transform translate 0.5,0.25 cubic, edges", twin(34, 0.98)),
        # Transform and TransformMasked 2, Clamp with a sharp filter on an
        # image whose first filtering pass goes below 0 (Rifman on the
        # checker, whose red and green go below 0): the reference sets to 0
        # the negative results of its first filtering pass as well as those
        # of the output, so its values are higher near the edges (0.547
        # where ours gives 0.203). Ours sets only the negative output values
        # to 0, except with Downscale Filtering
        # Rows, which matches the reference (the ", Rows" cases): the
        # maintainer kept SupportExt's Clamp so
        # (https://github.com/NatronGitHub/openfx-supportext/issues/402).
        # 272 of 484 pixels, by up to 0.344
        ("Transform filter Rifman, translate 0.3125,0.59375, clamp (Exact)",
         twin(275, 0.35)),
        ("TransformMasked filter Rifman, translate 0.3125,0.59375, clamp "
         "(Exact)", twin(275, 0.35)),
        ("Blur size 4 on the ramp (edges)", twin(546, 1.8)),
        ("Convolve2 3x3 kernel, edges", twin(126, 1.9)),
        ("Roto no clip, Source in a box", twin(478, 2.0)),
        # Reformat to a 20x12 box, Fit: the 32x32 input becomes 12x12 pixels
        # in the box, columns 4 to 15. Outside it, inside the box, the
        # reference repeats the image's edge columns (the edge rule above),
        # ours is black: the columns 3 and 16 of the compared region (24
        # pixels; by 2.94 at 16,0). With the reference's Black Outside (ours
        # has no such param): the reference's 44 edge pixels of the fitted
        # image are blended with black (an alpha of 0.83), ours keep alpha 1
        # (by up to 0.48).
        ("Reformat to box 20x12 fit, box PAR = PAR", twin(26, 3.0)),
        ("Reformat to box 20x12 fit, reference black outside",
         twin(46, 0.48)),
        # Radial, softness 0 or 0.001: the ellipse's edge. Ours anti-aliases
        # it (#318); on the 31 compared pixels of the edge, the reference's
        # values differ from ours by up to 0.58 (0.13 for the reference,
        # 0.72 for ours at 584,352), by no rule found. Inside and outside
        # the ellipse both match.
        ("Radial softness 0", twin(33, 0.59)),
        ("Radial softness 0.001", twin(33, 0.59)),
        # The reference host's inversion is approximate, and has no value at
        # all over most of the image with an anisotropic Scale and no radial
        # terms; ours is the exact inverse (see the case): a reference
        # defect. 444 of the 484 compared pixels differ, so it keeps its
        # twin.
        ("LensDistortion twist 45, scale 2,0.5, undistort", twin(449, 3.0)),
        # Position: a difference of host model, by design (maintainer's
        # decision, 2026-12-11). The reference host's rule:
        # every node that reads outside an image's bounding box sees the
        # edge pixels repeated, so a moved element shows its edge pixels
        # smeared over the whole frame downstream; that is the host's
        # general model, not something its Position does. OFX
        # (ofxRendering.rst): "If an effect is asked to render outside of its
        # region of definition, it should fill those pixels in with black
        # transparent pixels", which ours does. Repeating the edges by
        # default would need an infinite region of definition. To get the
        # edges: AdjustRoD (Border Conditions: Nearest) before Position, as
        # its description says. 864 of the 1024 compared pixels differ: all
        # but the 160 of the moved element itself (10x16 pixels, from 5,8),
        # where both match.
        ("Position 3,4 on an element, edges seen downstream",
         twin(873, 1.4)),
        # GodRays 2 where the rays leave the image: the reference's passes
        # treat the edges differently along x and y, a defect of the
        # reference, not matched (maintainer, 2026-12-10). The rule found:
        # its renders differ from one rule at every edge only in a strip
        # along the first columns and the top rows (4 columns and 2 rows
        # for Translate 3,-2 alone), where the rays leave the image; no
        # model of that strip was found. Ours is black beyond the box of
        # each transformed copy (Black Outside), at every edge. Measured, the
        # largest difference: "translate 3 -2" 0.932 (x = 0, y = 29, green:
        # the reference 1.374, ours 0.442); with "rotate 10" 0.665 (0, 31:
        # 0.980, 0.316); with "skew 0.2" 0.912 (0, 8, blue: 1.452, 0.540).
        # Pixels beyond the tolerance (1e-3, any channel), of the 1024
        # compared: 184, all in the strip of 4 columns and 2 rows (every
        # pixel of it); with "rotate 10", 168: 148 in its strip of 5
        # columns, 6 bottom rows and 3 top rows (403 pixels), and 20 inside
        # it (by at most 1.57e-3, the ray that enters through the top
        # strip); with "skew 0.2", 187, all in its strip of 6 columns and 3
        # rows (270 pixels). The same renders without that strip pass (the
        # twins: not every pixel differs, so they are kept).
        ("GodRays translate 3 -2, steps 3, full frame", twin(186, 0.94)),
        ("GodRays translate 3 -2, rotate 10, steps 3, full frame",
         twin(170, 0.67)),
        ("GodRays translate 3 -2, skew 0.2, steps 3, full frame",
         twin(189, 0.92)),
        # The reference documents its premultiplied knob, for IDistort and
        # STMap, as "Check this if the UV and blur channels have been
        # premultiplied by the alpha channel, such as when output by a
        # renderer.":
        # https://learn.foundry.com/nuke/content/reference_guide/transform_nodes/idistort.html
        # https://learn.foundry.com/nuke/content/reference_guide/transform_nodes/stmap.html
        # That sentence describes the input. Our Premultiplied divides the UV
        # and blur values by the UV alpha, while the tests/nuke reference
        # renders show no effect from its knob (#352, #470). The reference does
        # not follow its documentation (a reference defect). All 1024 and all
        # 768 compared pixels differ in the two STMap cases with no twin, by
        # 1.67 and 1.71 (more than half the range of the values); in the
        # others, 1018, 256 and 743 of the 1024 do (IDistort, alpha 0.5:
        # its twin allows 1023, every pixel but one, up to 0.13).
        ("IDistort, alpha 0.5, premultiplied", twin(1023, 0.13)),
        ("STMap uv = rgb, premultiplied, alpha 0.5", None),
        ("STMap uv = rgb, premultiplied, alpha 0 on the left",
         twin(259, 1.5)),
        ("IDistort uv = rgb, premultiplied, alpha ramp from 0",
         twin(751, 0.33)),
        ("STMap uv = rgb, blur = blue, premultiplied, alpha ramp from 0",
         None),
        # Without a Blur Channel, the reference's IDistort and STMap render
        # Filter = Box exactly as Cubic; with a Blur Channel, Box is the mean
        # over the footprint (#467, where IDistort and STMap 3 first copied
        # it). We render Box as the footprint mean in both cases, as
        # Transform's Box does. This is a defect of the reference: two menu
        # options give the same render, and Box means something else once a
        # blur is set. Measured, the largest difference (red): "STMap shift
        # 0.3,0.7" 0.154 (x = 16, y = 11: the reference 1.129, ours 0.975);
        # "STMap shift 0.4902,0.4898" 0.024 (3, 9: 0.584, 0.608); "STMap uv =
        # rgb" 0.334 (5, 15: 0.084, -0.25; 0.632 at the last column with
        # forward differences); "IDistort uv = rgb, uv scale 2"
        # 0.0155 (15, 3: -1.630, -1.646); "IDistort uv = rgb" 0.0142 (19, 8:
        # -0.989, -0.974). Pixels beyond 2e-3: 371, 322, 360, 949 and 989
        # (of 900, 900, 1024, 1024 and 1024), which their twins allow.
        # Evidence: with the copy, these cases matched the
        # reference within 1e-4 (the two shifts) and 1e-3 (the others).
        ("STMap shift 0.3,0.7, box, checker", twin(375, 0.16)),
        ("STMap shift 0.4902,0.4898, box, checker", twin(326, 0.026)),
        ("STMap uv = rgb, box, checker", twin(364, 0.34)),
        ("IDistort uv = rgb, uv scale 2, box (minifies)", twin(959, 0.018)),
        ("IDistort uv = rgb, box", twin(999, 0.017)),
        # The reference's UV derivatives (the footprint of IDistort and
        # STMap) are forward differences, u(x + 1) - u(x), on every pixel,
        # so its footprint is half a pixel off; on the last column (row)
        # the derivative along x (y) is 0, so the footprint there is one
        # pixel even where the map minifies (#352, where IDistort and STMap
        # 3 first copied it); on the first row, du/dY is 0 too (dV/dY, dU/dX
        # and dV/dX keep their values there). Version 3 uses central
        # differences, one-sided on the first and last columns and rows. This
        # is a defect of the reference: the footprint is shifted, and the
        # last column and row alias. Measured, the largest difference:
        # "IDistort uv = rgb, alpha ramp from 0" 0.015 (x = 7, y = 31, the last row, red: the
        # reference 0.0236, ours 0.0087); "STMap uv = rgb, blur = blue,
        # alpha ramp from 0" 0.0175 (8, 0: -0.793, -0.775); "STMap uv =
        # rgb, V flipped, blur = blue (1), blur scale 3, checker" 0.131
        # (31, 31, the last column and row: 1.095, 0.964). Pixels beyond the
        # tolerance: 15 of 1024 (x = 7 and 8, y >= 22), 150 of 768 and 47
        # of 1024 (all on the last column and row), which their twins allow.
        # Evidence: these cases passed (at 2e-3, 4e-3 and 2e-2) with forward differences.
        ("IDistort uv = rgb, alpha ramp from 0", twin(17, 0.017)),
        ("STMap uv = rgb, blur = blue, alpha ramp from 0", twin(152, 0.022)),
        ("STMap uv = rgb, V flipped, blur = blue (1), blur scale 3, checker",
         twin(49, 0.16)),
        # With Filter = Impulse, the reference's IDistort and STMap take the
        # pixel that contains the sample position plus 0.01 pixel along x
        # and y (#467, where IDistort and STMap 3 first copied it): measured
        # on a checker, a sample 0.0098 pixel before a pixel edge takes the
        # next pixel and one 0.0102 pixel before takes the same pixel, so
        # the threshold is between 0.0098 and 0.0102. Version 3 takes the
        # pixel that contains the position, with a tie-break of 1e-4 pixel
        # for float UV maps aimed at pixel edges. This is a defect of the
        # reference: a constant offset that shifts the image by up to a
        # pixel near the pixel edges. Measured: the full contrast of the
        # checker, 1.75 (x = 3, y = 0, red: the reference 1.5, ours -0.25),
        # in both cases, on 210 of the 900 pixels (the columns x = 3, 7, ...
        # 27), which their twins allow. Evidence: these cases passed at
        # 1e-4 with the 0.01 offset.
        ("STMap shift 0.495,0.505, impulse, checker", twin(212, 1.8)),
        ("STMap shift 0.4902,0.4898, impulse, checker", twin(212, 1.8)),
        # With Gamma 0, the reference's GodRays draws every intermediate
        # image in the colour 1, ignoring From Color and To Color (#583,
        # where GodRays 2 first copied it). We use the limit as Gamma
        # tends to 0: the colours go geometrically from From Color to To
        # Color with a floor of 0, as a negative Gamma also gives (GodRays
        # 1.1's Gamma 0 is a geometric ramp too, over its own steps). This
        # is a defect of the reference: the colour params stop working at
        # the single value 0, while Gamma 0.01 renders the geometric ramp.
        # Measured: 0.57 at most (x = 31, y = 0, red: the reference 2.465,
        # ours 3.037); all 1024 pixels differ (no twin). Evidence: this case
        # passed when GodRays copied it.
        ("GodRays scale 2, steps 3, from 2, to 0.5, gamma 0", None),
        # With a Steps of 0 or less, the reference's GodRays passes the
        # source through unchanged: From Color (and To Color) are ignored. Its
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
        # Rows' Mitchell is the cubic of B = C = 1/3, the filter the menu
        # names; the reference's table is that of B = C = 0.33 (0.89 at 0
        # and 0.055 at one pixel, against 8/9 and 1/18), which Rows copied
        # until SupportExt 183a814. A defect of the reference (its Mitchell is
        # not Mitchell's), not matched. Measured, the largest difference:
        # 0.0013 (x = 8, y = 6, red: the reference 0.99999, ours 0.99868) and
        # 0.00126 (11, 5: 1.6205, 1.6217); 176 of 484 pixels beyond 1e-3 in
        # each. Evidence: both passed at 1e-3 with B = C = 0.33.
        ("Transform filter Mitchell, translate 0.3,0.6", twin(178, 0.0023)),
        ("Transform filter Mitchell, translate 0.3125,0.59375",
         twin(178, 0.0023)),
        # GodRays 2 with a Scale of 0, which it renders as 1e-5: the copies
        # of the first passes are scaled down to almost a point, and each
        # pass widens its filter to the footprint, up to 64 pixels (SupportExt
        # 183a814; 16 before). The reference renders are closer to a
        # narrower limit: with 16 pixels, ours matched them within 7.93e-3.
        # A limit on the filter width, not a defect of either; not matched.
        # Measured: 1.6e-2 at most, at 3 pixels from the center, 7.93e-3
        # elsewhere; 53 of the 1024 pixels past 1e-3, which its twin allows.
        ("GodRays scale 0", twin(55, 0.017)),
        # VectorBlur2: the reference's rules that the plug-in does not copy
        # (the maintainer's decisions on #542, 2026-12-11, and on #577,
        # 2026-12-09). Each note gives the rule found on the reference, the
        # plug-in's commits that had it, and the largest deviation measured
        # with --runxfail. Each case has a passing twin ("<name>, bound"),
        # from that run: where most pixels differ by more than the strict
        # tolerance, the twin also takes a looser tolerance (a power of ten,
        # or just above 1 where many pixels differ by 1), so that the count
        # of pixels past it stays small; the count and bound then follow the
        # rule above. Where all its compared pixels differ, only a value twin
        # with a tight bound, or none, which its note says. The plug-in's own
        # rules are in the VectorBlur description and hints.
        #
        # Holes (with normalize): the reference gives 0 to a pixel that
        # receives no weight; the plug-in keeps the Source there ("VectorBlur:
        # move the edge pixels of the Source like the others; fill holes with
        # the Source"). Shutter offsets beyond the slider, where a pixel
        # receives only far tails of gaussians (under 1e-3 of weight in all),
        # are also weighed differently, by no rule found: up to 4, at the hole
        # pixels, for offset 0.5, and up to 1 for -1.5 (0.138 and 0.105 off the
        # holes). Their twins allow 22 and 6 pixels past 1e-3, up to 4.1 and
        # 1.1.
        ("VectorBlur2 offset 0.5, vb_rand",
         dict(twin(22, 4.1), tolerance=0.001)),
        ("VectorBlur2 offset -1.5, uv_offset 2 -1.5, vb_rand",
         dict(twin(6, 1.1), tolerance=0.001)),
        # The cut at the edges of the format. The reference cuts a segment 1.5
        # pixels beyond each edge of the format, along both axes, and its
        # weights sum to 1 over what is left; past the right or top edge, when
        # more of a segment lies beyond the cut than within, its weights within
        # the cut sum to within / beyond (less than 1), and the left and bottom
        # edges are weighed asymmetrically, not decoded. The plug-in had the
        # 1.5-pixel cut, alike at the four edges (kEdgeCut = 1.5, from
        # "VectorBlur: Blur UV, Soft Lines, Blur Inside, the edge cut and Edge
        # Defects", removed in "VectorBlur: cut the segments at the edges of
        # the format"); it now cuts at the edges themselves and renormalises.
        # Here up to 3.68 at x = 1, which receives the segment of the left edge
        # column now that it moves (see the edges below; 0.21 in the last three
        # columns before).
        ("VectorBlur2 gaussian, scale 2, offset 0, constant 5 0, vb_rand",
         dict(twin(69, 3.7), tolerance=1.01)),
        # Blur UV Linear: the reference adds 1 to the weight of a pixel's own
        # tap (dx = dy = 0) when its vector's segment is shorter than one pixel
        # (m1 - m0 < 1), so the weight jumps by 1 when the length crosses 1
        # pixel (the plug-in's "w += 1.", from "VectorBlur: Blur UV Linear
        # weighs short vectors as the reference does", removed in "VectorBlur:
        # Blur UV Linear without the extra weight of short vectors"). The
        # plug-in reads a vector shorter than one pixel as one pixel long,
        # weight 1 on its own pixel, continuous from a still pixel to a moving
        # one. vb_rand's small alphas make many short vectors: 0.42 in the UVs
        # output.
        ("VectorBlur2 blur_uv linear, output uvs, vb_rand",
         dict(twin(58, 0.43), tolerance=0.1)),
        # The region of definition: the reference rounds the move ((offset +
        # 0.5) * UV Offset * Motion Amount) to the nearest integer, halves to
        # even, and ceils the growth (half the length of UV Offset times Motion
        # Amount, plus grow_bbox) separately (the plug-in's nearbyint and ceil,
        # from "VectorBlur: the parameters, defaults and region of definition
        # of the reference", removed in "VectorBlur: round the region of
        # definition outwards; grow it for Soft Lines"). The plug-in rounds the
        # exact sides outwards, the low ones down and the high ones up: at
        # offset 0, the move of 0.5 rounds to 0 and the reference's y1 is 8 -
        # ceil(0.5 + 1) = 6, the plug-in's floor(8 + 0.5 - 1.5) = 7 (the blur
        # still within). A RoD case compares one value, the region of
        # definition, and it differs; off by 1 here, its value twin allows 1.1.
        ("VectorBlur2 uv_offset 3 1, offset 0, grow_bbox 2.4 1, RoD",
         value_twin(1.1)),
        # A Source entirely outside the format: only the pixels within the
        # format move, so nothing is drawn, and OFX defines the region of
        # definition as the area the effect can fill (ofxImageEffect.h,
        # kOfxImageEffectActionGetRegionOfDefinition): the plug-in's is empty,
        # or the Source where the mix lets it through (-12, 8, -4, 24). The
        # reference's, along the axis where the Source is outside, is the
        # column or row of the format next to it (x 0 to 1) without the mix and
        # the Source's span (x -12 to -4) with it, grown along the other axis
        # as usual: (0, 5, 1, 27) and (-12, 5, -4, 27) (the plug-in's
        # outsideAxis, from "VectorBlur: Scatter's region of definition for a
        # Source outside the format", removed in "VectorBlur: a Source outside
        # the format has an empty region of definition"). The one compared
        # value differs: by 27 without the mix (no twin), by 3 with it (y1 and
        # y2, in a 32-pixel format: its value twin allows 3.1).
        ("VectorBlur2 uv_offset 3 1, grow_bbox 2.4, Source outside the format, RoD",
         None),
        ("VectorBlur2 uv_offset 3 1, grow_bbox 2.4, mix 0.5, Source outside the format, RoD",
         value_twin(3.1)),
        # Blur UV with the UVs output: the vectors are in square pixels (U is
        # divided by the pixel aspect ratio to move pixels), and the plug-in
        # spreads each one along the pixels it moves across, for the result and
        # the UVs output alike. The reference spreads them in square pixels for
        # the result, but in pixels for its UVs output (the plug-in's "geomX =
        # outputUVs ? renderScale.x : renderScale.x / par", from "VectorBlur:
        # Blur UV, Soft Lines, Blur Inside, the edge cut and Edge Defects",
        # removed in "VectorBlur: Blur UV spreads the vectors in square pixels
        # for the UVs output too"), so at the tests' aspect ratio of 1.0667 its
        # UVs output is not the field its blur uses: 0.332, 0.27, 0.0445,
        # 0.0254 and 0.0424 here. The result with Blur UV still matches
        # ("blur_uv uniform, uniform, vb_rand").
        ("VectorBlur2 blur_uv uniform, output uvs, vb_rand",
         dict(twin(50, 0.34), tolerance=0.102)),
        ("VectorBlur2 blur_uv linear, output uvs, vb_rand_opaque",
         dict(twin(136, 0.28), tolerance=0.101)),
        ("VectorBlur2 blur_uv uniform, output uvs, alpha, vb_aa_block",
         twin(66, 0.045)),
        ("VectorBlur2 blur_uv uniform, output uvs, vb_aa_block",
         twin(150, 0.026)),
        ("VectorBlur2 blur_uv linear, output uvs, vb_aa_block",
         dict(twin(78, 0.049), tolerance=0.01)),
        # MV Presets from unequal UV Offset values: a renderer's convention
        # applies to U and V alike, so the plug-in's presets set both values.
        # The reference sets both only while they are equal, and only the
        # second otherwise (the plug-in's "setValue((offset.x == offset.y) ?
        # p.offsetV : offset.x, p.offsetV)", from "VectorBlur: MV Presets set
        # the params to a renderer's conventions", removed in "VectorBlur: MV
        # Presets set both values of the UV Offset"), so from (0.3, -0.2) its U
        # stays 0.3: 0.0927 (V-Ray Velocity: all 400 pixels differ, its value
        # twin allows 0.093) and 0.522 (Arnold).
        ("VectorBlur2 mv_presets V-Ray Velocity, uv_offset 0.3 -0.2, vb_rand",
         value_twin(0.093)),
        ("VectorBlur2 mv_presets Arnold, uv_offset 0.3 -0.2, vb_rand",
         dict(twin(57, 0.53), tolerance=0.1)),
        # The edges of the Source: the reference keeps the outermost columns of
        # the Source within the format in place along x (u = 0 at x1 and x2 -
        # 1) and the outermost rows along y (v = 0 at y1 and y2 - 1), in the
        # blur and in Blur UV (the plug-in's rule, from "VectorBlur: Scatter
        # keeps the edges of the Source in place (#559)", removed in
        # "VectorBlur: move the edge pixels of the Source like the others; fill
        # holes with the Source"), which fills the band that inward vectors
        # leave empty but draws a sharp line along the edges while the inside
        # blurs. The plug-in moves every pixel alike, and a pixel that receives
        # nothing keeps the Source. Its segments are also cut at the edges of
        # the format, not 1.5 pixels beyond (see the cut above). These cases
        # put vectors on or across the edges: 6.25, 3.23, 3.47, 0.444, 1.59,
        # 4.1, 2.03, 0.232 and 0.312 on vb_edges and the impulses; 2.51, 2.51,
        # 1.01, 3.17, 1.3, 4.33 and 3.68 on vb_rand with one vector (their
        # "inside" variants also compare the pixels away from the edge bands at
        # the strict tolerance; in "gaussian, scale 2, constant 12 6", all 200
        # pixels differ, by up to 1.3 on vectors of 12 and 6: no twin).
        ("VectorBlur2 uniform, vb_edges", twin(67, 6.3)),
        ("VectorBlur2 uniform, scale 2, vb_edges", twin(168, 3.3)),
        ("VectorBlur2 uniform, scale 1.3, vb_edges", twin(96, 3.5)),
        ("VectorBlur2 uniform, impulses at the edges", twin(17, 0.45)),
        ("VectorBlur2 vb_edges", dict(twin(55, 1.6), tolerance=0.001)),
        ("VectorBlur2 scale 2, vb_edges",
         dict(twin(110, 4.2), tolerance=0.001)),
        ("VectorBlur2 scale 1.3, vb_edges", twin(80, 2.1)),
        ("VectorBlur2 soft_lines, vb_edges",
         dict(twin(114, 0.24), tolerance=0.001)),
        ("VectorBlur2 soft_lines, scale 1.3, vb_edges",
         dict(twin(114, 0.32), tolerance=0.01)),
        ("VectorBlur2 uniform, offset 0, constant 5 3, vb_rand",
         dict(twin(59, 2.6), tolerance=1.02)),
        ("VectorBlur2 uniform, offset -1, constant -5 -3, vb_rand",
         dict(twin(59, 2.6), tolerance=1.02)),
        ("VectorBlur2 gaussian, constant 5 3, vb_rand",
         dict(twin(166, 1.1), tolerance=0.001)),
        ("VectorBlur2 uniform, offset 0, constant 12 6, vb_rand",
         dict(twin(46, 3.2), tolerance=1)),
        ("VectorBlur2 gaussian, scale 2, constant 12 6, vb_rand", None),
        ("VectorBlur2 gaussian, scale 2, offset 0, constant 0 3, vb_rand",
         dict(twin(308, 4.4), tolerance=0.001)),
        ("VectorBlur2 gaussian, scale 2, offset 0, before x = 29, constant 5 0, vb_rand",
         dict(twin(396, 3.7), tolerance=0.001)),
        # The alpha (uv alpha, #559): the docs describe it as the channel the
        # vectors are premultiplied by. The reference also weighs each pixel's
        # colour by it: each tap adds w * alpha * colour to the colour and w to
        # the normalize divisor, so the result is multiplied by the alpha even
        # at Motion Amount 0, a pixel of alpha 0 or below brings its weight but
        # no colour, and the constant 0 gives black (the plug-in's rule, from
        # "VectorBlur: Scatter uses the alpha as the reference's current node
        # does", with isIdentity's "dropsPixels" from "VectorBlur: Scatter with
        # an Alpha channel drops the pixels of alpha 0 at Scale 0 too": no
        # identity at Motion Amount 0 with an alpha other than the constant 1;
        # both removed in "VectorBlur: UV Alpha only unpremultiplies the
        # vectors"). The plug-in only divides the vectors by it: 2.25, 1.23, 2,
        # 1.85, 2, 1.67, 1.67 and 0.556 (in "soft_lines, uniform, alpha", all
        # 400 pixels differ: no twin).
        ("VectorBlur2 alpha, uvblock_premult",
         dict(twin(44, 2.3), tolerance=1)),
        ("VectorBlur2 alpha, uniform, vb_rand",
         dict(twin(4, 1.3), tolerance=1.01)),
        ("VectorBlur2 alpha, uv_offset 1 -0.5, vb_sparse",
         dict(twin(24, 2.1), tolerance=1.01)),
        ("VectorBlur2 alpha, not normalized, vb_sparse",
         dict(twin(24, 1.9), tolerance=1.01)),
        ("VectorBlur2 alpha, scale 0, vb_rand",
         dict(twin(14, 2.1), tolerance=1.01)),
        ("VectorBlur2 alpha, vb_rand_box", dict(twin(5, 1.7), tolerance=1.01)),
        ("VectorBlur2 alpha, vb_rand_box5",
         dict(twin(5, 1.7), tolerance=1.01)),
        ("VectorBlur2 soft_lines, uniform, alpha, vb_rand", None),
        # Blur UV at a Shutter Offset other than -0.5: the reference spreads
        # each vector (Uniform) over the shutter's part of it, v * [offset,
        # offset + 1], then blurs the colours along the opposite of the blurred
        # vectors, so the blur goes the other way (at -0.5 the segments are
        # centred and the direction does not show); with invert_uv, it blurs
        # along them. The plug-in always blurs along the blurred vectors, and
        # Invert UV only makes Blur UV spread each vector the other way, over
        # -v * [offset, offset + 1], the vector keeping its value. That reading
        # leaves the blur's direction the same whatever Blur UV is; inverting
        # the vectors themselves before Blur UV ("VectorBlur: implement Invert
        # UV and Blur Inside") differed more (7.38 and 6.92 for the two
        # invert_uv cases, against 5.93 and 5.42 now). Uniform: 6.82 without
        # invert_uv, 5.93 with both; the plug-in's Uniform result matches the
        # reference's invert_uv result within 0.0627, next to the right edge of
        # the compared region, and 9.1e-4 inside, not decoded (its twin allows
        # 6 pixels past 1e-3, up to 0.063). Linear spreads over the same part
        # of the vector as Uniform, with a weight falling from the pixel to the
        # far end; the reference's Linear at offset 0 was not decoded, and
        # differs more than its Uniform does: 6.04, 6.19 against invert_uv,
        # 5.42 with both (centred on the pixel, as at -0.5, before "VectorBlur:
        # Blur UV Linear follows Shutter Offset too": 5.65, 5.39 and 7.27).
        # Most pixels differ by more than 1 here, so the twins of the five
        # cases other than "blur_uv uniform, ..., against invert_uv" (tolerance
        # 1, 167 to 240 pixels past it, up to 5.5 to 6.9, on vectors within -4
        # to 4) catch only gross failures: a NaN, an infinite value or a
        # blow-up. The twin of "blur_uv uniform, ..., against invert_uv" is the
        # close one: Blur UV ignored there differs by 6.25. rendertest's
        # "Invert UV, Shutter Offset 0" row checks Invert UV with Uniform.
        ("VectorBlur2 blur_uv uniform, offset 0, vb_rand",
         dict(twin(190, 6.9), tolerance=1)),
        ("VectorBlur2 blur_uv linear, offset 0, vb_rand",
         dict(twin(240, 6.1), tolerance=1)),
        ("VectorBlur2 blur_uv uniform, offset 0, vb_rand, against invert_uv",
         dict(twin(6, 0.063), tolerance=0.001)),
        ("VectorBlur2 blur_uv linear, offset 0, vb_rand, against invert_uv",
         dict(twin(194, 6.2), tolerance=1)),
        ("VectorBlur2 invert_uv, blur_uv uniform, offset 0, vb_rand",
         dict(twin(167, 6), tolerance=1)),
        ("VectorBlur2 invert_uv, blur_uv linear, offset 0, vb_rand",
         dict(twin(224, 5.5), tolerance=1)),
        # Premult supports only RGBA: the host converts an RGB input to RGBA
        # (ofxClipPreferences.rst), with an alpha of 1 in hostDemo and Natron,
        # so Premult passes it through (issue #474); the reference gives black
        # (as if the alpha were 0). The difference is by design (the host
        # model); all 1024 compared pixels differ, by up to 2.94, the whole
        # range of the input, so no twin.
        ("Premult, RGB input", None),
        # DirBlur2 does not copy these behaviours of the reference:
        # - Linear with a Length gives each channel that is not blurred (alpha,
        #   by default) the Source value at the left edge of the format, pixel
        #   (x1 of the format, y), on the same row, clamped to the format;
        #   DirBlur2 keeps the Source there, as Zoom and Radial do (DirBlur2
        #   had the rule from the commit "DirBlur2: the reference's defaults,
        #   edges, region of definition and pixels" until "DirBlur2: no copy of
        #   three reference defects"). Measured on hash and hash_alpha_ramp (32
        #   x 32): with the defaults, 650 of the 1024 pixels differ, in alpha
        #   only, by up to 1 (the Source's alpha against that of x = 0); with
        #   alpha not blurred (Length 0.4, or 10 at 120.3 degrees), 992 pixels
        #   (all but column 0), by up to 0.0303; with BlurLayer rgba.red,
        #   alpha, none or rgba.blue, the 992 pixels in each channel not
        #   blurred, by up to 0.966; with Holdout alpha (few samples, the
        #   quality check), DirBlur2 is at max 1, mean 0.190 from the reference
        #   at Samples 100, the reference at 0.135, 0.0308, and at the same
        #   Samples 650 pixels differ, in alpha, by up to 1. Each case has its
        #   twin (that of Holdout alpha compares equal); the blurred channels
        #   also have their strict cases ("..., RGB", "BlurLayer rgba.red, R",
        #   "BlurLayer alpha, A", "BlurLayer rgba.blue, B"). With 650 or 992
        #   of the 1024 pixels past the tolerance, these twins catch only
        #   gross failures (NaN, inf, or a value past the bound).
        ("DirBlurWrapper linear, defaults", twin(657, 1.1)),
        ("DirBlurWrapper linear, length 0.4", twin(1002, 0.031)),
        ("DirBlurWrapper linear, alpha not blurred", twin(1002, 0.031)),
        ("DirBlurWrapper linear, alpha not blurred, length 10, angle 120.3",
         twin(1002, 0.031)),
        ("DirBlurWrapper linear, BlurLayer rgba.red", twin(1002, 0.97)),
        ("DirBlurWrapper linear, BlurLayer alpha", twin(1002, 0.97)),
        ("DirBlurWrapper linear, BlurLayer none", twin(1002, 0.97)),
        ("DirBlurWrapper linear, BlurLayer rgba.blue", twin(1002, 0.97)),
        ("DirBlurWrapper linear, holdout alpha",
         dict(twin(657, 1.1), quality=None)),
        # - At a Quality above 1, the channels that are not blurred keep the
        #   Source; the reference's wrapper (DirBlurWrapper, the node of its
        #   menu) passes them through its shrink and enlargement as well, so
        #   they come back as the bilinear enlargement of the box means. For
        #   example, with Zoom, Length 6, centre (10, 20) and Quality 3 on
        #   hash_alpha_ramp (alpha not blurred), the alpha differs most on the
        #   first and last rows: on y = 0 the reference gives 0.0215 to 0.0508
        #   and DirBlur2 0 to 0.0303 (the Source); on y = 29 to 31 the
        #   reference is lower, by up to 0.0108 (at (31, 31): 0.9892 against
        #   1). On y = 1 to 28, x = 0 and x = 29 to 31 differ by at most 7e-4,
        #   and the other pixels match. The blurred channels match (the RGB
        #   twin of this case passes). This is a defect: the channels that are
        #   not blurred are meant to pass through unchanged, as they do in the
        #   reference at Quality 1; the wrapper changes them only as a side
        #   effect of resizing the whole image (DirBlur2 never had it).
        #   Measured: 240 of the 1024 pixels differ, in alpha, by up to 0.0215;
        #   the case has its twin (the RGB case is strict).
        ("DirBlurWrapper zoom, alpha not blurred, Quality 3",
         twin(243, 0.022)),
        # - Linear, Use Target with Target on Center (no direction): every
        #   channel of every pixel is that left-edge pixel, (x1 of the format,
        #   y), its only sample; DirBlur2 does not blur (no direction: the
        #   Source; DirBlur2 had the rule from the commit "DirBlur2: negative
        #   Length, fractional Samples, no hard limits; fixes" until "DirBlur2:
        #   no copy of three reference defects"). Measured: with Length 6 or
        #   -5, 992 of the 1024 pixels differ (column 0 is its own left edge),
        #   by up to 0.966; at Quality 2 with Pixel Aspect 2 and 4 samples,
        #   DirBlur2Bare 992 pixels, by up to 0.966, and DirBlur2 all 1024
        #   pixels, by up to 0.486 (the shrink and enlargement change every
        #   pixel, more than a tenth of the range of the values): that case
        #   has no twin; the others have theirs, which, with 992 of the 1024
        #   pixels past the tolerance, catch only gross failures.
        ("DirBlurWrapper linear, UseTarget, Target on Center",
         twin(1002, 0.97)),
        ("DirBlur linear, UseTarget, Target on Center, samples 4, Quality 2, "
         "PixelAspect 2",
         twin(1002, 0.97)),
        ("DirBlurWrapper linear, length -5, UseTarget, Target on Center",
         twin(1002, 0.97)),
        # (and, at Quality 2, the shift of DirBlurWrapper below)
        ("DirBlurWrapper linear, UseTarget, Target on Center, samples 4, "
         "Quality 2, PixelAspect 2", None),
        # - Pixel Aspect 0: a sample that moves horizontally has no finite x
        #   (its step in x is divided by 0) and reads column 0 (x = 0) of the
        #   Source; DirBlur2 takes 1e-6, the limit of a small Pixel Aspect
        #   (DirBlur2 had the rule from the commit "DirBlur2: negative Length,
        #   fractional Samples, no hard limits; fixes" until "DirBlur2: no copy
        #   of three reference defects"). Measured: Zoom, Length 6: 958 of the
        #   1024 pixels differ, by up to 0.871 in R; with Holdout alpha, 936,
        #   by up to 0.966; few samples (the quality check, against the
        #   reference at Samples 100): Zoom, Length -5, DirBlur2 at max 0.588,
        #   mean 0.135 (the reference at 0.0966, 0.0247); Radial, 0.965, 0.344
        #   (0.0240, 0.00248), with the centre on a pixel 0.965, 0.342 (0.0271,
        #   0.00330); Linear, 0.282, 0.0642 (0.183, 0.0568). At the same
        #   Samples, Zoom, Length -5, 1021 of the 1024 pixels differ, by up to
        #   0.600; Radial all 1024 pixels, by up to 0.965 (most of the range
        #   of the values), so that case has no twin; with the centre on a
        #   pixel, 1023. The other cases have their twins (those of Zoom,
        #   Length -5 and Radial with the centre on a pixel compare equal, a
        #   flat image being as far from the converged render). Most pixels are
        #   past the tolerance, so these twins catch only gross failures;
        #   Linear has a quality twin.
        ("DirBlurWrapper zoom, PixelAspect 0", twin(968, 0.88)),
        ("DirBlurWrapper zoom, length -5, PixelAspect 0",
         dict(twin(1023, 0.61), quality=None)),
        ("DirBlurWrapper zoom, holdout alpha, PixelAspect 0", twin(946, 0.97)),
        ("DirBlurWrapper radial, PixelAspect 0", None),
        ("DirBlurWrapper radial, centre on a pixel, PixelAspect 0",
         dict(twin(1023, 0.97), quality=None)),
        ("DirBlurWrapper linear, PixelAspect 0", quality_twin(0.11, 0.0079)),
        # - With Zoom and a negative Pixel Offset, the reference adds as many
        #   samples beyond each pixel, but drops those on a row farther from
        #   the centre than the pixel's row and, with a negative Length, those
        #   past the row Length - 1 beyond the centre, so the added samples
        #   show only on near-horizontal rays. DirBlur2 keeps every added
        #   sample; like the reference, it divides by the number of samples
        #   with a Pixel Offset of 0, so the result can be brighter than the
        #   Source. The row rule depends on the orientation: rotating the input
        #   by 90 degrees changes the result, not just its position. For
        #   example, on a white solid with Zoom, Length 5 and Pixel Offset -2,
        #   a pixel 200 rows above the centre is 1 in the reference and 1.4 in
        #   DirBlur2 (DirBlur2 had the row rule from the commit "DirBlur2:
        #   negative Length, fractional Samples, no hard limits; fixes" until
        #   "DirBlur2: no copy of the row rules of Pixel Offset and Holdout").
        #   Measured on hash (32 x 32, centre (16, 16)): Pixel Offset -1, 637
        #   of the 1024 pixels differ, by up to 0.897 in G (at (16, 15): 0.379
        #   against 1.276); -5.5, 814, by up to 4.17; Length -5 and Pixel
        #   Offset -10, 37, by up to 0.628 (at (16, 14): 1.207 against 1.834);
        #   Length -2 and -10, 143, by up to 3.07. Each case has its twin;
        #   those of Pixel Offset -1 and -5.5, with most pixels past the
        #   tolerance, catch only gross failures.
        ("DirBlurWrapper zoom, pixeloffset -1", twin(644, 0.9)),
        ("DirBlurWrapper zoom, pixeloffset -5.5", twin(823, 4.2)),
        ("DirBlurWrapper zoom, length -5, pixeloffset -10", twin(39, 0.63)),
        ("DirBlurWrapper zoom, length -2, pixeloffset -10", twin(145, 3.1)),
        # - Zoom, on the row of a centre that is not on a whole pixel (a
        #   horizontal ray): the reference gives the pixel just left of the
        #   centre the Source value of the pixel nearest the centre (its own
        #   up to half-way, that of the pixel to its right past it), whatever
        #   the Length, its sign and the Pixel Offset. DirBlur2 treats it as
        #   any pixel that close: with a positive Length it is its only
        #   sample, black with a Pixel Offset of 1 or more, and with a
        #   negative Length it is blurred. On the hash input, the Source is
        #   (0.323, 0.621, 0.304) at (10, 20) and (0, 0.621, 0.391) at
        #   (11, 20). With Length -6 and centre (10.5, 20), (10, 20) is
        #   (0.323, 0.621, 0.304) in the reference and (0.263, 0.632, 0.609)
        #   in DirBlur2, while (11, 20), as close to the centre, is
        #   (0.328, 0.632, 0.464) in both. With Length 6 and Pixel Offset 1,
        #   (10, 20) is (0.323, 0.621, 0.304) in the reference and black in
        #   DirBlur2, and (11, 20) is black in both. With Length 6 and centre
        #   (10.6, 20), (10, 20) is (0, 0.621, 0.391) in the reference and
        #   its Source in DirBlur2: the default Length and Pixel Offset show
        #   it too. The same at centres (10.4, 20), (10.9, 20) and (16.5, 15),
        #   with Length -2, Pixel Offset -2, 0 and 1, with a Holdout, and in
        #   DirBlurWrapper at Quality 1. It is not a tie-break: it holds off
        #   the middle of the two pixels. On a vertical ray (centres
        #   (10, 20.4), (10, 20.5) and (10, 20.6), Length 6 and -6, Pixel
        #   Offset 0 and 1) and off the row (centres (10.5, 20.2) and
        #   (10.5, 20.5)), the reference treats both pixels near the centre
        #   as DirBlur2 does. It is a defect: on the row of the centre only,
        #   and on one side of the centre only, a pixel takes the value of
        #   another pixel (issue #602; DirBlur2 never had the rule). Measured
        #   on the region (8, 20)-(14, 21), 6 pixels: one pixel differs,
        #   (10, 20), in 3 channels with Length -6 (by up to 0.304 in B: the
        #   reference 0.304, DirBlur2 0.609) and with Pixel Offset 1 (0.621
        #   in G against 0), in 2 with centre (10.6, 20) (0.323 in R: the
        #   reference 0, DirBlur2 0.323). Each case has its twin, which
        #   allows that pixel.
        ("DirBlurWrapper zoom, length -6, centre between pixels on its row",
         twin(3, 0.31)),
        ("DirBlurWrapper zoom, pixeloffset 1, centre between pixels on its "
         "row",
         twin(3, 0.63)),
        ("DirBlurWrapper zoom, centre between pixels on its row, past the "
         "middle",
         twin(3, 0.33)),
        # - With Zoom and a Holdout, the reference goes on smearing past the
        #   centre to replace held samples, and stops on the first row one
        #   pixel or more past the centre, so on a horizontal ray it never
        #   stops before the edge of the image; with a negative Length, it
        #   stops Length rows above (rounded down) or below (rounded up) the
        #   pixel. DirBlur2 stops at the same distances measured along the ray.
        #   The row stop depends on the ray's orientation, and is asymmetric
        #   between up and down. For example, with Holdout R on rendertest.sh's
        #   dirblur2hw input, a pixel on a horizontal ray smears on past the
        #   held pixels to the green in the reference (0.5 in G), and DirBlur2
        #   stops one pixel past the centre (0). The cases with a negative
        #   Pixel Offset also show the row rule above. At a Quality above 1,
        #   the same row stop shows in the shrunk image: with DirBlurWrapper,
        #   Zoom, Length 6, centre (10, 20), Holdout alpha and Quality 3 on the
        #   hash_holdout input. The case has one sample per pixel, so it is
        #   judged against the reference at Samples 100, in RGB (the alpha, not
        #   blurred, is the Quality difference above): DirBlur2 is at a
        #   distance of 0.492 (max; the reference's 0.762) and 0.0701
        #   (mean) from it, the reference at Samples 1 at 0.762 and 0.0554. At
        #   Quality 3 the alpha of the shrunk image is a box mean, and a box is
        #   free only if none of its columns is a multiple of 5 and none of its
        #   rows is 4 modulo 5: about 84 % of the shrunk pixels are held. The
        #   walk then often finds nothing before DirBlur2's stop, one pixel
        #   past the centre, where the reference's row stop lets it go on. For
        #   example, at (19, 19), G: the reference 0.264, DirBlur2 0, the
        #   reference at Samples 100 0.383; in G, 28 pixels are 0 in DirBlur2
        #   and above 0.1 in the reference. (DirBlur2 had the row stop from the
        #   commit "DirBlur2: Holdout stop row, Radial far from the centre,
        #   single-precision sums", and for a negative Length from "DirBlur2:
        #   negative Length, fractional Samples, no hard limits; fixes", until
        #   "DirBlur2: no copy of the row rules of Pixel Offset and Holdout".)
        #   Measured on hash_holdout (32 x 32): Length -5, Pixel Offset -8, 307
        #   of the 1024 pixels differ, by up to 0.870 in B (at (9, 11): 1.261
        #   against 0.391); Length -2, Pixel Offset -3, 261, by up to 1.85;
        #   Pixel Offset -3, 794, by up to 2.62; Holdout red, Length 6.1, Pixel
        #   Offset -1, Samples 3, 106, by up to 0.188. The cases with few
        #   samples, against the reference at Samples 100 (DirBlur2's distance,
        #   max and mean, then the reference's at the same Samples): Holdout
        #   alpha 0.481, 0.0347 (0.481, 0.0325); Holdout red, Samples 3, 0.360,
        #   0.00870 (0.360, 0.00600); Length 20, 0.533, 0.0420 (0.826, 0.0337);
        #   Length -5.5, 0.482, 0.0504 (0.314, 0.0403); Length -6, Samples 2,
        #   0.548, 0.0364 (0.123, 0.0195); Holdout green 0.903, 0.00683 (0.188,
        #   0.00577); blue 0.898, 0.00784 (0.155, 0.00537); centre between rows
        #   0.498, 0.0361 (0.498, 0.0354); Pixel Aspect -1 0.498, 0.0358
        #   (0.498, 0.0355); -0.5 0.545, 0.04189 (0.848, 0.04185);
        #   DirBlurWrapper at Quality 3, 0.492, 0.0701 (0.763, 0.0554). Each
        #   case has its twin.
        ("DirBlurWrapper zoom, holdout alpha", quality_twin(1e-05, 0.0024)),
        ("DirBlurWrapper zoom, holdout red, samples 3",
         quality_twin(1e-05, 0.0029)),
        ("DirBlurWrapper zoom, holdout alpha, length 20",
         quality_twin(1e-05, 0.0088)),
        ("DirBlurWrapper zoom, length -5.5, holdout alpha",
         quality_twin(0.18, 0.011)),
        ("DirBlurWrapper zoom, length -6, holdout alpha, samples 2",
         quality_twin(0.45, 0.018)),
        ("DirBlurWrapper zoom, holdout green", quality_twin(0.76, 0.0012)),
        ("DirBlurWrapper zoom, holdout blue", quality_twin(0.78, 0.0026)),
        ("DirBlurWrapper zoom, holdout alpha, centre between rows",
         quality_twin(1e-05, 0.00076)),
        ("DirBlurWrapper zoom, holdout alpha, PixelAspect -1",
         quality_twin(1e-05, 0.00035)),
        ("DirBlurWrapper zoom, holdout alpha, PixelAspect -0.5",
         quality_twin(1e-05, 4.2e-05)),
        ("DirBlurWrapper zoom, length -5, holdout alpha, pixeloffset -8",
         twin(311, 0.87)),
        ("DirBlurWrapper zoom, length -2, holdout alpha, pixeloffset -3",
         twin(264, 1.9)),
        ("DirBlurWrapper zoom, holdout alpha, pixeloffset -3", twin(802, 2.7)),
        ("DirBlurWrapper zoom, holdout red, length 6.1, pixeloffset -1, "
         "samples 3",
         twin(108, 0.19)),
        ("DirBlurWrapper zoom, holdout alpha, Quality 3",
         quality_twin(1e-05, 0.016)),
        # - DirBlurWrapper (the node of the reference's menu) with an even
        #   Quality q moves its result half a pixel to the right, on x only:
        #   after its shrink and enlargement, a ramp r = x comes back as x -
        #   0.5 at q = 2 and 4, but as x at q = 3, and a ramp r = y comes back
        #   as y at every q. DirBlur2 stays centred on both axes (the output
        #   pixel x reads the shrunk image at (x + 0.5) / q - 0.5). A defect:
        #   the y axis and the odd q are centred, and nothing moves the blur by
        #   half a pixel along x only (DirBlur2 never had it: the commit
        #   "DirBlur2: Quality renders the blur on a smaller image" centres the
        #   enlargement on both axes). These cases also show the centre shift
        #   below. Measured, few samples, against the reference at Samples 100
        #   (DirBlur2, then the reference at the same Samples, max and mean):
        #   Zoom, Length 13, Quality 2.7, 0.155, 0.0193 (0.177, 0.0170);
        #   Radial, Length 20, Quality 2, 0.183, 0.0103 (0.0249, 0.00337);
        #   Linear, Quality 2, Samples 2, 0.129, 0.0209 (0.152, 0.0147). Each
        #   case has its twin.
        ("DirBlurWrapper zoom, length 13, Quality 2.7",
         quality_twin(1e-05, 0.0025)),
        ("DirBlurWrapper radial, length 20, Quality 2",
         quality_twin(0.17, 0.0073)),
        ("DirBlurWrapper linear, Quality 2, samples 2",
         quality_twin(1e-05, 0.0066)),
        # - Radial, on the vertical line through the centre (vx = 0, or vx
        #   times PixelAspect = 0, but not at the centre): the reference turns
        #   the pixel as if it were pi / 2 = 1.5708 pixels right of that line.
        #   It takes vxs = pi / 2 in place of vx * PixelAspect, so that the
        #   distance to the centre is r = sqrt(vy^2 + pi^2 / 4) and the start
        #   angle atan(vy / (pi / 2)), not +-90 degrees; the samples are at the
        #   centre plus r (cos, sin) of that angle plus k steps (x divided by
        #   PixelAspect). For a pixel 10 rows above the centre, r = 10.12 and
        #   the start angle is 81.1 degrees: its first sample, which is the
        #   pixel itself everywhere else, reads the pixel 2 columns to the
        #   right (r cos = 1.57, rounded), and the whole column is a seam.
        #   DirBlur2 turns that pixel from +-90 degrees, at its distance |vy|
        #   (DirBlur2 had the rule from the commit "DirBlur2: the reference's
        #   defaults, edges, region of definition and pixels" until "DirBlur2:
        #   Radial turns the pixels on the centre's column from themselves").
        #   It is a defect: a distance in pixels stands for an angle, on one
        #   column only. Few samples: judged against the reference at Samples
        #   100, which has the rule too (DirBlur2's distance, max and mean,
        #   then the reference's at the same Samples): with centre (16, 16) and
        #   Length 20, 0.636, 0.0120 (0.0720, 0.00898); with Length 2 and Pixel
        #   Aspect 2, 0.936, 0.0232 (0.224, 0.0155); with centre (16, 12),
        #   Length 30 and Samples 2, 0.495, 0.00608 (0.0255, 0.00356); at
        #   Quality 3 (centre (21, 41), column 7 of the image made 3 times
        #   smaller), 0.265, 0.0111 (0.0261, 0.00259). Each case has its
        #   twin.
        ("DirBlurWrapper radial, centre on a whole pixel",
         quality_twin(0.6, 0.0032)),
        ("DirBlurWrapper radial, centre on a whole pixel, length 2, "
         "PixelAspect 2",
         quality_twin(0.75, 0.0082)),
        ("DirBlurWrapper radial, centre on a whole pixel, length 30, samples "
         "2",
         quality_twin(0.5, 0.0027)),
        ("DirBlurWrapper radial, length 20, Quality 3",
         quality_twin(0.26, 0.009)),
        # - Zoom with a positive Length: in the reference, a pixel closer to
        #   the centre than one step (its distance d times Samples below 1, so
        #   that its sample count floor(d * Samples) is 0) is its only sample:
        #   a Pixel Offset of 1 or more makes it black (but the pixel at the
        #   centre, d = 0, is kept), a negative Pixel Offset adds no samples to
        #   it, and a Holdout does not apply to it (a held pixel keeps its
        #   Source); with a Length times Samples below 1, the whole image is
        #   the Source whatever Pixel Offset and Holdout are. These are jumps
        #   at the radius 1 / Samples with no meaning of their own, from the
        #   floor count. DirBlur2 takes max(1, floor(d * Samples)) samples, the
        #   first one the pixel itself, and treats the pixel as any other: a
        #   negative Pixel Offset adds its samples (divided by the 1 sample
        #   without them), and a Holdout replaces a held pixel by the walk
        #   towards the centre; only the pixel at the centre, which has no
        #   direction, keeps itself, and Length 0 is no blur (DirBlur2 had the
        #   reference's rules from the commits "DirBlur2: negative Length,
        #   fractional Samples, no hard limits; fixes" and "DirBlur2: the
        #   Linear divisor, exact sums of integer images, no fused
        #   multiply-adds, a limit of 32768 samples", and their Pixel Offset 1
        #   part from "DirBlur2: Pixel Offset makes the pixels near the centre
        #   black", until "DirBlur2: Zoom treats the pixels near the centre as
        #   any other"). For example, with centre (10.5, 20), Length 6 and
        #   Pixel Offset -2, (10, 20) is (0.323, 0.621, 0.304) in the reference
        #   (its Source) and 2.24 in G in DirBlur2 (3 samples); with Holdout
        #   alpha and centre (10.5, 20.5) on hash_holdout, (10, 21) is 0.710 in
        #   R in the reference (held, kept) and 0 in DirBlur2 (no free sample
        #   before the walk stops, one pixel past the centre); with Pixel
        #   Offset -2 too, 0.217 in B against 2.13. Measured: with Pixel Offset
        #   -2, 2 of the 6 compared pixels differ, by up to 1.62 in G; with
        #   Holdout alpha, 2 of 4, by up to 0.710; with both, 3 of 4, by up to
        #   1.91. Each case has its twin.
        ("DirBlurWrapper zoom, pixeloffset -2, centre between pixels",
         twin(4, 1.7)),
        ("DirBlurWrapper zoom, holdout alpha, centre between pixels",
         twin(3, 0.71)),
        ("DirBlurWrapper zoom, holdout alpha, pixeloffset -2, centre between "
         "pixels",
         twin(3, 2.0)),
        # - Zoom and Radial at a Quality above 1: the reference places its
        #   centre in pixel indices (pixel (x, y) sampled at (x, y)) and
        #   divides that position by q, the whole part of Quality. Its wrapper
        #   (DirBlurWrapper) then blurs the image q times smaller around index
        #   C / q, whose pixel covers q (C / q) to q (C / q) + q at full size:
        #   the blur is centred at C + q / 2 in OFX coordinates (pixel x covers
        #   x to x + 1), (q - 1) / 2 pixels up and to the right of the centre C
        #   + 0.5 it is given; its inner DirBlur alone (DirBlur2Bare's
        #   reference) centres at C / q + 0.5, (q - 1) / (2 q) pixels up and to
        #   the right of DirBlur2Bare's (C + 0.5) / q. DirBlur2 centres the
        #   shrunk blur at the same place as the full one: the centre c (OFX)
        #   divided by q, at the index c / q - 0.5 of the image q times smaller
        #   (DirBlur2 had the reference's rule, the index centre divided by q,
        #   from the commit "DirBlur2: negative Length, fractional Samples, no
        #   hard limits; fixes" for DirBlur2Bare and "DirBlur2: Quality renders
        #   the blur on a smaller image" for DirBlur2, whose Quality hint said
        #   "within (Quality - 1) / 2 pixels up and to the right", until
        #   "DirBlur2: Quality keeps the blur centred where it is"). It is a
        #   defect: a lower Quality moves the blur. Few samples: judged against
        #   the reference at Samples 100, at its own centre, with Length 13 and
        #   centre (10, 20) DirBlur2 is at max 0.265, mean 0.01927 from it at
        #   Quality 3 (the reference at the same Samples: 0.265, 0.01924); with
        #   Length -6 at Quality 3.5, 0.211, 0.0274 (0.183, 0.0259);
        #   DirBlur2Bare with Length 13 at Quality 2.7, 0.532, 0.0397 (0.297,
        #   0.0369), with Radial, Length 20 and centre (16, 16) at Quality 2,
        #   0.141, 0.0140 (0.0688, 0.00891). The cases of the options at
        #   Quality 3 move their reference centre by the 1 pixel instead
        #   (_DB_Q3_OPTIONS). The Radial region at Quality 3.5 follows the
        #   centre: the reference's starts at (-14, -14) in DirBlurWrapper,
        #   DirBlur2's at (-11, -11), 3 pixels inside (both end at (44, 44));
        #   DirBlur2Bare's is (-32, -32, 43, 43), the reference's (-33, -33,
        #   44, 44), one pixel inside on every side: all its 4 values differ,
        #   but by 1 pixel on a region 77 pixels wide, a tight bound, so it has
        #   a twin too. Each case has its twin.
        ("DirBlurWrapper zoom, length 13, Quality 3",
         quality_twin(1e-05, 3e-05)),
        ("DirBlurWrapper zoom, length -6, Quality 3.5",
         quality_twin(0.03, 0.0016)),
        ("DirBlur zoom, length 13, Quality 2.7", quality_twin(0.25, 0.003)),
        ("DirBlur radial, length 20, Quality 2", quality_twin(0.077, 0.0054)),
        ("DirBlurWrapper radial, Quality 3.5, RoD", value_twin(3.1)),
        ("DirBlur radial, Quality 3.5, RoD", value_twin(1.1)),
        # - Zoom with a negative Length, the region of definition: the
        #   reference's grows the box of the Source and the centre (towards the
        #   bottom left from c - 0.5, the index of the pixel whose centre it
        #   is; towards the top right from c) by the length L plus its whole
        #   part, rounded outwards, one pixel less towards the bottom left and
        #   one more towards the top right: x1 = ceil(min(x1, c - 0.5) - L) + 1
        #   - floor(L), x2 = floor(max(x2, c) + L) + floor(L) + 1, the same
        #   along y. With a negative Length the samples go away from the
        #   centre, so a pixel outside of the box of the Source and the centre
        #   reads the Source only within the reach of the samples (L, or the
        #   samples that a negative Pixel Offset adds): the reference's pixels
        #   beyond that are black. DirBlur2's region is that box grown by the
        #   reach, rounded down, plus one pixel, on every side, so it is
        #   smaller where the reference's is twice the length, and it still
        #   holds every pixel that DirBlur2 fills (DirBlur2 had the reference's
        #   region as a lower bound from the commit "DirBlur2: the Zoom region
        #   of definition holds every pixel it fills" until "DirBlur2: the Zoom
        #   region of definition with a negative Length is the one it fills").
        #   Measured on hash (32 x 32; the reference's region, then
        #   DirBlur2's): Length -5, centre (16, 16), (-9, -9, 43, 43) and (-6,
        #   -6, 38, 38); Length -10.7, centre (-50.5, -30.7), (-70, -50, 53,
        #   53) and (-62, -43, 43, 43); Length -5, centre (320.6, 240.4), (-9,
        #   -9, 331, 251) and (-6, -6, 329, 248); Length -10, centre (100, 80),
        #   Quality 2, in DirBlurWrapper (-20, -20, 122, 102) and (-14, -14,
        #   116, 96), in DirBlur (-9, -9, 61, 51) and (-6, -6, 58, 48). Where
        #   the reach is larger than twice the length (Length -0.7 and -0.4, or
        #   Pixel Offset -60), DirBlur2's region encloses the reference's. Each
        #   case has a twin with a tolerance just above its largest side
        #   difference, 3 to 10 pixels on regions 44 to 140 pixels wide.
        ("DirBlurWrapper zoom, length -5, RoD", value_twin(5.1)),
        ("DirBlurWrapper zoom, length -10.7, centre bottom left, RoD",
         value_twin(11.0)),
        ("DirBlurWrapper zoom, length -5, centre 320.6,240.4, RoD",
         value_twin(3.1)),
        ("DirBlurWrapper zoom, length -10, centre 100,80, Quality 2, RoD",
         value_twin(6.1)),
        ("DirBlur zoom, length -10, centre 100,80, Quality 2, RoD",
         value_twin(3.1)),
        # - Radial with a Pixel Aspect other than 1, the region of definition:
        #   the reference's is the box of the circle around the centre through
        #   the farthest corner of the Source, whatever Pixel Aspect is, but
        #   its samples, like DirBlur2's, lie on an ellipse (x divided by Pixel
        #   Aspect at the same distance): at Pixel Aspect 2 its region is wider
        #   than what its samples fill, and lower than it, which cuts its blur
        #   above and below. DirBlur2's region is the box of the ellipse
        #   through that corner (DirBlur2 had the circle from the commit
        #   "DirBlur2: the reference's defaults, edges, region of definition
        #   and pixels" until "DirBlur2: the Linear and Radial regions of
        #   definition follow Pixel Aspect"). Measured, Pixel Aspect 2, Pixel
        #   Offset 2, Samples 3, centre (16, 16) on hash: the reference (-7,
        #   -7, 39, 39), DirBlur2 (-2, -21, 35, 54), 5 and 4 pixels inside
        #   along x, 14 and 15 outside along y. The case has its twin, at a
        #   tolerance of 5.1.
        ("DirBlurWrapper radial, PixelAspect 2, pixeloffset 2, samples 3, RoD",
         value_twin(5.1)),
        # HistEQCImg, Mode Fraction: a brightness of 0 or less is shifted (the
        # same amount added to R, G and B, as our hint says), where the
        # reference outputs a grey that loses the colour; and a mask between
        # 0 and 1 blends the result with the input by the mask (and Mix),
        # where the reference outputs the equalized pixel wherever the mask
        # is not 0 (the counted pixels are the same). Negative: all 1024
        # compared pixels differ, by 0.2 on outputs in (0, 1], so no twin;
        # the mask: 512 of them.
        ("HistEQ Fraction, negative", None),
        ("HistEQ Fraction, mask 0.5 left, 0 right", twin(518, 0.016)),
        # Retime, Timing set to Input frame, against the menu's TimeWarp,
        # before the first and after the last frame of the input (0 to 25):
        # the reference's lookup, keyed (0, 0) and (25, 25) by the menu's
        # helper, extrapolates the identity (lookup(-3) = -3, lookup(30) =
        # 30), and its output shows input frames -3 and 30 (red -3 and 30:
        # the input, a Constant whose colour is the frame, gives them).
        # Retime keys Input frame the same way, but OFX has no API for the
        # extrapolation of a parameter's keys: hostDemo and Natron hold the
        # first and last keys, so Retime shows frames 0 and 25 there. The
        # whole image differs: the source frame differs, so every pixel that
        # changes with time does: all 2048 compared pixels (two frames), by 3
        # at -3 and 5 at 30. The twin compares ours at -3 and 30 with the
        # reference at 0 and 25 (frames 0 and 25, ofx_times -3 and 30), at
        # the standard tolerance: it checks that ours holds the end keys.
        # With an input that holds its first and last frames outside its
        # range (e.g. a Read, Before and After Hold), the two show the same
        # frames.
        ("TimeWarp (menu) outside the input range",
         {"frames": [0, 25], "ofx_times": [-3, 30]}),
        # Fringe with Invert Mask: the reference's weight is 1 - 4m(1-m)
        # for a mask m in [0, 1), 1 below 0 (the -0.5 to 1.5 case matches
        # there) and 0 where the mask is 1 or more: inside the mask the
        # effect is absent, with a hard edge where the soft edge reaches 1
        # (a defect). Ours (ofxsMaskFringe) is 1 - 4c(1-c) for every m,
        # with c the mask clamped to [0, 1], so the effect applies fully
        # inside the mask. The 256 of the 1024 compared pixels where the
        # mask is 1 differ, by the whole effect, and the other pixels
        # match: at x=31, y=9, both Grade cases give 2.9375 where ours
        # gives 5.875 (up to 2.94), Exposure stops 1 the same values (1
        # relative), and at x=31, y=0 Copy rgba gives -0.9375 where ours
        # gives 2.9375 (up to 3.88).
        ("Grade fringe on an inverted mask", twin(259, 3.0)),
        ("Grade fringe on an inverted mask -0.5 to 1.5", twin(259, 3.0)),
        ("Exposure stops 1, fringe on an inverted mask", twin(259, 1.1)),
        ("Copy rgba, fringe on an inverted mask", twin(259, 3.9)),
        # Reference defects that ZDefocusCImg does not copy (it never
        # did): the reference's -depth gives the blur 2 - d instead of d
        # (in units of Size, d = |1 - C/w| the defocus of w = -v; here 1.5
        # instead of 0.5) for a positive C, and its -depth, far=1, far=-0
        # and far=-1 put the pixels farther than the focus plane in front
        # of it (contrary to their tooltips; the sign of the defocus is
        # swapped, in its setup views and in its renders, ZDefocus.md 1.3);
        # ZDefocusCImg follows the tooltips. -depth: 281 of the 1024
        # compared pixels differ, by up to 3.3e-3; far=1: 800, by up to
        # 0.45 (the 7 leftmost columns, which the swapped sides leave
        # alone, match).
        ("ZDefocus2 -depth, C 0.5, Z -1 (ZDefocusCImg -Depth)",
         twin(284, 0.0044)),
        ("ZDefocus2 far=1, C 0.5, split depth (ZDefocusCImg Far = 1)",
         twin(808, 0.45)),
        # The reference's Layer Setup does not show the layers that its
        # renders use: it rounds the blur to N - 1 even steps of the
        # square root of the radius (49 by default), where its renders
        # blur with the N levels that ZDefocusCImg decodes (2.1 of
        # ZDefocus.md). The radius it shows is about
        # r0 + M*((j + e)/(N - 1))^2, with j an integer, r0 = 10/23,
        # M = Maximum Size - r0 and e between 0.04 and 0.10 (fitted on
        # these cases, no exact rule found): at Maximum Size 40 it shows
        # 9.18, 9.96 and 10.77 where its renders use the levels 9.33,
        # 10.09 and 10.88. ZDefocusCImg never copied it: it shows the
        # levels it renders, as the option's tooltip says. With curve -0.5,
        # all 1024 compared pixels differ, by up to 0.29 on a Layer Setup
        # output of about 2 (15 % of the signal): not a tight bound, so no
        # twin. The other two differ on 896 and 928 of the 1024 pixels, by
        # up to 0.047 and 0.13.
        ("ZDefocus2 layer setup (ZDefocusCImg Layer Setup)", twin(905, 0.049)),
        ("ZDefocus2 layer setup, 10 layers, curve 0.5 "
         "(ZDefocusCImg Layer Setup, Layer Curve)", twin(938, 0.14)),
        ("ZDefocus2 layer setup, 10 layers, curve -0.5 "
         "(ZDefocusCImg Layer Setup, Layer Curve)", None),
        # The reference's Fill Foreground has no effect: its renders with
        # it off are those with it on (probed on a near half over an
        # in-focus half, a nearer one, and over a far half);
        # ZDefocusCImg's Fill Foreground off leaves the background hidden
        # by the blurred foreground unfilled, as its tooltip says (992 of
        # the 1024 pixels differ, by up to 0.95).
        ("ZDefocus2 fill foreground off (ZDefocusCImg Fill Foreground)",
         twin(1002, 0.96)),
        # The Image filter, with the reference's Legacy Resize Mode off:
        # its kernel has an even number of pixels and is half a pixel off
        # its center, to the bottom left of the blurred pixel (a defect);
        # ZDefocusCImg centers it. The reference's kernel size goes in steps
        # and also depends on the size of the Filter: 18 x 8 pixels here
        # (with a constant Filter and Impulse; 18 to 20 pixels for Filters
        # of 16 to 48 pixels at r = 10, ZDefocus.md 7.5). Commit 57a45edc
        # had the reference's nominal size (removed on review): the larger
        # Filter dimension became 2*floor(r) pixels and the other one
        # n*2*floor(r)/max(w, h) rounded to an even number, the centers of
        # the first and last Filter pixels on those of the kernel (so the
        # size went in steps of two pixels). ZDefocusCImg scales the Filter
        # so that its larger dimension spans 2r pixels, continuously: 21 x
        # 11 pixels here (the pixel centers within r = 10.09).
        # ZDefocusCImg has no Legacy Resize Mode (the reference documents
        # it as "Enabled automatically on older scripts", a compatibility
        # mode; it is on by default on its new nodes). The reference's rule
        # in that mode (commit 57a45edc implemented it): the kernel is
        # (2*ceil(rx') + 1) x (2*ceil(ry') + 1) pixels, with
        # rx' = r*w/max(w, h) and ry' = r*h/max(w, h) for a
        # Filter of w x h pixels, r the smallest blur radius of the kernel
        # level (the lower end of its step, R(k/(N + 1/2)) in KernelLevels),
        # so the size goes in steps of one pixel; the Filter's region of
        # definition (its format, with Filter Bounds Format) fills it,
        # resampled by area (each kernel pixel the mean of the Filter over
        # its footprint). The kernel is then centered. This matched the
        # reference within 1.8e-3 at the sharp edges of this Filter's alpha
        # (21 x 11 pixels at r = 10) and within 8e-5 on its red ramp, also
        # with Filter Channel red and Use Input Channels (tolerance 2e-3).
        # The four differ on 96, 20, 184 and 231 of the 1024 pixels, by up
        # to 8.1e-3, 0.015, 6.0e-3 and 6.0e-3.
        ("ZDefocus2 image, cubic (ZDefocusCImg Image Filter)",
         twin(98, 0.0092)),
        ("ZDefocus2 image, impulse (ZDefocusCImg Image Filter)",
         twin(22, 0.017)),
        ("ZDefocus2 image, filter channel red (ZDefocusCImg Filter Channel)",
         twin(186, 0.007)),
        ("ZDefocus2 image, use input channels (ZDefocusCImg Use Input "
         "Channels)", twin(234, 0.007)),
        # Clamp Image Filter on the red of the Filter (-0.5 to 1.44): the
        # same kernel offset and size as above, on 184 of the 1024 pixels,
        # by up to 5.95e-3, as with Filter Channel red alone.
        ("ZDefocus2 image, filter channel red, clamp (ZDefocusCImg Clamp "
         "Image Filter)", twin(186, 0.007)),
        # With Blur Inside, the reference softens only the pixels whose blur
        # is exactly 0 (within the depth of field, or at the focus) with a
        # kernel of about 0.5 pixel (see the in-focus case below), and
        # leaves the other pixels of level 0, which the defocus does not
        # blur, sharp: those with a blur above 0 and below the first step
        # boundary of the kernel levels (about r0 = 10/23 = 0.435 pixel
        # with the automatic spacing). Commit 4ada054b implemented that
        # rule (the Blur Inside kernel on the in-focus pixels only), with
        # which this case passed; commit 17e692ac removed it. ZDefocusCImg
        # applies the Blur Inside kernel to every pixel that the defocus
        # does not blur. A defect: sharpness is not monotonic in depth,
        # which makes a sharp band between the softened focus and the
        # blurred background. Only the 9 pixels of the 3x3 block around the
        # impulse differ (up to 0.44).
        ("ZDefocus2 blur inside, level 0 (ZDefocusCImg Blur Inside)",
         twin(11, 0.44)),
        # ZDefocusCImg's Blur Inside kernel is the separable binomial
        # [1/8, 3/4, 1/8] (a variance of 1/4, a standard deviation of 0.5
        # pixel; its center weight is 0.5625). The reference's in-focus
        # impulse gives the separable [a, 1 - 2a, a] with a = 0.126653 (a
        # variance of 0.253306; the center 0.557553 and the neighbours
        # 0.094571 and 0.016041), which commit e36a0728 implemented (removed
        # on review); it matched within 1e-5. The binomial differs by
        # 4.95e-3 at the center (9 of the 1024 pixels differ).
        ("ZDefocus2 blur inside, in focus (ZDefocusCImg Blur Inside)",
         twin(11, 0.005)),
        # Bloom Gain: ZDefocusCImg multiplies a highlight by
        # 1 + (gain - 1)*R/Rmax, with R the blur radius of its slice (0 for
        # an unblurred level 0) and Rmax that of the last level, so that the
        # most blurred highlights get the full gain and the unblurred ones
        # none. The reference multiplies by 1 + (gain - 1)*R/Maximum Size,
        # with R the radius of the kernel level, also on level 0, which it
        # does not blur (R = 0.436, the boost 1.0327 at gain 4 and Maximum
        # Size 40), so the last level (R = Maximum Size - 0.87) never gets
        # the full gain; with non-square pixels, its level 0 counts as R
        # times the pixel aspect ratio (0.464 at PAR 1.0667: the boost
        # 1.0348), and its other levels as R (renders at PAR 1.0667, gain 4,
        # Maximum Size 40: a highlight at a blur of 0.2, level 0, is boosted
        # by 1.0348 = 1 + 3*0.464/40, one at a blur of 10 by 1 + 3*R/40, as
        # at PAR 1). Commit 06cc7362
        # implemented the Maximum Size rule (removed on review), with which
        # these cases matched at their tolerance (all but the PAR one: it
        # used R = 0.436 whatever the PAR). With the R/Rmax rule, the boost
        # at a blur of 10 is 2.60, 1.77 and 1.37 at Maximum Size 20, 40 and
        # 80 instead of 2.53, 1.76 and 1.36: the relative differences are
        # 2.7e-2, 9.3e-3 and 2.7e-3 (at Maximum Size 20, also the
        # difference of the disc edges, see above), on 702, 644 and 540 of
        # the 864 compared pixels. The
        # level-0 cases differ by design (no boost against 1.0327 and
        # 1.0348: up to 0.049 and 0.052, on the 512 pixels above the
        # threshold).
        ("ZDefocus2 bloom threshold 0.5, gain 4, maximum 20 "
         "(ZDefocusCImg Bloom Threshold, Bloom Gain)", twin(710, 0.028)),
        ("ZDefocus2 bloom threshold 0.5, gain 4, maximum 40 "
         "(ZDefocusCImg Bloom Threshold, Bloom Gain)", twin(651, 0.011)),
        ("ZDefocus2 bloom threshold 0.5, gain 4, maximum 80 "
         "(ZDefocusCImg Bloom Threshold, Bloom Gain)", twin(546, 0.0037)),
        ("ZDefocus2 bloom, level 0, gain 4 (ZDefocusCImg Bloom)",
         twin(518, 0.051)),
        ("ZDefocus2 bloom, level 0, gain 4, PAR 1.0667 (ZDefocusCImg Bloom)",
         twin(518, 0.054)),
        # Bloom Threshold applies to the Rec. 709 luminance (0.2126 R +
        # 0.7152 G + 0.0722 B), as ZDefocusCImg's Luminance options of Depth
        # Channel and Filter Channel; the reference thresholds the Rec. 601
        # luma, 0.299 R + 0.587 G + 0.114 B (after the gamma correction,
        # implemented in commit 06cc7362, removed on review), with which
        # this case matched within 1e-3 (with the disc of that time). The
        # weights select other pixels of the ramp, which get another boost:
        # up to 0.16 here (with the Bloom Gain rule above; 934 of the 1024
        # pixels differ). A difference by design; the
        # cases on the grey ramp (R = G = B) check the rest of the bloom.
        ("ZDefocus2 bloom (ZDefocusCImg Bloom)", twin(944, 0.17)),
        # ZDefocusCImg's Disc of kernel radius r is the ellipse of radius
        # r - 0.5 (on non-square pixels, of radii rx, ry times
        # 1 - 0.5/max(rx, ry)), each pixel weighing the fraction of its area
        # inside it, so that along its larger axis the kernel pixels are
        # those whose centers are within r. The reference's disc edge is softer
        # and spreads a little farther out. Commit 4ada054b had a fit to
        # the reference's renders (removed on review), on the exact 2D
        # kernel of commit b930b57d: the edge at r - 0.57 (radii rx, ry
        # times 1 - 0.57/max(rx, ry)), smoothed by a Gaussian of standard
        # deviation 0.23 pixel across it: the pixel (dx, dy) weighed
        # 0.5*erfc((d - ey)/(0.23*sqrt(2))) with d = hypot(dx*ey/ex, dy)
        # and ex, ey the radii of the edge, 0 where |d - ey| > 1.1,
        # normalized. That fit matched these cases at their tolerance
        # (1e-3, 2e-3 for aspect 2; the disc cases within 9e-4), with
        # residuals on an impulse of 1.4e-4 at a radius of 9.9, 8.9e-4 at
        # 3.9 and 2.3e-3 at 2.9. The coverage
        # differs by up to 5.2e-3 (gamma correction), and on an impulse by
        # 5.9e-4 at a radius of 9.9 (Size 20, which passes), 1.1e-3 at
        # about 7, 2.2e-3 at 4.9, 2.7e-3 at 3.9 and 3.0e-3 at about 3.5.
        # In gamma correction, all 1024 compared pixels differ, by at most
        # 5.2e-3 on values up to 2.7 (0.2 % of the signal), a tight bound:
        # its twin bounds the value only.
        ("ZDefocus2 depth 2, focus 1, size 20, ramp (ZDefocusCImg disc)",
         twin(453, 0.0041)),
        ("ZDefocus2 depth 2, focus 1, size 10, ramp (ZDefocusCImg disc)",
         twin(194, 0.0045)),
        ("ZDefocus2 depth 2, focus 1, size 10, impulse (ZDefocusCImg disc)",
         twin(20, 0.0032)),
        ("ZDefocus2 depth 2, focus 1, size 8, ramp (ZDefocusCImg disc)",
         twin(194, 0.0035)),
        ("ZDefocus2 depth 2, focus 1, size 8, impulse (ZDefocusCImg disc)",
         twin(22, 0.0038)),
        ("ZDefocus2 depth 2, focus 1, size 9, maximum 7.3, ramp "
         "(ZDefocusCImg disc)", twin(130, 0.0029)),
        ("ZDefocus2 depth 2, focus 1, size 9, maximum 7.3, impulse "
         "(ZDefocusCImg disc)", twin(20, 0.0041)),
        ("ZDefocus2 depth 2, focus 1, size 14, maximum 60, ramp "
         "(ZDefocusCImg disc)", twin(259, 0.0028)),
        ("ZDefocus2 depth 2, focus 1, size 14, maximum 60, impulse "
         "(ZDefocusCImg disc)", twin(4, 0.0021)),
        ("ZDefocus2 10 layers, curve -1 (ZDefocusCImg Layer Curve)",
         twin(18, 0.0024)),
        ("ZDefocus2 aspect 2 (ZDefocusCImg Aspect Ratio)", twin(10, 0.0043)),
        ("ZDefocus2 aspect 0.5 (ZDefocusCImg Aspect Ratio)", twin(10, 0.0029)),
        ("ZDefocus2 gamma correction (ZDefocusCImg Gamma Correction)",
         value_twin(0.0063)),
        ("ZDefocus2 depth of field 0.4 (ZDefocusCImg Depth of Field)",
         twin(6, 0.0027)),
        ("ZDefocus2 mix 0.5 (ZDefocusCImg Mix)", twin(324, 0.0026)),
        # The Mask: the Disc's coverage differs where the mask lets the blur
        # through, on 224 of the 1024 pixels, by up to 3.0e-3, in the
        # columns near the image edges.
        ("ZDefocus2 mask (ZDefocusCImg Mask)", twin(227, 0.004)),
        # With Invert Mask and Fringe, the reference's weight is 1 - 4m(1-m)
        # below a mask of 1 and 0 from 1 on, a hard line one pixel inside
        # the mask edge (a defect); ofxsMaskFringe's is 1 - 4c(1-c) for
        # every m (c the mask clamped to [0, 1]), so inside the mask the
        # effect applies fully. 480 of the 1024 pixels differ, by up to
        # 0.24 (the Disc's coverage as above, and the mask's inside).
        ("ZDefocus2 mask, inverted, fringe (ZDefocusCImg Invert Mask, "
         "Fringe)", twin(485, 0.24)),
        ("ZDefocus2 channels rgb (ZDefocusCImg Process A off)",
         twin(245, 0.0043)),
        # The reduced blur with an even factor f (#543). The reference
        # enlarges the reduced image at other positions than the pixel
        # centres, which ours uses along both axes ((X + 0.5)/f - 0.5, the
        # centre of the block of f pixels). Reference rules (they were in
        # the first version of this PR, for ErodeBlur and Blur): along x,
        # pixel X takes the reduced value at (X - f/2)/f, half a pixel
        # before the block centre, along y at (Y + 0.5)/f - 0.5; and (Blur)
        # from pixel kT f + f/2 to the last pixel L, with
        # kT = floor((L - f/2)/f), both axes use (X + 0.5)/f - 0.5, and if
        # L = kT f + f/2 that pixel takes the reduced pixel kT as it is. L
        # is the end of the output region of definition cut to the format
        # (the smaller of the two, on each axis): with crop off, on a source
        # in a box smaller than the format, the tail ends with the box plus
        # the blur's margin, or at the format (measured on 10 cases: the
        # ramp in 5 boxes, sizes 7 and 16, Quality 4).
        # Measured at the fix: Blur size 5 triangle and quadratic, size 7
        # gaussian (Quality 4), size 24 gaussian and size 30 quadratic
        # (Quality 15): all 1024 pixels differ, by up to 0.0625, 0.0625,
        # 0.0625, 0.056 and 0.045; size 16 gaussian (Quality 4, crop on and
        # off): 960 of 1024 pixels, up to 0.0614; ErodeBlur size 12
        # (Quality 15, also with the source at 3,5): 32 pixels (x = 29), up
        # to 0.42; size -12, Blur 0.5: 288 pixels, up to 0.076; size 4,
        # Quality 5: 64 pixels (x = 23, 24), up to 0.29; Blur size 17
        # gaussian on the ramp in a box (Quality 15, crop off): all 1024
        # pixels, up to 0.030. Twins: the six Blur cases where every pixel
        # differs bound the value (value_twin); the others allow their
        # pixels past the tolerance, each within a bound (twin).
        ("Blur size 5, Quality 4, triangle", value_twin(0.063)),
        ("Blur size 5, Quality 4, quadratic", value_twin(0.063)),
        ("Blur size 7, Quality 4, gaussian", value_twin(0.063)),
        ("Blur size 24, default Quality, gaussian", value_twin(0.056)),
        ("Blur size 30, default Quality, quadratic", value_twin(0.045)),
        ("Blur size 17, ramp in a box, Expand RoD (crop off), BlurCImg "
         "boundary Nearest", value_twin(0.031)),
        ("Blur size 16, Quality 4, gaussian", twin(970, 0.062)),
        ("Blur size 16, Quality 4, gaussian, Expand RoD (crop off)",
         twin(970, 0.062)),
        ("Erode (blur) size 12, Quality 15", twin(34, 0.43)),
        ("Erode (blur) size 12, source at 3,5", twin(34, 0.43)),
        ("Erode (blur) size -12, blur 0.5, Quality 15", twin(291, 0.076)),
        ("Erode (blur) size 4, Quality 5", twin(66, 0.3)),
        # The reduction factor (#543). Ours is the one the Quality hint
        # describes, ceil(size / Quality), the smallest that makes the
        # filter no larger than Quality pixels on the reduced image. The
        # reference's factors follow thresholds fitted to its output, which
        # the first version of this PR had (for the FIR Gaussian, and for
        # Box, Triangle and Quadratic), with q = Quality: FIR Gaussian, with
        # R = floor(1.5 size): f = 1 + the number of k >= 1 such that
        # 2R >= T(k), T(k) = 3qk + 2 for an even q; for an odd q, 3qk + 1
        # (k = 1), 3qk (even k), 3qk - 1 (odd k >= 3). Box, Triangle,
        # Quadratic: f = 1 + the number of k >= 1 such that v >= T(k),
        # T(k) = uk + 1 (k = 1), uk (even k), uk - 1 (odd k >= 3), with Box:
        # v = ceil(size), u = q made odd; Triangle: v = 2 (ceil(size) - 1),
        # u = 2q - 1; Quadratic: v = 2 (ceil(1.5 size) - 1), u = 3q, less 1
        # if even (v changes only just above the whole sizes, the whole
        # thirds for Quadratic). Fitted on Quality 4, 5, 6, 9, 10 and 15,
        # factors up to 8, sizes by steps of 0.25. Where they differ here:
        # box size 5, Quality 4: 1 (reference) and 2 (ours); triangle and
        # quadratic size 12, Quality 4: 4 and 3; box size 30, Quality 15: 3
        # and 2; box size 7, Quality 2: 3 and 4. Measured with the
        # reference's factor and the PR's other rules: 0.067, 0.0625, 0.063
        # and 0.017; at the fix (with the centred enlargement): box size 5:
        # 348 of 1024 pixels, up to 0.02; box size 7, Quality 2: 624
        # pixels, up to 0.048; the three others: all 1024 pixels differ, by
        # up to 0.0625, 0.063 and 0.0625. Twins: box sizes 5 and 7 allow
        # their pixels past the tolerance, each within a bound (twin); the
        # three others bound the value (value_twin).
        ("Blur size 5, Quality 4, box", twin(352, 0.021)),
        ("Blur size 7, Quality 2, box", twin(631, 0.049)),
        ("Blur size 12, Quality 4, triangle", value_twin(0.063)),
        ("Blur size 12, Quality 4, quadratic", value_twin(0.064)),
        ("Blur size 30, default Quality, box", value_twin(0.063)),
        # Quality 0 (#543): ours is the strongest reduction, the same as
        # Quality 1 (by 12 at size 12). Measured: FIR Gaussian size 12 on
        # the ramp (values from -1 to 3): all 1024 pixels differ, by up to
        # 0.78, a fifth of the range of the values, so no twin.
        ("Blur size 12, Quality 0, gaussian", None),
        # Expand RoD with a reduction (#543). Ours grows the output by the
        # reach of the reduced blur: the reduced pixels whose block meets
        # the source, the radius of the reduced kernel, and the pixels
        # that the enlargement gives a weight. The reference's bounding box
        # is one pixel larger on each side. Measured: size 17 on the ramp in
        # the box 4,4-14,14 (Quality 15, by 2), in pixels: ours -19,-21 to
        # 37,39, the reference's -20,-22 to 38,40. Without a reduction (size
        # 7), both pad the source by floor(1.5 size). The twin bounds the
        # difference at one pixel, so that a larger RoD still fails.
        ("Blur size 17, ramp in a box, Expand RoD (crop off), RoD",
         value_twin(1.1)),
        # ErodeBlur's per-axis sizes (#543). Both apply only the larger
        # size in pixels (x if they are equal) when the signs differ, the
        # other taken as 0, and one pass with the thresholds of the radius
        # sqrt(rx ry) when both axes are blurred. Ours does not blur an axis
        # of size 0, and its thresholds then use the other radius alone.
        # Reference rule (in the first version of this PR): an axis below
        # 0.2 pixel (also 0, or the axis dropped for its sign) is raised to
        # min(0.2, the other radius), so that both axes are always blurred
        # and the thresholds use sqrt(r 0.2): size 0,4 erodes as 4,0.2.
        # Measured at the fix: size 0,4 (on the mask): 160 of 1024 pixels,
        # up to 0.37; on the square, size -2,1: 212 pixels, 2,-3 with Blur
        # 0.5: 320, 4,-0.5: 192, -3,3: 220, up to 0.52, 0.25, 0.59 and 0.54.
        # Their twins allow those pixels, each within a bound.
        ("Erode (blur) size 0,4", twin(162, 0.37)),
        ("Erode (blur) size -2,1, square", twin(215, 0.53)),
        ("Erode (blur) size 2,-3, blur 0.5, square", twin(324, 0.26)),
        ("Erode (blur) size 4,-0.5, square", twin(194, 0.59)),
        ("Erode (blur) size -3,3, square (y is larger in pixels)",
         twin(223, 0.55)),
        # ErodeBlur's thresholds at radii up to 1 pixel (#543). Ours meets
        # the r > 1 branch at r = 1: the high threshold of r <= 1 is
        # (1 + r - r^2)/(1 + 3r) - d r^2 and its Blur step r^2/(1 + 3r) +
        # d r^2, with d = 1/4 - c - kHigh = 0.00646. Reference (in the
        # first version of this PR): no d r^2 term, so at r = 1 the high
        # threshold jumps from 0.25 (r <= 1) to c + kHigh = 0.2435 (r > 1),
        # and its step from 0.25 to 0.2565: the output jumps by about 0.003
        # next to the edge; c = 0.1192628, kLow = 0.1094728 and
        # kHigh = 0.1242772, fitted to the reference within 1e-6 (sizes up
        # to 7.5 pixels; ours: 0.119263, 0.109473, 0.124277). Measured at
        # the fix: defaults (size -1, r = 0.968): 160 of 1024 pixels, up to
        # 0.023; size 0.5: 60 pixels, up to 0.002; sizes 0.05 and -0.05: 68
        # pixels, up to 0.0017. Their twins allow those pixels, each within
        # a bound.
        ("Erode (blur) defaults (ErodeBlur)", twin(162, 0.023)),
        ("Erode (blur) size 0.5, square (ErodeBlur 0.5)", twin(62, 0.0021)),
        ("Erode (blur) size 0.05, square", twin(70, 0.0019)),
        ("Erode (blur) size -0.05, square", twin(70, 0.0019)),
    ],
}
_BY_NAME = {_c["name"]: _c for _c in CASES}
for _known, _entries in KNOWN.items():
    for _name, _twin in _entries:
        if _name not in _BY_NAME or _BY_NAME[_name]["known"] is not None:
            raise ValueError("KNOWN: no case %r, or it already has a known "
                             "issue" % _name)
        _BY_NAME[_name].update(known=_known, twin=_twin)
_MISSING = object()
_TWIN_KEYS = {"tolerance", "outliers", "outlier_tolerance", "nuke_inf_finite",
              "frames", "ofx_times", "quality"}
for _c in list(CASES):
    _twin = _c.pop("twin", _MISSING)
    if _c["known"] is None:
        if _twin is not _MISSING:
            raise ValueError("case %r: a twin without known" % _c["name"])
        continue
    if _twin is _MISSING:
        raise ValueError("case %r: a known difference needs a twin (or "
                         "None)" % _c["name"])
    if _twin is None:
        continue
    _tolerance = _twin.get("tolerance", _c["tolerance"])
    _outliers = _twin.get("outliers", 0)
    _bound = _twin.get("outlier_tolerance", math.nan)
    if (set(_twin) - _TWIN_KEYS or _tolerance < _c["tolerance"]
            or (_outliers and not (math.isfinite(_bound)
                                   and _bound > _tolerance))
            or ("quality" in _twin and "quality" not in _c)
            or not (_tolerance > _c["tolerance"] or _outliers
                    or _twin.get("nuke_inf_finite") or "ofx_times" in _twin
                    or _twin.get("quality"))):
        raise ValueError("case %r: a twin needs a larger tolerance, or "
                         "outliers with a finite outlier_tolerance above "
                         "the tolerance, or nuke_inf_finite, or other "
                         "ofx_times, or larger quality tolerances: %r"
                         % (_c["name"], _twin))
    _bound_case = dict(_c, name=_c["name"] + ", bound", known=None)
    _bound_case.update((k, v) for k, v in _twin.items() if k != "quality")
    if _twin.get("quality"):  # a larger quality tolerance (max, mean)
        _bound_case["quality"] = dict(_c["quality"],
                                      tolerance=_twin["quality"])
    elif "quality" in _twin:  # compared equal to the reference instead
        del _bound_case["quality"]
    CASES.append(_bound_case)

# The short titles of the issues of known differences (xfail reasons).
ISSUES = {
    318: 'Documented differences (intentional, from OFX, or accepted)',
    581: 'IDistort 3: UV Scale far outside the slider',
    565: 'ErodeBlur: an edge is 0.6 px off at size 9, Quality 4',
}
