"""Helpers of the Natron-driven cases (regression/cases.py, functional/cases.py).

The cases run inside NatronRenderer (natronrun.py); pytest imports the case
modules only for their CASES, so the Natron modules are imported inside the
functions.

The pixel values are read with ImageStatistics (Analyze Frame), so that the
cases need no writer plug-in and no OpenColorIO configuration.
"""

CONSTANT = "net.sf.openfx.ConstantPlugin"
STATISTICS = "net.sf.openfx.ImageStatistics"
SHUFFLE = "net.sf.openfx.ShufflePlugin"
LAYER_RENAME = "net.sf.openfx.LayerRename"
TOLERANCE = 1e-4


class Skipped(Exception):
    """The case cannot run here; the message says why."""


class ExpectedFailure(Exception):
    """The case failed because of a known bug of the Natron under test (an xfail)."""


class UnexpectedPass(Exception):
    """The case passed, although the Natron under test has the known bug (a strict xfail)."""


def check(condition, message):
    """Like assert, but not removed by python -O."""
    if not condition:
        raise AssertionError(message)


def require_plugins(*plugin_ids):
    """Raises Skipped if one of plugin_ids is not loaded.

    With `pytest --no-skip` (CI), natronrun.py makes the skip a failure.
    """
    from NatronEngine import natron  # pylint: disable=import-error,import-outside-toplevel
    ids = natron.getPluginIDs()
    missing = [p for p in plugin_ids if p not in ids]
    if missing:
        raise Skipped("plug-ins %s not found (a partial build? the Templates bundle needs "
                      "-DBUILD_TEMPLATES=ON)" % ", ".join(missing))


def create(app, plugin_id, major):
    """Creates a node of plugin_id, version major; fails if Natron cannot create it."""
    node = app.createNode(plugin_id, major)
    check(node is not None, "createNode(%s, %d) failed" % (plugin_id, major))
    return node


def param(node, name):
    """The param name of node; fails if there is none."""
    p = node.getParam(name)
    check(p is not None, "%s has no param %s" % (node.getPluginID(), name))
    return p


def set_option(node, name, option):
    """Sets the choice param name of node to the option whose id is option.

    Natron's ChoiceParam.getOptions() gives the option ids (the label for an
    OFX option that has none), not the labels shown in the menu.
    """
    p = param(node, name)
    options = [str(o) for o in p.getOptions()]
    check(option in options, "%s: no option %s in %s" % (name, option, options))
    p.set(options.index(option))


def constant(app, rgba, components="RGBA"):
    """A Constant node of colour rgba, whose output has these components."""
    node = create(app, CONSTANT, 1)
    param(node, "color").set(*rgba)
    set_option(node, "outputComponents", components)
    return node


def layer_source(app, layer, rgba):
    """An image whose color is 1 and whose layer (e.g. "depth") is rgba.

    A Constant whose color layer LayerRename renames, then a Shuffle that writes 1 into
    the color layer and passes the other layer through. Needs CONSTANT, LAYER_RENAME and
    SHUFFLE (require_plugins).
    """
    rename = create(app, LAYER_RENAME, 1)
    connect(rename, constant(app, rgba))
    param(rename, "find").set("Color")
    param(rename, "replace").set(layer)
    param(rename, "renameColor").set(True)
    source = create(app, SHUFFLE, 4)
    connect(source, rename)
    for channel in "RGBA":
        set_option(source, "output" + channel, "1")
    return source


def connect(node, source):
    """Connects source to the first input of node (a user edit of the clip in Natron)."""
    check(node.connectInput(0, source),
          "cannot connect %s to %s" % (source.getPluginID(), node.getPluginID()))


def rgba_mean(app, node):
    """The mean RGBA of node's output at the current frame, by ImageStatistics."""
    stats = create(app, STATISTICS, 1)
    connect(stats, node)
    param(stats, "analyzeFrame").trigger()
    mean = param(stats, "statMean")
    return tuple(mean.getValue(i) for i in range(4))


def process_param(node, channel):
    """The R, G, B or A checkbox of node ("R", "G", "B" or "A").

    The plug-ins of these cases (Clamp, ClipTest, ColorLookup, HueCorrect)
    define their own checkboxes. Built with the Natron extension
    (OFX_EXTENSIONS_NATRON), they give them the names of Natron's
    channel-selector params, NatronOfxParamProcessR etc., so that Natron shows
    them in its channel selector.
    """
    return param(node, "NatronOfxParamProcess" + channel)


def check_rgba(got, expected, what):
    """Fails if got and expected differ by more than TOLERANCE."""
    check(all(abs(g - e) <= TOLERANCE for g, e in zip(got, expected)),
          "%s: %s, expected %s" % (what, ", ".join("%.6g" % v for v in got),
                                   ", ".join("%.6g" % v for v in expected)))


def natron_bug_2286(app):
    """Why a case is expected to fail on this Natron, or None.

    Before https://github.com/NatronGitHub/Natron/pull/2320 (4cb1893d, 2026-12-03,
    Natron issue 2286), the instanceChanged action of a first connection saw the
    clip's components before the new input's (RGBA). The version string can't tell:
    NatronRenderer -v reports the commit of the last configure, not of the build. So
    this probes the behaviour: a new Gamma connected to an Alpha input must turn
    Premult off (a non-RGBA input), but sees RGBA (premultiplied) and turns it on.
    """
    require_plugins("net.sf.openfx.GammaPlugin", CONSTANT)
    probe = create(app, "net.sf.openfx.GammaPlugin", 2)
    connect(probe, constant(app, (0.5, 0.25, 0.125, 0.5), "Alpha"))
    if param(probe, "premult").get():
        return ("this Natron gives a first connection's instanceChanged the wrong components "
                "(fixed by https://github.com/NatronGitHub/Natron/pull/2320)")
    return None


def set_curve(p, dimension, points):
    """Replaces a curve of a parametric param by linear control points.

    Args:
        p: the ParametricParam.
        dimension: the curve (dimension) of p.
        points: the control points, ((x, y), ...).
    """
    from NatronEngine import Natron  # pylint: disable=import-error,import-outside-toplevel
    p.deleteAllControlPoints(dimension)
    for x, y in points:
        p.addControlPoint(dimension, x, y, Natron.KeyframeTypeEnum.eKeyframeTypeLinear)
    check(p.getNControlPoints(dimension) == len(points),
          "curve %d has %d control points, expected %d"
          % (dimension, p.getNControlPoints(dimension), len(points)))


# The plug-ins whose Premult follows the Source clip until the user edits it (a
# secret, saved premultChanged flag, #460), with their major versions.
PREMULT_PLUGINS = [
    ("net.sf.openfx.Quantize", 1),
    ("net.sf.openfx.PLogLin", 1),
    ("net.sf.openfx.Log2Lin", 1),
    ("net.sf.openfx.GammaPlugin", 2),
    ("net.sf.openfx.AddPlugin", 2),
    ("net.sf.openfx.Clamp", 2),
    ("net.sf.openfx.ClipTestPlugin", 2),
    # the Templates bundle (-DBUILD_TEMPLATES=ON)
    ("net.sf.openfx.SimpleFilter", 1),
    ("net.sf.openfx.MaskableFilter", 1),
    ("net.sf.openfx.MixableFilter", 1),
]
# The plug-ins whose R, G, B and A follow the Source clip's components until the
# user edits one of them (a secret, saved processChanged flag, #460).
CHANNEL_PLUGINS = [
    ("net.sf.openfx.Clamp", 2),
    ("net.sf.openfx.ClipTestPlugin", 2),
]


def per_plugin(functions, plugins):
    """The CASES entries of functions, once per plug-in.

    Args:
        functions: case functions that take (app, plugin_id, major).
        plugins: (plugin_id, major) pairs.

    Returns:
        A dict from "function/plugin_id" to (function, (plugin_id, major)).
    """
    return {"%s/%s" % (f.__name__, plugin_id): (f, (plugin_id, major))
            for f in functions for plugin_id, major in plugins}


def all_cases():
    """The cases of regression/ and functional/.

    Returns:
        A dict from case name ("regression/..." or "functional/...") to
        (function, extra arguments after app).
    """
    # (imported here: the case modules import this one)
    import functional.cases  # pylint: disable=import-outside-toplevel
    import regression.cases  # pylint: disable=import-outside-toplevel
    cases = {}
    for kind, module in (("regression", regression.cases), ("functional", functional.cases)):
        cases.update(("%s/%s" % (kind, k), v) for k, v in module.CASES.items())
    return cases
