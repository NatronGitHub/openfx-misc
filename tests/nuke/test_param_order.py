"""Parameter order: each plug-in against the Nuke node of the same name.

Maintainer rule (2026-11-24): the order of a plug-in's parameters stays as
close as possible to the knob order of the node with the same name in
Nuke. (No host should address parameters by index: the OFX API has none.)

For each plug-in that has compatibility cases (cases/), the test lists
the Nuke node's knobs in panel order (without the Node tab, the hidden
knobs and the labels and separators) and the plug-in's params in
definition order (hostDemo --describe lists them in that order; pages,
groups and secret params are left out). Names are compared after the
mapping below (NAMES, then COMMON_NAMES), ignoring case, "_" and "."
(two knobs whose names differ only so are an error); params that map to
the same knob (e.g. the four NatronOfxParamProcess* and "channels") count
once, at the first one. The params common to both sides must be in the same
relative order.

A known difference is a strict expected failure whose reason is the
GitHub issue that records it (see KNOWN and ISSUES), as in
test_compatibility.py, while the common params keep exactly the order
recorded in KNOWN. Any other failure (a different order, a stale mapping,
a name collision, fewer than two params in common) is a plain failure.
"""

import pytest

import cases
import harness


# The plug-ins that are not compared, with the reason; our param name -> Nuke
# knob name, by plug-in (before COMMON_NAMES); the known differences:
# plug-in -> (the GitHub issue that records it, the params common with the
# Nuke node, as Nuke knob names, in our order). The test is an expected
# failure only while the common params keep exactly this order, so a new
# misorder fails; a fixed order passes (a strict XPASS). Each is in the
# module of its plug-in (cases/<Plugin>.py: PARAM_EXCLUDED, PARAM_NAMES,
# PARAM_KNOWN).
EXCLUDED = cases.table("PARAM_EXCLUDED")
NAMES = cases.table("PARAM_NAMES")
KNOWN = cases.table("PARAM_KNOWN")

# The short titles of the issues (xfail reasons).
ISSUES = cases.ISSUES


# Our param name -> Nuke knob name, for all plug-ins, where they differ by
# more than case, "_" and ".".
COMMON_NAMES = {
    # The four "process this channel" checkboxes are Nuke's channels.
    "NatronOfxParamProcessR": "channels",
    "NatronOfxParamProcessG": "channels",
    "NatronOfxParamProcessB": "channels",
    "NatronOfxParamProcessA": "channels",
    # The output components of a generator.
    "outputComponents": "channels",
    "maskInvert": "invert_mask",
    "maskFringe": "fringe",
    # The (un)premult Invert is Nuke's invert_unpremult.
    "premultInvert": "invert_unpremult",
    # The (Un)premult checkbox is Nuke's "unpremult by" channel.
    "premult": "unpremult",
    "NatronParamFormatChoice": "format",
}


def _plugins():
    """The plug-ins with cases: plug-in -> (Nuke node class, OFX context).

    Both come from the plug-in's first case.
    """
    plugins = {}
    for case in cases.CASES:
        plugins.setdefault(case["ofx"][0],
                           (case["nuke"][0], case.get("context")))
    return plugins


PLUGINS = _plugins()
COMPARED = [p for p in PLUGINS if p not in EXCLUDED]

# The Nuke classes are listed in batches of one Nuke process each (a Nuke
# Non-Commercial session allows only 10 node objects).
NUKE_BATCH_SIZE = 8


def _nuke_batches():
    """The Nuke node classes of COMPARED, in batches of NUKE_BATCH_SIZE."""
    classes = sorted(set(PLUGINS[p][0] for p in COMPARED))
    return [classes[i:i + NUKE_BATCH_SIZE]
            for i in range(0, len(classes), NUKE_BATCH_SIZE)]


NUKE_BATCHES = _nuke_batches()


def _key(name):
    """The name used to compare a param and a knob."""
    return name.lower().replace("_", "").replace(".", "")


def knobs_by_key(knobs):
    """The knobs by their _key.

    Args:
        knobs: the Nuke node's knob names.

    Returns:
        A dict from _key(knob) to knob.

    Raises:
        ValueError: two knobs have the same key.
    """
    by_key = {}
    for knob in knobs:
        other = by_key.setdefault(_key(knob), knob)
        if other != knob:
            raise ValueError("the knobs %s and %s have the same name key %s"
                             % (other, knob, _key(knob)))
    return by_key


def _mapped(plugin, param):
    """The Nuke knob name that a param maps to (NAMES, then COMMON_NAMES),
    or None if it maps to none."""
    return NAMES.get(plugin, {}).get(param, COMMON_NAMES.get(param, param))


def common_orders(plugin, params, knobs):
    """The params and knobs that both sides have, each in its own order.

    Args:
        plugin: the OFX plug-in identifier.
        params: the plug-in's param names, in definition order.
        knobs: the Nuke node's knob names, in panel order.

    Returns:
        (ours, nuke): two lists of the same Nuke knob names, in our order
        and in Nuke's.

    Raises:
        ValueError: two knobs have the same key.
    """
    by_key = knobs_by_key(knobs)
    ours = []
    for param in params:
        name = _mapped(plugin, param)
        knob = by_key.get(_key(name)) if name else None
        if knob and knob not in ours:
            ours.append(knob)
    nuke = [k for k in knobs if k in ours]
    return ours, nuke


def first_inversion(ours, nuke):
    """The first pair that is not in the same order on both sides.

    Args:
        ours: knob names, in our order.
        nuke: the same knob names, in Nuke's order.

    Returns:
        The first pair (a, b) of ours with a before b in ours but after it
        in nuke, or None if both orders are the same.
    """
    position = {k: i for i, k in enumerate(nuke)}
    for i, a in enumerate(ours):
        for b in ours[i + 1:]:
            if position[b] < position[a]:
                return a, b
    return None


def test_tables():
    """EXCLUDED, NAMES and KNOWN name plug-ins with cases, consistently."""
    for table in (EXCLUDED, NAMES, KNOWN):
        missing = sorted(set(table) - set(PLUGINS))
        assert not missing, "no compatibility case: %s" % missing
    for table, name in ((KNOWN, "KNOWN"), (NAMES, "NAMES")):
        excluded = sorted(set(table) & set(EXCLUDED))
        assert not excluded, "excluded but in %s: %s" % (name, excluded)
    untitled = sorted(set(i for i, _ in KNOWN.values()) - set(ISSUES))
    assert not untitled, "KNOWN issues without a title: %s" % untitled


def _param(plugin):
    """The pytest parameter of a plug-in, with its marks."""
    marks = [pytest.mark.nuke]
    if plugin in KNOWN:
        issue = KNOWN[plugin][0]
        marks.append(pytest.mark.xfail(
            strict=True, raises=AssertionError,
            reason="#%d: %s" % (issue, ISSUES[issue])))
    return pytest.param(plugin, id=harness.plugin_name(plugin), marks=marks)


def _orders(renderer, plugin):
    """The plug-in's params and its Nuke node's knobs."""
    node_class, context = PLUGINS[plugin]
    batch = next(b for b in NUKE_BATCHES if node_class in b)
    return (renderer.param_order(plugin, context),
            renderer.knob_order(node_class, batch))


@pytest.mark.parametrize("plugin", [_param(p) for p in COMPARED])
def test_param_order(plugin, renderer):
    """The params common with the Nuke node are in the same order.

    Only the order check raises AssertionError (the xfail of a KNOWN
    difference); the other checks fail with pytest.fail.
    """
    node_class = PLUGINS[plugin][0]
    params, knobs = _orders(renderer, plugin)
    try:
        by_key = knobs_by_key(knobs)
    except ValueError as ex:
        pytest.fail("%s: %s" % (node_class, ex))
    # a None entry is stale without a knob of the param's name
    stale = sorted(p for p, k in NAMES.get(plugin, {}).items()
                   if p not in params or _key(k or p) not in by_key)
    if stale:
        pytest.fail("NAMES entries of %s without that param or knob: %s"
                    % (plugin, " ".join(stale)))
    ours, nuke = common_orders(plugin, params, knobs)
    if len(ours) < 2:
        pytest.fail("fewer than two params in common with %s: map their "
                    "names (NAMES) or exclude the plug-in (EXCLUDED)\n"
                    "  ours: %s\n  Nuke: %s"
                    % (node_class, " ".join(params), " ".join(knobs)))
    inversion = first_inversion(ours, nuke)
    expected = KNOWN.get(plugin, (None, None))[1]
    if inversion and expected and ours != expected.split():
        pytest.fail("the common params are not in the known order (KNOWN)"
                    "\n  known:      %s\n  our order:  %s\n  Nuke order: %s"
                    % (expected, " ".join(ours), " ".join(nuke)))
    assert inversion is None, (
        "%s comes before %s, but after it in %s\n"
        "  common, our order:  %s\n  common, Nuke order: %s\n"
        "  our params: %s\n  Nuke knobs: %s"
        % (inversion[0], inversion[1], node_class, " ".join(ours),
           " ".join(nuke), " ".join(params), " ".join(knobs)))


@pytest.mark.nuke
def test_common_names_used(renderer):
    """Every COMMON_NAMES entry maps a param of a plug-in to a knob."""
    unused = set(COMMON_NAMES)
    missing = []
    for plugin in COMPARED:
        try:
            params, knobs = _orders(renderer, plugin)
        except pytest.skip.Exception:  # the plug-in is not installed
            missing.append(plugin)
            continue
        keys = set(_key(k) for k in knobs)
        unused -= set(p for p in params if p in COMMON_NAMES
                      and p not in NAMES.get(plugin, {})
                      and _key(COMMON_NAMES[p]) in keys)
    if unused and missing:
        pytest.skip("partial install: %s may be used by %s"
                    % (" ".join(sorted(unused)), " ".join(missing)))
    assert not unused, ("COMMON_NAMES entries that match no param and "
                        "knob: %s" % " ".join(sorted(unused)))
