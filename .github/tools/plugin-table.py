#!/usr/bin/env python3
"""Checks against the plug-in table, cmake/OFXMiscPlugins.cmake.

Usage:
  plugin-table.py counts [--total] [SRCDIR]
      Prints the number of plug-ins of each bundle of a release build,
      "Misc:N CImg:N Shadertoy:N Test:N" (the expected bundles of
      smoketest.sh), or with --total the number of plug-ins of Misc, CImg and
      Shadertoy together (a release build without the Test bundle, e.g. the
      "separate bundles" job of nightly.yml).

SRCDIR is the top of the source tree (default: that of this script). The
plug-ins are counted in the sources: one plug-in (identifier and major
version) per mRegisterPluginFactoryInstance line at the start of a line,
outside the "#ifdef DEBUG" parts (a release build), in the directories of the
ofxmisc_plugin() lines of the table, except the DEBUG_ONLY ones (the CImg/...
directories are the CImg bundle, the others the Misc bundle), and in
Shadertoy/ and Test/ (their own bundles). So adding a plug-in changes no
count in the tests, and a plug-in that its bundle lost still fails them.
"""

import glob
import os
import re
import sys

# The start of a "#ifdef DEBUG" part (#ifdef DEBUG, #if DEBUG,
# #if defined(DEBUG)), of a "#ifndef DEBUG" one, and the other directives
# that open, switch or close a part.
_IF_DEBUG = re.compile(r"^\s*#\s*(ifdef\s+DEBUG|if\s+(defined\s*\(?\s*)?DEBUG)"
                       r"\b\s*\)?\s*(//.*|/\*.*)?$")
_IFNDEF_DEBUG = re.compile(r"^\s*#\s*(ifndef\s+DEBUG|if\s+!\s*defined\s*\(?"
                           r"\s*DEBUG)\b")
_IF = re.compile(r"^\s*#\s*if")
_ELSE = re.compile(r"^\s*#\s*(else|elif)\b")
_ENDIF = re.compile(r"^\s*#\s*endif\b")
_REGISTER = re.compile(r"^\s*mRegisterPluginFactoryInstance\b")


def count_registrations(path):
    """The plug-ins that a source file registers in a release build."""
    count = 0
    # one entry per open #if: True where its current part is debug-only
    stack = []
    with open(path, errors="replace") as f:
        for line in f:
            if _IF_DEBUG.match(line):
                stack.append(True)
            elif _IFNDEF_DEBUG.match(line):
                stack.append(False)
            elif _IF.match(line):
                stack.append(None)
            elif _ELSE.match(line) and stack:
                # the #else of a DEBUG part is the release part, and back
                if stack[-1] is not None:
                    stack[-1] = not stack[-1]
            elif _ENDIF.match(line) and stack:
                stack.pop()
            elif _REGISTER.match(line) and True not in stack:
                count += 1
    return count


def table(top):
    """The plug-in directories: [(name, directory, bundle)].

    The ofxmisc_plugin() lines of the table that are not DEBUG_ONLY, then
    Shadertoy and Test.
    """
    with open(os.path.join(top, "cmake", "OFXMiscPlugins.cmake")) as f:
        text = f.read()
    dirs = []
    for m in re.finditer(r"^\s*ofxmisc_plugin\(([^)]*)\)", text, re.M):
        args = m.group(1).split()
        if "DEBUG_ONLY" in args:
            continue
        directory = args[args.index("DIR") + 1] if "DIR" in args else args[0]
        bundle = "CImg" if directory.startswith("CImg/") else "Misc"
        dirs.append((args[0], directory, bundle))
    return dirs + [("Shadertoy", "Shadertoy", "Shadertoy"),
                   ("Test", "Test", "Test")]


def counts(top):
    """The plug-ins of each bundle: {"Misc": n, "CImg": n, ...}."""
    result = {"Misc": 0, "CImg": 0, "Shadertoy": 0, "Test": 0}
    for _, directory, bundle in table(top):
        for path in sorted(glob.glob(os.path.join(top, directory, "*.cpp"))):
            result[bundle] += count_registrations(path)
    return result


def main(argv):
    command, args = (argv[0], argv[1:]) if argv else (None, [])
    total = command == "counts" and "--total" in args
    args = [a for a in args if not (total and a == "--total")]
    if (command != "counts" or len(args) > 1
            or any(a.startswith("-") for a in args)):
        print(__doc__)
        return 2
    top = args[0] if args else os.path.join(os.path.dirname(
        os.path.abspath(__file__)), "..", "..")
    result = counts(top)
    if total:
        print(sum(n for b, n in result.items() if b != "Test"))
    else:
        print(" ".join("%s:%d" % item for item in result.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
