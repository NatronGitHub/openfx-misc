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
"""Makes the Natron project of LensDistortion-tutorial.md and its zip file.

The project is lensdistortion-tutorial.ntp, and the zip file
lensdistortion-tutorial.zip.

NatronRenderer 2.6.0 or later runs this script headless, without network
access, in the folder where the project goes, which may be empty:

    NatronRenderer -t <path to>/make_project.py </dev/null

It builds the node graphs of the tutorial, one Backdrop per section, and
saves them in Natron's binary project format as lensdistortion-tutorial.ntp,
in the current folder, or in the folder that the environment variable
LENSDISTORTION_OUTDIR names. Every file path in the project is relative to it,
through the [Project] variable: the photographs are read from footage/ next to
the .ntp, where download-footage.py puts them, and the Write nodes write to
renders/. The photographs need not be there: the Read node gets its frame
range and its colour settings from this script. The project holds no image.
The script loads the saved project again to check it, then writes
lensdistortion-tutorial.zip, the file that is downloaded: the .ntp,
download-footage.py and the empty footage and renders folders. It also copies
download-footage.py and makes the empty folders next to the .ntp.

The lines are those that the tutorial draws in the viewer. The script writes
them into the plug-in's hidden parameter and presses Solve, as the user does,
then checks the coefficients against the ones that the tutorial gives.

download-footage.py is the one next to this script, found through the
script's path on NatronRenderer's command line, or in the folder that
LENSDISTORTION_DOCDIR names. The helpers that this script shares with the
other tutorials' generators are doc/tutorial_project.py at the top of
openfx-misc, found the same way, so the script runs from a checkout of
openfx-misc. NatronRenderer -t does not pass the arguments after the script to
sys.argv (https://github.com/NatronGitHub/Natron/issues/3096), hence the
environment variables.

The OpenFX plug-ins of openfx-misc (CornerPin, LensDistortion, Merge, Reformat,
STMap), openfx-io (the reader and the writer) and openfx-arena (Text) must be
in the plug-in path.
"""

from __future__ import annotations

import os
import sys
from collections.abc import Mapping, Sequence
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
# the script on NatronRenderer's command line, or else $LENSDISTORTION_DOCDIR.
HERE = script_folder() or os.environ.get("LENSDISTORTION_DOCDIR", "")
if not HERE:
    raise SystemExit(
        "no download-footage.py: set LENSDISTORTION_DOCDIR to the folder of "
        "make_project.py"
    )
# The helpers that the tutorials' scripts share, doc/tutorial_project.py at
# the top of openfx-misc, are found from it (no __pycache__ is written there).
HELPERS = os.path.normpath(os.path.join(HERE, *[os.pardir] * 3, "doc"))
if not os.path.isfile(os.path.join(HELPERS, "tutorial_project.py")):
    raise SystemExit(
        "no %s: run NatronRenderer -t with the path of make_project.py in a "
        "checkout of openfx-misc" % os.path.join(HELPERS, "tutorial_project.py")
    )
sys.path.insert(0, HELPERS)
sys.dont_write_bytecode = True
import tutorial_project  # noqa: E402  # pyright: ignore[reportMissingImports]

NAME = "lensdistortion-tutorial"
FOOTAGE = "[Project]/footage/sprinkenhof_#.jpg"
FRAMES = 2
# The size of the plate, which is the project's output format: the photographs
# are scaled to it.
WIDTH, HEIGHT = 1920, 1280
FORMAT = "%dx%d %dx%d 1" % (WIDTH, HEIGHT, WIDTH, HEIGHT)
# The Read node's settings that the reader takes from the file: RGB and opaque,
# in sRGB; scene_linear is the working space of Natron's default OpenColorIO
# configuration.
READ_SETTINGS: dict[str, Any] = {
    "filePremult": 0,
    "outputPremult": 0,
    "outputComponents": 1,
    "ocioInputSpace": "sRGB",
    "ocioOutputSpace": "scene_linear",
    "ParamExistingInstance": True,
}

# The Backdrops: script name, title, then left, top, width and height.
SECTIONS = [
    ("SectionPlate", "The plate", 0, -400, 1050, 280),
    ("SectionRemove", "Removing the distortion", 0, -80, 450, 360),
    ("SectionAdd", "Adding a sign", 500, -80, 550, 660),
    ("SectionFurther", "Going further", 0, 320, 450, 260),
]

XY = tuple[float, float]
Line = tuple[XY, ...]
# The lines, in pixels from the bottom left of the plate. All but EDGE join
# the bottom left corners of the white window frames.
BOTTOM: Line = (
    (38, 213),
    (143, 216),
    (375, 220),
    (653, 227),
    (993, 239),
    (1398, 263),
    (1864, 295),
)
MIDDLE: Line = (
    (48, 579),
    (217, 606),
    (410, 639),
    (762, 699),
    (1204, 770),
    (1728, 853),
)
TOP: Line = (
    (194, 950),
    (335, 991),
    (495, 1039),
    (672, 1090),
    (872, 1145),
    (1093, 1202),
    (1333, 1260),
)
LEFT: Line = (
    (412, 1015),
    (355, 897),
    (290, 762),
    (217, 606),
    (134, 425),
    (38, 213),
)
RIGHT: Line = (
    (1633, 1198),
    (1676, 1043),
    (1728, 853),
    (1790, 607),
    (1864, 295),
)
# The edge of the building, against the sky.
EDGE: Line = (
    (218, 1041),
    (170, 963),
    (127, 890),
    (77, 810),
    (31, 733),
    (3, 682),
)
SIX_LINES = (BOTTOM, MIDDLE, TOP, LEFT, RIGHT, EDGE)
# A seventh line, along another row of windows, whose last click is on the
# metal bracket below the window rather than on the corner of its frame.
SLIPPED: Line = (
    (338, 446),
    (576, 471),
    (862, 501),
    (1198, 536),
    (1385, 559),
    (1581, 582),
    (1771, 553),
)
# The lines of frame 2: the edge of the roof, a row of windows, and a column of
# windows on each side.
SECOND_LINES: tuple[Line, ...] = (
    (
        (172, 1272),
        (400, 1215),
        (640, 1156),
        (900, 1090),
        (1150, 1025),
        (1400, 954),
        (1565, 906),
    ),
    (
        (57, 504),
        (291, 481),
        (504, 461),
        (703, 443),
        (885, 428),
        (1052, 415),
        (1203, 404),
        (1338, 394),
        (1459, 387),
    ),
    ((57, 504), (78, 625), (99, 739), (117, 848), (139, 951), (159, 1049)),
    ((1459, 387), (1443, 555), (1436, 635), (1427, 712), (1418, 788)),
)
# What Solve finds: K1, K2, Center (x, y) and Solve Error.
SOLVED_ONE = (-0.0775, 0.0256, -0.0056, 0.0081, 0.46)
SOLVED_SLIPPED = (-0.0994, 0.0252, 0.3882, -0.2607, 5.52)
SOLVED_TWO = (-0.0745, 0.0234, 0.0249, 0.0157, 0.51)
TOLERANCE = (0.002, 0.002, 0.005, 0.005, 0.05)
COEFFICIENTS = ("k1", "k2", "center")

# The sign: its size, and the positions of its corners on the corrected plate,
# from the bottom left, counter-clockwise.
SIGN_SIZE = (1900, 108)
SIGN_CORNERS: tuple[XY, ...] = ((-24, 102), (1877, 135), (1852, 240), (9, 170))
SIGN_TEXT = "O P E N   D A Y      4   A U G U S T"
# The same corners on the plate as it was filmed, for the comparison.
SIGN_CORNERS_PLATE: tuple[XY, ...] = (
    (31, 133),
    (1827, 163),
    (1807, 261),
    (60, 196),
)


def lines_text(lines: Mapping[int, Sequence[Line]]) -> str:
    """Returns lines drawn by hand as LensDistortion's hidden parameter.

    Args:
        lines: The lines of each frame.

    Returns:
        The version of the format, then each frame ("F", its number) and its
        lines ("H", the number of points, their x and y).
    """
    words = ["1"]
    for frame in sorted(lines):
        words += ["F", str(frame)]
        for line in lines[frame]:
            words += ["H", str(len(line))]
            words += ["%g %g" % point for point in line]
    return " ".join(words)


def solve(
    node: tutorial_project.Effect,
    lines: Mapping[int, Sequence[Line]],
    expected: Sequence[float],
) -> None:
    """Gives lines to a LensDistortion node, and presses Solve.

    Args:
        node: The node.
        lines: The lines of each frame.
        expected: What Solve finds (see SOLVED_ONE).

    Raises:
        SystemExit: The node has no analysis, or Solve finds something else.
    """
    tutorial_project.param(node, "analysisLines").set(lines_text(lines))
    tutorial_project.param(node, "analysisSolve").trigger()
    center = tutorial_project.param(node, "center")
    found = (
        tutorial_project.param(node, "k1").getValue(),
        tutorial_project.param(node, "k2").getValue(),
        center.getValue(0),
        center.getValue(1),
        tutorial_project.param(node, "analysisError").getValue(),
    )
    if any(abs(a - b) > t for a, b, t in zip(found, expected, TOLERANCE)):
        raise SystemExit(
            "%s: Solve found %s, not %s"
            % (node.getScriptName(), found, tuple(expected))
        )


def read(
    app: tutorial_project.App, x: float, y: float
) -> tutorial_project.Effect:
    """Creates the Read node of the photographs.

    Args:
        app: Natron's app.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The Read node cannot be created or lacks a parameter.
    """
    node = tutorial_project.create(
        app, "fr.inria.built-in.Read", "ReadPlate", "Read (photographs)", x, y
    )
    tutorial_project.param(node, "filename").set(FOOTAGE)
    # Set the frame range, which the reader cannot find when the footage is not
    # there yet, then what the reader would find in the first file;
    # ParamExistingInstance tells it that these are set, so that it does not
    # guess them again.
    tutorial_project.param(node, "originalFrameRange").set(1, FRAMES)
    tutorial_project.param(node, "firstFrame").set(1)
    tutorial_project.param(node, "lastFrame").set(FRAMES)
    tutorial_project.param(node, "startingTime").set(1)
    tutorial_project.set_params(node, READ_SETTINGS)
    return node


def write(
    app: tutorial_project.App,
    name: str,
    source: tutorial_project.Effect,
    x: float,
    y: float,
    extension: str = "png",
) -> None:
    """Creates a Write node, which writes frames to renders/.

    Args:
        app: Natron's app.
        name: The name of the file; the node is Write<Name>.
        source: The node to write.
        x: The horizontal position.
        y: The vertical position.
        extension: The extension of the file, "png" or "exr" (which keeps the
            image around the format).

    Raises:
        SystemExit: The node cannot be created or connected.
    """
    node = tutorial_project.create(
        app,
        "fr.inria.built-in.Write",
        "Write" + name[0].upper() + name[1:],
        "Write (%s)" % name,
        x,
        y,
    )
    tutorial_project.param(node, "filename").set(
        "[Project]/renders/%s_#.%s" % (name, extension)
    )
    tutorial_project.connect(node, "Source", source)


def lens(
    app: tutorial_project.App,
    name: str,
    label: str,
    source: tutorial_project.Effect,
    x: float,
    y: float,
    like: tutorial_project.Effect | None = None,
) -> tutorial_project.Effect:
    """Creates a LensDistortion node.

    Args:
        app: Natron's app.
        name: The script name.
        label: What the node does, for its label.
        source: The node connected to its input.
        x: The horizontal position.
        y: The vertical position.
        like: The node whose coefficients this one uses, or None. They are
            linked: they change with those of that node.

    Returns:
        The node.

    Raises:
        SystemExit: The node cannot be created, connected or linked.
    """
    node = tutorial_project.create(
        app,
        "net.sf.openfx.LensDistortion",
        name,
        "LensDistortion (%s)" % label,
        x,
        y,
    )
    tutorial_project.connect(node, "Source", source)
    if like is not None:
        for coefficient in COEFFICIENTS:
            target: Any = tutorial_project.param(node, coefficient)
            other: Any = tutorial_project.param(like, coefficient)
            for dimension in range(other.getNumDimensions()):
                if not target.slaveTo(other, dimension, dimension):
                    raise SystemExit("cannot link %s.%s" % (name, coefficient))
    return node


def sign(
    app: tutorial_project.App,
    name: str,
    text: tutorial_project.Effect,
    corners: Sequence[XY],
    x: float,
    y: float,
) -> tutorial_project.Effect:
    """Creates the CornerPin node that puts the sign on the facade.

    Args:
        app: Natron's app.
        name: The script name.
        text: The node of the sign.
        corners: Where the corners of the sign go (see SIGN_CORNERS).
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The node cannot be created, set or connected.
    """
    node = tutorial_project.create(
        app, "net.sf.openfx.CornerPinPlugin", name, "CornerPin (sign)", x, y
    )
    tutorial_project.connect(node, "Source", text)
    w, h = SIGN_SIZE
    for i, (start, end) in enumerate(
        zip(((0, 0), (w, 0), (w, h), (0, h)), corners), 1
    ):
        tutorial_project.set_params(
            node, {"from%d" % i: start, "to%d" % i: end}
        )
    return node


def merge(
    app: tutorial_project.App,
    name: str,
    a: tutorial_project.Effect,
    b: tutorial_project.Effect,
    x: float,
    y: float,
) -> tutorial_project.Effect:
    """Creates a Merge node, A over B.

    Args:
        app: Natron's app.
        name: The script name.
        a: The node connected to A.
        b: The node connected to B.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The node cannot be created or connected.
    """
    node = tutorial_project.create(
        app, "net.sf.openfx.MergePlugin", name, "Merge (over)", x, y
    )
    tutorial_project.connect(node, "A", a)
    tutorial_project.connect(node, "B", b)
    return node


def build(app: tutorial_project.App) -> None:
    """Builds the graphs of the tutorial's sections.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    for name, title, x, y, w, h in SECTIONS:
        tutorial_project.section(app, name, title, x, y, w, h)
    plate = tutorial_project.create(
        app, "net.sf.openfx.Reformat", "Plate", "Reformat (plate)", 500, -220
    )
    tutorial_project.connect(plate, "Source", read(app, 500, -330))
    tutorial_project.set_params(
        plate,
        {
            "reformatType": "box",
            "boxFixed": True,
            "boxSize": (WIDTH, HEIGHT),
            "resize": "distort",
        },
    )

    write(app, "plate", plate, 700, -220)

    corrected = lens(app, "LensUndistort", "undistort", plate, 50, 20)
    solve(corrected, {1: SIX_LINES}, SOLVED_ONE)
    write(app, "undistorted", corrected, 50, 170)
    slipped = lens(app, "LensSlipped", "with a bad line", plate, 250, 20)
    solve(slipped, {1: SIX_LINES + (SLIPPED,)}, SOLVED_SLIPPED)
    write(app, "slipped", slipped, 250, 170)

    build_sign(app, plate, corrected)

    both = lens(app, "LensTwoFrames", "two frames", plate, 50, 400)
    solve(both, {1: SIX_LINES, 2: SECOND_LINES}, SOLVED_TWO)
    whole = lens(app, "LensOverscan", "overscan", plate, 250, 400, corrected)
    tutorial_project.param(whole, "cropToFormat").set(False)
    write(app, "overscan", whole, 250, 500, "exr")


def build_sign(
    app: tutorial_project.App,
    plate: tutorial_project.Effect,
    corrected: tutorial_project.Effect,
) -> None:
    """Builds the graphs of the sign.

    Args:
        app: Natron's app.
        plate: The plate, as it was filmed.
        corrected: The LensDistortion node that corrects it.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    text = tutorial_project.create(
        app, "net.fxarena.openfx.Text", "Sign", "Text (sign)", 700, -20
    )
    w, h = SIGN_SIZE
    tutorial_project.set_params(
        text,
        {
            "text": SIGN_TEXT,
            "canvas": (w, h),
            "size": 52,
            "color": (0.02, 0.02, 0.02, 1),
            "backgroundColor": (0.9, 0.45, 0.03, 1),
            "transform": False,
            "wrap": 1,
            "align": 2,
            "valign": 1,
        },
    )
    pinned = sign(app, "SignPinned", text, SIGN_CORNERS, 700, 80)
    write(
        app,
        "check",
        merge(app, "MergeCheck", pinned, corrected, 520, 180),
        520,
        280,
    )

    distorted = lens(app, "LensDistort", "distort", pinned, 700, 180, corrected)
    tutorial_project.param(distorted, "direction").set("Distort")
    write(
        app,
        "final",
        merge(app, "MergeFinal", distorted, plate, 700, 280),
        700,
        380,
    )

    # The two ways that the tutorial advises against: the sign pinned on the
    # plate as it was filmed, and the whole composite distorted back.
    direct = sign(app, "SignDirect", text, SIGN_CORNERS_PLATE, 880, 80)
    write(
        app,
        "direct",
        merge(app, "MergeDirect", direct, plate, 880, 280),
        880,
        380,
    )
    check = app.getNode("MergeCheck")
    if check is None:
        raise SystemExit("no node MergeCheck")
    twice = lens(
        app, "LensTwice", "the whole image", check, 520, 380, corrected
    )
    tutorial_project.param(twice, "direction").set("Distort")
    write(app, "twice", twice, 520, 480)

    # The same as LensDistort, through an STMap.
    stmap = lens(app, "LensSTMap", "STMap", plate, 880, 430, corrected)
    tutorial_project.param(stmap, "direction").set("Distort")
    tutorial_project.param(stmap, "outputMode").set("STMap")
    apply_map = tutorial_project.create(
        app, "net.sf.openfx.STMap", "ApplySTMap", "STMap", 700, 480
    )
    tutorial_project.connect(apply_map, "Source", pinned)
    tutorial_project.connect(apply_map, "UV", stmap)
    write(
        app,
        "stmap",
        merge(app, "MergeSTMap", apply_map, plate, 700, 530),
        880,
        530,
    )


def check_project(app: tutorial_project.App, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, or its Read node, its output
            format or its frame range are not those that were saved.
    """
    loaded = tutorial_project.load_project(
        app, path, FORMAT.split()[0], (1, FRAMES)
    )
    reads = tutorial_project.read_files(loaded)
    if reads != {"ReadPlate": FOOTAGE}:
        raise SystemExit("%s: unexpected Read nodes %s" % (path, reads))


def main() -> None:
    """Builds the project and saves it, then writes the zip file.

    Raises:
        SystemExit: download-footage.py is missing, the project cannot be
            saved, or one of the steps fails.
    """
    folder = tutorial_project.output_dir("LENSDISTORTION_OUTDIR")
    downloader = tutorial_project.downloader_path(HERE, "LENSDISTORTION_DOCDIR")
    folders = ["footage", "renders"]
    for sub in folders:
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    tutorial_project.copy_downloader(downloader, folder)
    target = os.path.join(folder, NAME + ".ntp")
    app = tutorial_project.natron_app()
    had_backup = tutorial_project.start_project(app, target)
    app.addFormat(FORMAT)
    output_format = app.getProjectParam("outputFormat")
    if output_format is None:
        raise SystemExit("the project has no output format")
    output_format.set(FORMAT.split()[0])
    build(app)
    # (again: the first Read node sets it to the size of its file)
    output_format.set(FORMAT.split()[0])
    # (after the Read nodes, which extend the frame range)
    frame_range = app.getProjectParam("frameRange")
    if frame_range is not None:
        frame_range.setValue(1, 0)
        frame_range.setValue(FRAMES, 1)
    tutorial_project.finish_project(app, target, had_backup)
    check_project(app, target)
    archive = os.path.join(folder, NAME + ".zip")
    tutorial_project.write_zip(target, downloader, folders, archive)
    print("saved %s and %s" % (target, archive))


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
