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
"""Helpers shared by the scripts of the tutorials' Natron projects.

Each tutorial of openfx-misc that comes with a Natron project has a generator,
<plug-in>/doc/tutorial/make_project.py, which NatronRenderer runs headless:

    NatronRenderer -t <path to>/make_project.py </dev/null

The generator builds the node graph and saves it in Natron's binary project
format, with every file path relative to the project, then writes the zip file
that the reader downloads. This module holds what the generators share: the
creation, naming and connection of nodes, the setting of parameters, the
saving of a project that holds no absolute path, the common checks of the
saved project once loaded again, and the zip file with fixed dates and modes.
Each generator keeps its graph, its constants and its own checks.
MatchGrade's doc/tutorial/render_panels.py, which renders the panels of its
figures under NatronRenderer, uses the same node and parameter helpers.

Keep it in step with Natron's Documentation/source/guide/tutorial_project.py,
which does the same for the User Guide's tutorials and is being brought in
line with this module: the functions of the same name take the same first
arguments.

NatronRenderer -t runs a generator without __file__, so a generator finds this
module from its own path on the command line, the argument after -t, and puts
this folder on sys.path before it imports it.
"""

from __future__ import annotations

import os
import re
import shutil
import sys
import zipfile
from typing import Any, Protocol, Sequence, cast

# The project holds no absolute path. Natron keeps the [OCIO] and [Project]
# folders in the projectPaths parameter and sets both when it loads a project,
# [Project] to the folder of the .ntp and [OCIO] to that of the colour
# configuration in use, so their saved values are never used. [OCIO] is emptied
# before the project is saved. [Project] can't be, because saving sets it to
# the folder of the .ntp: its value is emptied in the saved file, where the
# parameter is one string preceded by its length, as Natron's portable binary
# archive writes it (Engine/PortableBinaryArchive.h in Natron). Workaround for
# https://github.com/NatronGitHub/Natron/issues/3097 ([Project] is saved as an
# absolute path), which Natron 2.5 and RB-2.6 builds before its commit
# 26f76e6f03 do: since that commit, a saved project has no [Project] entry,
# and there is nothing to empty. Remove the splice (clear_project_path,
# encode_length, SAVED_PATHS, PROJECT_ENTRY, EMPTY_PATHS), and keep the reload
# check, once the natron-weekly packages include 26f76e6f03.
OCIO_PATH = re.compile(r"<Name>OCIO</Name><Value>[^<]*</Value>")
SAVED_PATHS = re.compile(
    rb"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value>[^<]*</Value>"
)
PROJECT_ENTRY = b"<Name>Project</Name>"
EMPTY_PATHS = (
    b"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value></Value>"
)
# The date of every entry of the zip file, so that a rebuild gives the same
# file.
ZIP_DATE = (2026, 1, 1, 0, 0, 0)


class Param(Protocol):
    """The part of Natron's Param classes that the generators use."""

    def set(self, *values: Any) -> None:
        """Sets the value."""
        ...

    def getValue(self, *dimension: int) -> Any:
        """Returns the value, or that of one dimension."""
        ...

    def getValueAtTime(self, time: float, *dimension: int) -> Any:
        """Returns the value at a time, or that of one dimension."""
        ...

    def getValueID(self) -> str:
        """Returns the option ID of the value of a ChoiceParam."""
        ...

    def setValue(self, value: Any, dimension: int) -> None:
        """Sets the value of one dimension."""
        ...

    def setValueAtTime(self, value: Any, time: float, dimension: int) -> None:
        """Sets a keyframe of one dimension."""
        ...

    def getNumDimensions(self) -> int:
        """Returns the number of dimensions."""
        ...

    def getNumOptions(self) -> int:
        """Returns the number of options of a ChoiceParam."""
        ...

    def trigger(self) -> None:
        """Presses a ButtonParam."""
        ...


class Bezier(Protocol):
    """The part of Natron's BezierCurve that the generators use."""

    def addControlPoint(self, x: float, y: float) -> None:
        """Adds a control point at the end of the curve."""
        ...

    def setCurveFinished(self, finished: bool) -> None:
        """Closes the curve."""
        ...

    def setScriptName(self, name: str) -> bool:
        """Sets the script name of the shape."""
        ...


class Roto(Protocol):
    """The part of Natron's Roto that the generators use."""

    def createBezier(self, x: float, y: float, time: int) -> Bezier:
        """Creates a shape with one control point."""
        ...


class Effect(Protocol):
    """The part of Natron's Effect that the generators use."""

    def getParam(self, name: str) -> Param | None:
        """Returns a parameter by script name."""
        ...

    def getScriptName(self) -> str:
        """Returns the script name."""
        ...

    def setScriptName(self, name: str) -> bool:
        """Sets the script name."""
        ...

    def setLabel(self, label: str) -> None:
        """Sets the label shown in the node graph."""
        ...

    def setPosition(self, x: float, y: float) -> None:
        """Moves the node in the node graph."""
        ...

    def setSize(self, w: float, h: float) -> None:
        """Resizes the node (a Backdrop) in the node graph."""
        ...

    def getMaxInputCount(self) -> int:
        """Returns the number of inputs."""
        ...

    def getInputLabel(self, index: int) -> str:
        """Returns the label of an input."""
        ...

    def getInput(self, index: int) -> Effect | None:
        """Returns the node connected to an input."""
        ...

    def connectInput(self, index: int, node: Effect) -> bool:
        """Connects a node to an input."""
        ...

    def getPluginID(self) -> str:
        """Returns the plug-in identifier."""
        ...

    def getRotoContext(self) -> Roto | None:
        """Returns the Roto context of a Roto node."""
        ...

    def destroy(self) -> None:
        """Removes the node from the project."""
        ...


class App(Protocol):
    """The part of Natron's App that the generators use."""

    def createNode(self, plugin_id: str) -> Effect | None:
        """Creates a node."""
        ...

    def getNode(self, name: str) -> Effect | None:
        """Returns a node by script name."""
        ...

    def addFormat(self, spec: str) -> None:
        """Adds a format to the project."""
        ...

    def getProjectParam(self, name: str) -> Param | None:
        """Returns a parameter of the project settings."""
        ...

    def saveProjectAs(self, filename: str, file_format: Any) -> bool:
        """Saves the project under a new name, in a format."""
        ...

    def loadProject(self, filename: str) -> App | None:
        """Loads a project, and returns the app that holds it."""
        ...

    def projectLoadedWithErrors(self) -> bool:
        """Returns whether the project loaded with errors."""
        ...

    def getChildren(self) -> list[Effect]:
        """Returns the nodes at the top level of the project."""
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

    return cast(App, getattr(__main__, "app"))


def natron_engine() -> Any:
    """Returns the NatronEngine module, which NatronRenderer provides.

    Returns:
        The module.
    """
    return sys.modules["NatronEngine"]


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
    """Sets parameters of a node, in the order given.

    Args:
        node: The node.
        values: The values by script name: a number (the option index of a
            choice parameter), a boolean, a string (the option ID of a choice
            parameter, or the text of a string or file parameter) or a tuple
            or list of numbers, one per dimension. A number given to a
            parameter of several dimensions, such as a colour, goes to all of
            them: give a tuple to a colour whose alpha must stay at 1.

    Raises:
        SystemExit: The node lacks one of the parameters, a choice parameter
            gets neither an option ID nor an option index, or has no option
            of that ID or index (Natron would keep the old value), or a
            tuple or list has not one number per dimension.
    """
    choice_param = natron_engine().ChoiceParam
    for name, value in values.items():
        p = param(node, name)
        if isinstance(p, choice_param) and (
            isinstance(value, bool) or not isinstance(value, (str, int))
        ):
            raise SystemExit(
                "%s.%s takes an option ID or index, not %r"
                % (node.getScriptName(), name, value)
            )
        if isinstance(value, str) and isinstance(p, choice_param):
            p.set(value)
            if p.getValueID() != value:
                raise SystemExit(
                    "%s.%s has no option %s"
                    % (node.getScriptName(), name, value)
                )
            continue
        if (
            isinstance(value, int)
            and not isinstance(value, bool)
            and isinstance(p, choice_param)
            and not 0 <= value < p.getNumOptions()
        ):
            raise SystemExit(
                "%s.%s has no option %d" % (node.getScriptName(), name, value)
            )
        if (
            isinstance(value, (int, float))
            and not isinstance(value, bool)
            and p.getNumDimensions() > 1
        ):
            value = (value,) * p.getNumDimensions()
        if isinstance(value, (tuple, list)):
            value = cast(Sequence[Any], value)
            if len(value) != p.getNumDimensions():
                raise SystemExit(
                    "%s.%s has %d dimensions, not %d"
                    % (
                        node.getScriptName(),
                        name,
                        p.getNumDimensions(),
                        len(value),
                    )
                )
            for dimension, v in enumerate(value):
                p.setValue(v, dimension)
        else:
            p.set(value)


def create(
    app: App,
    plugin_id: str,
    script_name: str | None,
    label: str,
    x: float,
    y: float,
) -> Effect:
    """Creates a node, names it and places it in the node graph.

    Args:
        app: Natron's app.
        plugin_id: The plug-in identifier.
        script_name: The script name, by which a figure script or the tutorial
            finds the node, or None to keep the name that Natron gives it.
        label: The label shown in the node graph.
        x: The horizontal position in the node graph.
        y: The vertical position in the node graph.

    Returns:
        The node.

    Raises:
        SystemExit: The plug-in is not loaded, or the script name is taken.
    """
    node = app.createNode(plugin_id)
    if node is None:
        raise SystemExit(
            "cannot create %s: is its plug-in in the plug-in path?" % plugin_id
        )
    if script_name is not None and not node.setScriptName(script_name):
        raise SystemExit("cannot name a node %s" % script_name)
    node.setLabel(label)
    node.setPosition(x, y)
    return node


def connect(node: Effect, label: str, source: Effect) -> None:
    """Connects a node to the input of another, by the input's label.

    Args:
        node: The node whose input is connected.
        label: The label of the input (Source, Bg, A, B...).
        source: The node connected to it.

    Raises:
        SystemExit: The node has no input of that label, or the connection
            fails.
    """
    for i in range(node.getMaxInputCount()):
        if node.getInputLabel(i) == label:
            if not node.connectInput(i, source):
                raise SystemExit(
                    "cannot connect input %s of %s"
                    % (label, node.getScriptName())
                )
            return
    raise SystemExit("%s has no input %s" % (node.getScriptName(), label))


def section(
    app: App,
    script_name: str | None,
    title: str,
    x: float,
    y: float,
    w: float,
    h: float,
) -> None:
    """Creates the Backdrop of a section of a tutorial.

    Args:
        app: Natron's app.
        script_name: The script name of the Backdrop, or None.
        title: The title of the section in the tutorial.
        x: The left of the Backdrop in the node graph.
        y: The top of the Backdrop in the node graph.
        w: The width.
        h: The height.

    Raises:
        SystemExit: The Backdrop cannot be created.
    """
    create(app, "fr.inria.built-in.BackDrop", script_name, title, x, y).setSize(
        w, h
    )


def encode_length(length: int) -> bytes:
    """Encodes a string length as Natron's portable binary archive does.

    The archive stores an integer as a signed byte count followed by the
    magnitude, little-endian, in as few bytes as it needs
    (Engine/PortableBinaryArchive.cpp in Natron).

    Args:
        length: The length, 0 or more.

    Returns:
        The encoded length.
    """
    if length == 0:
        return b"\x00"
    magnitude = length.to_bytes((length.bit_length() + 7) // 8, "little")
    return bytes([len(magnitude)]) + magnitude


def clear_ocio_path(app: App) -> None:
    """Empties the [OCIO] folder in the projectPaths parameter.

    It is called before the project is saved.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: The project has no projectPaths parameter.
    """
    paths = app.getProjectParam("projectPaths")
    if paths is None:
        raise SystemExit("the project has no projectPaths parameter")
    paths.set(
        OCIO_PATH.sub("<Name>OCIO</Name><Value></Value>", str(paths.getValue()))
    )


# Workaround for https://github.com/NatronGitHub/Natron/issues/3097; see
# SAVED_PATHS.
def clear_project_path(path: str) -> None:
    """Empties the saved [Project] folder in a binary .ntp file.

    A file without a [Project] entry, which Natron saves since its commit
    26f76e6f03, is left as it is.

    Args:
        path: The .ntp file, saved in the binary format with an empty [OCIO]
            folder.

    Raises:
        SystemExit: The file has a [Project] entry but not exactly one
            projectPaths string with it, or the string's length is not where
            it should be.
    """
    with open(path, "rb") as ntp:
        project = ntp.read()
    found = list(SAVED_PATHS.finditer(project))
    if not found and PROJECT_ENTRY not in project:
        return
    if len(found) != 1:
        raise SystemExit(
            "%s: expected one projectPaths string, found %d"
            % (path, len(found))
        )
    old = found[0]
    prefix = encode_length(len(old.group(0)))
    if project[old.start() - len(prefix) : old.start()] != prefix:
        raise SystemExit(
            "%s: the projectPaths string has no length before it" % path
        )
    project = (
        project[: old.start() - len(prefix)]
        + encode_length(len(EMPTY_PATHS))
        + EMPTY_PATHS
        + project[old.end() :]
    )
    with open(path, "wb") as ntp:
        ntp.write(project)


def binary_format() -> Any:
    """Returns Natron's binary project format, its default one.

    Returns:
        The format, from the NatronEngine module that NatronRenderer provides.
    """
    engine = natron_engine()
    return engine.Natron.ProjectFileFormatEnum.eProjectFileFormatBinary


def start_project(app: App, target: str) -> bool:
    """Saves the empty project once, before its nodes are created.

    The first save makes [Project] the folder of the .ntp while the Read nodes
    are created.

    Args:
        app: Natron's app.
        target: The .ntp file.

    Returns:
        Whether the backup that the second save makes, <target>.~1~, was
        already there; finish_project removes it otherwise.

    Raises:
        SystemExit: The project cannot be saved.
    """
    had_backup = os.path.exists(target + ".~1~")
    if not app.saveProjectAs(target, binary_format()):
        raise SystemExit("cannot save %s" % target)
    return had_backup


def finish_project(app: App, target: str, had_backup: bool) -> None:
    """Saves the project with no absolute path in it.

    It empties [OCIO], saves the project again, removes the backup of the first
    save unless it was there before, and empties [Project] in the saved file
    if Natron saved it there.

    Args:
        app: Natron's app.
        target: The .ntp file, which start_project saved.
        had_backup: What start_project returned.

    Raises:
        SystemExit: The project cannot be saved, or its [Project] folder cannot
            be emptied.
    """
    clear_ocio_path(app)
    if not app.saveProjectAs(target, binary_format()):
        raise SystemExit("cannot save %s" % target)
    backup = target + ".~1~"
    if not had_backup and os.path.exists(backup):
        os.remove(backup)
    clear_project_path(target)


def read_files(project: App) -> dict[str, str]:
    """Returns the files of the Read nodes at the top level of a project.

    Args:
        project: The app that holds the project.

    Returns:
        The file parameter of each Read node, by script name.
    """
    return {
        str(node.getScriptName()): str(param(node, "filename").getValue())
        for node in project.getChildren()
        if node.getPluginID() == "fr.inria.built-in.Read"
    }


def load_project(
    app: App,
    path: str,
    format_id: str,
    frame_range: tuple[int, int] | None = None,
) -> App:
    """Loads a saved project again and makes the checks that all share.

    The output format and the frame range are stored after the projectPaths
    string that clear_project_path rewrites, so a wrong length there would show
    in them; the nodes are stored before it.

    Args:
        app: Natron's app.
        path: The .ntp file.
        format_id: The option ID of the project's output format.
        frame_range: The project's frame range, or None not to check it.

    Returns:
        The app that holds the loaded project, for the generator's own checks.

    Raises:
        SystemExit: The project does not load, or loads with errors, its
            output format or its frame range is not the expected one, or
            Natron did not set [Project] again.
    """
    loaded = app.loadProject(path)
    if loaded is None:
        raise SystemExit("%s does not load" % path)
    if loaded.projectLoadedWithErrors():
        raise SystemExit("%s loads with errors" % path)
    output_format = loaded.getProjectParam("outputFormat")
    got_format = None if output_format is None else output_format.getValueID()
    if got_format != format_id:
        raise SystemExit(
            "%s: the output format is %s, not %s"
            % (path, got_format, format_id)
        )
    if frame_range is not None:
        project_range = loaded.getProjectParam("frameRange")
        got_range = (
            None
            if project_range is None
            else (project_range.getValue(0), project_range.getValue(1))
        )
        if got_range != frame_range:
            raise SystemExit(
                "%s: the frame range is %s, not %d-%d"
                % ((path, got_range) + frame_range)
            )
    paths = loaded.getProjectParam("projectPaths")
    if (
        paths is None
        or re.search(
            r"<Name>Project</Name><Value>[^<]+</Value>", str(paths.getValue())
        )
        is None
    ):
        raise SystemExit("%s: [Project] is not set after loading" % path)
    return loaded


def write_zip(
    ntp: str, downloader: str, folders: Sequence[str], archive: str
) -> None:
    """Writes the downloadable zip file.

    It holds the .ntp and the download script, at its top, and the empty
    footage folders. The entries have a fixed date and fixed permissions, so
    that the same project gives the same zip file.

    Args:
        ntp: The .ntp file.
        downloader: download-footage.py.
        folders: The empty folders, in order, as relative paths with "/"
            between their parts.
        archive: The zip file to write.
    """
    with zipfile.ZipFile(archive, "w") as out:
        for path, mode in ((ntp, 0o100644), (downloader, 0o100755)):
            with open(path, "rb") as f:
                data = f.read()
            entry = zipfile.ZipInfo(os.path.basename(path), ZIP_DATE)
            # Unix, so that unzip keeps the modes wherever the zip is made.
            entry.create_system = 3
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.external_attr = mode << 16
            out.writestr(entry, data)
        for folder in folders:
            entry = zipfile.ZipInfo(folder.rstrip("/") + "/", ZIP_DATE)
            # Unix, so that unzip keeps the modes wherever the zip is made.
            entry.create_system = 3
            # A directory, for Unix and for MS-DOS.
            entry.external_attr = (0o40755 << 16) | 0x10
            out.writestr(entry, b"")


def downloader_path(folder: str, docdir_variable: str) -> str:
    """Returns the download-footage.py of a tutorial.

    Args:
        folder: The folder of the generator (from its path on NatronRenderer's
            command line, or else the environment variable docdir_variable).
        docdir_variable: The environment variable that may name the folder,
            for the error message.

    Returns:
        The path of download-footage.py.

    Raises:
        SystemExit: There is no download-footage.py there.
    """
    downloader = os.path.join(folder, "download-footage.py")
    if not os.path.isfile(downloader):
        raise SystemExit(
            "no %s: set %s to the folder of make_project.py"
            % (downloader, docdir_variable)
        )
    return downloader


def output_dir(outdir_variable: str) -> str:
    """Returns the folder where a generator writes the project and the zip.

    NatronRenderer -t does not pass the arguments after the script to
    sys.argv (https://github.com/NatronGitHub/Natron/issues/3096), so the
    folder is named by an environment variable.

    Args:
        outdir_variable: The environment variable that may name the folder.

    Returns:
        The absolute path of the folder that the variable names, or else of
        the current folder.

    Raises:
        SystemExit: The folder does not exist.
    """
    folder = os.path.abspath(os.environ.get(outdir_variable) or ".")
    if not os.path.isdir(folder):
        raise SystemExit("no folder %s" % folder)
    return folder


def copy_downloader(downloader: str, folder: str) -> str:
    """Copies download-footage.py into the folder of the project.

    The folder then holds what the zip file holds, so that the tutorial's
    commands are the same after the generator as after unzipping.

    Args:
        downloader: The path of download-footage.py.
        folder: The folder of the project.

    Returns:
        The path of download-footage.py in the folder (not copied when the
        folder already holds that file, as the script's own folder does).
    """
    copy = os.path.join(folder, os.path.basename(downloader))
    # (samefile: also when the folder is the script's through a link)
    if not (os.path.exists(copy) and os.path.samefile(copy, downloader)):
        shutil.copyfile(downloader, copy)
        os.chmod(copy, 0o755)
    return copy
