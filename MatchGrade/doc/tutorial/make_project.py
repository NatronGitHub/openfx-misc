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
"""Makes the Natron project of MatchGrade-tutorial.md and its zip file.

The project is matchgrade-tutorial.ntp, and the zip file
matchgrade-tutorial.zip.

NatronRenderer 2.6.0 or later runs this script headless, without network
access, in the folder where the project goes, which may be empty:

    NatronRenderer -t <path to>/make_project.py </dev/null

It builds the node graphs of the tutorial's three walk-throughs, one Backdrop
each, and saves them in Natron's binary project format as
matchgrade-tutorial.ntp, in the current folder, or in the folder that the
environment variable MATCHGRADE_OUTDIR names. Every file path in the project
is relative to it, through the [Project] variable: the frames are read from
footage/2012, footage/2013 and footage/01_2a next to the .ntp, where
download-footage.py puts them. The frames need not be there: each Read node
gets its frame range from FRAME_RANGES, which are the frames that the download
script fetches. The project holds no image and no analysis: the reader presses
Analyze Reference Frames in each MatchGrade node. The script loads the saved
project again to check it, then writes matchgrade-tutorial.zip, the file that
is downloaded: the .ntp, download-footage.py and the empty footage folders,
which it also makes next to the .ntp.

download-footage.py is the one next to this script, found through the script's
path on NatronRenderer's command line, or in the folder that MATCHGRADE_DOCDIR
names. NatronRenderer -t does not pass the arguments after the script to
sys.argv (https://github.com/NatronGitHub/Natron/issues/3096), hence the
environment variables.

The OpenFX plug-ins of openfx-misc (MatchGrade, Grade, ColorCorrect, Transform,
Crop, Merge) and openfx-io (the reader) must be in the plug-in path.
doc/tutorial_figures.py renders the figures of the tutorial from this project.
"""

from __future__ import annotations

import os
import re
import sys
import zipfile
from typing import Any, Protocol

NAME = "matchgrade-tutorial"
DOWNLOADER = "download-footage.py"
FOOTAGE_DIRS = ("footage/2012", "footage/2013", "footage/01_2a")
# The file pattern of each Read node, by script name (Natron's # are the frame
# digits).
READ_2012 = "[Project]/footage/2012/graded_edit_final_#####.png"
READ_2013 = "[Project]/footage/2013/#####.png"
READ_PLATE = "[Project]/footage/01_2a/01_2a_#####.exr"
READS = {
    "Read2012": READ_2012,
    "Read2013": READ_2013,
    "Read2012b": READ_2012,
    "Read2013b": READ_2013,
    "ReadPlate": READ_PLATE,
}
# The frame range of each Read node: the first and last frames that
# download-footage.py fetches. The frames in between are missing.
FRAME_RANGES = {
    "Read2012": (3700, 4000),
    "Read2013": (3700, 4000),
    "Read2012b": (3700, 4000),
    "Read2013b": (3700, 4000),
    "ReadPlate": (100, 500),
}

# The Read nodes' settings that the reader takes from the file (all the frames
# are RGB and opaque; scene_linear is the working space of Natron's default
# OpenColorIO configuration).
READ_SETTINGS: dict[str, Any] = {
    "filePremult": 0,
    "outputPremult": 0,
    "outputComponents": 1,
    "ocioOutputSpace": "scene_linear",
    "ParamExistingInstance": True,
}
# The project's output format: that of the 2012 and 2013 frames, which Natron
# would take from the first Read node if its frames were there.
FORMAT = "1920x800 1920x800 1"
# The project's frame range: the first and last frames of the footage.
PROJECT_RANGE = (100, 4000)

# MatchGrade's Task options, by index (MatchGrade.cpp).
TASK_DIFFERENT, TASK_PITIE = 1, 2

# Walk-through 1: the 2012 release graded to the 2013 regrade, on three
# reference frames of the church scene.
WT1_MATCHGRADE: dict[str, Any] = {"sourceRefFrames": "3700 3850 4000"}
# Walk-through 2: the grade that we make on shot 01_2a (the truth), then the
# reframing.
WT2_GRADE: dict[str, Any] = {
    "white": (1.3, 1.05, 0.8),
    "black": (0.002, 0.002, 0.002),
    "gamma": (1.0, 1.0, 1.1),
}
WT2_COLORCORRECT: dict[str, Any] = {"HighlightsSaturation": 0.6}
# The centre is the middle of the plate, 1920 by 1012 pixels, which the
# Transform would take from its input if the footage were there.
WT2_TRANSFORM: dict[str, Any] = {
    "scale": (1.02, 1.02),
    "translate": (7.0, -4.0),
    "center": (960.0, 506.0),
    "transformCenterChanged": True,
}
WT2_CROP: dict[str, Any] = {"bottomLeft": (40.0, 40.0), "size": (1840.0, 932.0)}
WT2_MATCHGRADE: dict[str, Any] = {
    "sourceRefFrames": "100 500",
    "autoCrop": True,
}
# Walk-through 3: frame 3850 of the 2012 release takes the look of frame 4000 of
# the 2013 regrade.
WT3_MATCHGRADE: dict[str, Any] = {
    "matchGradeTask": TASK_DIFFERENT,
    "sourceRefFrames": "3850",
    "targetRefFrames": "4000",
}
WT3_PITIE: dict[str, Any] = {
    "matchGradeTask": TASK_PITIE,
    "sourceRefFrames": "3850",
    "targetRefFrames": "4000",
}

# The project holds no absolute path. Natron keeps the [OCIO] and [Project]
# folders in the projectPaths parameter and sets both when it loads a project,
# so their saved values are never used. [OCIO] is emptied before the project is
# saved. [Project] can't be, because saving sets it to the folder of the .ntp:
# its value is emptied in the saved file, where the parameter is one string
# preceded by its length, as Natron's portable binary archive writes it
# (Engine/PortableBinaryArchive.h in Natron). Workaround for
# https://github.com/NatronGitHub/Natron/issues/3097 ([Project] is saved as an
# absolute path): remove the splice (clear_project_path, encode_length,
# SAVED_PATHS, EMPTY_PATHS), and keep the reload check, once it is fixed.
OCIO_PATH = re.compile(r"<Name>OCIO</Name><Value>[^<]*</Value>")
SAVED_PATHS = re.compile(
    rb"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value>[^<]*</Value>"
)
EMPTY_PATHS = (
    b"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value></Value>"
)
# The date of every entry of the zip file, so that a rebuild gives the same
# file.
ZIP_DATE = (2026, 1, 1, 0, 0, 0)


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

    def getNumDimensions(self) -> int:
        """Returns the number of dimensions."""
        ...


class Effect(Protocol):
    """The part of Natron's Effect that this script uses."""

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

    def connectInput(self, index: int, node: Effect) -> bool:
        """Connects a node to an input."""
        ...

    def getPluginID(self) -> str:
        """Returns the plug-in identifier."""
        ...


class App(Protocol):
    """The part of Natron's App that this script uses."""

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

    def getChildren(self) -> list[Effect]:
        """Returns the nodes at the top level of the project."""
        ...


def natron_app() -> tuple[App, Any]:
    """Returns Natron's app object and the NatronEngine module.

    NatronRenderer provides both.

    Returns:
        The app and the module.
    """
    import __main__

    return getattr(__main__, "app"), sys.modules["NatronEngine"]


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
        values: The values by script name: a number, a boolean, a string or a
            tuple of numbers (one per dimension). A number given to a parameter
            of several dimensions, such as a colour, goes to all of them.

    Raises:
        SystemExit: The node lacks one of the parameters.
    """
    for name, value in values.items():
        p = param(node, name)
        if (
            isinstance(value, (int, float))
            and not isinstance(value, bool)
            and p.getNumDimensions() > 1
        ):
            value = (value,) * p.getNumDimensions()
        if isinstance(value, tuple):
            for dimension, v in enumerate(value):
                p.setValue(v, dimension)
        else:
            p.set(value)


def create(
    app: App, plugin_id: str, script_name: str, label: str, x: float, y: float
) -> Effect:
    """Creates a node, names it and places it in the node graph.

    Args:
        app: Natron's app.
        plugin_id: The plug-in identifier.
        script_name: The script name, by which doc/tutorial_figures.py finds the
            node.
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
    if not node.setScriptName(script_name):
        raise SystemExit("cannot name a node %s" % script_name)
    node.setLabel(label)
    node.setPosition(x, y)
    return node


def connect(node: Effect, label: str, source: Effect) -> None:
    """Connects a node to the input of another, by the input's label.

    Args:
        node: The node whose input is connected.
        label: The label of the input (Source, Target, A, B).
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
    script_name: str,
    title: str,
    x: float,
    y: float,
    w: float,
    h: float,
) -> None:
    """Creates the Backdrop of a walk-through.

    Args:
        app: Natron's app.
        script_name: The script name of the Backdrop.
        title: The title of the walk-through in the tutorial.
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


def read(app: App, script_name: str, label: str, x: float, y: float) -> Effect:
    """Creates a Read node on one of the footage folders.

    Args:
        app: Natron's app.
        script_name: The script name, a key of READS.
        label: The label.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The Read node cannot be created or lacks a parameter.
    """
    node = create(app, "fr.inria.built-in.Read", script_name, label, x, y)
    param(node, "filename").set(READS[script_name])
    # Set the frame range, which the reader cannot find when the footage is not
    # there yet. Setting the original range also sets the first and last
    # frames and the starting time, and the project keeps them.
    first, last = FRAME_RANGES[script_name]
    param(node, "originalFrameRange").set(first, last)
    param(node, "firstFrame").set(first)
    param(node, "lastFrame").set(last)
    param(node, "startingTime").set(first)
    # And what the reader would find in the first file: RGB, opaque, in sRGB
    # (PNG) or scene-linear (EXR) values; ParamExistingInstance tells it that
    # these are set, so that it does not guess them again.
    pattern = READS[script_name]
    set_params(node, READ_SETTINGS)
    param(node, "ocioInputSpace").set(
        "scene_linear" if pattern.endswith(".exr") else "sRGB"
    )
    first_file = os.path.basename(pattern).replace("#####", "%05d" % first)
    param(node, "userTextArea").set("<Natron>(%s)</Natron>" % first_file)
    return node


def difference(
    app: App, script_name: str, a: Effect, b: Effect, x: float, y: float
) -> Effect:
    """Creates a Merge node that shows the absolute difference of two nodes.

    Args:
        app: Natron's app.
        script_name: The script name.
        a: The node on the A input.
        b: The node on the B input.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The Merge node cannot be created or connected.
    """
    node = create(
        app, "net.sf.openfx.MergePlugin", script_name, "Difference", x, y
    )
    param(node, "operation").set("difference")
    connect(node, "A", a)
    connect(node, "B", b)
    return node


def build(app: App) -> None:
    """Builds the three walk-throughs' graphs.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    section(
        app,
        "WalkThrough1",
        "Walk-through 1: reproducing a regrade",
        -50,
        -100,
        400,
        500,
    )
    r12 = read(app, "Read2012", "2012 release", 0, 0)
    r13 = read(app, "Read2013", "2013 regrade", 200, 0)
    mg1 = create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade1",
        "MatchGrade (Match Graded Source)",
        0,
        150,
    )
    connect(mg1, "Source", r12)
    connect(mg1, "Target", r13)
    set_params(mg1, WT1_MATCHGRADE)
    difference(app, "Difference1", mg1, r13, 100, 300)

    section(
        app,
        "WalkThrough2",
        "Walk-through 2: a scene-linear plate and a reframed grade",
        400,
        -100,
        450,
        800,
    )
    plate = read(app, "ReadPlate", "Shot 01_2a", 450, 0)
    grade = create(
        app,
        "net.sf.openfx.GradePlugin",
        "Grade2",
        "Grade (our grade)",
        650,
        100,
    )
    connect(grade, "Source", plate)
    set_params(grade, WT2_GRADE)
    cc = create(
        app,
        "net.sf.openfx.ColorCorrectPlugin",
        "ColorCorrect2",
        "ColorCorrect (the truth)",
        650,
        200,
    )
    connect(cc, "Source", grade)
    set_params(cc, WT2_COLORCORRECT)
    xf = create(
        app,
        "net.sf.openfx.TransformPlugin",
        "Transform2",
        "Transform (reframing)",
        650,
        300,
    )
    connect(xf, "Source", cc)
    set_params(xf, WT2_TRANSFORM)
    crop = create(app, "net.sf.openfx.CropPlugin", "Crop2", "Crop", 650, 400)
    connect(crop, "Source", xf)
    set_params(crop, WT2_CROP)
    mg2 = create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade2",
        "MatchGrade (scene-linear, aligned)",
        450,
        500,
    )
    connect(mg2, "Source", plate)
    connect(mg2, "Target", crop)
    set_params(mg2, WT2_MATCHGRADE)
    difference(app, "Difference2", mg2, cc, 550, 650)

    section(
        app,
        "WalkThrough3",
        "Walk-through 3: matching a different shot",
        900,
        -100,
        450,
        500,
    )
    r12b = read(app, "Read2012b", "2012 release", 950, 0)
    r13b = read(app, "Read2013b", "2013 regrade", 1150, 0)
    mg3 = create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade3",
        "MatchGrade (Match Different Clip)",
        950,
        150,
    )
    connect(mg3, "Source", r12b)
    connect(mg3, "Target", r13b)
    set_params(mg3, WT3_MATCHGRADE)
    mg3p = create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade3Pitie",
        "MatchGrade (Pitié)",
        1150,
        150,
    )
    connect(mg3p, "Source", r12b)
    connect(mg3p, "Target", r13b)
    set_params(mg3p, WT3_PITIE)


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

    Args:
        path: The .ntp file, saved in the binary format with an empty [OCIO]
            folder.

    Raises:
        SystemExit: The file has not exactly one projectPaths string, or its
            length is not where it should be.
    """
    with open(path, "rb") as ntp:
        project = ntp.read()
    found = list(SAVED_PATHS.finditer(project))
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


def check_project(app: App, path: str) -> App:
    """Loads the saved project again and checks it.

    The output format and the frame range are stored after the projectPaths
    string that clear_project_path rewrites, so a wrong length there would show
    in them; the nodes are stored before it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Returns:
        The app that holds the loaded project.

    Raises:
        SystemExit: The project does not load, its Read nodes are not those of
            READS, a MatchGrade node lost its task or its reference frames, the
            output format or the frame range is not the project's, or Natron
            did not set [Project] again.
    """
    loaded = app.loadProject(path)
    if loaded is None:
        raise SystemExit("%s does not load" % path)
    reads = {
        str(node.getScriptName()): str(param(node, "filename").getValue())
        for node in loaded.getChildren()
        if node.getPluginID() == "fr.inria.built-in.Read"
    }
    if reads != READS:
        raise SystemExit("%s: unexpected Read nodes %s" % (path, reads))
    for name, (first, last) in FRAME_RANGES.items():
        node = loaded.getNode(name)
        if node is None:
            raise SystemExit("%s: %s is missing" % (path, name))
        got = (
            param(node, "firstFrame").getValue(),
            param(node, "lastFrame").getValue(),
        )
        if got != (first, last):
            raise SystemExit(
                "%s: %s has the frame range %s, expected %s"
                % (path, name, got, (first, last))
            )
    for name, values in (
        ("MatchGrade1", WT1_MATCHGRADE),
        ("MatchGrade2", WT2_MATCHGRADE),
        ("MatchGrade3", WT3_MATCHGRADE),
        ("MatchGrade3Pitie", WT3_PITIE),
    ):
        node = loaded.getNode(name)
        if node is None:
            raise SystemExit("%s: %s is missing" % (path, name))
        for key in ("matchGradeTask", "sourceRefFrames", "targetRefFrames"):
            if key not in values:
                continue
            expected = values[key]
            got = param(node, key).getValue()
            if isinstance(expected, str):
                got = str(got)
            if got != expected:
                raise SystemExit(
                    "%s: %s has %s %r, expected %r"
                    % (path, name, key, got, expected)
                )
    output_format = loaded.getProjectParam("outputFormat")
    if output_format is None or output_format.getValueID() != FORMAT.split()[0]:
        raise SystemExit("%s: the output format is not %s" % (path, FORMAT))
    frame_range = loaded.getProjectParam("frameRange")
    got_range = (
        None
        if frame_range is None
        else (frame_range.getValue(0), frame_range.getValue(1))
    )
    if got_range != PROJECT_RANGE:
        raise SystemExit(
            "%s: the frame range is not %d-%d" % ((path,) + PROJECT_RANGE)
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


def write_zip(ntp: str, downloader: str, archive: str) -> None:
    """Writes the downloadable zip file.

    It holds the .ntp, the download script and the empty footage folders.

    The entries have a fixed date and fixed permissions, so that the same
    project gives the same zip file.

    Args:
        ntp: The .ntp file.
        downloader: download-footage.py.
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
        for folder in ["footage/"] + [d + "/" for d in FOOTAGE_DIRS]:
            entry = zipfile.ZipInfo(folder, ZIP_DATE)
            # Unix, so that unzip keeps the modes wherever the zip is made.
            entry.create_system = 3
            # A directory, for Unix and for MS-DOS.
            entry.external_attr = (0o40755 << 16) | 0x10
            out.writestr(entry, b"")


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


def main() -> None:
    """Builds the project and saves it, then writes the zip file.

    Raises:
        SystemExit: The output folder or download-footage.py is missing, the
            project cannot be saved, or one of the steps fails.
    """
    folder = os.path.abspath(os.environ.get("MATCHGRADE_OUTDIR", "."))
    if not os.path.isdir(folder):
        raise SystemExit("no folder %s" % folder)
    here = os.environ.get("MATCHGRADE_DOCDIR", "") or script_folder()
    downloader = os.path.join(here, DOWNLOADER)
    if not os.path.isfile(downloader):
        raise SystemExit(
            "no %s: set MATCHGRADE_DOCDIR to the folder of make_project.py"
            % downloader
        )
    for footage in FOOTAGE_DIRS:
        os.makedirs(os.path.join(folder, footage), exist_ok=True)
    target = os.path.join(folder, NAME + ".ntp")
    app, engine = natron_app()
    binary = engine.Natron.ProjectFileFormatEnum.eProjectFileFormatBinary
    # The second save keeps the first as a backup, <target>.~1~, which is
    # removed unless it was there before.
    backup = target + ".~1~"
    had_backup = os.path.exists(backup)
    # Save first, so that [Project] is the folder of the .ntp while the Read
    # nodes are created.
    if not app.saveProjectAs(target, binary):
        raise SystemExit("cannot save %s" % target)
    app.addFormat(FORMAT)
    build(app)
    output_format = app.getProjectParam("outputFormat")
    if output_format is not None:
        output_format.set(FORMAT.split()[0])
    frame_range = app.getProjectParam("frameRange")
    if frame_range is not None:
        frame_range.setValue(PROJECT_RANGE[0], 0)
        frame_range.setValue(PROJECT_RANGE[1], 1)
    clear_ocio_path(app)
    if not app.saveProjectAs(target, binary):
        raise SystemExit("cannot save %s" % target)
    if not had_backup and os.path.exists(backup):
        os.remove(backup)
    clear_project_path(target)
    check_project(app, target)
    archive = os.path.join(folder, NAME + ".zip")
    write_zip(target, downloader, archive)
    print("saved %s and %s" % (target, archive))


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
