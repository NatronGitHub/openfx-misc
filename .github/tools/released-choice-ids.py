#!/usr/bin/env python3
"""Writes tests/released-choice-ids.txt: the choice option ids of the previous release.

Natron saves a Choice parameter as the index of its option together with the option's id
(kOfxParamPropChoiceEnum; the Support library uses the label where the plug-in gives no id).
It restores a Choice by the id: exactly, then case-insensitively, then by the label; but a
parameter defined with defineChoiceParamByID(), a StrChoice in Natron 2.6, by the exact id only.
Hosts that restore a choice by its index lose an option that moves. So an option that a release
shipped keeps its exact id, and options are only appended. smoketest.sh checks the options
against this file: the released options of a parameter must still be its first options, each
with its released id; no two options of a parameter have the same id, except where the release
had them.

The ids are those that the plug-ins describe: this script describes, with a hostDemo whose
--describe JSON has choiceEnums, a build of the release tag. It describes the plug-ins that
SupportExt/tools/released_versions.py (configured by tests/released-versions.json) finds
in the sources of the release, each major from 1 to the highest one,
and prints to stderr each version it can't describe, with the reason (a major that the release
never had, or a plug-in that hostDemo can't describe: those that need the parametric parameter
suite, which smoketest skips too, and the 2.5.0 Premult and Unpremult, which fail on a host
without multi-plane support and whose only choice is a channel menu). These are not in the file.
The ids are those of hostDemo's default profile. Also left out: the parameters whose options are
image planes or channels (an id with "OfxImagePlane": their options depend on the host), and the
parameters that the release build doesn't have (e.g.
Shadertoy's cpuDriver, which only OSMesa builds have).

After each release, build the release tag (e.g. git worktree add, then cmake and cmake
--install), and regenerate the file with the hostDemo of this tree's build:

    HOSTDEMO=<prefix>/bin/hostDemo .github/tools/released-choice-ids.py \\
        <directory of the release's *.ofx.bundle> [TAG] > tests/released-choice-ids.txt

Regenerate tests/released-versions.txt for the same release: smoketest fails when the two files
name different releases.

Usage: released-choice-ids.py PLUGINS [TAG]
  PLUGINS: the directory that holds the *.ofx.bundle of a build of the release
  TAG: the release tag (default: the newest Natron-X.Y.Z tag that is an ancestor of HEAD)
Environment: HOSTDEMO (the hostDemo binary, default hostDemo), SMOKETEST_TIMEOUT (seconds per
describe, default 120).
"""

import importlib.util
import json
import os
import subprocess
import sys
import tempfile

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CONFIG = os.path.join(TOP, "tests", "released-versions.json")
PLANE = "OfxImagePlane"


def released_versions():
    """Imports SupportExt's released_versions.py, for its release tag and plug-in list.

    Returns:
        The module. (sys.dont_write_bytecode is set: no __pycache__ in the source tree.)
    """
    sys.dont_write_bytecode = True
    spec = importlib.util.spec_from_file_location(
        "released_versions", os.path.join(TOP, "SupportExt", "tools", "released_versions.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def describe(hostdemo, plugins, pid, major, work, timeout):
    """Describes pid v<major> with hostDemo.

    Returns:
        (the describe JSON, None), or (None, why it could not be described): hostDemo's first
        error line, or what its JSON lacks.
    """
    out = os.path.join(work, "describe.json")
    env = dict(os.environ, OFX_PLUGIN_PATH=plugins)
    why = "no describe JSON"
    for gl in ([], ["--opengl-describe"]):
        if os.path.exists(out):
            os.remove(out)
        try:
            run = subprocess.run([hostdemo, "--no-std-paths", "--no-cache", "-p", pid, "-m", str(major)] + gl +
                                 ["--describe", out], env=env, cwd=work, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                 errors="replace", timeout=timeout)
        except subprocess.TimeoutExpired:
            sys.exit("released-choice-ids.py: %s v%d: hostDemo --describe timed out" % (pid, major))
        # (hostDemo's errors, wherever a wrapper such as a debugger puts them)
        errors = [line.strip() for line in run.stdout.splitlines()
                  if line.lstrip().startswith("Error")]
        try:
            with open(out) as f:
                desc = json.load(f)
        except (OSError, ValueError):
            desc = None
        # (an OpenGL-only plug-in may describe no context to a host without OpenGL render)
        if desc and desc.get("ok") and desc.get("contexts"):
            return desc, None
        if not gl:
            why = (errors[0] if errors else
                   "exit status %d, %s" % (run.returncode, "no context described" if desc else "no describe JSON"))
    return None, why


def choice_ids(desc):
    """{param: [option id...]} of the choice parameters. A context may have fewer options (e.g. no
    B input in the filter context): the options of each context must start the longest list."""
    params = {}
    for ctx, c in sorted(desc["contexts"].items()):
        for p in c.get("params") or []:
            ids = p.get("choiceEnums")
            if not p.get("choiceOptions") or ids is None or any(PLANE in i for i in ids):
                continue
            old = params.setdefault(p["name"], ids)
            short, long_ = sorted((old, ids), key=len)
            if long_[:len(short)] != short:
                sys.exit("released-choice-ids.py: %s: the options of %s differ between contexts"
                         % (desc["plugin"]["id"], p["name"]))
            params[p["name"]] = long_
    return params


def main():
    if not 2 <= len(sys.argv) <= 3 or sys.argv[1].startswith("-"):
        sys.exit("usage: released-choice-ids.py PLUGINS [TAG]")
    plugins = os.path.abspath(sys.argv[1])
    rv = released_versions()
    with open(CONFIG, encoding="utf-8") as f:
        config = json.load(f)
    rv.check_config(config, CONFIG)
    repo = rv.Repo(TOP)
    tag = sys.argv[2] if len(sys.argv) == 3 else rv.default_tag(repo, config["tag_prefix"])
    hostdemo = os.environ.get("HOSTDEMO", "hostDemo")
    timeout = int(os.environ.get("SMOKETEST_TIMEOUT", "120"))
    lines, described = [], 0
    with tempfile.TemporaryDirectory() as work:
        for pid, highest in sorted(rv.plugins(repo, tag, config).items()):
            for major in range(1, highest + 1):
                desc, why = describe(hostdemo, plugins, pid, major, work, timeout)
                if desc is None:
                    print("released-choice-ids.py: not described: %s v%d: %s" % (pid, major, why), file=sys.stderr)
                    continue
                if any("choiceEnums" not in p for c in desc["contexts"].values() for p in c.get("params") or []):
                    sys.exit("released-choice-ids.py: %s has no choiceEnums in its describe JSON" % hostdemo)
                described += 1
                for param, ids in sorted(choice_ids(desc).items()):
                    lines += ["%s %d %s %s" % (pid, major, param, json.dumps(i)) for i in ids]
    if not described:
        sys.exit("released-choice-ids.py: no plug-in of %s could be described in %s" % (tag, plugins))
    date = repo.git("log", "-1", "--format=%cs", tag).strip()
    sys.stdout.reconfigure(newline="\n")
    print("# release %s %s" % (tag, date))
    print("# The choice option ids of the release: \"identifier major parameter id\", the id as a JSON")
    print("# string, in option order. Read by smoketest.sh. Generated by .github/tools/released-choice-ids.py")
    print("# from a build of the release (%d plug-in versions described); the parameters whose options" % described)
    print("# are image planes or channels are left out (they depend on the host). After each release,")
    print("# regenerate it (see released-choice-ids.py) and commit it.")
    for line in lines:
        print(line)


if __name__ == "__main__":
    main()
