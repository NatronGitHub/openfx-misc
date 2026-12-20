"""Sampler's curves against the reference's, measured on its interface (sampler/reference.json).

The reference's Sampler fills its curves only when its panel is open, so they can't be read in a
headless session: sampler/measure_reference.py measured them once, on the reference's interface
(its docstring says how to run it again), and sampler/reference.json holds the cases and the keys
(x, value) of the red, green and blue curves.  Here, for each case, the same input is built in
NumPy (PATTERNS, the expressions of measure_reference.py), given to the plug-in through the ofxh
module (openfx's HostSupport Python bindings, -DOFX_PYTHON_BINDINGS=ON, on PYTHONPATH), and the
plug-in's Samples param, after Sample Current Frame is pressed, must have the same keys, within a
rounding tolerance (the reference stores its keys as text, with about 10 significant digits).
No reference host is needed: the test is skipped without ofxh or without the plug-in.

Known differences (KNOWN, each a strict expected failure with its twin, ``<name>, bound``):
- Normalize X on an input whose left edge is not at 0 (a crop, a translation): the reference's x
  is the pixel's column divided by the row's width minus one, which goes past 1 (or starts below
  0); ours goes from 0 at the first pixel of the row to 1 at the last.  Twin: the values, and the
  x of the reference shifted by its first one.
- A row of one pixel with Normalize X: the reference's x is NaN (0 / 0); ours is 0.  Twin: the
  values.
- Infinite and NaN values: the reference keeps them as keys; ours leaves them out, as a curve
  can't hold them.  Twin: the finite keys.
- Normalize X turned off after a sampling (frame 7, step 4: at frame 3, after a sampling at frame
  9): both keep the samples of frame 9 until the next sampling, but the reference keeps their
  normalized x, while ours rewrites the x as columns.  Twin: the values, and our x divided by the
  row's width minus one.

The compatibility mode, for a Sampler built with -DSAMPLER_NK_COMPAT: run the test with
SAMPLER_NK_COMPAT=1 in the environment.  That build reproduces the first and the last of these
differences (the x of Normalize X on an input whose left edge is not at 0, and the keys kept when
Normalize X changes), so their cases are expected to pass (_COMPAT_FIXED, after KNOWN), and the
functional Normalize X case expects the keys to stay.  Neither build reproduces the other two: an
OFX parametric curve can't hold a NaN x or a non-finite value safely, so they stay known
differences in both modes.

The functional cases (test_sampler_functional, no reference) cover what the measured cases can't:
byte, short and Alpha inputs, an input with an infinite region of definition (the project's extent
replaces its infinite sides, and only the sampled row is fetched), a Normalize X change (no new
fetch), the same change after a project load (the keys read as samplesNormalized records), and a
sampling whose fetch gets no image (the previous samples stay).
"""

import contextlib
import json
import math
import os

import numpy as np
import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, "sampler", "reference.json"), encoding="utf-8") as _f:
    REFERENCE = json.load(_f)

PLUGIN = "net.sf.openfx.Sampler"
CURVES = ("red", "green", "blue")
# the R, G and B checkboxes (Natron's channel selector names, kNatronOfxParamProcessR...)
PROCESS_PARAMS = ("NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB")
# the tolerance on the keys: the reference prints them with about 10 significant digits
TOLERANCE = 1e-6

ISSUE = 611  # Sampler: plot the values along a line
# the expressions of measure_reference.py's PATTERNS (red, green, blue, alpha), which pattern() computes
PATTERNS = {
    "xy": ["x", "y", "x*1000+y", "0.5+x*0.01"],
    "frame": ["frame", "y", "x*1000+y", "frame*0.1"],
    "smooth": ["sin(x*0.3)*0.5+0.5", "pow(x/40,2.2)+y*0.01", "1-x/40", "0.25"],
    "nonfinite": ["x<5?1/0:x", "x>30?sqrt(-1):y", "x*1000+y", "1"],
}
_OFFSET = ("Normalize X: the reference's x is column / (bbox width - 1), with the column absolute, so it "
           "runs from x1 / (n - 1) to (x2 - 1) / (n - 1) when the left edge x1 is not 0 (crop at 4: "
           "4/26 to 30/26); ours is (column - x1) / (n - 1), 0 to 1")
KNOWN = {
    "crop": _OFFSET,
    "crop, y below": _OFFSET,
    "crop without black outside, y below": _OFFSET,
    "crop without black outside, y above": _OFFSET,
    "translate 10 5": _OFFSET,
    "translate 10 5, y 33": _OFFSET,
    "translate -10 0": _OFFSET,
    # not reproduced in any build, SAMPLER_NK_COMPAT included: an OFX parametric curve can't hold a NaN x or a
    # non-finite value safely
    "width 1": "Normalize X on a row of one pixel: the reference's x is 0 / 0 = NaN; ours is 0",
    "non-finite values": ("infinite and NaN pixel values: the reference keeps them as keys (inf at x < 5, "
                          "NaN at x > 30); ours leaves them out"),
    "frame 7, step 4": ("Normalize X turned off after a sampling: the reference keeps its keys unchanged "
                        "(x = column / 39, the samples of frame 9) until the next sampling; ours keeps the "
                        "samples of frame 9 and rewrites their x as the column"),
}

# The compatibility mode (see the docstring): the known differences that a build with -DSAMPLER_NK_COMPAT
# reproduces; "width 1" and "non-finite values" stay known in both modes, as no OFX parametric curve holds them.
COMPAT = os.environ.get("SAMPLER_NK_COMPAT") == "1"
_COMPAT_FIXED = [name for name, reason in KNOWN.items() if reason is _OFFSET] + ["frame 7, step 4"]
if COMPAT:
    KNOWN = {name: reason for name, reason in KNOWN.items() if name not in _COMPAT_FIXED}


def pattern(name, x, y, t):
    """The pixels (H x W x 4, float32) of an input pattern of measure_reference.py's PATTERNS, at the
    full-resolution pixel indices x, y (arrays of the same shape) and the frame t."""
    with np.errstate(divide="ignore", invalid="ignore"):
        if name == "xy":
            c = (x, y, x * 1000. + y, 0.5 + x * 0.01)
        elif name == "frame":
            c = (np.full_like(x, t), y, x * 1000. + y, np.full_like(x, t * 0.1))
        elif name == "smooth":
            c = (np.sin(x * 0.3) * 0.5 + 0.5, np.power(x / 40., 2.2) + y * 0.01, 1. - x / 40.,
                 np.full_like(x, 0.25))
        elif name == "nonfinite":
            c = (np.where(x < 5, np.inf, x), np.where(x > 30, np.nan, y), x * 1000. + y, np.ones_like(x))
        else:
            raise ValueError(name)
    return np.stack(c, axis=-1).astype(np.float32)


def input_image(case, scale, t):
    """The input of a case at frame t: (pixels, bottom-up; bounds at the scale), as the reference's node tree
    makes it."""
    w, h = case["size"]
    x1, y1, x2, y2 = (int(v) for v in case["bbox"])
    if scale != 1.:
        # the reference's proxy image: one pixel per 1 / scale, its values those of the full-resolution
        # pixel at its lower-left corner
        x1, y1 = int(math.floor(x1 * scale)), int(math.floor(y1 * scale))
        x2, y2 = int(math.ceil(x2 * scale)), int(math.ceil(y2 * scale))
    ys, xs = np.mgrid[y1:y2, x1:x2].astype(np.float64)
    fx, fy = xs / scale, ys / scale
    inside = (fx >= 0) & (fx < w) & (fy >= 0) & (fy < h)  # the format
    for cls, knobs in case.get("extra", []):
        if cls == "Crop":
            bx1, by1, bx2, by2 = (float(v) for v in knobs["box"].split())
            inside &= (fx >= bx1) & (fx < bx2) & (fy >= by1) & (fy < by2)
        elif cls == "Transform":
            tx, ty = (float(v) for v in knobs["translate"].split())
            fx, fy = fx - tx, fy - ty
            inside = (fx >= 0) & (fx < w) & (fy >= 0) & (fy < h)
        else:
            raise ValueError(cls)
    pix = pattern(case["pattern"], fx, fy, t)
    pix[~inside] = 0.
    return np.ascontiguousarray(pix), (x1, y1, x2, y2)


def process(channels):
    """The R, G and B checkboxes of the reference's channels knob."""
    if channels in (None, "rgba"):
        return (True, True, True)
    if channels in ("alpha", "none"):
        return (False, False, False)
    if channels == "rgba.green":
        return (False, True, False)
    if channels == "-rgba.green rgba.red rgba.blue":
        return (True, False, True)
    raise ValueError(channels)


@pytest.fixture(scope="module")
def host(request):
    """ofxh, initialized with the plug-in's directory (skipped without ofxh or the plug-in)."""
    ofxh = pytest.importorskip("ofxh", reason="needs openfx's ofxh module on PYTHONPATH (-DOFX_PYTHON_BINDINGS=ON)")
    prefix = request.config.getoption("--ofx-prefix")
    if not prefix:
        pytest.skip("no --ofx-prefix")
    plugins = os.path.join(prefix, "OFX", "Plugins")

    class Host(ofxh.Host):
        def message(self, message_type, message_id, text):
            print("%s: %s" % (message_type, text))

    ofxh.init(Host(), [plugins], use_env_path=False)
    if ofxh.get_plugin(PLUGIN) is None:
        ofxh.shutdown()
        pytest.skip("%s is not in %s" % (PLUGIN, plugins))
    yield ofxh
    ofxh.shutdown()


class Driver:
    """A Sampler instance in ofxh, on an input that image_at(time, region) makes: (pixels, bounds) or None."""

    def __init__(self, inst, ofxh, scale):
        self.inst = inst
        self.ofxh = ofxh
        self.scale = scale

    def set(self, name, value):
        """Sets a param, without an instance changed action."""
        self.inst.set_param(name, value)

    def press(self, name, t, why="user"):
        """The instance changed action of param name at frame t (a press, for a push button)."""
        ofxh = self.ofxh
        self.inst.begin_instance_changed_action(why)
        st = self.inst.param_changed_action(name, why, t, (self.scale, self.scale))
        self.inst.end_instance_changed_action(why)
        assert st in (ofxh.Stat.OK, ofxh.Stat.ReplyDefault), st

    def curves(self):
        """The keys of the Samples curves: {curve name: [(x, value), ...]}."""
        return {n: [tuple(p) for p in c] for n, c in zip(CURVES, self.inst.get_param("samples"))}


@contextlib.contextmanager
def sampler(ofxh, extent, rod, image_at, depth="float", components="rgba", scale=1.):
    """A Driver of a Sampler instance whose Source has the region of definition rod (canonical) and the
    images of image_at; the project extent is extent. The regions fetched go in fetched[]."""
    fetched = []

    class Clip(ofxh.ClipInstance):
        def __init__(self, source):
            super().__init__()
            self.source = source
            self.images = []
            if source:
                self.unmapped_bit_depth = depth
                self.unmapped_components = components

        @property
        def connected(self):
            return self.is_output or self.source

        def region_of_definition(self, time, view):
            if not self.source:
                return super().region_of_definition(time, view)
            return tuple(float(v) for v in rod)

        def get_image(self, time, view, bounds_, plane="Colour"):
            if not self.source:
                return super().get_image(time, view, bounds_, plane)
            fetched.append(tuple(bounds_))
            image = image_at(time, bounds_)
            if image is None:
                return None
            self.images.append(image[0])  # kept alive while the instance may read it
            return ofxh.ImageData(image[0], image[1])

    class Instance(ofxh.ImageEffectInstance):
        def __init__(self):
            super().__init__()
            self.project_size = self.project_extent = extent
            self.project_pixel_aspect_ratio = 1.

        def new_clip_instance(self, desc, index):
            return Clip(desc.name == "Source")

    inst = ofxh.create_instance(ofxh.get_plugin(PLUGIN), "filter", Instance())
    assert inst is not None
    with inst:
        assert inst.create_instance_action() in (ofxh.Stat.OK, ofxh.Stat.ReplyDefault)
        assert inst.get_clip_preferences_action() in (ofxh.Stat.OK, ofxh.Stat.ReplyDefault)
        driver = Driver(inst, ofxh, scale)
        driver.fetched = fetched
        yield driver


def sample(ofxh, case):
    """Our curves for a case: {curve name: [(x, value), ...]}, after Sample Current Frame, and the steps'."""
    scale = float(case.get("proxy", 1.))

    def image_at(time, _region):
        return input_image(case, scale, time)  # (the frame pattern changes with the time)

    knobs = case["knobs"]
    time = float(case.get("frame", 1))
    with sampler(ofxh, tuple(case["size"]), case["bbox"], image_at, scale=scale) as d:

        def set_knobs(k):
            if "sampler" in k:
                d.set("sampler", tuple(float(v) for v in k["sampler"]))
            if "normalize_x" in k:
                d.set("normalizeX", bool(k["normalize_x"]))
            if "channels" in k:
                for name, on in zip(PROCESS_PARAMS, process(k["channels"])):
                    d.set(name, on)

        set_knobs(knobs)
        d.press("sampleCurrent", time)
        out = {"curves": d.curves(), "steps": []}
        for st in case.get("steps", []):
            time = float(st.get("frame", time))
            if "knobs" in st:
                set_knobs(st["knobs"])
                for name in st["knobs"]:  # the host sends one instance changed action per changed param
                    d.press({"sampler": "sampler", "normalize_x": "normalizeX"}[name], time)
            if st.get("press"):
                d.press("sampleCurrent", time)
            out["steps"].append(d.curves())
    return out


def compare(ours, ref, mode=None, width=None):
    """Asserts that our keys of each curve are the reference's (mode: a twin's comparison; width: the row's,
    for the "denormalized" mode)."""
    for name in CURVES:
        r = [(k[0], k[1]) for k in ref.get(name, [])]
        o = list(ours[name])
        if mode == "finite":
            r = [k for k in r if math.isfinite(k[1])]
        assert len(o) == len(r), "%s: %d keys, the reference has %d" % (name, len(o), len(r))
        if not r:
            continue
        rx = np.array([k[0] for k in r])
        ox = np.array([k[0] for k in o])
        if mode == "shifted":
            rx = rx - rx[0]
        elif mode == "denormalized":
            # our x are columns: normalized as the reference's, column / (width - 1)
            ox = ox / (width - 1)
        if mode != "values":
            dx = np.where(np.isnan(ox - rx), np.inf, np.abs(ox - rx))
            assert np.all(dx <= TOLERANCE), "%s: x differs by %.3g at key %d" % (
                name, np.max(dx), int(np.argmax(dx)))
        rv = np.array([k[1] for k in r])
        ov = np.array([k[1] for k in o])
        dv = np.abs(ov - rv) / np.maximum(1., np.abs(rv))
        bad = ~(dv <= TOLERANCE)
        i = int(np.argmax(bad))
        assert not bad.any(), "%s: value differs by %.3g at key %d (ours %r, reference %r)" % (
            name, np.nanmax(np.where(np.isnan(dv), np.inf, dv)), i, ov[i], rv[i])


TWINS = {
    "width 1": "values",
    "non-finite values": "finite",
    "frame 7, step 4": "denormalized",
}


def _test_id(case, step):
    """The id of the test of a case's curves after its first sampling (step 0) or after step N."""
    return case["name"] if step == 0 else "%s, step %d" % (case["name"], step)


def _params():
    out = []
    for c in REFERENCE["cases"]:
        if "error" in c:
            continue
        for step in range(1 + len(c.get("steps", []))):
            name = _test_id(c, step)
            marks = []
            if name in KNOWN:
                marks.append(pytest.mark.xfail(strict=True, raises=AssertionError,
                                               reason="#%d: %s" % (ISSUE, KNOWN[name])))
            out.append(pytest.param(c, step, None, id="Sampler/" + name, marks=marks))
            if name in KNOWN:
                out.append(pytest.param(c, step, TWINS.get(name, "shifted"), id="Sampler/%s, bound" % name))
    return out


@pytest.fixture(scope="module")
def sampled(host):
    """Our curves of each case, by name, computed once per case."""
    cache = {}

    def get(case):
        if case["name"] not in cache:
            cache[case["name"]] = sample(host, case)
        return cache[case["name"]]
    return get


@pytest.mark.parametrize("case,step,mode", _params())
def test_sampler(sampled, case, step, mode):
    """The curves after Sample Current Frame (step 0), or after step N of the case, must be the reference's."""
    ours = sampled(case)
    width = input_image(case, float(case.get("proxy", 1.)), 1.)[1]
    width = width[2] - width[0]
    if step == 0:
        compare(ours["curves"], case["curves"], mode, width)
    else:
        compare(ours["steps"][step - 1], case["steps"][step - 1]["curves"], mode, width)


def test_reference_complete():
    """Every measured case ran on the reference, with no dialog, on the patterns that pattern() computes."""
    assert not REFERENCE["modal"]
    assert [c["name"] for c in REFERENCE["cases"] if "error" in c] == []
    assert REFERENCE["patterns"] == PATTERNS


# The functional cases: an 8 x 4 input whose red is the column, green the row and blue 1 - column / 8,
# in the depth's range.
_W, _H = 8, 4
_INFINITE = (-2147483648., -2147483648., 2147483647., 2147483647.)  # kOfxFlagInfiniteMin/Max


def _functional_image(depth, components):
    """The image maker of a functional case, and the expected (red, green, blue) of column x, row y."""
    top = {"byte": 255, "short": 65535, "float": 1.}[depth]
    dtype = {"byte": np.uint8, "short": np.uint16, "float": np.float32}[depth]

    def values(x, y):
        return (x * 20. / 255., y * 50. / 255., 1. - x / 8.)

    def image_at(_time, region):
        x1, y1 = (int(math.floor(v)) for v in region[:2])
        x2, y2 = (int(math.ceil(v)) for v in region[2:])
        ys, xs = np.mgrid[y1:y2, x1:x2].astype(np.float64)
        c = np.stack(values(xs, ys), axis=-1)
        if components == "alpha":
            c = c[..., :1]
        elif components == "rgba":
            c = np.concatenate([c, np.ones_like(c[..., :1])], axis=-1)
        if top != 1.:
            c = np.rint(c * top)
        return np.ascontiguousarray(c.astype(dtype)), (x1, y1, x2, y2)

    return image_at, values, top


def _expect(values, top, y, x1=0, x2=_W):
    """The expected keys (columns as x) of row y, with the values quantized to the depth's range top."""
    out = {}
    for c, name in enumerate(CURVES):
        keys = []
        for x in range(x1, x2):
            v = values(float(x), float(y))[c]
            keys.append((float(x), v if top == 1. else round(v * top) / top))
        out[name] = keys
    return out


def _compare_keys(ours, expected):
    """Asserts that the keys of each curve are the expected ones, within TOLERANCE."""
    for name in CURVES:
        assert len(ours[name]) == len(expected[name]), name
        for o, e in zip(ours[name], expected[name]):
            assert abs(o[0] - e[0]) <= TOLERANCE and abs(o[1] - e[1]) <= TOLERANCE, (name, o, e)


@pytest.mark.parametrize("depth", ["byte", "short", "float"])
def test_sampler_functional_depth(host, depth):
    """Byte and short samples are the pixel values divided by 255 and 65535."""
    image_at, values, top = _functional_image(depth, "rgba")
    with sampler(host, (_W, _H), (0, 0, _W, _H), image_at, depth=depth) as d:
        d.set("sampler", (3., 2.5))
        d.set("normalizeX", False)
        d.press("sampleCurrent", 1.)
        _compare_keys(d.curves(), _expect(values, top, 2))


def test_sampler_functional_alpha(host):
    """An Alpha input has no colour channel: three empty curves."""
    image_at, _, _ = _functional_image("float", "alpha")
    with sampler(host, (_W, _H), (0, 0, _W, _H), image_at, components="alpha") as d:
        d.press("sampleCurrent", 1.)
        assert d.curves() == {n: [] for n in CURVES}


def test_sampler_functional_infinite(host):
    """An infinite region of definition is bounded by the project's extent, and only the row is fetched."""
    image_at, values, top = _functional_image("float", "rgba")
    with sampler(host, (_W, _H), _INFINITE, image_at) as d:
        d.set("sampler", (0., 1.))
        d.set("normalizeX", False)
        d.press("sampleCurrent", 1.)
        _compare_keys(d.curves(), _expect(values, top, 1))
        assert [tuple(r) for r in d.fetched] == [(0., 1., float(_W), 2.)]


def test_sampler_functional_normalize(host):
    """A Normalize X change rewrites the x of the samples, without fetching the input again (in the compatibility
    mode, the keys stay as they are until the next sampling). The secret samplesNormalized records the Normalize X
    of the keys (test_sampler_functional_reload reads it)."""
    image_at, values, top = _functional_image("float", "rgba")
    expected = _expect(values, top, 3)
    normalized = {k: [(x / (_W - 1), v) for x, v in e] for k, e in expected.items()}
    with sampler(host, (_W, _H), (0, 0, _W, _H), image_at) as d:
        d.set("sampler", (0., 3.))
        d.press("sampleCurrent", 1.)
        n = len(d.fetched)
        d.set("normalizeX", False)
        d.press("normalizeX", 2.)
        assert len(d.fetched) == n
        _compare_keys(d.curves(), normalized if COMPAT else expected)
        assert d.inst.get_param("samplesNormalized") is COMPAT
        d.set("normalizeX", True)
        d.press("normalizeX", 2.)
        _compare_keys(d.curves(), normalized)
        assert d.inst.get_param("samplesNormalized") is True
        if COMPAT:  # the next sampling follows the checkbox
            d.set("normalizeX", False)
            d.press("normalizeX", 2.)
            assert d.inst.get_param("samplesNormalized") is True
            d.press("sampleCurrent", 2.)
            _compare_keys(d.curves(), expected)
            assert d.inst.get_param("samplesNormalized") is False


@pytest.mark.parametrize("recorded", [False, True])
def test_sampler_functional_reload(host, recorded):
    """After a project load (a new instance, no sampling yet), a Normalize X change reads the keys as their
    samplesNormalized says, on an input whose left edge is not at 0: columns, which become normalized, or normalized
    x, which stay (in the compatibility mode, the keys stay in both cases). The overlay's reading of the keys, the
    only one in the compatibility build, isn't tested: no test host draws overlays."""
    image_at, _, _ = _functional_image("float", "rgba")
    x1, n = 2, _W - 2
    columns = [[(float(x), x * 0.1 + c) for x in range(x1, _W)] for c in range(3)]
    normalized = [[((x - x1) / (n - 1.), v) for x, v in curve] for curve in columns]
    keys = normalized if recorded else columns
    with sampler(host, (_W, _H), (x1, 0, _W, _H), image_at) as d:
        d.set("samples", keys)
        d.set("samplesNormalized", recorded)
        d.press("normalizeX", 1.)  # Normalize X is on (its default): the host sends its change
        expected = keys if COMPAT else normalized
        _compare_keys(d.curves(), dict(zip(CURVES, expected)))
        assert d.inst.get_param("samplesNormalized") is (recorded if COMPAT else True)


def test_sampler_functional_no_image(host):
    """A sampling whose fetch gets no image (a host refusing a fetch outside a user edit) keeps the samples."""
    image_at, values, top = _functional_image("float", "rgba")
    refuse = []

    def maybe(time, region):
        return None if refuse else image_at(time, region)

    with sampler(host, (_W, _H), (0, 0, _W, _H), maybe) as d:
        d.set("sampler", (0., 2.))
        d.set("normalizeX", False)
        d.press("sampleCurrent", 1.)
        refuse.append(True)
        d.set("sampler", (0., 0.))
        d.press("sampler", 1., why="plugin")
        _compare_keys(d.curves(), _expect(values, top, 2))
