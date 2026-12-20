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
"""Makes the Natron project of ZDefocus-tutorial.md and its zip file.

The project is zdefocus-tutorial.ntp, and the zip file zdefocus-tutorial.zip.

NatronRenderer 2.6.0 or later runs this script headless, without network
access, in the folder where the project goes, which may be empty:

    NatronRenderer -t <path to>/make_project.py </dev/null

It builds the node graphs of the tutorial, one Backdrop per section, and
saves them in Natron's binary project format as zdefocus-tutorial.ntp, in the
current folder, or in the folder that the environment variable
ZDEFOCUS_OUTDIR names. Every file path in the project is relative to it,
through the [Project] variable: the plates are read from
footage/<shot>/<shot>_image.exr and footage/<shot>/<shot>_depth.exr next to
the .ntp, where download-footage.py puts them. The plates need not be there:
each Read node gets its frame range, its format and its colour settings from
this script. The project holds no image. The script loads the saved project
again to check it, then writes zdefocus-tutorial.zip, the file that is
downloaded: the .ntp, download-footage.py and the empty footage folder, which
it also makes next to the .ntp.

download-footage.py is the one next to this script, found through the
script's path on NatronRenderer's command line, or in the folder that
ZDEFOCUS_DOCDIR names. NatronRenderer -t does not pass the arguments after the
script to sys.argv (https://github.com/NatronGitHub/Natron/issues/3096), hence
the environment variables.

The OpenFX plug-ins of openfx-misc (ZDefocusCImg, DefocusCImg, Keyer, Merge,
Rectangle, Transform) and openfx-io (the reader) must be in the plug-in path.
"""

from __future__ import annotations

import os
import re
import sys
import zipfile
from typing import Any, Protocol

NAME = "zdefocus-tutorial"
DOWNLOADER = "download-footage.py"
FOOTAGE_DIR = "footage"
# The shots of the plates: their image and depth files, their size, and the
# inverse depth in focus (the R channel of the depth file: the disparity in
# pixels for the Spring shots, sp_*, and 1/z in 1/m for the Hypersim shots,
# hs_*).
SHOTS: dict[str, tuple[int, int, float]] = {
    "sp_0038_0101_creature": (1920, 1080, 6.016),
    "sp_0021_0103_ribs": (1920, 1080, 37.03),
    "sp_0005_0001_rackfocus": (1920, 1080, 14.64),
    "sp_0044_0015_forest": (1920, 1080, 21.17),
    "hs_054_001_lamps": (1024, 768, 0.21105),
    "hs_055_003_slats": (1024, 768, 0.29544),
    "hs_027_009_library": (1024, 768, 0.1751),
    "hs_010_009_bamboo": (1024, 768, 0.1764),
}


def read_files() -> dict[str, str]:
    """Returns the file of each Read node, by script name.

    Read<n> reads the image of shot n, ReadDepth<n> its depth, where <n> is
    the last word of the shot's name, capitalized.
    """
    reads: dict[str, str] = {}
    for shot in SHOTS:
        key = shot.split("_")[-1].capitalize()
        for prefix, kind in (("Read", "image"), ("ReadDepth", "depth")):
            reads[prefix + key] = "[Project]/footage/%s/%s_%s.exr" % (
                shot,
                shot,
                kind,
            )
    return reads


READS = read_files()

# The Read nodes' settings that the reader takes from the file: RGB and
# opaque, and scene-linear (the working space of Natron's default OpenColorIO
# configuration), so that neither the image nor the depth is converted.
READ_SETTINGS: dict[str, Any] = {
    "filePremult": 0,
    "outputPremult": 0,
    "outputComponents": 1,
    "ocioInputSpace": "scene_linear",
    "ocioOutputSpace": "scene_linear",
    "ParamExistingInstance": True,
}
# The lamps image is read as RGBA (opaque), like the Filter input of
# ZDefocusImageFilter, an RGBA Rectangle: ZDefocusCImg leaves the components
# of its output to the host, and Natron gives it those of the input that has
# the most, so an RGB Source with an RGBA Filter fails with "The Source and
# Output images have different numbers of components".
RGBA_READS = ("ReadLamps",)
OUTPUT_RGBA = 0  # the reader's Output Components, by index: RGBA
# The project's output format, that of the Spring shots, which Natron would
# take from the first Read node if its file were there: Natron's built-in HD
# format, 1920 by 1080 square pixels.
FORMAT = "HD"
# The project's frame range: the rack focus of the advanced topics animates
# the focus over it; every Read node holds its single image.
PROJECT_RANGE = (1, 48)

# ZDefocusCImg's choice options, by index (CImgZDefocus.cpp).
CHANNEL_G = 1
MATH_DEPTH = 1
OUTPUT_FOCAL_PLANE, OUTPUT_LAYER = 1, 2
FILTER_BLADED, FILTER_IMAGE = 1, 2
# Keyer's options, by index (Keyer.cpp).
KEYER_COLOR = 1
KEYER_INTERMEDIATE = 0

# The settings of the shots: Size 15 and Maximum Size 40 on the 1920-pixel
# Spring frames, Size 10 and Maximum Size 25 on the 1024-pixel Hypersim frames.
SPRING: dict[str, Any] = {"size": 15.0, "maxSize": 40.0}
HYPERSIM: dict[str, Any] = {"size": 10.0, "maxSize": 25.0}
# The depth of the creature, in metres: the depth file's G channel there,
# fx * 0.065 / 6.016 with the dataset's fx of 3232.32 pixels.
CREATURE_DEPTH = 34.92
# A point of the creature's body, in canonical coordinates (pixels from the
# bottom left), whose disparity is 6.0.
CREATURE_POINT = (1413.5, 691.5)
# The disparity of the girl's face in the creature and rack focus frames.
GIRL_CREATURE = 21.9
GIRL_RACK = 95.0

# The parameters of each ZDefocusCImg node, by script name: (shot, values).
ZDEFOCUS: dict[str, tuple[str, dict[str, Any]]] = {
    # 2. Connecting the image and the depth
    "ZDefocusDisparity": ("sp_0038_0101_creature", dict(SPRING)),
    "ZDefocusDepth": (
        "sp_0038_0101_creature",
        dict(
            SPRING,
            depthChannel=CHANNEL_G,
            depthType=MATH_DEPTH,
            focus=CREATURE_DEPTH,
        ),
    ),
    # 3. The focal plane
    "ZDefocusFocalPlane": (
        "sp_0038_0101_creature",
        dict(SPRING, output=OUTPUT_FOCAL_PLANE),
    ),
    "ZDefocusFocusPoint": (
        "sp_0038_0101_creature",
        dict(SPRING, useFocusPoint=True, focusPoint=CREATURE_POINT),
    ),
    # 5. Occlusion
    "ZDefocusNoFill": (
        "sp_0038_0101_creature",
        dict(SPRING, fillForeground=False),
    ),
    "ZDefocusSlats": ("hs_055_003_slats", dict(HYPERSIM)),
    "ZDefocusRibs": ("sp_0021_0103_ribs", dict(SPRING)),
    "ZDefocusLibrary": (
        "hs_027_009_library",
        dict(HYPERSIM, blurInside=False),
    ),
    # 6. Filter shapes
    "ZDefocusHighlights": (
        "sp_0038_0101_creature",
        dict(
            SPRING,
            focus=GIRL_CREATURE,
            bloomGamma=True,
            bloom=True,
            bloomThreshold=0.3,
            bloomGain=4.0,
        ),
    ),
    "ZDefocusLamps": (
        "hs_054_001_lamps",
        dict(HYPERSIM, filterType=FILTER_BLADED, blades=6, roundness=0.1),
    ),
    # 7. Layers
    "ZDefocusThreeLayers": (
        "sp_0021_0103_ribs",
        dict(SPRING, autoLayerSpacing=False, layers=3, layerCurve=0.0),
    ),
    "ZDefocusLayerSetup": (
        "sp_0021_0103_ribs",
        dict(
            SPRING,
            autoLayerSpacing=False,
            layers=3,
            layerCurve=0.0,
            output=OUTPUT_LAYER,
        ),
    ),
    # Advanced topics
    "ZDefocusBamboo": ("hs_010_009_bamboo", dict(HYPERSIM)),
    "ZDefocusRackFocus": ("sp_0005_0001_rackfocus", dict(SPRING)),
    "ZDefocusImageFilter": (
        "hs_054_001_lamps",
        dict(HYPERSIM, filterType=FILTER_IMAGE),
    ),
}
# The rack focus: the focus on the rock at the first frame, on the girl at
# the last.
RACK_KEYS = ((PROJECT_RANGE[0], 14.64), (PROJECT_RANGE[1], GIRL_RACK))

# 8. DefocusCImg in layers, on the library: the three layers of inverse depth
# (R of the depth file, 1/z): far (0, 0.125], z of 8 m or more; in focus
# (0.125, 0.2105], z from 4.75 to 8 m; near (0.2105, 1], z below 4.75 m. The
# Keyer, in Color mode with the key colour red, keys the R channel: its key is
# 1 on (Center + Tolerance (lower), Center + Tolerance (upper)], with no
# softness. Each layer has the blur of ZDefocusLibrary at its typical depth
# (11.5, 5.7 and 3 m): Size * |z_f/z - 1| with z_f = 5.71 m.
LAYERS: list[tuple[str, float, float, float]] = [
    # (name, lower bound, upper bound, DefocusCImg radius)
    ("Far", 0.0, 0.125, 5.0),
    ("Focus", 0.125, 0.2105, 0.0),
    ("Near", 0.2105, 1.0, 9.0),
]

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

    def getInput(self, index: int) -> Effect | None:
        """Returns the node connected to an input."""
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
        script_name: The script name, by which the tutorial names the node.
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
        label: The label of the input (Source, Depth, Filter, A, B).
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
    """Creates the Backdrop of a section of the tutorial.

    Args:
        app: Natron's app.
        script_name: The script name of the Backdrop.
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


def read(app: App, script_name: str, x: float, y: float) -> Effect:
    """Creates a Read node on one of the plates.

    Args:
        app: Natron's app.
        script_name: The script name, a key of READS.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The Read node cannot be created or lacks a parameter.
    """
    path = READS[script_name]
    filename = os.path.basename(path)
    label = filename[: -len(".exr")]
    node = create(app, "fr.inria.built-in.Read", script_name, label, x, y)
    param(node, "filename").set(path)
    # Set the frame range, which the reader cannot find when the file is not
    # there yet: one image, frame 1, held before and after it (the default).
    param(node, "originalFrameRange").set(1, 1)
    param(node, "firstFrame").set(1)
    param(node, "lastFrame").set(1)
    param(node, "startingTime").set(1)
    # And what the reader would find in the file; ParamExistingInstance tells
    # it that these are set, so that it does not guess them again.
    set_params(node, READ_SETTINGS)
    if script_name in RGBA_READS:
        param(node, "outputComponents").set(OUTPUT_RGBA)
    param(node, "userTextArea").set("<Natron>(%s)</Natron>" % filename)
    return node


def zdefocus(
    app: App,
    script_name: str,
    reads: dict[str, Effect],
    x: float,
    y: float,
) -> Effect:
    """Creates a ZDefocusCImg node on the image and depth of a shot.

    Args:
        app: Natron's app.
        script_name: The script name, a key of ZDEFOCUS.
        reads: The Read nodes, by script name.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The node cannot be created, set or connected.
    """
    shot, values = ZDEFOCUS[script_name]
    key = shot.split("_")[-1].capitalize()
    label = script_name[len("ZDefocus") :]
    node = create(
        app,
        "net.sf.cimg.CImgZDefocus",
        script_name,
        "ZDefocusCImg (%s)" % label,
        x,
        y,
    )
    connect(node, "Source", reads["Read" + key])
    connect(node, "Depth", reads["ReadDepth" + key])
    set_params(node, dict({"focus": SHOTS[shot][2]}, **values))
    return node


def build_layers(
    app: App, reads: dict[str, Effect], x: float, y: float
) -> None:
    """Builds the layered DefocusCImg graph of the library.

    Args:
        app: Natron's app.
        reads: The Read nodes, by script name.
        x: The left of the graph.
        y: The top of the graph.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    image, depth = reads["ReadLibrary"], reads["ReadDepthLibrary"]
    below: Effect | None = None
    for i, (name, low, high, radius) in enumerate(LAYERS):
        column = x + 200 * i
        keyer = create(
            app,
            "net.sf.openfx.KeyerPlugin",
            "Key" + name,
            "Keyer (%s)" % name.lower(),
            column,
            y,
        )
        connect(keyer, "Source", depth)
        centre = (low + high) / 2
        set_params(
            keyer,
            {
                "mode": KEYER_COLOR,
                "keyColor": (1.0, 0.0, 0.0),
                "softnessLower": 0.0,
                "toleranceLower": low - centre,
                "center": centre,
                "toleranceUpper": high - centre,
                "softnessUpper": 0.0,
                "show": KEYER_INTERMEDIATE,
            },
        )
        matte = create(
            app,
            "net.sf.openfx.MergePlugin",
            "Matte" + name,
            "Merge (image in %s key)" % name.lower(),
            column,
            y + 100,
        )
        param(matte, "operation").set("in")
        connect(matte, "A", image)
        connect(matte, "B", keyer)
        layer = matte
        if radius > 0:
            layer = create(
                app,
                "net.sf.cimg.CImgDefocus",
                "Defocus" + name,
                "DefocusCImg (%s)" % name.lower(),
                column,
                y + 200,
            )
            connect(layer, "Source", matte)
            param(layer, "defocus").set(radius)
        if below is None:
            below = layer
            continue
        over = create(
            app,
            "net.sf.openfx.MergePlugin",
            "Over" + name,
            "Merge (%s over)" % name.lower(),
            column,
            y + 300,
        )
        param(over, "operation").set("over")
        connect(over, "A", layer)
        connect(over, "B", below)
        below = over


def build(app: App) -> dict[str, Effect]:
    """Builds the graphs of the tutorial's sections.

    Args:
        app: Natron's app.

    Returns:
        The Read nodes, by script name.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    reads: dict[str, Effect] = {}
    # The Read nodes, in two rows at the top: the images, then the depths.
    for i, shot in enumerate(SHOTS):
        key = shot.split("_")[-1].capitalize()
        reads["Read" + key] = read(app, "Read" + key, 300 * i, -400)
        reads["ReadDepth" + key] = read(app, "ReadDepth" + key, 300 * i, -300)
    section(
        app, "SectionPlates", "The plates and the project", -50, -500, 2450, 300
    )

    sections = [
        (
            "Connecting",
            "Connecting the image and the depth",
            ["ZDefocusDisparity", "ZDefocusDepth"],
        ),
        (
            "FocalPlane",
            "Choosing and showing the focal plane",
            ["ZDefocusFocalPlane", "ZDefocusFocusPoint"],
        ),
        (
            "Occlusion",
            "Occlusion",
            [
                "ZDefocusNoFill",
                "ZDefocusSlats",
                "ZDefocusRibs",
                "ZDefocusLibrary",
            ],
        ),
        ("Filters", "Filter shapes", ["ZDefocusHighlights", "ZDefocusLamps"]),
        ("Layers", "Layers", ["ZDefocusThreeLayers", "ZDefocusLayerSetup"]),
        (
            "Advanced",
            "Advanced topics",
            ["ZDefocusBamboo", "ZDefocusRackFocus", "ZDefocusImageFilter"],
        ),
    ]
    x = -50
    nodes: dict[str, Effect] = {}
    for script_name, title, names in sections:
        width = 250 * len(names) + 50
        section(app, "Section" + script_name, title, x, -100, width, 300)
        for i, name in enumerate(names):
            nodes[name] = zdefocus(app, name, reads, x + 50 + 250 * i, 0)
        x += width + 50

    # The rack focus: two keyframes of the focus.
    focus = param(nodes["ZDefocusRackFocus"], "focus")
    for time, value in RACK_KEYS:
        focus.setValueAtTime(value, time, 0)
    # The Image filter: a rectangle turned by 45 degrees, a diamond, as the
    # Filter input.
    rect = create(
        app,
        "net.sf.openfx.Rectangle",
        "FilterRectangle",
        "Rectangle",
        x - 250,
        150,
    )
    set_params(rect, {"bottomLeft": (0.0, 0.0), "size": (64.0, 64.0)})
    turn = create(
        app,
        "net.sf.openfx.TransformPlugin",
        "FilterTurn",
        "Transform (45 degrees)",
        x - 250,
        250,
    )
    connect(turn, "Source", rect)
    set_params(
        turn,
        {
            "rotate": 45.0,
            "center": (32.0, 32.0),
            "transformCenterChanged": True,
        },
    )
    connect(nodes["ZDefocusImageFilter"], "Filter", turn)

    section(
        app, "SectionDefocusLayers", "DefocusCImg in short", -50, 300, 700, 500
    )
    build_layers(app, reads, 0, 400)
    return reads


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
            READS, a ZDefocusCImg node lost its inputs, its focus or its Math,
            the rack focus lost its keyframes, the output format or the frame
            range is not the project's, or Natron did not set [Project] again.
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
    for name, (shot, values) in ZDEFOCUS.items():
        node = loaded.getNode(name)
        if node is None:
            raise SystemExit("%s: %s is missing" % (path, name))
        for index in (0, 1):
            if node.getInput(index) is None:
                raise SystemExit(
                    "%s: %s lost its input %d" % (path, name, index)
                )
        expected = dict({"focus": SHOTS[shot][2]}, **values)
        for key in ("focus", "depthType", "size", "maxSize"):
            if key not in expected or name == "ZDefocusRackFocus":
                continue
            got = param(node, key).getValue()
            if abs(float(got) - float(expected[key])) > 1e-6:
                raise SystemExit(
                    "%s: %s has %s %r, expected %r"
                    % (path, name, key, got, expected[key])
                )
    rack = loaded.getNode("ZDefocusRackFocus")
    if rack is None:
        raise SystemExit("%s: ZDefocusRackFocus is missing" % path)
    for time, value in RACK_KEYS:
        got = param(rack, "focus").getValueAtTime(time, 0)
        if abs(float(got) - value) > 1e-6:
            raise SystemExit(
                "%s: the rack focus is %r at frame %d, expected %r"
                % (path, got, time, value)
            )
    for name, _, _, _ in LAYERS:
        if loaded.getNode("Matte" + name) is None:
            raise SystemExit("%s: Matte%s is missing" % (path, name))
    output_format = loaded.getProjectParam("outputFormat")
    if output_format is None or output_format.getValueID() != FORMAT:
        raise SystemExit(
            "%s: the output format is %s, not %s"
            % (
                path,
                None if output_format is None else output_format.getValueID(),
                FORMAT,
            )
        )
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

    It holds the .ntp, the download script and the empty footage folder.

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
        entry = zipfile.ZipInfo(FOOTAGE_DIR + "/", ZIP_DATE)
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
    folder = os.path.abspath(os.environ.get("ZDEFOCUS_OUTDIR", "."))
    if not os.path.isdir(folder):
        raise SystemExit("no folder %s" % folder)
    here = os.environ.get("ZDEFOCUS_DOCDIR", "") or script_folder()
    downloader = os.path.join(here, DOWNLOADER)
    if not os.path.isfile(downloader):
        raise SystemExit(
            "no %s: set ZDEFOCUS_DOCDIR to the folder of make_project.py"
            % downloader
        )
    os.makedirs(os.path.join(folder, FOOTAGE_DIR), exist_ok=True)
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
    build(app)
    output_format = app.getProjectParam("outputFormat")
    if output_format is not None:
        output_format.set(FORMAT)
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
