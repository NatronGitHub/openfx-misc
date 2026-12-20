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
ZDEFOCUS_DOCDIR names. The helpers that this script shares with the other
tutorials' generators are doc/tutorial_project.py at the top of openfx-misc,
found the same way, so the script runs from a checkout of openfx-misc.
NatronRenderer -t does not pass the arguments after the script to sys.argv
(https://github.com/NatronGitHub/Natron/issues/3096), hence the environment
variables.

The OpenFX plug-ins of openfx-misc (ZDefocusCImg, DefocusCImg, Keyer, Merge,
Rectangle, Transform) and openfx-io (the reader) must be in the plug-in path.
"""

from __future__ import annotations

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


# The folder of this script, which holds download-footage.py: from the path of
# the script on NatronRenderer's command line, or else $ZDEFOCUS_DOCDIR.
HERE = script_folder() or os.environ.get("ZDEFOCUS_DOCDIR", "")
if not HERE:
    raise SystemExit(
        "no download-footage.py: set ZDEFOCUS_DOCDIR to the folder of "
        "make_project.py"
    )
# The helpers that the tutorials' scripts share, doc/tutorial_project.py at
# the top of openfx-misc, are found from it (no __pycache__ is written there).
HELPERS = os.path.normpath(os.path.join(HERE, *[os.pardir] * 4, "doc"))
if not os.path.isfile(os.path.join(HELPERS, "tutorial_project.py")):
    raise SystemExit(
        "no %s: run NatronRenderer -t with the path of make_project.py in a "
        "checkout of openfx-misc" % os.path.join(HELPERS, "tutorial_project.py")
    )
sys.path.insert(0, HELPERS)
sys.dont_write_bytecode = True
import tutorial_project  # noqa: E402  # pyright: ignore[reportMissingImports]

NAME = "zdefocus-tutorial"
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


def read_patterns() -> dict[str, str]:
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


READS = read_patterns()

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


def read(
    app: tutorial_project.App, script_name: str, x: float, y: float
) -> tutorial_project.Effect:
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
    node = tutorial_project.create(
        app, "fr.inria.built-in.Read", script_name, label, x, y
    )
    tutorial_project.param(node, "filename").set(path)
    # Set the frame range, which the reader cannot find when the file is not
    # there yet: one image, frame 1, held before and after it (the default).
    tutorial_project.param(node, "originalFrameRange").set(1, 1)
    tutorial_project.param(node, "firstFrame").set(1)
    tutorial_project.param(node, "lastFrame").set(1)
    tutorial_project.param(node, "startingTime").set(1)
    # And what the reader would find in the file; ParamExistingInstance tells
    # it that these are set, so that it does not guess them again.
    tutorial_project.set_params(node, READ_SETTINGS)
    if script_name in RGBA_READS:
        tutorial_project.param(node, "outputComponents").set(OUTPUT_RGBA)
    tutorial_project.param(node, "userTextArea").set(
        "<Natron>(%s)</Natron>" % filename
    )
    return node


def zdefocus(
    app: tutorial_project.App,
    script_name: str,
    reads: dict[str, tutorial_project.Effect],
    x: float,
    y: float,
) -> tutorial_project.Effect:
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
    node = tutorial_project.create(
        app,
        "net.sf.cimg.CImgZDefocus",
        script_name,
        "ZDefocusCImg (%s)" % label,
        x,
        y,
    )
    tutorial_project.connect(node, "Source", reads["Read" + key])
    tutorial_project.connect(node, "Depth", reads["ReadDepth" + key])
    tutorial_project.set_params(node, dict({"focus": SHOTS[shot][2]}, **values))
    return node


def build_layers(
    app: tutorial_project.App,
    reads: dict[str, tutorial_project.Effect],
    x: float,
    y: float,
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
    below: tutorial_project.Effect | None = None
    for i, (name, low, high, radius) in enumerate(LAYERS):
        column = x + 200 * i
        keyer = tutorial_project.create(
            app,
            "net.sf.openfx.KeyerPlugin",
            "Key" + name,
            "Keyer (%s)" % name.lower(),
            column,
            y,
        )
        tutorial_project.connect(keyer, "Source", depth)
        centre = (low + high) / 2
        tutorial_project.set_params(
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
        matte = tutorial_project.create(
            app,
            "net.sf.openfx.MergePlugin",
            "Matte" + name,
            "Merge (image in %s key)" % name.lower(),
            column,
            y + 100,
        )
        tutorial_project.param(matte, "operation").set("in")
        tutorial_project.connect(matte, "A", image)
        tutorial_project.connect(matte, "B", keyer)
        layer = matte
        if radius > 0:
            layer = tutorial_project.create(
                app,
                "net.sf.cimg.CImgDefocus",
                "Defocus" + name,
                "DefocusCImg (%s)" % name.lower(),
                column,
                y + 200,
            )
            tutorial_project.connect(layer, "Source", matte)
            tutorial_project.param(layer, "defocus").set(radius)
        if below is None:
            below = layer
            continue
        over = tutorial_project.create(
            app,
            "net.sf.openfx.MergePlugin",
            "Over" + name,
            "Merge (%s over)" % name.lower(),
            column,
            y + 300,
        )
        tutorial_project.param(over, "operation").set("over")
        tutorial_project.connect(over, "A", layer)
        tutorial_project.connect(over, "B", below)
        below = over


def build(app: tutorial_project.App) -> dict[str, tutorial_project.Effect]:
    """Builds the graphs of the tutorial's sections.

    Args:
        app: Natron's app.

    Returns:
        The Read nodes, by script name.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    reads: dict[str, tutorial_project.Effect] = {}
    # The Read nodes, in two rows at the top: the images, then the depths.
    for i, shot in enumerate(SHOTS):
        key = shot.split("_")[-1].capitalize()
        reads["Read" + key] = read(app, "Read" + key, 300 * i, -400)
        reads["ReadDepth" + key] = read(app, "ReadDepth" + key, 300 * i, -300)
    tutorial_project.section(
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
    nodes: dict[str, tutorial_project.Effect] = {}
    for script_name, title, names in sections:
        width = 250 * len(names) + 50
        tutorial_project.section(
            app, "Section" + script_name, title, x, -100, width, 300
        )
        for i, name in enumerate(names):
            nodes[name] = zdefocus(app, name, reads, x + 50 + 250 * i, 0)
        x += width + 50

    # The rack focus: two keyframes of the focus.
    focus = tutorial_project.param(nodes["ZDefocusRackFocus"], "focus")
    for time, value in RACK_KEYS:
        focus.setValueAtTime(value, time, 0)
    # The Image filter: a rectangle turned by 45 degrees, a diamond, as the
    # Filter input.
    rect = tutorial_project.create(
        app,
        "net.sf.openfx.Rectangle",
        "FilterRectangle",
        "Rectangle",
        x - 250,
        150,
    )
    tutorial_project.set_params(
        rect, {"bottomLeft": (0.0, 0.0), "size": (64.0, 64.0)}
    )
    turn = tutorial_project.create(
        app,
        "net.sf.openfx.TransformPlugin",
        "FilterTurn",
        "Transform (45 degrees)",
        x - 250,
        250,
    )
    tutorial_project.connect(turn, "Source", rect)
    tutorial_project.set_params(
        turn,
        {
            "rotate": 45.0,
            "center": (32.0, 32.0),
            "transformCenterChanged": True,
        },
    )
    tutorial_project.connect(nodes["ZDefocusImageFilter"], "Filter", turn)

    tutorial_project.section(
        app, "SectionDefocusLayers", "DefocusCImg in short", -50, 300, 700, 500
    )
    build_layers(app, reads, 0, 400)
    return reads


def check_project(app: tutorial_project.App, path: str) -> tutorial_project.App:
    """Loads the saved project again and checks it.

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
    loaded = tutorial_project.load_project(app, path, FORMAT, PROJECT_RANGE)
    reads = tutorial_project.read_files(loaded)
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
            got = tutorial_project.param(node, key).getValue()
            if abs(float(got) - float(expected[key])) > 1e-6:
                raise SystemExit(
                    "%s: %s has %s %r, expected %r"
                    % (path, name, key, got, expected[key])
                )
    rack = loaded.getNode("ZDefocusRackFocus")
    if rack is None:
        raise SystemExit("%s: ZDefocusRackFocus is missing" % path)
    for time, value in RACK_KEYS:
        got = tutorial_project.param(rack, "focus").getValueAtTime(time, 0)
        if abs(float(got) - value) > 1e-6:
            raise SystemExit(
                "%s: the rack focus is %r at frame %d, expected %r"
                % (path, got, time, value)
            )
    for name, _, _, _ in LAYERS:
        if loaded.getNode("Matte" + name) is None:
            raise SystemExit("%s: Matte%s is missing" % (path, name))
    return loaded


def main() -> None:
    """Builds the project and saves it, then writes the zip file.

    Raises:
        SystemExit: The output folder or download-footage.py is missing, the
            project cannot be saved, or one of the steps fails.
    """
    folder = os.path.abspath(os.environ.get("ZDEFOCUS_OUTDIR", "."))
    if not os.path.isdir(folder):
        raise SystemExit("no folder %s" % folder)
    downloader = tutorial_project.downloader_path(HERE, "ZDEFOCUS_DOCDIR")
    os.makedirs(os.path.join(folder, FOOTAGE_DIR), exist_ok=True)
    target = os.path.join(folder, NAME + ".ntp")
    app = tutorial_project.natron_app()
    had_backup = tutorial_project.start_project(app, target)
    build(app)
    output_format = app.getProjectParam("outputFormat")
    if output_format is not None:
        output_format.set(FORMAT)
    frame_range = app.getProjectParam("frameRange")
    if frame_range is not None:
        frame_range.setValue(PROJECT_RANGE[0], 0)
        frame_range.setValue(PROJECT_RANGE[1], 1)
    tutorial_project.finish_project(app, target, had_backup)
    check_project(app, target)
    archive = os.path.join(folder, NAME + ".zip")
    tutorial_project.write_zip(target, downloader, (FOOTAGE_DIR,), archive)
    print("saved %s and %s" % (target, archive))


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
