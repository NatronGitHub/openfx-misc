"""The cases and input images of the compatibility tests (harness.py).

One module per plug-in, <Plugin>.py, with the shared images, helpers and
constants in common.py, whose docstring gives the format of IMAGES and of
the cases. <Plugin> is the name of the plug-in in the test ids
(plugin_name): the last part of its identifier, without a final "Plugin",
with a "CImg" prefix moved to the end, and with a capital first letter
(net.sf.openfx.MergePlugin: Merge.py, net.sf.cimg.CImgBlur: BlurCImg.py).
Each plug-in module defines:
- CASES: its cases, in their order (the tests of a plug-in keep it);
- OTHER_PLUGINS (optional): the other plug-ins whose cases it makes, in a
  loop over several plug-ins (each other case belongs in its own module);
- KNOWN (optional): its known differences, issue -> [(case name, twin)]
  (see common.py);
- ISSUES (optional): the titles of the issues that only it uses (those of
  the issues of several plug-ins are in common.py);
- PARAM_EXCLUDED, PARAM_NAMES, PARAM_KNOWN (optional): its entries in the
  tables of test_param_order.py.
A module adds its own images to common.IMAGES. Every image gets a
self-test, a "noop" case of NoOp.py, added once every module has added its
images (see self_tests in NoOp.py); collection stops at an image that has
none.

This package gathers them: CASES (every case, each known difference followed
by its passing twins), TWIN_OF (twin name -> its case's name), ISSUES, and
the names of common.py (WIDTH, IMAGES...). A twin whose keys only change
how the renders are compared (_COMPARE_KEYS) has its case's name in
"renders": it reuses the renders of its case (see harness.SharedRenders).
The modules are found by name, and gathered in the C order of their names:
adding a plug-in adds a module and edits no shared file.
"""

import importlib
import math
import os
import pkgutil
import re

from cases import common

# The names of common.py (WIDTH, HEIGHT, PAR, IMAGES, Script, case...).
globals().update((_k, _v) for _k, _v in vars(common).items()
                 if not _k.startswith("_"))


def plugin_name(identifier):
    """The short name of a plug-in, for test ids and module names.

    It is the last part of the OFX identifier, without "Plugin" and with
    "CImg" at the end (e.g. Merge, BlurCImg).
    """
    plugin = identifier.split(".")[-1]
    plugin = re.sub(r"Plugin$", "", plugin)
    if plugin.startswith("CImg"):
        plugin = plugin[len("CImg"):] + "CImg"
    return plugin[0].upper() + plugin[1:]


ISSUES = dict(common.ISSUES)

# The plug-in modules: name -> module (every module but common).
MODULES = {}
for _info in sorted(pkgutil.iter_modules(__path__), key=lambda m: m.name):
    if _info.name == "common":
        continue
    if not _info.name[:1].isupper():
        raise ValueError("cases/%s.py: a module of cases is named as its "
                         "plug-in (<Plugin>.py)" % _info.name)
    MODULES[_info.name] = importlib.import_module("cases." + _info.name)

# The self-tests of every image, the plug-in modules' included, first in the
# cases of NoOp; an image that no NoOp case takes as its input stops here.
MODULES["NoOp"].CASES[:0] = MODULES["NoOp"].self_tests(common.IMAGES)
_MISSING = MODULES["NoOp"].missing_self_tests(common.IMAGES,
                                             MODULES["NoOp"].CASES)
if _MISSING:
    raise ValueError("no NoOp case takes these images as its input (see "
                     "self_tests in NoOp.py): %s" % ", ".join(_MISSING))

# The OFX identifier of the plug-in of each module.
PLUGINS = {}
CASES = []
KNOWN = {}
for _name, _module in MODULES.items():
    _others = getattr(_module, "OTHER_PLUGINS", ())
    for _c in _module.CASES:
        _plugin = plugin_name(_c["ofx"][0])
        if _plugin == _name:
            PLUGINS.setdefault(_name, _c["ofx"][0])
        elif _plugin not in _others:
            raise ValueError("cases/%s.py: case %r is of %s (cases/%s.py)"
                             % (_name, _c["name"], _plugin, _plugin))
    if _name not in PLUGINS:
        raise ValueError("cases/%s.py: no case of %s" % (_name, _name))
    CASES += _module.CASES
    for _known, _entries in getattr(_module, "KNOWN", {}).items():
        KNOWN.setdefault(_known, []).extend(_entries)
    for _issue, _title in getattr(_module, "ISSUES", {}).items():
        if ISSUES.setdefault(_issue, _title) != _title:
            raise ValueError("cases/%s.py: issue %d has another title in "
                             "another module" % (_name, _issue))


def table(name):
    """A test_param_order.py table: plug-in identifier -> the value of the
    module-level name (e.g. PARAM_NAMES) of each module that defines it."""
    return {PLUGINS[m]: getattr(module, name)
            for m, module in MODULES.items() if hasattr(module, name)}


def menu_classes(path=os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                     os.pardir, "menu_classes.txt")):
    """The node classes that the reference's menus create (menu_classes.txt,
    written by menu_classes.py in the reference host)."""
    with open(path, encoding="utf-8") as lines:
        return {line.split("\t")[0] for line in lines
                if line.strip() and not line.startswith("#")}


# Every case renders a node class that the reference's menus create, or one
# that common.NOT_MENU_CLASSES allows for its module; and each of those is
# needed.
MENU_CLASSES = menu_classes()
_USED = set()
_NOT_MENU = {}
for _name, _module in MODULES.items():
    for _c in _module.CASES:
        _class = _c["nuke"][0]
        if _class in MENU_CLASSES:
            continue
        if common.NOT_MENU_CLASSES.get(_class, (None,))[0] == _name:
            _USED.add(_class)
        else:
            _NOT_MENU.setdefault((_name, _class), _c["name"])
if _NOT_MENU:
    raise ValueError("cases that render a class that the reference's menus "
                     "do not create (menu_classes.txt): test the class that "
                     "the menu creates, or add it to common.NOT_MENU_CLASSES "
                     "for its module, with its reason: %s" % "; ".join(
                         "cases/%s.py: %s (case %r...)" % (m, k, n)
                         for (m, k), n in sorted(_NOT_MENU.items())))
_IN_MENU = sorted(set(common.NOT_MENU_CLASSES) & MENU_CLASSES)
if _IN_MENU:
    raise ValueError("common.NOT_MENU_CLASSES: the menu creates %s"
                     % ", ".join(_IN_MENU))
_UNUSED = sorted(set(common.NOT_MENU_CLASSES) - MENU_CLASSES - _USED)
if _UNUSED:
    raise ValueError("common.NOT_MENU_CLASSES: no case of its module renders "
                     "%s" % ", ".join(_UNUSED))

# The cases of two modules can't have the same name (the test ids).
_SEEN = set()
for _c in CASES:
    if _c["name"] in _SEEN:
        raise ValueError("two cases named %r" % _c["name"])
    _SEEN.add(_c["name"])
_BY_NAME = {_c["name"]: _c for _c in CASES}
for _known, _entries in KNOWN.items():
    for _name, _twin in _entries:
        if _name not in _BY_NAME or _BY_NAME[_name]["known"] is not None:
            raise ValueError("KNOWN: no case %r, or it already has a known "
                             "issue" % _name)
        _BY_NAME[_name].update(known=_known, twin=_twin)
_MISSING = object()
# The keys that only change how the renders are compared: a twin that has no
# other key renders what its case renders.
_COMPARE_KEYS = {"tolerance", "outliers", "outlier_tolerance",
                 "nuke_inf_finite", "stats_tolerance", "quality"}
_TWIN_KEYS = _COMPARE_KEYS | {"frames", "ofx_times", "region"}


def _check_twin(c, twin):
    """Raises ValueError unless twin (a dict) bounds the known case c.

    A twin is never stricter than its case and loosens one thing at
    least. The twin of a "stats" case bounds each statistic on its own
    ("stats_tolerance"), not all of them at once ("tolerance").
    """
    tolerance = twin.get("tolerance", c["tolerance"])
    outliers = twin.get("outliers", 0)
    bound = twin.get("outlier_tolerance", math.nan)
    stats = twin.get("stats_tolerance", {})
    if c.get("compare") == "stats":
        wrong_kind = "tolerance" in twin or not stats
    else:
        wrong_kind = "stats_tolerance" in twin
    if (wrong_kind or set(twin) - _TWIN_KEYS or tolerance < c["tolerance"]
            or (outliers and not (math.isfinite(bound) and bound > tolerance))
            or ("quality" in twin and "quality" not in c)
            or any(not v >= c["tolerance"] for v in stats.values())
            or not (tolerance > c["tolerance"] or outliers
                    or twin.get("nuke_inf_finite")
                    or "ofx_times" in twin
                    or twin.get("quality") or "region" in twin
                    or any(v > c["tolerance"] for v in stats.values()))):
        raise ValueError("case %r: a twin needs a larger tolerance, or "
                         "outliers with a finite outlier_tolerance above "
                         "the tolerance, or nuke_inf_finite, or other "
                         "ofx_times, or larger quality tolerances, or a "
                         "region; a stats case's twin, larger "
                         "stats_tolerance instead: %r" % (c["name"], twin))


_WITH_TWINS = []
TWIN_OF = {}
for _c in CASES:
    _WITH_TWINS.append(_c)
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
    # a list of twins: "<name>, bound", "<name>, bound 2", ...
    for _i, _twin in enumerate(_twin if isinstance(_twin, list) else [_twin]):
        _check_twin(_c, _twin)
        _suffix = " %d" % (_i + 1) if _i else ""
        _bound_case = dict(_c, name=_c["name"] + ", bound" + _suffix,
                           known=None)
        _bound_case.update((k, v) for k, v in _twin.items()
                           if k != "quality")
        if _twin.get("quality"):  # a larger quality tolerance (max, mean)
            _bound_case["quality"] = dict(_c["quality"],
                                          tolerance=_twin["quality"])
        elif "quality" in _twin:  # compared equal to the reference instead
            del _bound_case["quality"]
        if set(_twin) <= _COMPARE_KEYS:
            _bound_case["renders"] = _c["name"]
        _WITH_TWINS.append(_bound_case)
        TWIN_OF[_bound_case["name"]] = _c["name"]
CASES[:] = _WITH_TWINS
