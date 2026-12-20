"""Write menu_classes.txt: the node classes that the reference's menus create.

Run by the reference host, in its terminal mode, from this directory's
parent or anywhere (the list is written next to this script):

    nuke --nc --safe --nukex -t tests/nuke/menu_classes.py

It runs the toolbar set-up script that the reference ships in readable form
(nukescripts.toolbars.setup_toolbars, which its menu.py calls) with a
recording menu, then runs each item's command with node creation recorded
instead of done (nuke.createNode, nukescripts.createNodeLocal, nuke.tcl,
nuke.nodes.<Class>), so no node is created: a Non-Commercial session
allows only 10. A nuke.tcl call is recorded as its first word, which may
be a Tcl procedure rather than a class (add32p and remove32p, the 3:2
pulldown items): harmless, as no case renders those names. An item whose
command creates no node (Backdrop, Group, the Toolsets...) adds no class.

cases/__init__.py reads the list: every node class that a case renders on
the reference side must be one of them, or be in common.NOT_MENU_CLASSES
with its reason. Re-run this script when the reference host is upgraded,
and commit the new list with the cases it changes.
"""

import contextlib
import os
import sys

import nuke  # pylint: disable=import-error
import nukescripts  # pylint: disable=import-error
from nukescripts import toolbars  # pylint: disable=import-error

OUTPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "menu_classes.txt")

# The commands that open a dialog or need the interface, which a terminal
# session can't run (they abort it): UDIM import (Read nodes, which the Read
# item creates), Backdrop, Precomp, the "All plugins" Update, and the items
# that collapse the selection into a group.
GUI_COMMANDS = ("udim_import", "autoBackdrop", "precomp_selected",
                "update_plugin_menu", "collapseTo", "createLiveInput")


class _Anything(object):
    """A stand-in for a node, a knob or a panel: every use gives another."""

    def __getattr__(self, name):
        return _Anything()

    def __call__(self, *args, **kwargs):
        return _Anything()

    def __getitem__(self, key):
        return _Anything()

    def __iter__(self):
        return iter(())

    def __bool__(self):
        return False

    def __enter__(self):
        return self

    def __exit__(self, *args):
        return False


class _Panel(_Anything):
    """A dialog that the user accepts with its default values (Matrix...)."""

    def __init__(self, *args, **kwargs):
        self.values = {}

    def addSingleLineInput(self, name, value):  # pylint: disable=invalid-name
        self.values[name] = value

    def show(self):
        return 1

    def value(self, name):
        return self.values.get(name)


class _Menu(object):
    """Records addCommand(name, command) under its menu path."""

    def __init__(self, path, items):
        self.path = path
        self.items = items

    def addMenu(self, name, *args, **kwargs):  # pylint: disable=invalid-name
        del args, kwargs
        return _Menu(self.path + "/" + name, self.items)

    def addCommand(self, name, command=None, *args, **kwargs):  # pylint: disable=invalid-name
        del args, kwargs
        self.items.append((self.path + "/" + name, command))
        return _Anything()

    def __getattr__(self, name):
        return _Anything()


def menu_items():
    """The (menu path, command) of each item of the "Nodes" toolbar."""
    items = []
    toolbars.nuke.menu = lambda name: _Menu(name, items)
    # the Toolsets, node presets and Cattery submenus list user files
    for name in ("createToolsetsMenu", "createNodePresetsMenu",
                 "create_menu"):
        setattr(toolbars, name, lambda *args, **kwargs: None)
    toolbars.setup_toolbars()
    # the commands call the helpers of toolbars.py as nukescripts.<name>,
    # which nukescripts imports from it in an interface session only
    for name in dir(toolbars):
        if not name.startswith("_") and not hasattr(nukescripts, name):
            setattr(nukescripts, name, getattr(toolbars, name))
    return items


def created_classes(command):
    """The node classes that running a menu command creates."""
    created = []
    if command is None or (not callable(command)
                           and any(c in command for c in GUI_COMMANDS)):
        return created

    def create(node_class, *args, **kwargs):
        del args, kwargs
        created.append(node_class)
        return _Anything()

    class _Nodes(object):
        def __getattr__(self, node_class):
            return lambda *args, **kwargs: create(node_class)

    patches = {"createNode": create,
               # nuke.tcl("IBKGizmoV3") creates that gizmo
               "tcl": lambda script, *args: create(script.split()[0]),
               "nodes": _Nodes(),
               "lastHitGroup": contextlib.nullcontext,
               "Panel": _Panel,
               # the file browser of Read and DeepRead: one image file
               "getClipname": lambda *args, **kwargs: ["image.exr"],
               "selectedNode": _Anything,
               "selectedNodes": lambda *args: []}
    # nukescripts use nuke_internal, which the nuke module wraps
    targets = [(m, patches) for m in {id(m): m for m in (
        nuke, sys.modules.get("nuke_internal")) if m}.values()]
    targets.append((nukescripts, {"createNodeLocal": create}))
    saved = [(m, name, getattr(m, name)) for m, p in targets for name in p]
    for module, names in targets:
        for name, value in names.items():
            setattr(module, name, value)
    try:
        if callable(command):
            command()
        else:
            exec(command, {"nuke": nuke, "nukescripts": nukescripts})  # pylint: disable=exec-used
    except Exception as error:  # pylint: disable=broad-except
        # a command that needs a selection, a file or the interface: only
        # what it created before it stopped counts
        sys.stderr.write("menu_classes.py: %r: %s\n" % (command, error))
    finally:
        for module, name, value in saved:
            setattr(module, name, value)
    return created


def main():
    """Write OUTPUT: one line per class, with the menu items that create it."""
    by_class = {}
    for path, command in menu_items():
        for node_class in created_classes(command):
            by_class.setdefault(node_class, [])
            if path not in by_class[node_class]:
                by_class[node_class].append(path)
    with open(OUTPUT, "w", encoding="utf-8") as out:
        out.write("# The node classes that the reference host's menus create"
                  " (%s%s), one per line,\n# with the menu items that create"
                  " them. Generated by menu_classes.py: do not edit.\n"
                  % (nuke.NUKE_VERSION_STRING,
                     ", NukeX" if nuke.env["nukex"] else ""))
        for node_class in sorted(by_class):
            out.write("%s\t%s\n" % (node_class,
                                    "; ".join(by_class[node_class])))
    print("menu_classes.py: %d classes written to %s"
          % (len(by_class), OUTPUT))


if __name__ == "__main__":
    main()
