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
  box (Nuke repeats its edges, OFX inputs are black there);
- "ofx_times": the times hostDemo renders, one per frame, for a case whose
  "nuke_post" adds a time node (e.g. a Retime) that samples the node at
  those, maybe fractional, times (Nuke's sample() only takes whole frames);
- "major": the plug-in major version hostDemo uses (default: the newest);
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
  must match.
"""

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


# The alphas of "uvblock_premult", by (x + y) % 6: no move at 0.01 and
# below, divided by the alpha between 0.01 and 1, unchanged from 1.
_VB_ALPHAS = (0., .01, .02, .5, 1., 1.5)
_VB_ALPHA = "".join("fmod(x + y, 6) == %d ? %r : " % (_i, _a)
                    for _i, _a in enumerate(_VB_ALPHAS[:-1])) + repr(
                        _VB_ALPHAS[-1])


def _uvblock_premult(x, y):
    a = _VB_ALPHAS[(x + y) % 6]
    u, v, b, _ = _uvblock(x, y)
    return (u * a, v * a, b, a)


# The alphas of "uvblock_premult_near", by (x + y) % 6: on both sides of
# 0.01 and of 1, and between 0 and 0.01.
_VB_ALPHAS_NEAR = (.005, .0099, .0101, .3, .999, 1.001)
_VB_ALPHA_NEAR = "".join(
    "fmod(x + y, 6) == %d ? %r : " % (_i, _a)
    for _i, _a in enumerate(_VB_ALPHAS_NEAR[:-1])) + repr(_VB_ALPHAS_NEAR[-1])


def _uvblock_premult_near(x, y):
    a = _VB_ALPHAS_NEAR[(x + y) % 6]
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


def _stmap_tie(x, y):
    return (x + .5 + 3. / 128.) / WIDTH, (y + .5 + 1. / 128.) / HEIGHT, 1., 1.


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
    # The same with the alphas of _VB_ALPHAS_NEAR.
    "uvblock_premult_near": {
        "nuke": ("(" + _UVBLOCK + " ? 3 : 0) * (" + _VB_ALPHA_NEAR + ")",
                 "(" + _UVBLOCK + " ? -2 : 0) * (" + _VB_ALPHA_NEAR + ")",
                 "fmod(%d * x * x + %d * y + %d * x * y, %d) / %d" % (
                     _HASH[2] + _HASH[2][3:]), _VB_ALPHA_NEAR),
        "py": _uvblock_premult_near,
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
    # STMap: an identity map shifted by a fraction of a pixel (0.3, 0.7),
    # not a multiple of 1/64 pixel
    "stmap_subpixel": {
        "nuke": ("(x + 0.8) / %d" % WIDTH, "(y + 1.2) / %d" % HEIGHT, "1",
                 "1"),
        "py": _stmap_subpixel,
    },
    # the same, shifted by 3/128 and 1/128 pixel: halfway between two
    # multiples of 1/64 pixel
    "stmap_tie": {
        "nuke": ("(x + 0.5 + 3 / 128.) / %d" % WIDTH,
                 "(y + 0.5 + 1 / 128.) / %d" % HEIGHT, "1", "1"),
        "py": _stmap_tie,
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
# VectorBlur, Scatter with an alpha: rows that are all the same, of a
# vector U premultiplied by the alpha A (V is 0) and a colour B in [0, A].
# The alphas mix 0, below 0.01, below 1 and above 1 ("vb_row0", "vb_row2"),
# or a few opaque pixels among transparent ones ("vb_row1", "vb_row3").
_VB_ROWS = (
    ((.5, .75, 1.5, 0, 1, .25, 0, .005, 0, .75, 1, .25, 1, 1.5, 0, .25, 0,
      .25, 1, .5, .005, 1, .005, 0, .005, 1, .005, .005, 0, 0, .25, .25),
     (.5, .75, 2.5, 0, -1, -.25, 0, -.005, 0, 1.875, 0, -.625, 4, 1, 0, .625,
      0, -.625, 2.5, 0, -.013, 0, .013, 0, .013, -4, -.013, .005, 0, 0, .25,
      0),
     (.13, .7, 1.42, .36, .4, .14, .42, 0, .84, .34, .71, .16, .95, .18, .25,
      .2, .46, .13, .89, .13, 0, .59, 0, .37, 0, .43, 0, 0, .51, .36, .04,
      .07)),
    ((0,) * 10 + (.5,) + (0,) * 8 + (1,) + (0,) * 12,
     (0, 0, 3, 0, 3, 0, 0, 3, 3, 0, -2, 0, 0, 0, 0, 0, 0, 0, 3, 1, 3, 0, 0, 0,
      0, 0, 0, 3, 3, 3, 0, 0),
     (.79, .77, .69, .66, .76, .36, .7, .28, .49, .77, .35, .29, .95, .65,
      .58, .01, .55, .25, .67, .46, .82, .65, .8, .35, .64, .74, .83, .35,
      .84, .87, .69, .98)),
    ((.75, 1.5, .005, 1.5, .005, .25, .75, 1, .5, 0, 1, .005, 1.5, 1, .5, 1.5,
      .5, 0, .25, .005, 1, .005, .25, .005, 0, 1, .25, .005, 0, .005, 0, .75),
     (.75, -4, -.005, 0, .02, -1, -1.875, 4, 0, 3, -1, -.005, -2.5, 0, -1.25,
      4, 1.25, 0, 0, -.013, 0, .013, 0, .013, 3, -2.5, .625, -.013, 0, .02, 0,
      -1.875),
     (.35, .24, 0, .72, 0, .03, .07, .82, .33, .38, .33, 0, .81, .33, .44,
      .85, .21, .98, .12, 0, .71, 0, .21, 0, .59, .74, .08, 0, .02, 0, .31,
      .7)),
    ((0,) * 15 + (1.5, 1.5) + (0,) * 6 + (1.5,) + (0,) * 8,
     (3, 0, 0, 0, 0, 3, 3, 3, 0, 0, 0, 0, 3, 0, 3, 0, -1, 0, 0, 0, 3, 3, 3,
      -4, 0, 0, 0, 3, 3, 0, 0, 0),
     (.83, .07, .84, .69, .43, .29, .78, .91, .14, .48, .55, .5, .33, .15,
      .59, 1.22, .1, .23, .82, .79, .66, .03, .72, 1.47, 1., .7, .05, .84,
      .22, .65, .95, .71)),
)


def _vb_row_expr(values):
    """A Nuke expression that is values[x]."""
    expr = "0"
    for x in reversed(range(len(values))):
        expr = "(x == %d ? %r : %s)" % (x, values[x], expr)
    return expr


for _n, _row in enumerate(_VB_ROWS):
    IMAGES["vb_row%d" % _n] = {
        "nuke": (_vb_row_expr(_row[1]), "0", _vb_row_expr(_row[2]),
                 _vb_row_expr(_row[0])),
        "py": (lambda a, u, b: lambda x, y: (u[x], 0., b[x], a[x]))(*_row),
    }
# VectorBlur, Scatter with an alpha, in 2-D: pseudo-random alphas (as in
# the rows), vectors U, V from -4 to 4 and -3 to 3 premultiplied by the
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


# "vb_rand" transposed: x and y swapped, and U and V swapped (the segments
# along y at the left edge are those along x at the bottom edge of vb_rand)
def _vb_swap_xy(expr):
    """Swaps x and y in expr (whose only letters x and y are the variables:
    it has no other names with them, such as fmod and min)."""
    return expr.replace("x", "@").replace("y", "x").replace("@", "y")


_m = "min(%s, 1)" % _vb_swap_xy(_vb_table_expr(_VB_RAND_A, _VB_RAND_ALPHAS))
IMAGES["vb_rand_t"] = {
    "nuke": ("%s * %s" % (_vb_swap_xy(_VB_RAND_V), _m),
             "%s * %s" % (_vb_swap_xy(_VB_RAND_U), _m),
             _vb_swap_xy(_VB_RAND_B),
             _vb_swap_xy(_vb_table_expr(_VB_RAND_A, _VB_RAND_ALPHAS))),
    "py": lambda x, y: (_vb_rand(y, x)[1], _vb_rand(y, x)[0],
                        _vb_rand(y, x)[2], _vb_rand(y, x)[3]),
}
# "vb_rand" defined in 4,4-28,28 only (a Source inside the format)
IMAGES["vb_rand_box"] = dict(IMAGES["vb_rand"], box=(4, 4, 28, 28))
# the same in 5,4-29,28 (an odd x origin: the tie orders follow the pixel
# coordinates, not the origin of the Source)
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
# The ramp without alpha (an RGB Source, general context in OFX).
IMAGES["ramp_rgb"] = dict(IMAGES["ramp"], rgb=True)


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
OFX_LENS_ANAMORPHIC = {"k1": .1, "anamorphicSqueeze": 2,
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
    # Invert Mask, 1 - 4 m (1 - m) where m < 1, none where m >= 1 (#271)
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
    # Clamp Black is off by default (#272); the obsolete major versions
    # (ColorCorrect 2, ColorMatrix 2, Saturation 2, HSVTool 1) clamp by
    # default, and match with it off.
    case("ColorCorrect defaults (negatives)", ("ColorCorrect", {}),
         (ofx_id("ColorCorrectPlugin"), {}), input="ramp"),
    case("ColorCorrect 2 defaults, clamp black off", ("ColorCorrect", {}),
         (ofx_id("ColorCorrectPlugin"), {"clampBlack": 0}), input="ramp",
         major=2),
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
    case("ColorCorrect 2 contrast 2, positive values",
         ("ColorCorrect", {"contrast": 2.}),
         (ofx_id("ColorCorrectPlugin"), {"MasterContrast": rgba(2.),
                                         "clampBlack": 0}),
         input="ramp", region=(8, 7, 24, HEIGHT), tolerance=1e-4, major=2),
    # The tone ranges are weighted by the luminance of the input; with
    # colours, the weights differ by up to 0.012 (the Rec. 709 luminance
    # coefficients differ in the fourth decimal).
    case("ColorCorrect shadows gain 2, highlights gain 4",
         ("ColorCorrect", {"shadows.gain": 2., "highlights.gain": 4.}),
         (ofx_id("ColorCorrectPlugin"), {"ShadowsGain": rgba(2.),
                                         "HighlightsGain": rgba(4.)}),
         input="ramp", tolerance=1e-4,
         known=289),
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
         known=289),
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
    case("ColorMatrix 2 Rec.709 to XYZ, clamp black off",
         ("ColorMatrix", {"matrix": Script(
             "{0.4124 0.3576 0.1805} {0.2126 0.7152 0.0722}"
             " {0.0193 0.1192 0.9505}")}),
         (ofx_id("ColorMatrixPlugin"), {
             "outputRed": [.4124, .3576, .1805, 0.],
             "outputGreen": [.2126, .7152, .0722, 0.],
             "outputBlue": [.0193, .1192, .9505, 0.], "clampBlack": 0}),
         input="ramp", tolerance=1e-4, major=2),
    case("ColorMatrix invert",
         ("ColorMatrix", {"matrix": Script("{2 0 0} {0 1 0} {0 0 1}"),
                          "invert": True}),
         (ofx_id("ColorMatrixPlugin"), {"outputRed": [2., 0., 0., 0.],
                                        "invert": 1}),
         input="ramp"),
    case("Saturation 0.5", ("Saturation", {"saturation": 0.5}),
         (ofx_id("SaturationPlugin"), {"saturation": 0.5}), input="ramp",
         tolerance=SATURATION_TOLERANCE),
    case("Saturation 2 0.5, clamp black off",
         ("Saturation", {"saturation": 0.5}),
         (ofx_id("SaturationPlugin"), {"saturation": 0.5, "clampBlack": 0}),
         input="ramp", tolerance=SATURATION_TOLERANCE, major=2),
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
    case("HSVTool 1 defaults, clamp black off", ("HSVTool", {}),
         (ofx_id("HSVToolPlugin"), {"clampBlack": 0}), input="hues",
         channels="rgba", tolerance=1e-4, major=1),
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
    # Mode Input Range (the default) keeps the input's brightness range
    # (DOCUMENTED)
    case("HistEQ defaults (Input Range)", ("HistEQ", {}), (HISTEQ, {}),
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
for _major in (None, 2, 1):
    _version = "" if _major is None else " %d" % _major
    _kw = {} if _major is None else {"major": _major}
    CASES += [
        case("Merge%s over, A disconnected, B channels none" % _version,
             ("Merge2", {"Bchannels": "none"}),
             (ofx_id("MergePlugin"), dict(_B_NONE)),
             nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
             channels="rgba", **_kw),
        case("Merge%s over, A disconnected, B channels rgb" % _version,
             ("Merge2", {"Bchannels": "rgb"}),
             (ofx_id("MergePlugin"), {"BChannelsA": 0}),
             nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
             channels="rgba", **_kw),
        case("Merge%s over, A disconnected, output alpha, B channels none"
             % _version,
             ("Merge2", {"Bchannels": "none", "output": "alpha"}),
             (ofx_id("MergePlugin"), dict(_B_NONE, **_OUT_ALPHA)),
             nuke_inputs=["Ba01"], clips={"Source": "Ba01"},
             channels="rgba", **_kw),
        case("Merge%s over, A disconnected, B channels rgb, mask and mix 0.5"
             % _version,
             ("Merge2", dict(MASKED, Bchannels="rgb", mix=.5)),
             (ofx_id("MergePlugin"), {"BChannelsA": 0, "mix": .5}),
             nuke_inputs=["Ba01", None, "mask"],
             clips={"Source": "Ba01", "Mask": "mask"},
             channels="rgba", tolerance=1e-4, **_kw),
    ]
CASES += [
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
    # Version 1 has the opposite polarity: its Invert gives the reference.
    case("Keyer version 1, inverted, luminance key",
         ("Keyer", {"operation": "luminance key",
                    "range": [.2, .4, .6, .8]}),
         (ofx_id("KeyerPlugin"), {**KEYER_ABCD, "show": "Unpremultiplied",
                                  "invert": 1}),
         input="ramp", channels="a", tolerance=KEYER_LUMINANCE_TOLERANCE,
         major=1),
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
# Radial and Rectangle 3 (#288): Smooth, the default Falloff, is the curve of the reference (the cases above); version 2
# (obsolete) is compared too, and a tiny Softness.
CASES += [
    case("Radial 2 area 100,100-600,476 softness 1",
         ("Radial", {"area": [100, 100, 600, 476]}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376]}),
         major=2, **dict(GEN, tolerance=1e-4)),
    case("Radial 2 softness 0.3, plinear",
         ("Radial", {"area": [100, 100, 600, 476], "softness": .3,
                     "plinear": True}),
         (ofx_id("Radial"), {"bottomLeft": [cx(100), 100],
                             "size": [cx(500), 376], "softness": .3,
                             "plinear": 1}),
         major=2, **dict(GEN, tolerance=1e-4)),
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
    case("Rectangle 2 softness 40",
         ("Rectangle", {"area": [100, 100, 600, 476], "softness": 40}),
         (ofx_id("Rectangle"), {"bottomLeft": [cx(100), 100],
                                "size": [cx(500), 376], "softness": 40}),
         major=2, **dict(GEN, tolerance=1e-4)),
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
# Mitchell (the reference's table is the cubic of B = C = 0.33) and the sinc
# filters (their tables are corrected so that entries one pixel apart sum to
# 1), which Rows reproduces (SupportExt/doc/filtering.md). Rows is used off
# the grid, and on it for those four filters.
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
# The same shears with the other Downscale Filtering options: Off (the
# supersampling) and Rows match the reference; Feline, which filters them
# along the directions they stretch and shrink the image
# (NatronGitHub/openfx-supportext#292), differs by design (DOCUMENTED).
for _name, _knobs, _kwargs in (
        ("skewX 0.3", {"skewX": .3},
         dict(input="ramp", region=INNER, channels="rgba", tolerance=1e-3)),
        ("skewY 0.3", {"skewY": .3},
         dict(input="ramp", region=INNER, channels="rgba", tolerance=1e-3)),
        ("skewX 1, checker", {"skewX": 1}, _MINIFY)):
    for _option in ("Off", "Feline", "Rows"):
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
# Impulse (pixel centres map to pixel centres). Version 2 computes the
# similarity on the pixel grid, as the reference; version 1 in canonical
# coordinates (a rotation and a scale of 1 / PAR in pixels, DOCUMENTED).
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
    case("CornerPin 1 two pins rotate 90 impulse (canonical similarity)",
         ("CornerPin2D", dict(_TWO_PINS_90, filter="impulse")),
         (ofx_id("CornerPinPlugin"), _TWO_PINS_90_OFX),
         input="ramp", channels="rgba", major=1),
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
         channels="rgba", nuke_edges=True,
         known=300),
    case("Mirror2 flip", ("Mirror2", {"flip": True}),
         (ofx_id("Mirror"), {"flip": 1}), input="ramp", channels="rgba"),
    case("Mirror2 flop", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="ramp", channels="rgba"),
    case("Mirror2 flop on an element (axis)", ("Mirror2", {"flop": True}),
         (ofx_id("Mirror"), {"flop": 1}), input="element", channels="rgba",
         known=301),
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
    case("IDistort uv = rgb",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    case("IDistort uv = rgb, uv scale 2, impulse",
         ("IDistort", {"uv": "rgb", "uv_scale": 2, "filter": "impulse"}),
         (ofx_id("IDistort"), {"uvScale": [2, 2], "filter": "Impulse"}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    case("IDistort, alpha 0.5",
         ("IDistort", {"uv": "rgb"}),
         (ofx_id("IDistort"), {}),
         **_idistort_inputs("uvwarp_a"), tolerance=1e-3),
    case("STMap uv = rgb", ("STMap", {"uv": "rgb"}),
         (ofx_id("STMap"), {}),
         **_stmap_inputs("ramp", "stmap"), tolerance=2e-3),
    # Without a blur, the plug-ins sample at the nearest 1/64 pixel, a tie
    # to the even multiple (#467): a shift by 0.3, 0.7 pixel
    # (19.2/64 and 44.8/64), and ties (1.5/64 rounds up, 0.5/64 down), with
    # the bilinear filter on the hard edges of the checker, away from the
    # edges of the image (the right and top columns sample beyond it)
    case("STMap shift 0.3,0.7, bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_subpixel"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    case("STMap shift 0.3,0.7, checker",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("checker", "stmap_subpixel"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    case("STMap shift 3/128,1/128 (ties), bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_tie"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    # Impulse takes the pixel that contains the position plus 0.01 pixel
    # (#467): a sample less than 0.01 pixel before a pixel edge takes the
    # next pixel. x is 0.005 pixel before an edge (the next pixel, another
    # check every 4 pixels), y 0.005 after one (the same pixel); then the
    # threshold, 0.0098 (the next pixel) and 0.0102 (the same pixel) before
    # an edge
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
    # Box where the map magnifies interpolates as Cubic (#467): the shift by
    # 0.3,0.7 and the positions near pixel edges above, on the checker
    case("STMap shift 0.3,0.7, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap_subpixel"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    case("STMap shift 0.4902,0.4898, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap_edge2"), region=(0, 0, 30, 30),
         tolerance=1e-4),
    # the zoom by 2 with a twist (magnifies); then IDistort's uvwarp with UV
    # Scale 2 (minifies), and its shear (a footprint of 1.0078 pixel, at most
    # 64/63.5, so it magnifies: Box interpolates as Cubic at the nearest 1/64
    # pixel)
    case("STMap uv = rgb, box, checker",
         ("STMap", {"uv": "rgb", "filter": "box"}),
         (ofx_id("STMap"), {"filter": "Box"}),
         **_stmap_inputs("checker", "stmap"), tolerance=1e-3),
    case("IDistort uv = rgb, uv scale 2, box (minifies)",
         ("IDistort", {"uv": "rgb", "uv_scale": 2, "filter": "box"}),
         (ofx_id("IDistort"), {"uvScale": [2, 2], "filter": "Box"}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    case("IDistort uv = rgb, box",
         ("IDistort", {"uv": "rgb", "filter": "box"}),
         (ofx_id("IDistort"), {"filter": "Box"}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    # where the map minifies (footprints of 1.5 and 3 pixels), the kernel
    # is stretched over the footprint with a quantized argument (#467); the
    # columns whose footprint stays inside the image
    case("STMap minify 1.5, bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_minify15"), region=(7, 0, 25, 31),
         tolerance=1e-4),
    case("STMap minify 1.5, checker",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("checker", "stmap_minify15"), region=(7, 0, 25, 31),
         tolerance=1e-4),
    case("STMap minify 3, bilinear, checker",
         ("STMap", {"uv": "rgb", "filter": "linear"}),
         (ofx_id("STMap"), {"filter": "Bilinear"}),
         **_stmap_inputs("checker", "stmap_minify3"), region=(12, 0, 21, 31),
         tolerance=1e-4),
    case("STMap minify 3, checker",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {}),
         **_stmap_inputs("checker", "stmap_minify3"), region=(12, 0, 21, 31),
         tolerance=1e-4),
    # UV premultiplied by alpha 0.5 (Premultiplied): the offsets are doubled
    case("IDistort, alpha 0.5, premultiplied",
         ("IDistort", {"uv": "rgb", "premultiplied": True}),
         (ofx_id("IDistort"), {"unpremultUV": 1}),
         **_idistort_inputs("uvwarp_a"), tolerance=1e-3),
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
    # checkbox off: ours is within 0.0013 of the reference (on one row:
    # y = 18, x = 27 to 30; elsewhere 1e-3).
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
         tolerance=2e-3),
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
         region=(0, 0, 24, 24), tolerance=1e-3),
    case("STMap premultiplied, alpha 0 on the right and top",
         ("STMap", {"uv": "rgb"}), (ofx_id("STMap"), {"unpremultUV": 1}),
         **_stmap_inputs("ramp", "stmap", ofx_uv="stmap_prt"),
         region=(0, 0, 24, 24), tolerance=2e-3),
    # Blur channel: B of uvwarp goes from 1.47 (left) to -0.47 (right)
    case("IDistort uv = rgb, blur = blue",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue"}),
         (ofx_id("IDistort"), {"channelBlur": 2}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    case("IDistort uv = rgb, blur = blue, blur scale 4",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    # the whole frame: the blurred rows (B > 0 below y = 24) and the
    # unblurred rows above (the ordinary filter at the nearest 1/64 pixel,
    # #467)
    case("IDistort uv = rgb, blur = blue, blur scale 4, transposed, full frame",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4}),
         **_idistort_inputs("uvwarp_t"), tolerance=1e-3),
    # a radius-2 filter (Keys), whose kernels are wider: the whole frame,
    # with the blurred columns (x < 24) (#467)
    case("IDistort uv = rgb, blur = blue, blur scale 4, keys, full frame",
         ("IDistort", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 4,
                       "filter": "Keys"}),
         (ofx_id("IDistort"), {"channelBlur": 2, "blurScale": 4,
                               "filter": "Keys"}),
         **_idistort_inputs("uvwarp"), tolerance=1e-3),
    # V flipped, on the checker: dv/dY is negative (a flipped footprint), and
    # the kernel near the first UV row reads a source that is not linear
    # in y (du/dY is 0 there, dv/dY is not)
    case("STMap uv = rgb, V flipped, blur = blue (1), blur scale 3, checker",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 3}),
         (ofx_id("STMap"), {"channelBlur": 2, "blurScale": 3}),
         **_stmap_inputs("checker", "stmap_flip"), tolerance=2e-3),
    case("STMap uv = rgb, blur = blue (1), blur scale 3",
         ("STMap", {"uv": "rgb", "blur": "rgba.blue", "blur_scale": 3}),
         (ofx_id("STMap"), {"channelBlur": 2, "blurScale": 3}),
         **_stmap_inputs("ramp", "stmap"), tolerance=2e-3),
    # LensDistortion, Nuke model: K1 and K2 are the first and second
    # radial denominator coefficients of the reference's NukeX Classic model
    # (distortionDenominator0, 1), Center its centre, Squeeze and Asymmetric
    # its anamorphic squeeze and X00, Y00 denominator coefficients (with the
    # Anamorphic lens type). Undistort is the reference's Mode when it is
    # created from the menu (nuke.nodes gives STMap, so the cases set it).
    # Redistort: tolerance 2e-3, as STMap (the reference rounds the sub-pixel
    # sample positions).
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
    # version 4 (obsolete): Direction defaults to Distort
    case("LensDistortion 4 k1 0.1 (default: distort)",
         ("LensDistortion2", {"output": "Redistort",
                              "distortionDenominator0": .1}),
         (ofx_id("LensDistortion"), {"k1": .1}), major=4,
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
    # Undistort (the default) with Twist and Scale. Twist 45, Scale 2,0.5: the
    # model has no inverse over a diagonal band of the image (124 of the 484
    # compared pixels), where ours is transparent black (DOCUMENTED, below).
    case("LensDistortion twist 45, scale 2,0.5, undistort",
         ("LensDistortion2", dict(LENS_TWIST, output="Undistort",
                                  anamorphicTwist=45,
                                  anamorphicScale=[2, .5])),
         (ofx_id("LensDistortion"), dict(OFX_LENS_TWIST, anamorphicTwist=45,
                                         anamorphicScale=[2, .5])),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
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
         (ofx_id("LensDistortion"), {"anamorphicScale": [1.5, 1.5],
                                     "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2e-3),
    case("LensDistortion k1 -0.1, redistort",
         ("LensDistortion2", {"output": "Redistort",
                              "distortionDenominator0": -0.1}),
         (ofx_id("LensDistortion"), {"k1": -0.1, "direction": "Distort"}),
         input="ramp", region=INNER, channels="rgba", tolerance=2.5e-3),
]
# the channels that GodRays does not process are the source's (#271)
CASES.append(case(
    "GodRays scale 2, steps 5, channels rgb",
    ("GodRays", {"scale": 2, "steps": 5, "center": [16, 16],
                 "channels": "rgb"}),
    (ofx_id("GodRays"), {"scale": [2, 2], "steps": 5, "center": [cx(16), 16],
                         "NatronOfxParamProcessA": 0}),
    input="ramp", channels="rgba", tolerance=2e-2,
    clips={"Source": "ramp", "Mask": "white"}))
for _steps in (1, 2, 3, 5):
    CASES.append(case(
        "GodRays scale 2, steps %d" % _steps,
        ("GodRays", {"scale": 2, "steps": _steps, "center": [16, 16]}),
        (ofx_id("GodRays"), {"scale": [2, 2], "steps": _steps,
                             "center": [cx(16), 16]}),
        input="ramp", channels="rgba", tolerance=2e-2,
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
    # Version 2 (obsolete): integer sizes, in pixels (1.5 is (1, 2)).
    case("Dilate size 1.5 (DilateCImg 2: 1, 2)", ("Dilate", {"size": 1.5}),
         (CIMG + "CImgDilate", {"size": [1, 2]}), input="impulse",
         channels="rgba", major=2),
    case("Dilate size -1 (ErodeCImg 2: 1)", ("Dilate", {"size": -1}),
         (CIMG + "CImgErode", {"size": [1, 1]}), input="hash",
         channels="rgba", major=2),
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
    # version 4: a triangle filter of width 2*|size|, other thresholds,
    # black outside the image
    case("Erode (blur) defaults (ErodeBlur 4)", ("Erode", {}),
         ("eu.cimg.ErodeBlur", {}), input="mask", channels="rgba",
         tolerance=1e-4, major=4),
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
    # MedianCImg 2 (obsolete): one integer radius, default 1 (a 3x3 box), and
    # a smaller box at the image borders (compared away from them).
    case("Median size 1 (MedianCImg 2 defaults)", ("Median", {"size": 1}),
         (CIMG + "CImgMedian", {}), input="hash", channels="rgb",
         nuke_par=1, region=(1, 1, 31, 31), major=2),
    case("Median size 3 (MedianCImg 2: 3)", ("Median", {}),
         (CIMG + "CImgMedian", {"size": 3}), input="hash", channels="rgb",
         nuke_par=1, region=(3, 3, 29, 29), major=2),
    case("Convolve2 3x3 kernel, edges", ("Convolve2", {}),
         (CIMG + "CImgConvolve", {}), nuke_inputs=["ramp", "kernel"],
         clips={"Source": "ramp", "Filter": "kernel"}, channels="rgba",
         tolerance=1e-3),
    case("Convolve2 3x3 kernel (ConvolveCImg)", ("Convolve2", {}),
         (CIMG + "CImgConvolve", {}), nuke_inputs=["ramp", "kernel"],
         clips={"Source": "ramp", "Filter": "kernel"}, channels="rgba",
         region=(2, 2, 30, 30), tolerance=1e-3),
    case("Convolve2 coloured kernel (per channel in ConvolveCImg)",
         ("Convolve2", {}), (CIMG + "CImgConvolve", {}),
         nuke_inputs=["checker", "kernel_rgb"],
         clips={"Source": "checker", "Filter": "kernel_rgb"},
         channels="rgba",
         region=(2, 2, 30, 30), tolerance=1e-3,
         known=316),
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
    # #269 changes ZDefocusCImg's semantics (#266); its new cases will
    # replace these two.
    case("ZDefocus2 depth 2, focus 1, size 20 (ZDefocusCImg)",
         ("ZDefocus2", {"math": "depth", "center": 1., "size": 20.,
                        "max_size": 40.}),
         (CIMG + "CImgZDefocus", {"depthType": "Depth", "focus": 1.,
                                  "size": 20., "maxSize": 40.,
                                  "useFocusPoint": 0, "aperture": "Disc"}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "depth2"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='2')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-3, known=266),
    case("ZDefocus2 defaults, depth 2 (ZDefocusCImg defaults)",
         ("ZDefocus2", {}), (CIMG + "CImgZDefocus", {}),
         nuke_inputs=["impulse"],
         clips={"Source": "impulse", "Depth": "depth2"},
         nuke_post=("d = nuke.nodes.Expression(inputs=[images['impulse']],"
                    " expr0='2')\n"
                    "d['channel0'].fromScript('depth.Z')\n"
                    "n.setInput(0, d)"),
         channels="rgb", tolerance=1e-3,
         known=266),
]

# VectorBlur (#542) is the reference's VectorBlur2 (labelled VectorBlur in
# its menu): Scatter, its only method. Gather and Scatter with the legacy
# alpha rule are the legacy VectorBlur node (method backward and forward):
# those cases set the params to the legacy node's defaults (Gather, uniform,
# Motion Amount 1). The vector is the same for all pixels (the legacy
# node's constant with uv none, UV Offset with no UV input), or it is R and
# G of an image, copied to the forward layer in the reference. Black
# Outside, Lock Border off and the mix are not in the reference: rendertest
# checks them.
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
# the regions of definition of a Source inside the format
_VB_ROD = {"input": "vb_box", "compare": "rod", "channels": "rgba",
           "tolerance": 1e-6}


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


def _vb_legacy(cases):
    """The cases of the legacy node, with its defaults in the params."""
    for c in cases:
        if c["nuke"][0] == "VectorBlur":
            params = dict(method="Gather", blurType="Uniform",
                          motionAmount=[1, 1])
            params.update(c["ofx"][1])
            c["ofx"] = (c["ofx"][0], params)
    return cases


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
    # invert_uv changes nothing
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
    # the bottom edge asymmetrically (Edge Defects, compared below)
    case("VectorBlur2 uv = forward, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(0, 3, WIDTH, HEIGHT))),
] + [
    # the alpha (uv alpha): every pixel of alpha above 0 moves along its
    # vector (plus uv_offset) divided by its alpha, above 1 too, and its
    # colour weighs by its alpha, not the divisor of normalize; a pixel of
    # alpha 0 does not move and brings its weight only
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
    # with no motion, the pixels are multiplied by their alpha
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
    # them differently, which is not decoded)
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
    # blur_inside changes nothing
    case("VectorBlur2 blur_inside off, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_inside": False}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurInside": 0}),
         nuke_post=_vb_forward("vb_rand"), **_VB_RAND_INSIDE),
    # the edges: a segment is cut 1.5 pixels beyond them, and its weights sum
    # to 1 over what is left; the reference also weighs the segments that
    # cross the left and bottom edges differently (Edge Defects), so the
    # default is compared 5 pixels away from those two edges (the left and
    # bottom band is the Edge Defects default, a decision of the PR)
    case("VectorBlur2 uniform, vb_edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    # (at Motion Amount 2, the segments go beyond the right and top edges by
    # more than 1.5 pixels, and those of the left edge reach x = 8)
    case("VectorBlur2 uniform, scale 2, vb_edges",
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform"}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(9, 5, WIDTH, HEIGHT))),
    case("VectorBlur2 uniform, edge defects, vb_edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"})),
    case("VectorBlur2 uniform, scale 2, edge defects, vb_edges",
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"})),
    # (a fractional Motion Amount puts the low ends of the segments between
    # the whole and half pixels, in both ranges of Edge Defects)
    case("VectorBlur2 uniform, scale 1.3, edge defects, vb_edges",
         ("VectorBlur2", {"scale": 1.3, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"})),
    # 2-D vectors at every edge (a segment along x draws its pixel on the row
    # just below the bottom edge on the row just above it; whole frame)
    case("VectorBlur2 uniform, edge defects, vb_rand",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"})),
    # longer vectors (Motion Amount 2): taps on rows -2 and below are cut as
    # without Edge Defects. From row 2: (13, 0), (13, 1), (21, 0) and (21, 1)
    # differ by up to 0.529, which is not decoded (2-D segments along y near
    # the bottom edge)
    case("VectorBlur2 uniform, scale 2, edge defects, vb_rand",
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=(0, 2, WIDTH, HEIGHT))),
] + [
    # (rows 0 and 1 around the four pixels)
    case("VectorBlur2 uniform, scale 2, edge defects, vb_rand, rows 0-1, "
         "x %d-%d" % (_region[0], _region[2] - 1),
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                region=_region))
    for _region in ((0, 0, 13, 2), (14, 0, 21, 2), (22, 0, WIDTH, 2))
] + [
    # the left edge (vb_rand transposed): a segment along y draws its pixel on
    # the column just left of the left edge on the column just right of it
    case("VectorBlur2 uniform, edge defects, vb_rand_t",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand_t"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand_t"],
                clips={"Source": "vb_rand_t", "UV": "vb_rand_t"})),
    # (from column 2: (0, 12), (0, 13), (1, 12) and (1, 13) differ by up to
    # 0.656, which is not decoded, as for vb_rand)
    case("VectorBlur2 uniform, scale 2, edge defects, vb_rand_t",
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand_t"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand_t"],
                clips={"Source": "vb_rand_t", "UV": "vb_rand_t"},
                region=(2, 0, WIDTH, HEIGHT))),
] + [
    # (columns 0 and 1 around the four pixels)
    case("VectorBlur2 uniform, scale 2, edge defects, vb_rand_t, "
         "columns 0-1, y %d-%d" % (_region[1], _region[3] - 1),
         ("VectorBlur2", {"scale": 2, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [2, 2], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand_t"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand_t"],
                clips={"Source": "vb_rand_t", "UV": "vb_rand_t"},
                region=_region))
    for _region in ((0, 0, 2, 12), (0, 14, 2, HEIGHT))
] + [
    # Impulses on and near the left and right edges, vectors (12, 0): the
    # edge columns do not move along x, and a segment that goes beyond an
    # edge is cut 1.5 pixels beyond it, its weights summing to 1 over what
    # is left
    # (without Edge Defects, from x = 12: the left edge is the Edge Defects
    # default, a decision of the PR)
    case("VectorBlur2 uniform, impulses at the edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform"}),
         nuke_post=_vb_forward_expr("vb_impulses", "12", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_impulses"],
                clips={"Source": "vb_impulses", "UV": "vb_u12"},
                region=(12, 0, WIDTH, HEIGHT))),
    case("VectorBlur2 uniform, edge defects, impulses at the edges",
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward_expr("vb_impulses", "12", "0"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_impulses"],
                clips={"Source": "vb_impulses", "UV": "vb_u12"})),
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
] + [
    # Edge Defects with a Source inside the format: its edge pixels do not
    # move across its edges, but the segments are cut (and Edge Defects acts)
    # at the edges of the format. hostDemo cannot give a Source offset inside
    # the format (its file inputs are their own format, and its view-size
    # inputs start at 0, 0), so here the plug-in cuts at the box's edges:
    # (22, 6), (23, 4), (23, 6) and (24, 4) differ, and the regions leave out
    # only these four (the format-edge cut itself is checked by rendertest
    # and tests/natron)
    case("VectorBlur2 uniform, edge defects, vb_rand_box, %s" % _part,
         ("VectorBlur2", {"scale": 1, "blur_type": "uniform"}),
         (VECTORBLUR, {"motionAmount": [1, 1], "blurType": "Uniform",
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand_box"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand_box"],
                clips={"Source": "vb_rand_box", "UV": "vb_rand_box"},
                region=_region))
    for _part, _region in (("from row 7", (0, 7, WIDTH, HEIGHT)),
                           ("rows 0-6, x 0-21", (0, 0, 22, 7)),
                           ("rows 0-3, x 22-31", (22, 0, WIDTH, 4)),
                           ("row 4, x 22", (22, 4, 23, 5)),
                           ("row 4, x 25-31", (25, 4, WIDTH, 5)),
                           ("row 5, x 22-31", (22, 5, WIDTH, 6)),
                           ("row 6, x 24-31", (24, 6, WIDTH, 7)))
] + [
    # the gaussian at the left edge (vb_rand transposed)
    case("VectorBlur2 edge defects, vb_rand_t",
         ("VectorBlur2", {"scale": 1}),
         (VECTORBLUR, {"motionAmount": [1, 1], "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand_t"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand_t"],
                clips={"Source": "vb_rand_t", "UV": "vb_rand_t"},
                tolerance=1.1e-4)),
    # the gaussian: the mirrored pixel is weighed at its new row, and the
    # weights of the segment keep their sum (whole frame, up to 1.03e-4)
    case("VectorBlur2 edge defects, vb_rand",
         ("VectorBlur2", {"scale": 1}),
         (VECTORBLUR, {"motionAmount": [1, 1], "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"},
                tolerance=1.1e-4)),
    # the gaussian (the default) at the edges: cut 1.5 pixels beyond them as
    # the uniform weights are, each tap weighing by its part within the cut
    # (from 5 and 9 pixels: the left and bottom band is the Edge Defects
    # default, a decision of the PR)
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
    # (where a segment starts exactly at the bottom edge, 8 pixels of the
    # first rows differ by up to 6e-4, which is not decoded)
    case("VectorBlur2 edge defects, vb_edges",
         ("VectorBlur2", {"scale": 1}),
         (VECTORBLUR, {"motionAmount": [1, 1], "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                tolerance=7e-4)),
    case("VectorBlur2 scale 2, edge defects, vb_edges",
         ("VectorBlur2", {"scale": 2}),
         (VECTORBLUR, {"motionAmount": [2, 2], "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"})),
    case("VectorBlur2 scale 1.3, edge defects, vb_edges",
         ("VectorBlur2", {"scale": 1.3}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3], "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"})),
    case("VectorBlur2 soft_lines, vb_edges",
         ("VectorBlur2", {"scale": 1, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                region=(5, 5, WIDTH, HEIGHT))),
    # with Edge Defects, the taps of the segments that end in the pixels
    # beyond the edges are cut too (Soft Lines spreads them back onto the
    # edge pixels); the edge pixels still differ by up to 6.5e-4 and, at a
    # fractional Motion Amount, 1.1e-3, which is not decoded
    case("VectorBlur2 soft_lines, edge defects, vb_edges",
         ("VectorBlur2", {"scale": 1, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1, 1], "softLines": 1,
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                tolerance=7e-4)),
    case("VectorBlur2 soft_lines, scale 1.3, edge defects, vb_edges",
         ("VectorBlur2", {"scale": 1.3, "soft_lines": True}),
         (VECTORBLUR, {"motionAmount": [1.3, 1.3], "softLines": 1,
                       "edgeDefects": 1}),
         nuke_post=_vb_forward("vb_edges"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_edges"],
                clips={"Source": "vb_edges", "UV": "vb_edges"},
                tolerance=1.2e-3)),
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
    # (vectors shorter than a pixel, from small alphas)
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

CASES += _vb_legacy([
    # the defaults, with no vectors: the Source
    case("VectorBlur defaults", ("VectorBlur", {}), (VECTORBLUR, {}),
         input="hash"),
    case("VectorBlur constant 3 1",
         ("VectorBlur", {"uv": "none", "constant": [3, 1]}),
         (VECTORBLUR, {"uvOffset": [3, 1]}), input="hash"),
    case("VectorBlur constant -2.5 4, offset 0",
         ("VectorBlur", {"uv": "none", "constant": [-2.5, 4], "offset": 0}),
         (VECTORBLUR, {"uvOffset": [-2.5, 4], "shutterOffset": 0}),
         input="hash"),
    case("VectorBlur constant 2 3, scale 2 0.5, offset -1",
         ("VectorBlur", {"uv": "none", "constant": [2, 3], "scale": [2, .5],
                         "offset": -1}),
         (VECTORBLUR, {"uvOffset": [2, 3], "motionAmount": [2, .5],
                       "shutterOffset": -1}), input="hash"),
    # short segments: on two pixels of the main axis, or on three with more
    # of the segment in the first than in the last, the first pixel weighs
    # as a whole one; shorter than a pixel, the segment is one pixel long
    case("VectorBlur constant 1.5 0.5, offset -0.8",
         ("VectorBlur", {"uv": "none", "constant": [1.5, .5],
                         "offset": -.8}),
         (VECTORBLUR, {"uvOffset": [1.5, .5], "shutterOffset": -.8}),
         input="hash"),
    case("VectorBlur constant -1 2.2, offset -0.25",
         ("VectorBlur", {"uv": "none", "constant": [-1, 2.2],
                         "offset": -.25}),
         (VECTORBLUR, {"uvOffset": [-1, 2.2], "shutterOffset": -.25}),
         input="hash"),
    case("VectorBlur constant 0.3 -0.6",
         ("VectorBlur", {"uv": "none", "constant": [.3, -.6]}),
         (VECTORBLUR, {"uvOffset": [.3, -.6]}), input="hash"),
    # the vectors in the forward layer, as from a render
    case("VectorBlur uv = forward, defaults", ("VectorBlur", {}),
         (VECTORBLUR, {}), nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    case("VectorBlur uv = forward, method forward",
         ("VectorBlur", {"method": "forward"}),
         (VECTORBLUR, {"method": "Scatter"}),
         nuke_post=_vb_forward("uvblock"), **_VB_BLOCK),
    # premultiplied vectors (alpha: A of the UV input)
    case("VectorBlur uv = forward, alpha",
         ("VectorBlur", {"alpha": "rgba.alpha"}), (VECTORBLUR, {"alpha": 3}),
         nuke_post=_vb_forward("uvblock_premult"), **_VB_PREMULT),
] + [
    # method forward without an alpha, on the whole frame
    case("VectorBlur uv = forward, method forward, vb_rand",
         ("VectorBlur", {"method": "forward"}),
         (VECTORBLUR, {"method": "Scatter"}),
         nuke_post=_vb_forward("vb_rand"),
         **dict(_VB_BLOCK, nuke_inputs=["vb_rand"],
                clips={"Source": "vb_rand", "UV": "vb_rand"})),
    # the edges of the Source stay in place without an alpha too
    case("VectorBlur constant 3 1, method forward",
         ("VectorBlur", {"uv": "none", "constant": [3, 1],
                         "method": "forward"}),
         (VECTORBLUR, {"uvOffset": [3, 1], "method": "Scatter"}),
         input="hash"),
] + [
    # alphas on both sides of 0.01 and of 1 (the vectors divided by an alpha
    # near 0.01 differ by up to 5e-4 in single and double precision)
    case("VectorBlur uv = forward, alpha, near the thresholds",
         ("VectorBlur", {"alpha": "rgba.alpha"}), (VECTORBLUR, {"alpha": 3}),
         nuke_post=_vb_forward("uvblock_premult_near"),
         **dict(_VB_PREMULT, nuke_inputs=["uvblock_premult_near"],
                tolerance=1e-3,
                clips={"Source": "uvblock_premult_near",
                       "UV": "uvblock_premult_near"})),
    # the mask and the mix; the channels (alpha not processed)
    case("VectorBlur constant 3 1, masked, mix 0.5",
         ("VectorBlur", dict(MASKED, uv="none", constant=[3, 1], mix=.5)),
         (VECTORBLUR, {"uvOffset": [3, 1], "mix": .5}),
         nuke_inputs=["hash", "mask"], clips={"Source": "hash",
                                              "Mask": "mask"}),
    case("VectorBlur constant 3 1, channels rgb",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "channels": "rgb"}),
         (VECTORBLUR, {"uvOffset": [3, 1], "NatronOfxParamProcessA": 0}),
         input="Aa", channels="rgba"),
    # the region of definition: grown by the constant (half its length on
    # each side, moved by the offset) and by grow_bbox
    case("VectorBlur constant 3 1, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1]}),
         (VECTORBLUR, {"uvOffset": [3, 1]}), **_VB_ROD),
    case("VectorBlur constant 3 1, offset 0, grow_bbox 2.4 1, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "offset": 0,
                         "grow_bbox": [2.4, 1]}),
         (VECTORBLUR, {"uvOffset": [3, 1], "shutterOffset": 0,
                       "growBbox": [2.4, 1]}), **_VB_ROD),
    case("VectorBlur uv = forward, grow_bbox 3, RoD",
         ("VectorBlur", {"uv": "forward", "grow_bbox": 3}),
         (VECTORBLUR, {"growBbox": [3, 3]}),
         **dict(_VB_ROD, input=None, nuke_inputs=["vb_box"],
                clips={"Source": "vb_box", "UV": "vb_box"})),
    # a side on the edge of the format does not grow beyond it; a side beyond
    # it grows (Gather), but Scatter stays within the format unless the mix
    # lets the Source through
    case("VectorBlur constant 3 1, Source on the left edge, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1]}),
         (VECTORBLUR, {"uvOffset": [3, 1]}),
         **dict(_VB_ROD, input="vb_box_left")),
    case("VectorBlur constant 3 1, Source beyond the left edge, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1]}),
         (VECTORBLUR, {"uvOffset": [3, 1]}),
         **dict(_VB_ROD, input="vb_box_beyond")),
    case("VectorBlur constant 3 1, grow_bbox 2.4, method forward, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "grow_bbox": 2.4,
                         "method": "forward"}),
         (VECTORBLUR, {"uvOffset": [3, 1], "growBbox": [2.4, 2.4],
                       "method": "Scatter"}), **_VB_ROD),
    case("VectorBlur constant 3 1, grow_bbox 2.4, method forward, "
         "Source beyond the left edge, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "grow_bbox": 2.4,
                         "method": "forward"}),
         (VECTORBLUR, {"uvOffset": [3, 1], "growBbox": [2.4, 2.4],
                       "method": "Scatter"}),
         **dict(_VB_ROD, input="vb_box_beyond")),
    case("VectorBlur constant 3 1, grow_bbox 2.4, method forward, mix 0.5, "
         "Source beyond the left edge, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "grow_bbox": 2.4,
                         "method": "forward", "mix": .5}),
         (VECTORBLUR, {"uvOffset": [3, 1], "growBbox": [2.4, 2.4],
                       "method": "Scatter", "mix": .5}),
         **dict(_VB_ROD, input="vb_box_beyond")),
    # a Source entirely outside the format: the column of the format next
    # to it, or the Source where it shows through
    case("VectorBlur constant 3 1, grow_bbox 2.4, method forward, "
         "Source outside the format, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "grow_bbox": 2.4,
                         "method": "forward"}),
         (VECTORBLUR, {"uvOffset": [3, 1], "growBbox": [2.4, 2.4],
                       "method": "Scatter"}),
         **dict(_VB_ROD, input="vb_box_outside")),
    case("VectorBlur constant 3 1, grow_bbox 2.4, method forward, mix 0.5, "
         "Source outside the format, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "grow_bbox": 2.4,
                         "method": "forward", "mix": .5}),
         (VECTORBLUR, {"uvOffset": [3, 1], "growBbox": [2.4, 2.4],
                       "method": "Scatter", "mix": .5}),
         **dict(_VB_ROD, input="vb_box_outside")),
    # a Source that is the format does not grow
    case("VectorBlur constant 3 1, grow_bbox 3, on the format, RoD",
         ("VectorBlur", {"uv": "none", "constant": [3, 1], "grow_bbox": 3}),
         (VECTORBLUR, {"uvOffset": [3, 1], "growBbox": [3, 3]}),
         **dict(_VB_ROD, input="hash")),
])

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
    ofx = {"timing": "Input frame", "filter": filter_.capitalize()}
    if isinstance(lookup, tuple):
        nuke["lookup"] = Script("{curve L x0 %r x6 %r}" % lookup)
        ofx["lookup@0"], ofx["lookup@6"] = lookup
    else:
        nuke["lookup"] = lookup
        ofx["lookup"] = lookup
    if length is not None:
        nuke["length"] = length
        ofx["shutter"] = length
    ofx.update(ofx_extra or {})
    return case("TimeWarp lookup " + name, ("TimeWarp", nuke),
                (ofx_id("Retime"), ofx), frames=list(frames), **TIME)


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
             TIME, known=308)),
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
    # The defaults: the reference's lookup is 0 (frame 0 at every time), and
    # so is Input frame; Box with a length (Shutter) of 1.
    case("TimeWarp defaults, Retime input frame defaults",
         ("TimeWarp", {}),
         (ofx_id("Retime"), {"timing": "Input frame"}),
         frames=[0, 3], **TIME),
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
    case("FrameBlend defaults", ("FrameBlend", {}),
         (ofx_id("FrameBlend"), {}), frames=[10],
         **dict(TIME, known=310)),
    case("FrameBlend 6 frames (FrameBlend defaults)",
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
# pixels).
DOCUMENTED = 318
KNOWN = {
    288: [
        # version 2 (obsolete): the Softness at the pixel corner nearest to the center (Radial) or without the
        # extra pixel (Rectangle), and Quadratic by default
        "Radial 2 area 100,100-600,476 softness 1", "Radial 2 softness 0.3, plinear",
        "Rectangle 2 softness 40"],
    DOCUMENTED: [
        # shears with Exact (the default) widen the filter on purpose; Off and Rows match
        "Transform skewX 0.3", "Transform skewY 0.3",
        "Transform skewX 1, checker",
        # Downscale Filtering Feline, an option the reference doesn't have,
        # filters shears with an elliptical Gaussian along their footprint
        # (NatronGitHub/openfx-supportext#292), so it differs by design: by
        # 0.001 and 0.0012 for the skews of 0.3, and by 0.41 for the skew of
        # 1 on the checker, where the reference rings (-0.035) and Feline
        # is 0.37
        "Transform skewX 0.3, Feline", "Transform skewY 0.3, Feline",
        "Transform skewX 1, checker, Feline",
        # Accepted differences (maintainer's decision on #270, 2026-12-07).
        # CornerPin with two and three pins (a similarity and an affine
        # transform), with Exact (the default): by 0.0013 and 0.0012 on the
        # ramp (Rows: 0.0022 and 0.0023). Rows, which matches the
        # reference's Transform on the rotation, skew, scale and filter cases
        # above, does not help, so the difference is probably in the matrix
        # CornerPin builds from the pins, not in the filter.
        "CornerPin2D 2 pin(s) enabled", "CornerPin2D 3 pin(s) enabled",
        # Perspectives: by 0.0016 with Exact (the default, kept; 0.0025 with
        # Rows) for CornerPin with four pins on the ramp, 0.037 with Rows
        # (0.059 with Exact) for the CornerPin shrink on the hard-edged
        # checker, 0.0025 with Rows (0.2 with Exact) for the Card3D rotation
        # out of the image plane. There, the measured width of the
        # reference's filter across the rows differs from Rows' by a few
        # percent, by no rule found (SupportExt/doc/filtering.md, "What
        # still differs").
        "CornerPin2D four pins", "CornerPin2D shrink, checker",
        "Card3D rotate y 20, z 30",
        # A Card3D skew with a rotation about z (affine), by 0.0027 with
        # Rows (0.0087 with Exact), probably comes from the matrix Card3D
        # builds, as for CornerPin.
        "Card3D skew x 20, rotate z 30",
        # Process A is off by default on Add, Multiply and Gamma, which
        # leave alpha unchanged (their descriptions say how to process it);
        # the reference processes all channels by default (#271)
        "Add 0.1, alpha (all channels)", "Multiply 2, alpha (all channels)",
        "Gamma 0.5, alpha (all channels)",
        # ErodeBlurCImg 4 (obsolete) blurs with a triangle filter, remaps
        # with other thresholds, and is black outside the image (version 5:
        # as the reference)
        "Erode (blur) defaults (ErodeBlur 4)",
        # version 1 maps two pins with a similarity of canonical coordinates
        # (version 2: of the pixel grid, as the reference)
        "CornerPin 1 two pins rotate 90 impulse (canonical similarity)",
        "Log2Lin lin2log", "ColorWheel defaults, whole disc",
        "ColorWheel gamma 1, whole disc",
        "ColorWheel area 100,100-600,476, whole project",
        "Ramp defaults", "Transform translate 0.5,0.25 cubic, edges",
        "Reformat to box 20x12 fit, box PAR = PAR",
        "Reformat to box 20x12 fit, reference black outside",
        "Blur size 4 on the ramp (edges)", "Convolve2 3x3 kernel, edges",
        "Radial softness 0", "Radial softness 0.001", "Roto no clip, Source in a box",
        # Where the model has no inverse, ours is transparent black: no
        # source position maps there (only with extreme parameters, beyond a
        # fold of the model)
        "LensDistortion twist 45, scale 2,0.5, undistort",
        # The reference documents its premultiplied knob, for IDistort and
        # STMap, as "Check this if the UV and blur channels have been
        # premultiplied by the alpha channel, such as when output by a
        # renderer.":
        # https://learn.foundry.com/nuke/content/reference_guide/transform_nodes/idistort.html
        # https://learn.foundry.com/nuke/content/reference_guide/transform_nodes/stmap.html
        # That sentence describes the input. Our Premultiplied divides the UV
        # and blur values by the UV alpha, while the tests/nuke reference
        # renders show no effect from its knob (#352, #470)
        "IDistort, alpha 0.5, premultiplied",
        "STMap uv = rgb, premultiplied, alpha 0.5",
        "STMap uv = rgb, premultiplied, alpha 0 on the left",
        "IDistort uv = rgb, premultiplied, alpha ramp from 0",
        "STMap uv = rgb, blur = blue, premultiplied, alpha ramp from 0",
        # Accepted differences (maintainer's decision on #577, 2026-12-09):
        # VectorBlur with a Shutter Offset outside the slider, by up to 0.14
        # (0.5) and 3.6e-3 (-1.5), where a pixel receives only the far tails
        # of its neighbours' gaussians, which the reference weighs
        # differently, by no rule found
        "VectorBlur2 offset 0.5, vb_rand",
        "VectorBlur2 offset -1.5, uv_offset 2 -1.5, vb_rand",
        # Premult supports only RGBA: the host converts an RGB input to RGBA
        # (ofxClipPreferences.rst), with an alpha of 1 in hostDemo and Natron,
        # so Premult passes it through (issue #474); the reference gives black
        # (as if the alpha were 0)
        "Premult, RGB input",
        # HistEQCImg's default Mode, Input Range, keeps the input's brightness
        # range, where the reference outputs fractions in (0, 1] (Mode
        # Fraction); with Fraction, a brightness of 0 or less is shifted (the
        # same amount added to R, G and B, as our hint says), where the
        # reference outputs a grey that loses the colour; and a mask between
        # 0 and 1 blends the result with the input by the mask (and Mix),
        # where the reference outputs the equalized pixel wherever the mask
        # is not 0 (the counted pixels are the same)
        "HistEQ defaults (Input Range)", "HistEQ Fraction, negative",
        "HistEQ Fraction, mask 0.5 left, 0 right"] + [
            "Ramp %s, horizontal" % _t
            for _t in ("linear", "plinear", "smooth0", "smooth1", "smooth")],
}
_BY_NAME = {_c["name"]: _c for _c in CASES}
for _known, _names in KNOWN.items():
    for _name in _names:
        if _name not in _BY_NAME or _BY_NAME[_name]["known"] is not None:
            raise ValueError("KNOWN: no case %r, or it already has a known "
                             "issue" % _name)
        _BY_NAME[_name]["known"] = _known


# The short titles of the issues of known differences (xfail reasons).
ISSUES = {
    266: 'ZDefocus semantics',
    272: 'ColorCorrect, ColorMatrix, Saturation, HSVTool: Clamp Bla...',
    273: 'TimeBlur and motion blur: shutter limited to 0-2 frames;...',
    274: 'DirBlur, EdgeExtend, ChromaKeyer, SmoothPatchBased: say w...',
    275: 'Difference: with RGB input the matte overwrites blue',
    276: 'Wrong or misleading hints, descriptions and comments',
    277: 'Merge: alpha masking changes RGB, alpha outside [0, 1] is...',
    278: 'KeyMix: no bounding box choice',
    280: 'Keyer: the matte is inverted with respect to its A, B, C,...',
    282: 'CopyRectangle: softness ramp shape; whole-image default area',
    283: 'Roto: nothing is drawn by default (Process A off); no pre...',
    284: 'Constant: finite region of definition',
    288: 'Radial and Rectangle: softness falloff curve; missing Dra...',
    289: 'ColorCorrect: tonal range weighting, negative values unde...',
    290: 'ColorLookup: master curve combination, and the master cur...',
    291: 'ColorMatrix: no invert option',
    292: 'Saturation: negative saturation cannot be entered',
    293: 'HSVTool: no Set Saturation / Set Brightness, no per-compo...',
    295: 'Premult and Unpremult: no invert option; Premult does not...',
    296: 'ColorTransform nodes: say that HSV/HSL work on the values...',
    297: 'CImgExpression: x and y are buffer indices at render scale',
    298: 'Crop: softness falloff curve',
    299: 'AdjustRoD: cannot shrink the RoD; default amount 0',
    300: 'Position: no edge-pixel fill',
    301: 'Mirror: flips around the input RoD instead of the format',
    302: 'LensDistortion: the model does not follow its documented...',
    304: 'GodRays: translate and skew combine with the other controls',
    305: 'ContactSheet: placement in partially filled sheets; no Sn...',
    306: 'TimeOffset: no rounding mode',
    307: 'FrameHold: First Frame defaults to 0; no Set to Current F...',
    308: 'FrameRange: frames outside the range are black by default',
    309: 'Retime: output range ignores the speed; no Box filter; No...',
    310: 'FrameBlend: blends 6 frames by default',
    311: 'Anaglyph, MixViews, SideBySide, JoinViews: limited to the...',
    316: 'ConvolveCImg: per-channel kernels by default',
    317: 'Compatibility tests that cannot be automated yet',
    318: 'Documented differences (intentional, from OFX, or accepted)',
    319: 'AppendClip: first output frame, fade curve, cross-dissolve',
    320: 'TimeDissolve: the dissolve starts before the In frame',
}
