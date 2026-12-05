"""Regression cases: params restored from a project, then the Source clip connected.

Some hosts connect the clips after restoring a project's params, and report the
connection as a user edit: Quantize, PLogLin, Log2Lin, Clamp and ClipTest then
overwrote the restored Premult or R, G, B, A
(https://github.com/NatronGitHub/openfx-misc/issues/460). hostDemo cannot
reproduce that order. In Natron, Python param.set() changes a value as a project
load restores it (not as a user edit), and connectInput() then sends the clip's
instanceChanged as a user edit.
"""

from natronlib import (CHANNEL_PLUGINS, CONSTANT, PREMULT_PLUGINS, check, connect, constant,
                       create, param, per_plugin, process_param, require_plugins)


def premult_restored(app, plugin_id, major):
    """A restored Premult (off, edited by the user) stays off when Source is connected (#460).

    The premultiplied Constant would set it on (functional premult_fresh).
    """
    require_plugins(plugin_id, CONSTANT)
    node = create(app, plugin_id, major)
    # the values of a saved project: the user unticked Premult
    param(node, "premult").set(False)
    param(node, "premultChanged").set(True)
    connect(node, constant(app, (0.5, 0.25, 0.125, 0.5)))
    check(not param(node, "premult").get(),
          "Premult was set by the connection, although premultChanged is on")


def channels_restored(app, plugin_id, major):
    """Restored channels (R off, edited by the user) stay when Source is connected (#460).

    An RGBA input would tick R, G, B and A (functional channels_fresh).
    """
    require_plugins(plugin_id, CONSTANT)
    node = create(app, plugin_id, major)
    process_param(node, "R").set(False)
    param(node, "processChanged").set(True)
    restored = [process_param(node, c).get() for c in "RGBA"]
    connect(node, constant(app, (0.5, 0.25, 0.125, 1.)))
    got = [process_param(node, c).get() for c in "RGBA"]
    check(got == restored,
          "R, G, B, A are %s after the connection, expected the restored %s" % (got, restored))


# case name -> (function, extra arguments after app)
CASES = dict(per_plugin([premult_restored], PREMULT_PLUGINS),
             **per_plugin([channels_restored], CHANNEL_PLUGINS))
