"""Functional cases: what Natron can do and hostDemo can't.

- A new node takes Premult and R, G, B, A from its first input, through the
  clip's instanceChanged that connectInput() sends as a user edit
  (https://github.com/NatronGitHub/openfx-misc/issues/462).
- Parametric params, which hostDemo does not have: the R, G, B, A checkboxes
  of ColorLookup and HueCorrect (issue 462).
"""

from natronlib import (CHANNEL_PLUGINS, CONSTANT, PREMULT_PLUGINS, STATISTICS, TOLERANCE, check,
                       check_rgba, connect, constant, create, ExpectedFailure, natron_bug_2286,
                       param, per_plugin, process_param, require_plugins, rgba_mean, set_curve,
                       UnexpectedPass)

# the saturation curve (dimension) of HueCorrect's "hue" param (x from 0 to 6)
HUE_CORRECT_SAT = 1


def premult_fresh(app, plugin_id, major):
    """A new node takes Premult from its first input: on for a premultiplied RGBA input (#462).

    The other side of regression premult_restored: the connection must still set it.
    """
    require_plugins(plugin_id, CONSTANT)
    node = create(app, plugin_id, major)
    check(not param(node, "premult").get(), "Premult is on by default")
    connect(node, constant(app, (0.5, 0.25, 0.125, 0.5)))
    check(param(node, "premult").get(),
          "Premult was not set on by a premultiplied RGBA input")


def channels_fresh(app, plugin_id, major):
    """A new node takes its channels from its first input: A only for an Alpha input (#462).

    The other side of regression channels_restored: the connection must still set them.
    A strict expected failure on a Natron older than
    https://github.com/NatronGitHub/Natron/pull/2320 (natron_bug_2286): there, the
    action of a first connection saw RGBA, and the plug-in ticked R, G, B and A.
    Only that result is the expected failure: any other is a failure.
    """
    require_plugins(plugin_id, CONSTANT)
    known = natron_bug_2286(app)
    node = create(app, plugin_id, major)
    connect(node, constant(app, (0.5, 0.25, 0.125, 0.5), "Alpha"))
    got = [process_param(node, c).get() for c in "RGBA"]
    expected = [False, False, False, True]
    if known and got == [True, True, True, True]:
        raise ExpectedFailure("%s: R, G, B, A are %s after connecting an Alpha input" % (known, got))
    if known and got == expected:
        raise UnexpectedPass(known)
    check(got == expected,
          "R, G, B, A are %s after connecting an Alpha input, expected %s" % (got, expected))


def color_lookup_channels(app):
    """ColorLookup with R only: G, B and A are the source's (#462).

    ColorLookup has no checkboxes of its own: it sets the channel-selector
    property (desc.setChannelSelector(ePixelComponentRGBA), ColorLookup.cpp), and
    Natron adds its own R, G, B, A checkboxes and copies the unchecked channels
    from the source (Engine/Node.cpp). So this checks that declaration and
    Natron's checkboxes. The master curve maps everything to 1 (alpha too: 1 is
    the source's alpha).
    """
    require_plugins("net.sf.openfx.ColorLookupPlugin", CONSTANT, STATISTICS)
    node = create(app, "net.sf.openfx.ColorLookupPlugin", 2)
    connect(node, constant(app, (0.2, 0.4, 0.6, 1.)))
    set_curve(param(node, "lookupTable"), 0, [(0., 1.), (1., 1.)])
    for c, on in zip("RGBA", (True, False, False, False)):
        process_param(node, c).set(on)
    check_rgba(rgba_mean(app, node), (1., 0.4, 0.6, 1.), "ColorLookup, R only")


def hue_correct_channels(app):
    """HueCorrect with R only: G and B are the source's, with a saturation curve at 0 (#462).

    As ColorLookup (color_lookup_channels), HueCorrect sets the channel-selector
    property (ePixelComponentRGB, HueCorrect.cpp), and the checkboxes are Natron's.
    """
    require_plugins("net.sf.openfx.HueCorrect", CONSTANT, STATISTICS)
    node = create(app, "net.sf.openfx.HueCorrect", 2)
    connect(node, constant(app, (0.2, 0.4, 0.6, 1.)))
    set_curve(param(node, "hue"), HUE_CORRECT_SAT, [(0., 0.), (6., 0.)])
    for c, on in zip("RGB", (True, False, False)):
        process_param(node, c).set(on)
    r, g, b, a = rgba_mean(app, node)
    check(abs(r - 0.2) > 0.01, "HueCorrect, R only: R is unchanged (%.6g)" % r)
    check_rgba((g, b, a), (0.4, 0.6, 1.), "HueCorrect, R only: G, B, A")


# case name -> (function, extra arguments after app)
CASES = dict(per_plugin([premult_fresh], PREMULT_PLUGINS),
             **per_plugin([channels_fresh], CHANNEL_PLUGINS))
CASES.update((f.__name__, (f, ())) for f in (color_lookup_channels, hue_correct_channels))
