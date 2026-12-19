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
"""

from __future__ import annotations

import json
import os
import sys
from typing import Any, Protocol


class Param(Protocol):
    """The part of Natron's Param classes that this script uses."""

    def set(self, *values: Any) -> None:
        """Sets the value."""
        ...

    def getValue(self, *dimension: int) -> Any:
        """Returns the value, or that of one dimension."""
        ...

    def getValueID(self) -> str:
        """Returns the option ID of the value of a ChoiceParam."""
        ...

    def setValue(self, value: Any, dimension: int) -> None:
        """Sets the value of one dimension."""
        ...

    def trigger(self) -> None:
        """Presses a ButtonParam."""
        ...


class Effect(Protocol):
    """The part of Natron's Effect that this script uses."""

    def getParam(self, name: str) -> Param | None:
        """Returns a parameter by script name."""
        ...

    def getScriptName(self) -> str:
        """Returns the script name."""
        ...

    def getPluginID(self) -> str:
        """Returns the plug-in identifier."""
        ...

    def connectInput(self, index: int, node: Effect) -> bool:
        """Connects a node to an input."""
        ...

    def destroy(self) -> None:
        """Removes the node from the project."""
        ...


class App(Protocol):
    """The part of Natron's App that this script uses."""

    def loadProject(self, filename: str) -> App | None:
        """Loads a project, and returns the app that holds it."""
        ...

    def getNode(self, name: str) -> Effect | None:
        """Returns a node by script name."""
        ...

    def createNode(self, plugin_id: str) -> Effect | None:
        """Creates a node."""
        ...

    def timelineSetTime(self, frame: int) -> None:
        """Sets the current frame."""
        ...

    def render(self, write: Effect, first: int, last: int) -> None:
        """Renders a Write node over a frame range."""
        ...


def natron_app() -> App:
    """Returns Natron's app object, which NatronRenderer provides.

    Returns:
        The app.
    """
    import __main__

    return getattr(__main__, "app")


def param(node: Effect, name: str) -> Param:
    """Returns a parameter of a node, or stops if it has none of that name.

    Args:
        node: The node.
        name: The script name of the parameter.

    Returns:
        The parameter.

    Raises:
        SystemExit: The node has no parameter of that name.
    """
    p = node.getParam(name)
    if p is None:
        raise SystemExit(
            "%s has no parameter %s" % (node.getScriptName(), name)
        )
    return p


def set_params(node: Effect, values: dict[str, Any]) -> None:
    """Sets parameters of a node.

    Args:
        node: The node.
        values: The values by script name: a number, a boolean, a string, or a
            list of numbers (one per dimension).

    Raises:
        SystemExit: The node lacks one of the parameters.
    """
    for name, value in values.items():
        p = param(node, name)
        if isinstance(value, list):
            for dimension, v in enumerate(value):
                p.setValue(v, dimension)
        else:
            p.set(value)


def report(node: Effect) -> dict[str, Any]:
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
    used = param(node, "prelutUsed")
    return {
        "status": str(param(node, "status").getValue()),
        "prelutUsed": str(used.getValueID()),
        "alignScale": [param(node, "alignScale").getValue(d) for d in range(2)],
        "alignTranslation": [
            param(node, "alignTranslation").getValue(d) for d in range(2)
        ],
        "cdlError": [param(node, "cdlError").getValue(d) for d in range(3)],
    }


def main() -> None:
    """Loads the project and runs the jobs.

    Raises:
        SystemExit: The project does not load, a job names a node or a
            parameter that it lacks, or a Write node cannot be created.
    """
    app = natron_app()
    loaded = app.loadProject(os.environ["MATCHGRADE_PROJECT"])
    if loaded is None:
        raise SystemExit("cannot load %s" % os.environ["MATCHGRADE_PROJECT"])
    with open(os.environ["MATCHGRADE_JOBS"]) as f:
        jobs = json.load(f)
    for job in jobs:
        node = loaded.getNode(job["node"])
        if node is None:
            raise SystemExit("the project has no node %s" % job["node"])
        set_params(node, job.get("set", {}))
        for button in job.get("press", []):
            loaded.timelineSetTime(int(job.get("at", job["frame"])))
            param(node, button).trigger()
        write = loaded.createNode("fr.inria.built-in.Write")
        if write is None:
            raise SystemExit("cannot create a Write node")
        param(write, "filename").set(job["out"])
        write.connectInput(0, node)
        loaded.render(write, int(job["frame"]), int(job["frame"]))
        write.destroy()
        with open(job["out"] + ".json", "w") as f:
            json.dump(report(node), f, indent=1)
        sys.stdout.write("rendered %s\n" % job["out"])


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
