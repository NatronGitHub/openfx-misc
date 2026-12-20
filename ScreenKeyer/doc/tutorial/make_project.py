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
"""Makes screenkeyer-tutorial.ntp and screenkeyer-tutorial.zip, the Natron project of ScreenKeyer-tutorial.md.

NatronRenderer 2.6.0 or later runs this script headless, without network access, from the folder where the project
goes (the folder that holds, or will hold, the footage/ folder of the plates):

    NatronRenderer -t <path to>/make_project.py </dev/null

It builds the node graphs of the tutorial, one Backdrop per section, and saves them in Natron's default project format,
the binary one, as screenkeyer-tutorial.ntp. Every file path in the project is relative to it, through the [Project]
variable: the plates are read from footage/<shot>/<shot>_00010.exr next to the .ntp, and the background is a Ramp
node, so the project holds no image of its own, and the plates need not exist when it is made. The script loads the
saved project again to check it, then writes screenkeyer-tutorial.zip, the file that is downloaded: the .ntp and
download-footage.py at its top, and the empty footage/<shot>/ folders, where download-footage.py puts the plates. It
also copies download-footage.py and makes the empty footage/<shot>/ folders next to the .ntp.

download-footage.py is the one next to this script, found through the script's path on NatronRenderer's command line,
or in the folder that the environment variable SCREENKEYER_DOCDIR names.

The output folder is the one that the environment variable SCREENKEYER_OUTDIR names, or else the current folder.
NatronRenderer -t does not pass the arguments after the script to sys.argv
(https://github.com/NatronGitHub/Natron/issues/3096); once it does, the folder can also be given as the argument after
the script, NatronRenderer -t make_project.py <outdir>, which then comes first.

The OpenFX plug-ins of openfx-misc (ScreenKeyer, Ramp) and openfx-io (the reader) must be in the plug-in path.
"""

from __future__ import annotations

import os
import re
import shutil
import sys
import zipfile
from typing import Any, Protocol, cast

NAME = "screenkeyer-tutorial"
DOWNLOADER = "download-footage.py"
SHOTS = ("02_3a", "02_3c", "04_2a", "04_5a")
FOOTAGE = "[Project]/footage/%s/%s_00010.exr"
# The project holds no absolute path. Natron keeps the [OCIO] and [Project] folders in the projectPaths parameter and
# sets both when it loads a project, [Project] to the folder of the .ntp and [OCIO] to that of the colour configuration
# in use, so their saved values are never used. [OCIO] is emptied in the project before it is saved. [Project] can't
# be, because saving sets it to the folder of the .ntp: its value is emptied in the saved file, where the parameter is
# one string preceded by its length, as Natron's portable binary archive writes it (Engine/PortableBinaryArchive.h in
# Natron). The script then loads the file again, to check that it opens.
# Workaround for https://github.com/NatronGitHub/Natron/issues/3097 ([Project] is saved as an absolute path): remove
# the splice (clear_project_path, encode_length, SAVED_PATHS, EMPTY_PATHS), and keep the reload check, once it is fixed.
OCIO_PATH = re.compile(r"<Name>OCIO</Name><Value>[^<]*</Value>")
SAVED_PATHS = re.compile(rb"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value>[^<]*</Value>")
EMPTY_PATHS = b"<Name>OCIO</Name><Value></Value><Name>Project</Name><Value></Value>"
# The date of every entry of the zip file, so that a rebuild gives the same file.
ZIP_DATE = (2026, 1, 1, 0, 0, 0)
HEIGHT = 1012  # the plates are 1920 by 1012 pixels; Natron's y axis points up
FORMAT = "TearsOfSteel 1920x1012 1"

# The settings of each section, as in doc/tutorial_figures.py (the final ones of each section).
WALK_THROUGH = {"screenColor": (0.027, 0.25, 0.056), "screenGain": 1.1, "screenClipMin": 0.1,
                "screenClipMax": 0.85, "screenPreBlur": 1.5}
UNEVEN = {"screenColor": (0.128, 0.245, 0.080), "screenGain": 1.3}
MARKERS = {"screenColor": (0.0071, 0.1824, 0.0139), "screenClipMin": 0.1, "screenClipMax": 0.9,
           "screenDespotWhite": 20.0}
MOTION = {"screenColor": (0.149, 0.274, 0.0875), "screenClipMin": 0.15, "screenClipMax": 0.9,
          "screenPreBlur": 1.5}
# The curtain of 04_2a, which belongs to the screen: the polygon of the inside mask of the tutorial's exercise, which
# keeps the curtain as if it were a green object of the foreground; (x, y) in pixels from the top left of the plate.
CURTAIN_POLYGON = [(488.0, 536.0), (497.0, 540.0), (619.0, 1012.0), (488.0, 1012.0)]
# The background: a vertical dusk gradient (linear values), as in doc/tutorial_figures.py.
SKY_TOP = (0.05, 0.09, 0.22)
SKY_BOTTOM = (0.55, 0.30, 0.16)

# The View, InM Component and Inside Replace option indices of ScreenKeyer.
VIEW_STATUS = 6
VIEW_COMPOSITE = 9
COMPONENT_ALPHA = 3
REPLACE_SOURCE = 1


class Param(Protocol):
    """The part of Natron's Param classes that this script uses."""

    def set(self, *values: Any) -> None:
        """Sets the value."""
        ...

    def getValue(self) -> Any:
        """Returns the value."""
        ...

    def getValueID(self) -> str:
        """Returns the option ID of the value of a ChoiceParam."""
        ...

    def setValue(self, value: float, dimension: int) -> None:
        """Sets the value of one dimension."""
        ...


class Bezier(Protocol):
    """The part of Natron's BezierCurve that this script uses."""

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
    """The part of Natron's Roto that this script uses."""

    def createBezier(self, x: float, y: float, time: int) -> Bezier:
        """Creates a shape with one control point."""
        ...


class Effect(Protocol):
    """The part of Natron's Effect that this script uses."""

    def getParam(self, name: str) -> Param | None:
        """Returns a parameter by script name."""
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

    def getRotoContext(self) -> Roto | None:
        """Returns the Roto context of a Roto node."""
        ...


class App(Protocol):
    """The part of Natron's App that this script uses."""

    def createNode(self, plugin_id: str) -> Effect | None:
        """Creates a node."""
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
    """Returns Natron's app object and the NatronEngine module, which NatronRenderer provides.

    Returns:
        The app and the module.
    """
    import __main__

    engine = sys.modules["NatronEngine"]
    return cast(App, getattr(__main__, "app")), engine


def param(node: Effect, name: str) -> Param:
    """Returns a parameter of a node, or stops if it has none of that name.

    Args:
        node: The node.
        name: The script name of the parameter.

    Returns:
        The parameter.
    """
    p = node.getParam(name)
    if p is None:
        raise SystemExit("no parameter %s" % name)
    return p


def create(app: App, plugin_id: str, label: str, x: float, y: float) -> Effect:
    """Creates a node, labels it and places it in the node graph.

    Args:
        app: Natron's app.
        plugin_id: The plug-in identifier.
        label: The label.
        x: The horizontal position in the node graph.
        y: The vertical position in the node graph.

    Returns:
        The node.
    """
    node = app.createNode(plugin_id)
    if node is None:
        raise SystemExit("cannot create %s: is its plug-in in the plug-in path?" % plugin_id)
    node.setLabel(label)
    node.setPosition(x, y)
    return node


def connect(node: Effect, label: str, source: Effect) -> None:
    """Connects a node to the input of another, by the input's label.

    Args:
        node: The node whose input is connected.
        label: The label of the input (Source, InM, OutM, Bg).
        source: The node connected to it.
    """
    for i in range(node.getMaxInputCount()):
        if node.getInputLabel(i) == label:
            if not node.connectInput(i, source):
                raise SystemExit("cannot connect input %s" % label)
            return
    raise SystemExit("no input %s" % label)


def set_params(node: Effect, values: dict[str, Any]) -> None:
    """Sets parameters of a node.

    Args:
        node: The node.
        values: The values by script name: a number, a boolean or a tuple of numbers.
    """
    for name, value in values.items():
        if isinstance(value, tuple):
            p = param(node, name)
            for dimension, v in enumerate(cast(tuple[float, ...], value)):
                p.setValue(v, dimension)
        else:
            param(node, name).set(value)


def section(app: App, title: str, x: float, y: float, w: float, h: float) -> None:
    """Creates the Backdrop of a section.

    Args:
        app: Natron's app.
        title: The title of the section in the tutorial.
        x: The left of the Backdrop in the node graph.
        y: The top of the Backdrop in the node graph.
        w: The width.
        h: The height.
    """
    backdrop = create(app, "fr.inria.built-in.BackDrop", title, x, y)
    backdrop.setSize(w, h)


def keyer(app: App, shot: str, values: dict[str, Any], view: int, background: Effect, x: float, y: float) -> Effect:
    """Creates the Read node of a shot and a ScreenKeyer below it.

    Args:
        app: Natron's app.
        shot: The shot.
        values: The parameter values of the ScreenKeyer.
        view: The View option index.
        background: The node connected to the Bg input.
        x: The horizontal position of the nodes.
        y: The vertical position of the Read node.

    Returns:
        The ScreenKeyer node.
    """
    read = create(app, "fr.inria.built-in.Read", "Plate %s" % shot, x, y)
    param(read, "filename").set(FOOTAGE % (shot, shot))
    key = create(app, "net.sf.openfx.ScreenKeyer", "ScreenKeyer %s" % shot, x, y + 150)
    connect(key, "Source", read)
    connect(key, "Bg", background)
    set_params(key, values)
    param(key, "show").set(view)
    return key


def encode_length(length: int) -> bytes:
    """Encodes a string length as Natron's portable binary archive does.

    The archive stores an integer as a signed byte count followed by the magnitude, little-endian, in as few bytes as
    it needs (Engine/PortableBinaryArchive.cpp in Natron).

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
    """Empties the [OCIO] folder in the projectPaths parameter, before the project is saved.

    Args:
        app: Natron's app.
    """
    paths = app.getProjectParam("projectPaths")
    if paths is None:
        raise SystemExit("the project has no projectPaths parameter")
    paths.set(OCIO_PATH.sub("<Name>OCIO</Name><Value></Value>", str(paths.getValue())))


# Workaround for https://github.com/NatronGitHub/Natron/issues/3097 ([Project] is saved as an absolute path); remove
# this splice, and keep the reload check, once it is fixed.
def clear_project_path(path: str) -> None:
    """Empties the saved [Project] folder in a binary .ntp file.

    Args:
        path: The .ntp file, saved in the binary format with an empty [OCIO] folder.

    Raises:
        SystemExit: The file has not exactly one projectPaths string, or its length is not where it should be.
    """
    with open(path, "rb") as ntp:
        project = ntp.read()
    found = list(SAVED_PATHS.finditer(project))
    if len(found) != 1:
        raise SystemExit("%s: expected one projectPaths string, found %d" % (path, len(found)))
    old = found[0]
    prefix = encode_length(len(old.group(0)))
    if project[old.start() - len(prefix):old.start()] != prefix:
        raise SystemExit("%s: the projectPaths string has no length before it" % path)
    project = project[:old.start() - len(prefix)] + encode_length(len(EMPTY_PATHS)) + EMPTY_PATHS + project[old.end():]
    with open(path, "wb") as ntp:
        ntp.write(project)


def check_project(app: App, path: str) -> None:
    """Loads the saved project again and checks it.

    The output format is stored after the projectPaths string that clear_project_path rewrites, so a wrong length
    there would show in it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, its Read nodes are not those of the four plates, its output format is not
            the plates' or Natron did not set [Project] again.
    """
    loaded = app.loadProject(path)
    if loaded is None:
        raise SystemExit("%s does not load" % path)
    reads = sorted(str(param(node, "filename").getValue()) for node in loaded.getChildren()
                   if node.getPluginID() == "fr.inria.built-in.Read")
    if reads != sorted(FOOTAGE % (shot, shot) for shot in SHOTS):
        raise SystemExit("%s: unexpected Read nodes %s" % (path, reads))
    output_format = loaded.getProjectParam("outputFormat")
    if output_format is None or output_format.getValueID() != FORMAT.split()[0]:
        raise SystemExit("%s: the output format is not %s" % (path, FORMAT))
    paths = loaded.getProjectParam("projectPaths")
    if paths is None or re.search(r"<Name>Project</Name><Value>[^<]+</Value>", str(paths.getValue())) is None:
        raise SystemExit("%s: [Project] is not set after loading" % path)


def write_zip(ntp: str, downloader: str, archive: str) -> None:
    """Writes the downloadable zip file: the .ntp, the download script and the empty footage/<shot>/ folders.

    The entries have a fixed date and fixed permissions, so that the same project gives the same zip file.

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
        for folder in ["footage/"] + ["footage/%s/" % shot for shot in SHOTS]:
            entry = zipfile.ZipInfo(folder, ZIP_DATE)
            # Unix, so that unzip keeps the modes wherever the zip is made.
            entry.create_system = 3
            entry.external_attr = (0o40755 << 16) | 0x10  # a directory, for Unix and for MS-DOS
            out.writestr(entry, b"")


def output_dir(argv: list[str]) -> str:
    """Returns the folder where the project and the zip file go.

    Args:
        argv: The command line, which Natron gives as sys.argv: NatronRenderer -t make_project.py [<outdir>].

    Returns:
        The folder: the argument after the script, if NatronRenderer passed one; otherwise $SCREENKEYER_OUTDIR, or the
        current folder.

    Raises:
        SystemExit: The folder does not exist.
    """
    # NatronRenderer -t does not pass the arguments after the script to sys.argv
    # (https://github.com/NatronGitHub/Natron/issues/3096): until it does, $SCREENKEYER_OUTDIR or the current folder is
    # used. Once it is fixed, the argument is the way to name the folder, and this note goes.
    rest: list[str] = []
    for option in ("-t", "--interpreter"):
        if option in argv:
            rest = argv[argv.index(option) + 2:]
            break
    folder = os.path.abspath(rest[0] if rest else os.environ.get("SCREENKEYER_OUTDIR", "."))
    if not os.path.isdir(folder):
        raise SystemExit("no folder %s" % folder)
    return folder


def script_folder(argv: list[str]) -> str:
    """Returns the folder of this script, from NatronRenderer's command line.

    NatronRenderer -t runs the script without __file__; its path is the argument
    after -t (or --interpreter).

    Args:
        argv: The command line, which Natron gives as sys.argv.

    Returns:
        The folder, or an empty string if the command line does not name it.
    """
    for option, value in zip(argv, argv[1:]):
        if option in ("-t", "--interpreter") and os.path.isfile(value):
            return os.path.dirname(os.path.abspath(value))
    return ""


def main() -> None:
    """Builds the project and saves it, then writes the zip file.

    Raises:
        SystemExit: download-footage.py is missing, the project cannot be saved, or one of the steps fails.
    """
    folder = output_dir(sys.argv)
    here = os.environ.get("SCREENKEYER_DOCDIR", "") or script_folder(sys.argv)
    downloader = os.path.join(here, DOWNLOADER)
    if not os.path.isfile(downloader):
        raise SystemExit("no %s: set SCREENKEYER_DOCDIR to the folder of make_project.py" % downloader)
    for shot in SHOTS:
        os.makedirs(os.path.join(folder, "footage", shot), exist_ok=True)
    copy = os.path.join(folder, DOWNLOADER)
    if os.path.abspath(copy) != os.path.abspath(downloader):
        shutil.copyfile(downloader, copy)
        os.chmod(copy, 0o755)
    target = os.path.join(folder, NAME + ".ntp")
    app, engine = natron_app()
    binary = engine.Natron.ProjectFileFormatEnum.eProjectFileFormatBinary
    # The second save keeps the first as a backup, <target>.~1~, which is removed unless it was there before.
    backup = target + ".~1~"
    had_backup = os.path.exists(backup)
    # Save first, so that [Project] is the directory of the .ntp while the Read nodes are created.
    if not app.saveProjectAs(target, binary):
        raise SystemExit("cannot save %s" % target)
    app.addFormat(FORMAT)
    output_format = app.getProjectParam("outputFormat")
    if output_format is not None:
        output_format.set(FORMAT.split()[0])

    background = create(app, "net.sf.openfx.Ramp", "Background (dusk gradient)", 0, -200)
    set_params(background, {"point0": (0.0, 0.0), "color0": (*SKY_BOTTOM, 1.0),
                            "point1": (0.0, float(HEIGHT)), "color1": (*SKY_TOP, 1.0)})

    section(app, "A walk-through on shot 02_3c", -100, -50, 300, 400)
    keyer(app, "02_3c", WALK_THROUGH, VIEW_COMPOSITE, background, 0, 0)

    section(app, "An uneven screen: shot 02_3a", 250, -50, 300, 400)
    keyer(app, "02_3a", UNEVEN, VIEW_STATUS, background, 350, 0)

    section(app, "Tracking markers and a green curtain: shot 04_2a", 600, -50, 450, 400)
    curtain = keyer(app, "04_2a", {**MARKERS, "insideComponent": COMPONENT_ALPHA, "insideReplace": REPLACE_SOURCE},
                    VIEW_COMPOSITE, background, 700, 0)
    roto = create(app, "fr.inria.built-in.Roto", "Curtain (inside mask, exercise)", 900, 0)
    context = roto.getRotoContext()
    if context is None:
        raise SystemExit("the Roto node has no Roto context")
    (x0, y0), *rest = CURTAIN_POLYGON
    shape = context.createBezier(x0, HEIGHT - y0, 0)
    for x, y in rest:
        shape.addControlPoint(x, HEIGHT - y)
    shape.setCurveFinished(True)
    shape.setScriptName("Curtain")
    connect(curtain, "InM", roto)

    section(app, "Motion blur and spill: shot 04_5a", 1100, -50, 300, 400)
    keyer(app, "04_5a", MOTION, VIEW_COMPOSITE, background, 1200, 0)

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
