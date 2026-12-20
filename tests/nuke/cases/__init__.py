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

This package gathers them: CASES (every case, then the passing twins of the
known differences), ISSUES, and the names of common.py (WIDTH, IMAGES...).
The modules are found by name, and gathered in the C order of their names:
adding a plug-in adds a module and edits no shared file.
"""

import importlib
import math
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
_TWIN_KEYS = {"tolerance", "outliers", "outlier_tolerance", "nuke_inf_finite",
              "frames", "ofx_times", "quality", "region"}
for _c in list(CASES):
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
        _suffix = " %d" % (_i + 1) if _i else ""
        _tolerance = _twin.get("tolerance", _c["tolerance"])
        _outliers = _twin.get("outliers", 0)
        _bound = _twin.get("outlier_tolerance", math.nan)
        if (set(_twin) - _TWIN_KEYS or _tolerance < _c["tolerance"]
                or (_outliers and not (math.isfinite(_bound)
                                       and _bound > _tolerance))
                or ("quality" in _twin and "quality" not in _c)
                or not (_tolerance > _c["tolerance"] or _outliers
                        or _twin.get("nuke_inf_finite")
                        or "ofx_times" in _twin
                        or _twin.get("quality") or "region" in _twin)):
            raise ValueError("case %r: a twin needs a larger tolerance, or "
                             "outliers with a finite outlier_tolerance above "
                             "the tolerance, or nuke_inf_finite, or other "
                             "ofx_times, or larger quality tolerances, or a "
                             "region: %r"
                             % (_c["name"], _twin))
        _bound_case = dict(_c, name=_c["name"] + ", bound" + _suffix,
                           known=None)
        _bound_case.update((k, v) for k, v in _twin.items()
                           if k != "quality")
        if _twin.get("quality"):  # a larger quality tolerance (max, mean)
            _bound_case["quality"] = dict(_c["quality"],
                                          tolerance=_twin["quality"])
        elif "quality" in _twin:  # compared equal to the reference instead
            del _bound_case["quality"]
        CASES.append(_bound_case)
