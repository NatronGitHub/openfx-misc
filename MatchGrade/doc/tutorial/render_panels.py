# ***** BEGIN LICENSE BLOCK *****
# This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
# (C) 2018-2026 The Natron Developers
#
# openfx-misc is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# openfx-misc is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****
"""Renders the panels of the tutorial's figures, headless.

The panels are rendered from matchgrade-tutorial.ntp.

doc/tutorial_figures.py runs it; it is not meant to be run by hand:

    MATCHGRADE_PROJECT=<.ntp> MATCHGRADE_JOBS=<jobs.json> \
        NatronRenderer -t render_panels.py </dev/null

The jobs file is a JSON list. Each job names a node of the project (`node`), the
parameters to set on it first (`set`, by script name), the buttons to press then
(`press`, each at the frame `at`), the frame to render (`frame`) and the OpenEXR
file to write (`out`, scene-linear RGBA). The jobs run in order on one loaded
project, so a job's parameters stay set for the next ones on the same node.
After each job, the script writes the file `<out>.json` with what the node
reports (nothing, `{}`, for a node other than MatchGrade): MatchGrade's Status,
Pre LUT Used, alignment scale and translation, and CDL error, so that the
captions can be checked against what the plug-in reported.

It uses the helpers of doc/tutorial_project.py at the top of openfx-misc,
found from the script's path on NatronRenderer's command line.
"""

from __future__ import annotations

import json
import os
import sys
from typing import Any


def script_folder() -> str:
    """Returns the folder of this script, from NatronRenderer's command line.

    NatronRenderer -t (or --interpreter) runs the script without __file__;
    its path is the argument after the option.

    Returns:
        The folder, or an empty string if the command line does not name it.
    """
    for option, value in zip(sys.argv, sys.argv[1:]):
        if option in ("-t", "--interpreter") and os.path.isfile(value):
            return os.path.dirname(os.path.abspath(value))
    return ""


# The folder of this script, from its path on NatronRenderer's command line.
HERE = script_folder()
if not HERE:
    raise SystemExit("run NatronRenderer -t <path to>/render_panels.py")
# The helpers that the tutorials' scripts share, doc/tutorial_project.py at
# the top of openfx-misc, are found from it (no __pycache__ is written there).
HELPERS = os.path.normpath(os.path.join(HERE, *[os.pardir] * 3, "doc"))
if not os.path.isfile(os.path.join(HELPERS, "tutorial_project.py")):
    raise SystemExit(
        "no %s: run NatronRenderer -t with the path of render_panels.py in a "
        "checkout of openfx-misc" % os.path.join(HELPERS, "tutorial_project.py")
    )
sys.path.insert(0, HELPERS)
sys.dont_write_bytecode = True
import tutorial_project  # noqa: E402  # pyright: ignore[reportMissingImports]


def report(node: tutorial_project.Effect) -> dict[str, Any]:
    """Returns what a MatchGrade node reports.

    That is its Status, Pre LUT Used, alignment scale and translation, and CDL
    error. Another node reports nothing.

    Args:
        node: The node.

    Returns:
        The values by script name.

    Raises:
        SystemExit: The MatchGrade node lacks one of these parameters.
    """
    if node.getPluginID() != "net.sf.openfx.MatchGrade":
        return {}
    used = tutorial_project.param(node, "prelutUsed")
    return {
        "status": str(tutorial_project.param(node, "status").getValue()),
        "prelutUsed": str(used.getValueID()),
        "alignScale": [
            tutorial_project.param(node, "alignScale").getValue(d)
            for d in range(2)
        ],
        "alignTranslation": [
            tutorial_project.param(node, "alignTranslation").getValue(d)
            for d in range(2)
        ],
        "cdlError": [
            tutorial_project.param(node, "cdlError").getValue(d)
            for d in range(3)
        ],
    }


def main() -> None:
    """Loads the project and runs the jobs.

    Raises:
        SystemExit: The project does not load, a job names a node or a
            parameter that it lacks, or a Write node cannot be created
            or connected.
    """
    app = tutorial_project.natron_app()
    loaded = app.loadProject(os.environ["MATCHGRADE_PROJECT"])
    if loaded is None:
        raise SystemExit("cannot load %s" % os.environ["MATCHGRADE_PROJECT"])
    with open(os.environ["MATCHGRADE_JOBS"]) as f:
        jobs = json.load(f)
    for job in jobs:
        node = loaded.getNode(job["node"])
        if node is None:
            raise SystemExit("the project has no node %s" % job["node"])
        tutorial_project.set_params(node, job.get("set", {}))
        for button in job.get("press", []):
            loaded.timelineSetTime(int(job.get("at", job["frame"])))
            tutorial_project.param(node, button).trigger()
        write = loaded.createNode("fr.inria.built-in.Write")
        if write is None:
            raise SystemExit("cannot create a Write node")
        tutorial_project.param(write, "filename").set(job["out"])
        if not write.connectInput(0, node):
            raise SystemExit(
                "cannot connect the Write node to %s" % job["node"]
            )
        loaded.render(write, int(job["frame"]), int(job["frame"]))
        write.destroy()
        with open(job["out"] + ".json", "w") as f:
            json.dump(report(node), f, indent=1)
        sys.stdout.write("rendered %s\n" % job["out"])


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
