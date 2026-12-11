"""Functional cases: what Natron can do and hostDemo can't.

- A new node takes Premult and R, G, B, A from its first input, through the
  clip's instanceChanged that connectInput() sends as a user edit
  (https://github.com/NatronGitHub/openfx-misc/issues/462).
- ColorLookup, HueCorrect and HueKeyer, which smoketest and rendertest do not
  render (hostDemo has parametric params only with --parametric, #569): the
  R, G, B, A checkboxes of ColorLookup and the R, G, B checkboxes of
  HueCorrect (issue 462), and the curves of the three
  (https://github.com/NatronGitHub/openfx-misc/issues/317).
- Retime 2, Timing set to Input frame: an Input frame that was never set is
  keyed to the identity over the input frame range (the project's for a
  one-frame or disconnected input), and one already set is kept
  (https://github.com/NatronGitHub/openfx-misc/issues/598).
- CopyOFX with the layers of its inputs (hostDemo's multiplane host has only
  the hard-coded layers, and renders the color layer), Inject, and the mask
  channel that Natron's channel selector of the Mask input picks.
- HueShiftOFX: Inject (from the Mask input, from Mask From Input, and
  without a mask), and Mask From Input by a channel of another layer.
"""

from natronlib import (CHANNEL_PLUGINS, CONSTANT, LAYER_RENAME, PREMULT_PLUGINS, SHUFFLE,
                       STATISTICS, TOLERANCE, check, check_rgba, connect, constant, create,
                       ExpectedFailure, layer_source, natron_bug_2286, param, per_plugin,
                       process_param, require_plugins, rgba_mean, set_curve, set_option,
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
        raise ExpectedFailure("%s: R, G, B, A are %s after connecting an Alpha input"
                              % (known, got))
    if known and got == expected:
        raise UnexpectedPass(known)
    check(got == expected,
          "R, G, B, A are %s after connecting an Alpha input, expected %s" % (got, expected))


def color_lookup_channels(app):
    """ColorLookup with one of R, G, B, A checked: only that channel changes (#462).

    smoketest and rendertest do not render ColorLookup (hostDemo has parametric
    params only with --parametric, #569). The master curve maps everything to
    0.5 (alpha too, with Master Curve on Alpha): the checked channel is 0.5, the
    others are the source's.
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
# The curves (#317): smoketest and rendertest do not render them (hostDemo has
# parametric params only with --parametric, #569), so they were checked by hand.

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


CASES.update((f.__name__, (f, ())) for f in (color_lookup_master, hue_correct_saturation,
                                             hue_keyer_amount))


# CopyOFX on a host with the multiplane suites and dynamic choices (Natron): the
# layers of the inputs, which hostDemo cannot give.
COPY = "net.sf.openfx.CopyPlugin"
# the option of the red channel of the color layer
COLOR_R = "uk.co.thefoundry.OfxImagePlaneColour.R"
# the inputs of CopyOFX (in the order of their definition: B, A, then the mask)
COPY_B, COPY_A, COPY_MASK = 0, 1, 2
COPY_B_RGBA = (0.5, 0.6, 0.7, 0.8)


def _depth_source(app):
    """An image whose color is 1 and whose "depth" layer is 0.25, 0.5, 0.75, 1."""
    return layer_source(app, "depth", (0.25, 0.5, 0.75, 1.))


def _copy_sources(app, depth=True):
    """CopyOFX on B (COPY_B_RGBA) and A: _depth_source(), or a Constant of 0.1, 0.2, 0.3, 0.4."""
    require_plugins(COPY, SHUFFLE, LAYER_RENAME, CONSTANT, STATISTICS)
    source = _depth_source(app) if depth else constant(app, (0.1, 0.2, 0.3, 0.4))
    node = create(app, COPY, 1)
    check(node.connectInput(COPY_B, constant(app, COPY_B_RGBA)), "cannot connect B")
    check(node.connectInput(COPY_A, source), "cannot connect A")
    return node


def _layer_mean(app, node, channel):
    """The mean of a channel of node's output ("layer.channel", the option name), by a Shuffle into R."""
    shuffle = create(app, SHUFFLE, 4)
    check(shuffle.connectInput(0, node), "cannot connect the Shuffle")
    set_option(shuffle, "outputR", "B." + channel)
    return rgba_mean(app, shuffle)[0]


def copy_layer_into_alpha(app):
    """CopyOFX: a channel of another layer of A (depth.R) into the alpha."""
    node = _copy_sources(app)
    set_option(node, "from0", "depth.R")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA[:3] + (0.25,), "depth.R into alpha")


def copy_layer_copy_layer(app):
    """CopyOFX: Layer Copy Layer copies a whole layer of A (depth) into the output."""
    node = _copy_sources(app)
    set_option(node, "to0", "0")
    set_option(node, "layerCopyLayer", "depth")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA, "the color layer")
    got = _layer_mean(app, node, "depth.R")
    check(abs(got - 0.25) <= TOLERANCE, "depth.R is %.6g, expected 0.25" % got)


def copy_into_layer(app):
    """CopyOFX: A's red into a channel of another layer of B (depth.R)."""
    first = _copy_sources(app)
    set_option(first, "to0", "0")
    set_option(first, "layerCopyLayer", "depth")
    node = create(app, COPY, 1)
    check(node.connectInput(COPY_B, first), "cannot connect B")
    check(node.connectInput(COPY_A, constant(app, (0.9, 0.1, 0.1, 1.))), "cannot connect A")
    set_option(node, "from0", COLOR_R)
    set_option(node, "to0", "depth.R")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA, "the color layer")
    got = _layer_mean(app, node, "depth.R")
    check(abs(got - 0.9) <= TOLERANCE, "depth.R is %.6g, expected 0.9" % got)


def copy_inject(app):
    """CopyOFX: Inject writes the mask, as it is, into mask.a (with Invert Mask too)."""
    node = _copy_sources(app, depth=False)
    check(node.connectInput(COPY_MASK, constant(app, (0.3, 0.3, 0.3, 0.3))), "cannot connect the mask")
    param(node, "inject").set(True)
    param(node, "maskInvert").set(True)
    got = _layer_mean(app, node, "mask.a")
    check(abs(got - 0.3) <= TOLERANCE, "mask.a is %.6g, expected 0.3" % got)


def copy_mask_channel(app):
    """CopyOFX: the host's channel selector of the Mask input picks the mask channel.

    The mask's alpha is 0 and its red 1: with the alpha (the default), the output is B;
    with the red, A's alpha is copied.
    """
    node = _copy_sources(app, depth=False)
    check(node.connectInput(COPY_MASK, constant(app, (1., 0., 0., 0.))), "cannot connect the mask")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA, "the mask's alpha")
    selector = [p.getScriptName() for p in node.getParams() if p.getScriptName().startswith("maskChannel_")]
    check(selector, "no mask channel selector in %s" % [p.getScriptName() for p in node.getParams()])
    options = [str(o) for o in param(node, selector[0]).getOptions()]
    red = [o for o in options if o.endswith(".R")]
    check(red, "no red channel in the mask channel options %s" % options)
    set_option(node, selector[0], red[0])
    # Before https://github.com/NatronGitHub/Natron/pull/2293 (ca9fb5013e, 2026-12-02, Natron
    # issue 2285), the first choice in the mask channel menu of a connected mask input went
    # back to the alpha: the selector then reads alpha again, and the output is B.
    chosen = options[param(node, selector[0]).get()]
    rgba = rgba_mean(app, node)
    if chosen != red[0]:
        check_rgba(rgba, COPY_B_RGBA, "the mask's alpha, the choice of %s lost" % red[0])
        raise ExpectedFailure("this Natron loses the first choice in the mask channel menu (%s, not %s; "
                              "fixed by https://github.com/NatronGitHub/Natron/pull/2293)" % (chosen, red[0]))
    check_rgba(rgba, COPY_B_RGBA[:3] + (0.4,), "the mask's red")


def copy_defaults_a_later(app):
    """CopyOFX: with A disconnected the output is B; A connected later gets its alpha copied.

    The Copy menus are rebuilt from A's layers when it connects: the default (A's alpha
    into the output alpha) must stay.
    """
    require_plugins(COPY, CONSTANT, STATISTICS)
    node = create(app, COPY, 1)
    check(node.connectInput(COPY_B, constant(app, COPY_B_RGBA)), "cannot connect B")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA, "A disconnected")
    check(node.connectInput(COPY_A, constant(app, (0.1, 0.2, 0.3, 0.4))), "cannot connect A")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA[:3] + (0.4,), "A connected")


def copy_unpremult_layer(app):
    """CopyOFX: (Un)premult by a channel of another layer of B (depth.R, 0.25)."""
    require_plugins(COPY, SHUFFLE, LAYER_RENAME, CONSTANT, STATISTICS)
    node = create(app, COPY, 1)
    check(node.connectInput(COPY_B, _depth_source(app)), "cannot connect B")
    check(node.connectInput(COPY_A, constant(app, (0.1, 0.2, 0.3, 0.4))), "cannot connect A")
    set_option(node, "to0", "0")
    set_option(node, "layerCopy", "rgb")
    set_option(node, "unpremult", "depth.R")
    check_rgba(rgba_mean(app, node), (0.025, 0.05, 0.075, 1.), "RGB unpremultiplied by depth.R")


def copy_mask_from_b_layer(app):
    """CopyOFX: Mask From B by a channel of another layer of B (depth.R, 0.25)."""
    require_plugins(COPY, SHUFFLE, LAYER_RENAME, CONSTANT, STATISTICS)
    node = create(app, COPY, 1)
    check(node.connectInput(COPY_B, _depth_source(app)), "cannot connect B")
    check(node.connectInput(COPY_A, constant(app, (0.2, 0.2, 0.2, 0.2))), "cannot connect A")
    set_option(node, "to0", "0")
    set_option(node, "layerCopy", "rgba")
    set_option(node, "maskChannelInput", "depth.R")
    # 0.25 of A (0.2) and 0.75 of B (1)
    check_rgba(rgba_mean(app, node), (0.8, 0.8, 0.8, 0.8), "the mask depth.R")


def copy_layer_missing_in_a(app):
    """CopyOFX: a Copy channel of a layer that A no longer has fails the render.

    The output is then black (the render fails with "Missing input channel"), not B with
    A's alpha.
    """
    node = _copy_sources(app)
    set_option(node, "from0", "depth.R")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA[:3] + (0.25,), "depth.R into alpha")
    node.disconnectInput(COPY_A)
    check(node.connectInput(COPY_A, constant(app, (0.1, 0.2, 0.3, 0.4))), "cannot reconnect A")
    check_rgba(rgba_mean(app, node), (0., 0., 0., 0.), "A without depth")


def copy_inject_no_mask(app):
    """CopyOFX: without a mask, Inject writes nothing.

    B has a mask.a of 0.3 (a first CopyOFX that injects a mask). With Inject on and no
    Mask input, mask.a passes through, and a To of mask.a gets A's red (0.9).
    """
    first = _copy_sources(app, depth=False)
    check(first.connectInput(COPY_MASK, constant(app, (0.3, 0.3, 0.3, 0.3))), "cannot connect the mask")
    param(first, "inject").set(True)
    node = create(app, COPY, 1)
    check(node.connectInput(COPY_B, first), "cannot connect B")
    check(node.connectInput(COPY_A, constant(app, (0.9, 0.1, 0.1, 1.))), "cannot connect A")
    param(node, "inject").set(True)
    got = _layer_mean(app, node, "mask.a")
    check(abs(got - 0.3) <= TOLERANCE, "mask.a is %.6g, expected B's 0.3" % got)
    set_option(node, "from0", COLOR_R)
    set_option(node, "to0", "mask.a")
    got = _layer_mean(app, node, "mask.a")
    check(abs(got - 0.9) <= TOLERANCE, "mask.a is %.6g, expected A's red 0.9" % got)


def copy_to_layer_missing_in_b(app):
    """CopyOFX: a To channel of a layer that B no longer has copies nothing.

    The output is then B, with no new layer, rather than a one-channel layer. Passing B
    through is a host limit: Natron can't yet create a layer from a plug-in's To menu.
    """
    require_plugins(COPY, SHUFFLE, LAYER_RENAME, CONSTANT, STATISTICS)
    node = create(app, COPY, 1)
    check(node.connectInput(COPY_B, _depth_source(app)), "cannot connect B")
    check(node.connectInput(COPY_A, constant(app, (0.1, 0.2, 0.3, 0.4))), "cannot connect A")
    set_option(node, "from0", COLOR_R)
    set_option(node, "to0", "depth.R")
    got = _layer_mean(app, node, "depth.R")
    check(abs(got - 0.1) <= TOLERANCE, "depth.R is %.6g, expected A's red 0.1" % got)
    node.disconnectInput(COPY_B)
    check(node.connectInput(COPY_B, constant(app, COPY_B_RGBA)), "cannot reconnect B")
    check_rgba(rgba_mean(app, node), COPY_B_RGBA, "B without depth")
    shuffle = create(app, SHUFFLE, 4)
    check(shuffle.connectInput(0, node), "cannot connect the Shuffle")
    options = [str(o) for o in param(shuffle, "outputR").getOptions()]
    check(not [o for o in options if "depth" in o], "the output has a depth layer: %s" % options)


CASES.update((f.__name__, (f, ())) for f in (copy_defaults_a_later, copy_layer_into_alpha,
                                             copy_layer_copy_layer, copy_into_layer, copy_inject,
                                             copy_mask_channel, copy_unpremult_layer,
                                             copy_mask_from_b_layer, copy_layer_missing_in_a,
                                             copy_inject_no_mask, copy_to_layer_missing_in_b))


HUE_SHIFT = "net.sf.openfx.HueShift"
# the inputs of HueShiftOFX: the source, then the mask
HUE_SHIFT_SOURCE, HUE_SHIFT_MASK = 0, 1


def _hue_shift(app, rgba=(0.5, 0.25, 0.125, 1.)):
    """HueShiftOFX on a Constant source."""
    require_plugins(HUE_SHIFT, SHUFFLE, CONSTANT, STATISTICS)
    node = create(app, HUE_SHIFT, 1)
    check(node.connectInput(HUE_SHIFT_SOURCE, constant(app, rgba)), "cannot connect the source")
    return node


def hue_shift_inject(app):
    """HueShiftOFX: Inject writes the mask of the Mask input, as it is, into mask.a (with Invert Mask too)."""
    node = _hue_shift(app)
    check(node.connectInput(HUE_SHIFT_MASK, constant(app, (0.3, 0.3, 0.3, 0.3))), "cannot connect the mask")
    param(node, "inject").set(True)
    param(node, "maskInvert").set(True)
    got = _layer_mean(app, node, "mask.a")
    check(abs(got - 0.3) <= TOLERANCE, "mask.a is %.6g, expected 0.3" % got)


def hue_shift_inject_from_input(app):
    """HueShiftOFX: Inject writes the Mask From Input channel, unclamped, into mask.a."""
    node = _hue_shift(app, (1.5, 0.25, 0.125, 1.))
    set_option(node, "maskChannelInput", COLOR_R)
    param(node, "inject").set(True)
    got = _layer_mean(app, node, "mask.a")
    check(abs(got - 1.5) <= TOLERANCE, "mask.a is %.6g, expected the source's red 1.5" % got)


def hue_shift_inject_no_mask(app):
    """HueShiftOFX: without a mask, Inject writes nothing: the source's mask.a passes through."""
    first = _hue_shift(app)
    check(first.connectInput(HUE_SHIFT_MASK, constant(app, (0.3, 0.3, 0.3, 0.3))), "cannot connect the mask")
    param(first, "inject").set(True)
    node = create(app, HUE_SHIFT, 1)
    check(node.connectInput(HUE_SHIFT_SOURCE, first), "cannot connect the source")
    param(node, "inject").set(True)
    got = _layer_mean(app, node, "mask.a")
    check(abs(got - 0.3) <= TOLERANCE, "mask.a is %.6g, expected the source's 0.3" % got)


def hue_shift_mask_from_input_layer(app):
    """HueShiftOFX: Mask From Input by a channel of another layer of the input (depth.R, 0.25).

    The color is 1 and Brightness 0.5: the output is 0.25 of 0.5 and 0.75 of 1.
    """
    require_plugins(HUE_SHIFT, SHUFFLE, LAYER_RENAME, CONSTANT, STATISTICS)
    node = create(app, HUE_SHIFT, 1)
    check(node.connectInput(HUE_SHIFT_SOURCE, _depth_source(app)), "cannot connect the source")
    param(node, "brightness").set(0.5)
    set_option(node, "maskChannelInput", "depth.R")
    check_rgba(rgba_mean(app, node), (0.875, 0.875, 0.875, 1.), "the mask depth.R")


CASES.update((f.__name__, (f, ())) for f in (hue_shift_inject, hue_shift_inject_from_input,
                                             hue_shift_inject_no_mask, hue_shift_mask_from_input_layer))


RETIME = "net.sf.openfx.Retime"


def _key_times(p):
    """The key times of the first dimension of the animated param p."""
    times = []
    for i in range(p.getNumKeys(0)):
        got = p.getKeyTime(i, 0)  # (found, time)
        check(got[0], "no key %d" % i)
        times.append(got[1])
    return times


def retime_input_frame_keys(app, input_range):
    """Retime 2: setting Timing to Input frame keys Input frame to the identity (#598).

    As the node of the reference's menu does, the keys are at the first and last frames of the
    input, or of the project if the input has a single frame or is disconnected.

    Args:
        app: the Natron app.
        input_range: the frame range of the Constant input, or None for no input.
    """
    require_plugins(RETIME, CONSTANT)
    node = create(app, RETIME, 2)
    if input_range is not None:
        source = constant(app, (0.5, 0.25, 0.125, 1.))
        param(source, "frameRange").set(*input_range)
        connect(node, source)
    if input_range is not None and input_range[1] > input_range[0]:
        first, last = input_range
    else:
        project = app.getProjectParam("frameRange")
        first, last = project.getValue(0), project.getValue(1)
    lookup = param(node, "lookup")
    check(lookup.getNumKeys(0) == 0, "Input frame has keys before Timing is set")
    set_option(node, "timing", "frame")  # Input frame
    times = _key_times(lookup)
    check(times == [first, last], "Input frame keys at %s, expected %s" % (times, [first, last]))
    # a quarter of the way too: an ease-in/ease-out curve also gives the middle
    for t in (first, first + (last - first) / 4., (first + last) / 2., last):
        got = lookup.getValueAtTime(t, 0)
        check(abs(got - t) <= TOLERANCE, "Input frame at %g is %g, expected %g" % (t, got, t))


def retime_input_frame_kept(app):
    """Retime 2: an Input frame already set (7) is kept when Timing is set to Input frame (#598)."""
    require_plugins(RETIME, CONSTANT)
    node = create(app, RETIME, 2)
    source = constant(app, (0.5, 0.25, 0.125, 1.))
    param(source, "frameRange").set(5, 15)
    connect(node, source)
    lookup = param(node, "lookup")
    lookup.set(7.)
    set_option(node, "timing", "frame")  # Input frame
    check(lookup.getNumKeys(0) == 0, "Input frame got keys at %s" % _key_times(lookup))
    got = lookup.getValue(0)
    check(got == 7., "Input frame is %g, expected 7" % got)


CASES.update(("retime_input_frame_keys/" + name, (retime_input_frame_keys, (input_range,)))
             for name, input_range in (("input_5_15", (5, 15)), ("one_frame", (7, 7)),
                                       ("no_input", None)))
CASES["retime_input_frame_kept"] = (retime_input_frame_kept, ())
