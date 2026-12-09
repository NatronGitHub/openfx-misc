"""Functional cases: what Natron can do and hostDemo can't.

- A new node takes Premult and R, G, B, A from its first input, through the
  clip's instanceChanged that connectInput() sends as a user edit
  (https://github.com/NatronGitHub/openfx-misc/issues/462).
- ColorLookup, HueCorrect and HueKeyer, which hostDemo cannot render (it has
  no parametric params): the R, G, B, A checkboxes of ColorLookup and the R, G,
  B checkboxes of HueCorrect (issue 462), and the curves of the three
  (https://github.com/NatronGitHub/openfx-misc/issues/317).
- Noise's Clip To over a Source whose region is not its format: hostDemo gives
  a file input its bounds as its format
  (https://github.com/NatronGitHub/openfx-misc/issues/566).
"""

from natronlib import (CHANNEL_PLUGINS, CONSTANT, PREMULT_PLUGINS, STATISTICS, TOLERANCE, check,
                       check_rgba, connect, constant, create, ExpectedFailure, natron_bug_2286,
                       param, per_plugin, process_param, require_plugins, rgba_mean, set_curve,
                       set_option, UnexpectedPass)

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
        raise ExpectedFailure("%s: R, G, B, A are %s after connecting an Alpha input"
                              % (known, got))
    if known and got == expected:
        raise UnexpectedPass(known)
    check(got == expected,
          "R, G, B, A are %s after connecting an Alpha input, expected %s" % (got, expected))


def color_lookup_channels(app):
    """ColorLookup with one of R, G, B, A checked: only that channel changes (#462).

    hostDemo has no parametric params, so it cannot render ColorLookup. The
    master curve maps everything to 0.5 (alpha too, with Master Curve on Alpha):
    the checked channel is 0.5, the others are the source's.
    """
    require_plugins("net.sf.openfx.ColorLookupPlugin", CONSTANT, STATISTICS)
    source = (0.2, 0.4, 0.6, 1.)
    node = create(app, "net.sf.openfx.ColorLookupPlugin", 2)
    connect(node, constant(app, source))
    set_curve(param(node, "lookupTable"), 0, [(0., 0.5), (1., 0.5)])
    param(node, "masterOnAlpha").set(True)
    for i, channel in enumerate("RGBA"):
        for c in "RGBA":
            process_param(node, c).set(c == channel)
        expected = tuple(0.5 if j == i else v for j, v in enumerate(source))
        check_rgba(rgba_mean(app, node), expected, "ColorLookup, %s only" % channel)


def hue_correct_channels(app):
    """HueCorrect with one of R, G, B checked: only that channel changes (#462).

    hostDemo cannot render HueCorrect either. A saturation curve at 0 gives a
    grey; with one channel checked, that channel is the grey's and the others
    are the source's. HueCorrect never changes alpha, so it has no A checkbox.
    """
    require_plugins("net.sf.openfx.HueCorrect", CONSTANT, STATISTICS)
    source = (0.1, 0.5, 0.9, 1.)
    node = create(app, "net.sf.openfx.HueCorrect", 2)
    connect(node, constant(app, source))
    set_curve(param(node, "hue"), HUE_CORRECT_SAT, [(0., 0.), (6., 0.)])
    grey = rgba_mean(app, node)
    for i, channel in enumerate("RGB"):
        check(abs(grey[i] - source[i]) > 0.01,
              "HueCorrect sat 0 left %s unchanged (%.6g)" % (channel, grey[i]))
    for i, channel in enumerate("RGB"):
        for c in "RGB":
            process_param(node, c).set(c == channel)
        expected = tuple(grey[i] if j == i else v for j, v in enumerate(source))
        check_rgba(rgba_mean(app, node), expected, "HueCorrect, %s only" % channel)


# case name -> (function, extra arguments after app)
CASES = dict(per_plugin([premult_fresh], PREMULT_PLUGINS),
             **per_plugin([channels_fresh], CHANNEL_PLUGINS))
CASES.update((f.__name__, (f, ())) for f in (color_lookup_channels, hue_correct_channels))


# ---------------------------------------------------------------------------
# The curves (#317): hostDemo has no parametric params, so they were checked by hand.

# the amount and saturation threshold curves of HueKeyer's "hue" param (x from 0 to 6)
HUE_KEYER_AMOUNT, HUE_KEYER_SAT_THRESHOLD = 0, 1


def color_lookup_master(app):
    """ColorLookup: a linear master curve from (0, 0) to (1, 0.5) halves R, G and B (#317).

    With Master Curve on Alpha (on by default in version 2), alpha is halved too.
    """
    require_plugins("net.sf.openfx.ColorLookupPlugin", CONSTANT, STATISTICS)
    node = create(app, "net.sf.openfx.ColorLookupPlugin", 2)
    connect(node, constant(app, (0.2, 0.4, 0.6, 1.)))
    set_curve(param(node, "lookupTable"), 0, [(0., 0.), (1., 0.5)])
    param(node, "masterOnAlpha").set(False)
    check_rgba(rgba_mean(app, node), (0.1, 0.2, 0.3, 1.), "ColorLookup master 0.5x")
    # alpha 0.5; the premultiplied input is unpremultiplied and premultiplied again
    # (Premult follows the input), by the new alpha: 0.05, 0.1, 0.15
    param(node, "masterOnAlpha").set(True)
    check_rgba(rgba_mean(app, node), (0.05, 0.1, 0.15, 0.5),
               "ColorLookup master 0.5x, Master Curve on Alpha")


def hue_correct_saturation(app):
    """HueCorrect: a saturation curve at 0 for every hue gives a grey, R = G = B (#317)."""
    require_plugins("net.sf.openfx.HueCorrect", CONSTANT, STATISTICS)
    node = create(app, "net.sf.openfx.HueCorrect", 2)
    connect(node, constant(app, (0.2, 0.4, 0.6, 1.)))
    set_curve(param(node, "hue"), HUE_CORRECT_SAT, [(0., 0.), (6., 0.)])
    r, g, b, a = rgba_mean(app, node)
    check(abs(r - g) <= TOLERANCE and abs(g - b) <= TOLERANCE and 0.2 < g < 0.6,
          "HueCorrect sat 0: %.6g, %.6g, %.6g, expected a grey between 0.2 and 0.6" % (r, g, b))
    check(abs(a - 1.) <= TOLERANCE, "HueCorrect changed alpha: %.6g" % a)


def hue_keyer_amount(app):
    """HueKeyer: the output alpha is 1 - the amount curve at the input's hue (#317).

    With the saturation threshold curve at 0, every saturated colour gets the
    whole amount: 1 keys it out (alpha 0), 0 keeps it (alpha 1).
    """
    require_plugins("net.sf.openfx.HueKeyer", CONSTANT, STATISTICS)
    node = create(app, "net.sf.openfx.HueKeyer", 2)
    connect(node, constant(app, (0.2, 0.4, 0.6, 1.)))
    hue = param(node, "hue")
    set_curve(hue, HUE_KEYER_SAT_THRESHOLD, [(0., 0.), (6., 0.)])
    set_curve(hue, HUE_KEYER_AMOUNT, [(0., 1.), (6., 1.)])
    check_rgba(rgba_mean(app, node), (0.2, 0.4, 0.6, 0.), "HueKeyer amount 1")
    set_curve(hue, HUE_KEYER_AMOUNT, [(0., 0.), (6., 0.)])
    check_rgba(rgba_mean(app, node), (0.2, 0.4, 0.6, 1.), "HueKeyer amount 0")


def noise_clip_to(app):
    """Noise's Clip To over a Source whose region is not its format (#566).

    hostDemo gives a file input its bounds as its format, so only a host can
    tell BBox (Source's region), Format (Source's format), Union and Intersect
    (of the two) apart; None is Union. The Source is a Constant with Extent
    Size, from (-50, 100) to (150, 300), partly outside its format.
    """
    require_plugins("net.sf.openfx.NoisePlugin", CONSTANT)
    source = constant(app, (0.2, 0.4, 0.6, 0.8))
    set_option(source, "extent", "size")  # (the option ids)
    param(source, "bottomLeft").set(-50., 100.)
    param(source, "size").set(200., 200.)
    node = create(app, "net.sf.openfx.NoisePlugin", 1)
    connect(node, source)
    fmt = source.getOutputFormat()  # in pixels: the default project format has a PAR of 1
    fmt = (fmt.x1, fmt.y1, fmt.x2, fmt.y2)
    box = (-50., 100., 150., 300.)
    union = (min(fmt[0], box[0]), min(fmt[1], box[1]), max(fmt[2], box[2]), max(fmt[3], box[3]))
    inter = (max(fmt[0], box[0]), max(fmt[1], box[1]), min(fmt[2], box[2]), min(fmt[3], box[3]))
    for label, expected in (("bbox", box), ("format", fmt), ("union", union),
                            ("intersect", inter), ("none", union)):
        set_option(node, "cliptype", label)
        rod = node.getRegionOfDefinition(1., 0)
        got = (rod.x1, rod.y1, rod.x2, rod.y2)
        check(all(abs(g - e) < 1e-6 for g, e in zip(got, expected)),
              "Clip To %s: RoD %s, expected %s" % (label, got, expected))


CASES.update((f.__name__, (f, ())) for f in (color_lookup_master, hue_correct_saturation,
                                             hue_keyer_amount, noise_clip_to))
