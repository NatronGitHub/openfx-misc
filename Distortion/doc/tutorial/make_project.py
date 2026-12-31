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
"""Makes the Natron project of GridWarp-tutorial.md and its zip file.

The project is gridwarp-tutorial.ntp, and the zip file gridwarp-tutorial.zip.

NatronRenderer 2.6.0 or later runs this script headless, without network
access, in the folder where the project goes, which may be empty:

    NatronRenderer -t <path to>/make_project.py </dev/null

It builds the node graphs of the tutorial, one Backdrop per section, and
saves them in Natron's binary project format as gridwarp-tutorial.ntp, in the
current folder, or in the folder that the environment variable
GRIDWARP_OUTDIR names. Every file path in the project is relative to it,
through the [Project] variable: the frames are read from footage/<shot>/ next
to the .ntp, where download-footage.py puts them, and the Write nodes write to
renders/. The frames need not be there: each Read node gets its frame range
and its colour settings from this script. The project holds no image. The
script loads the saved project again to check it, then writes
gridwarp-tutorial.zip, the file that is downloaded: the .ntp,
download-footage.py and the empty footage and renders folders. It also copies
download-footage.py and makes the empty folders next to the .ntp.

The grids are made as the tutorial makes them in the viewer: a regular grid
over a rectangle (Draw Boundary, or the default grid), a box of selected
points that is moved and scaled (Transform Handle), then points moved one by
one. The class Grid has one method for each of these edits.

download-footage.py is the one next to this script, found through the
script's path on NatronRenderer's command line, or in the folder that
GRIDWARP_DOCDIR names. The helpers that this script shares with the other
tutorials' generators are doc/tutorial_project.py at the top of openfx-misc,
found the same way, so the script runs from a checkout of openfx-misc.
NatronRenderer -t does not pass the arguments after the script to sys.argv
(https://github.com/NatronGitHub/Natron/issues/3096), hence the environment
variables.

The OpenFX plug-ins of openfx-misc (GridWarp, LensDistortion, Ramp, STMap) and
openfx-io (the reader and the writer) must be in the plug-in path.
"""

from __future__ import annotations

import copy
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
# the script on NatronRenderer's command line, or else $GRIDWARP_DOCDIR.
HERE = script_folder() or os.environ.get("GRIDWARP_DOCDIR", "")
if not HERE:
    raise SystemExit(
        "no download-footage.py: set GRIDWARP_DOCDIR to the folder of "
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

NAME = "gridwarp-tutorial"
# The shots: the folder of each one's frames, below footage/, and the number of
# its first frame in the film. Each has FRAMES frames, read as frames 1 to
# FRAMES of the project.
SHOTS = {"turn": 1504, "glare": 5664, "squirrel": 4488}
FRAMES = 25
READS = {
    "Read" + shot.capitalize(): "[Project]/footage/%s/big_buck_bunny_#####.png"
    % shot
    for shot in SHOTS
}
# The frames' size, which is the project's output format.
WIDTH, HEIGHT = 640, 360
FORMAT = "%dx%d %dx%d 1" % (WIDTH, HEIGHT, WIDTH, HEIGHT)
# The Read nodes' settings that the reader takes from the file: RGB and opaque,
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
    ("SectionFootage", "The footage", 0, -400, 1050, 250),
    ("SectionStill", "A still warp", 0, -100, 250, 370),
    ("SectionAnimated", "A warp that follows its subject", 300, -100, 250, 370),
    ("SectionMorph", "A morph between two shots", 700, -100, 350, 370),
    ("SectionAdvanced", "Advanced topics", 0, 300, 1050, 520),
]

XY = tuple[float, float]


class Grid:
    """A grid of GridWarp, edited as in the viewer.

    Attributes:
        size: The number of columns, and of rows.
        points: The points, row by row from the bottom left. Each one is its
            position, then its north, south, east and west tangents, as
            offsets from it.
    """

    def __init__(self, size: int, rect: tuple[float, float, float, float]):
        """Makes a regular grid over a rectangle, as Draw Boundary does.

        Args:
            size: The number of columns, and of rows (Divisions).
            rect: The rectangle: left, bottom, right, top.
        """
        x1, y1, x2, y2 = rect
        w, h = (x2 - x1) / (size - 1), (y2 - y1) / (size - 1)
        self.size = size
        self.points: list[list[XY]] = [
            [
                (x1 + i * w, y1 + j * h),
                (0.0, h / 3),
                (0.0, -h / 3),
                (w / 3, 0.0),
                (-w / 3, 0.0),
            ]
            for j in range(size)
            for i in range(size)
        ]

    def copy(self) -> Grid:
        """Returns a copy of the grid."""
        return copy.deepcopy(self)

    def move(self, column: int, row: int, to: XY) -> None:
        """Moves a point; its tangents follow, as they are offsets."""
        self.points[row * self.size + column][0] = to

    def fit(self, a: XY, b: XY, to_a: XY, to_b: XY) -> None:
        """Moves, turns and scales the whole grid, with its tangents.

        This is what the box of Transform Handle does when it is moved by its
        centre, turned, and scaled by a corner with shift, until two of the
        points of the grid are where they should be.

        Args:
            a: A position.
            b: Another position.
            to_a: Where a goes.
            to_b: Where b goes.
        """
        turn = complex(to_b[0] - to_a[0], to_b[1] - to_a[1]) / complex(
            b[0] - a[0], b[1] - a[1]
        )
        for point in self.points:
            p = turn * complex(point[0][0] - a[0], point[0][1] - a[1])
            point[0] = (to_a[0] + p.real, to_a[1] + p.imag)
            for side in range(1, 5):
                t = turn * complex(*point[side])
                point[side] = (t.real, t.imag)

    def fit_inner(self, rect: tuple[float, float, float, float]) -> None:
        """Moves and scales the box of the inner points to a rectangle.

        The tangents of the points are scaled with them, as Transform Handle
        does.

        Args:
            rect: The rectangle: left, bottom, right, top.
        """
        n = self.size
        inner = [
            self.points[j * n + i]
            for j in range(1, n - 1)
            for i in range(1, n - 1)
        ]
        old_x, old_y = inner[0][0]
        sx = (rect[2] - rect[0]) / (inner[-1][0][0] - old_x)
        sy = (rect[3] - rect[1]) / (inner[-1][0][1] - old_y)
        for point in inner:
            x, y = point[0]
            point[0] = (
                rect[0] + (x - old_x) * sx,
                rect[1] + (y - old_y) * sy,
            )
            point[1:] = [(tx * sx, ty * sy) for tx, ty in point[1:]]


# 1. The still warp: a wider smile, on frame 25 of the shot "turn". The grid is
# drawn over the muzzle with Draw Boundary: 5 x 5 points.
SMILE_RECT = (240.0, 140.0, 400.0, 244.0)
# The points placed on features in both grids: (column, row) and the position.
# The corners of the mouth are the points (1, 2) and (3, 2).
SMILE_FIT: dict[tuple[int, int], XY] = {
    (1, 2): (284.0, 203.0),  # the left corner of the mouth
    (2, 2): (324.0, 194.0),  # the middle of the lips
    (3, 2): (357.0, 203.0),  # the right corner of the mouth
    (1, 3): (282.0, 225.0),  # the cheek above the left corner
    (2, 3): (324.0, 219.0),  # the bottom of the nose
    (3, 3): (360.0, 225.0),  # the cheek above the right corner
}
# How far the destination grid's corners of the mouth are from the source's.
SMILE_LIFT: dict[tuple[int, int], XY] = {
    (1, 2): (-10.0, 9.0),
    (3, 2): (10.0, 9.0),
}

# 2. The animated warp: the keys of both grids, by frame. Each one is where the
# left and right corners of the mouth, the middle of the lips and the bottom of
# the nose are in that frame, then how much of the lift of the right corner is
# kept there: less where the head is turned away.
FOLLOW_KEYS: dict[int, tuple[XY, XY, XY, XY, float]] = {
    1: ((373, 197), (434, 181), (421, 183), (424, 207), 0.3),
    4: ((362, 185), (427, 166), (413, 168), (416, 192), 0.3),
    7: ((341, 183), (405, 161), (387, 164), (391, 186), 0.5),
    13: ((305, 194), (373, 182), (348, 178), (349, 201), 0.8),
    19: ((289, 202), (360, 197), (330, 188), (331, 212), 1.0),
    25: ((284, 203), (357, 203), (324, 194), (324, 219), 1.0),
}

# 3. The morph, from the shot "glare" to the shot "squirrel": 7 x 7 points over
# the whole frame. The box of the inner 5 x 5 points is scaled and moved over
# the middle of each head, which also shortens the tangents, then the points are
# placed on its features. The boxes are smaller than the heads: with tangents
# that are too long, small errors in the positions fold the grid.
MORPH_SIZE = 7
MORPH_BOX = {
    "source": (240.0, 115.0, 340.0, 235.0),
    "destination": (130.0, 65.0, 275.0, 215.0),
}
MORPH_FIT: dict[str, dict[tuple[int, int], XY]] = {
    "source": {
        # the chin
        (1, 1): (212, 85),
        (2, 1): (250, 78),
        (3, 1): (282, 75),
        (4, 1): (320, 78),
        (5, 1): (368, 85),
        # the mouth
        (1, 2): (207, 140),
        (2, 2): (263, 152),
        (3, 2): (280, 158),
        (4, 2): (302, 153),
        (5, 2): (383, 145),
        # the nose
        (1, 3): (222, 185),
        (2, 3): (258, 183),
        (3, 3): (280, 192),
        (4, 3): (302, 183),
        (5, 3): (362, 190),
        # the eyes
        (1, 4): (238, 213),
        (2, 4): (262, 209),
        (3, 4): (281, 214),
        (4, 4): (307, 212),
        (5, 4): (334, 218),
        # the top of the head
        (1, 5): (245, 243),
        (2, 5): (262, 262),
        (3, 5): (284, 268),
        (4, 5): (310, 264),
        (5, 5): (326, 246),
    },
    "destination": {
        (1, 1): (150, 27),
        (2, 1): (182, 26),
        (3, 1): (207, 25),
        (4, 1): (238, 26),
        (5, 1): (280, 27),
        (1, 2): (125, 68),
        (2, 2): (188, 46),
        (3, 2): (207, 44),
        (4, 2): (228, 46),
        (5, 2): (290, 65),
        (1, 3): (106, 100),
        (2, 3): (168, 84),
        (3, 3): (207, 67),
        (4, 3): (250, 80),
        (5, 3): (303, 90),
        (1, 4): (113, 150),
        (2, 4): (150, 134),
        (3, 4): (216, 112),
        (4, 4): (280, 113),
        (5, 4): (309, 135),
        (1, 5): (124, 215),
        (2, 5): (150, 255),
        (3, 5): (220, 248),
        (4, 5): (285, 237),
        (5, 5): (308, 212),
    },
}
# The squirrel turns its head during the morph. The positions above are those of
# frame 17; these are the moves of the points from there to the other keys of
# the destination grid, row by row as above (from the chin to the top of the
# head), and from left to right.
MORPH_TURN: dict[int, list[list[XY]]] = {
    5: [
        [(7, 0), (7, 0), (7, 0), (7, 0), (7, 0)],
        [(22, 6), (37, 8), (37, 8), (37, 8), (15, 0)],
        [(20, 6), (37, 9), (37, 9), (27, 7), (13, 0)],
        [(25, 5), (30, 7), (33, 3), (18, 1), (20, 2)],
        [(23, 2), (20, 3), (15, 2), (11, 0), (12, 4)],
    ],
    11: [
        [(4, 0), (4, 0), (4, 0), (4, 0), (4, 0)],
        [(11, 1), (18, 1), (18, 1), (18, 1), (8, 0)],
        [(11, 1), (18, 1), (18, 1), (14, 1), (8, 0)],
        [(11, 0), (15, 0), (16, 0), (10, 0), (10, 0)],
        [(12, 0), (9, 0), (7, 0), (4, 0), (7, 0)],
    ],
}
# The morph's keys: Warp and Mix, from 0 to 1.
MORPH_KEYS = {5: 0.0, 17: 1.0}

# 4. Lines far from the features: the same lift with the points of the grid that
# a new GridWarp starts with, 5 x 5 over the whole frame. It folds, as these
# points come closer together than the length of their tangents.
LINES_FIT: dict[tuple[int, int], XY] = {
    (1, 2): SMILE_FIT[1, 2],
    (2, 2): SMILE_FIT[2, 2],
    (3, 2): SMILE_FIT[3, 2],
}
# 5. The masks, which keep the left half of the smile: the positions along x
# where the mask is 1 and 0. The first one fades through the middle of the
# lips, which the warp does not move, the second one through the corner of the
# mouth.
MASKS = {"Middle": (320.0, 328.0), "Corner": (264.0, 304.0)}


def lifted(source: Grid) -> Grid:
    """Returns a copy of a grid with the corners of the mouth lifted."""
    destination = source.copy()
    for (column, row), (dx, dy) in SMILE_LIFT.items():
        x, y = SMILE_FIT[column, row]
        destination.move(column, row, (x + dx, y + dy))
    return destination


def smile_grids() -> tuple[Grid, Grid]:
    """Returns the source and destination grids of the still warp."""
    source = Grid(5, SMILE_RECT)
    for (column, row), to in SMILE_FIT.items():
        source.move(column, row, to)
    return source, lifted(source)


def follow_grids() -> dict[int, tuple[Grid, Grid]]:
    """Returns the source and destination grids of each key, by frame."""
    keys: dict[int, tuple[Grid, Grid]] = {}
    corners = (SMILE_FIT[1, 2], SMILE_FIT[3, 2])
    for frame, (left, right, lips, nose, keep) in FOLLOW_KEYS.items():
        grids = smile_grids()
        for grid in grids:
            grid.fit(*corners, left, right)
            grid.move(2, 2, lips)
            grid.move(2, 3, nose)
        x, y = grids[1].points[2 * grids[1].size + 3][0]
        grids[1].move(
            3,
            2,
            (
                right[0] + keep * (x - right[0]),
                right[1] + keep * (y - right[1]),
            ),
        )
        keys[frame] = grids
    return keys


def lines_grids() -> tuple[Grid, Grid]:
    """Returns the still warp's grids, made from the default grid."""
    source = Grid(5, (0.0, 0.0, WIDTH, HEIGHT))
    for (column, row), to in LINES_FIT.items():
        source.move(column, row, to)
    return source, lifted(source)


def morph_grids() -> tuple[Grid, dict[int, Grid]]:
    """Returns the morph's source grid, and its destination grid by frame."""
    grids: list[Grid] = []
    for name in ("source", "destination"):
        grid = Grid(MORPH_SIZE, (0.0, 0.0, WIDTH, HEIGHT))
        grid.fit_inner(MORPH_BOX[name])
        for (column, row), to in MORPH_FIT[name].items():
            grid.move(column, row, to)
        grids.append(grid)
    source, destination = grids
    keys = {17: destination}
    for frame, rows in MORPH_TURN.items():
        keys[frame] = destination.copy()
        for row, moves in enumerate(rows, 1):
            for column, (dx, dy) in enumerate(moves, 1):
                x, y = MORPH_FIT["destination"][column, row]
                keys[frame].move(column, row, (x + dx, y + dy))
    return source, keys


def set_grids(
    node: tutorial_project.Effect,
    source: Grid | dict[int, Grid],
    destination: Grid | dict[int, Grid],
) -> None:
    """Sets the grids of a GridWarp node.

    Args:
        node: The node.
        source: The source grid, or its keys by frame, one of them on the
            last frame.
        destination: The destination grid, of the same size, or its keys.

    Raises:
        SystemExit: The node lacks a parameter.
    """
    natron = tutorial_project.natron_engine().Natron
    linear = natron.KeyframeTypeEnum.eKeyframeTypeLinear
    grids = {"source": source, "destination": destination}
    size = (source if isinstance(source, Grid) else source[FRAMES]).size
    # The numbers of columns and rows, the numbers of the points in the names
    # (in order), and the number of lines that Divisions last made: the plug-in
    # then keeps the grids as they are.
    tutorial_project.set_params(
        node,
        {
            "gridColumns": size,
            "gridRows": size,
            "gridLayout": "",
            "gridDivisions": size,
            "divisions": size,
        },
    )
    for name, grid in grids.items():
        keys = {None: grid} if isinstance(grid, Grid) else grid
        for frame, key in keys.items():
            for k, point in enumerate(key.points):
                for side, value in zip("pnsew", point):
                    p: Any = tutorial_project.param(
                        node, "%s_%s%d" % (name, side, k)
                    )
                    for dimension in (0, 1):
                        if frame is None:
                            p.setValue(value[dimension], dimension)
                        else:
                            p.setValueAtTime(value[dimension], frame, dimension)
                            # as the plug-in asks for
                            p.setInterpolationAtTime(frame, linear, dimension)


def read(
    app: tutorial_project.App, shot: str, x: float, y: float
) -> tutorial_project.Effect:
    """Creates the Read node of a shot, whose first frame is frame 1.

    Args:
        app: Natron's app.
        shot: The shot, a key of SHOTS.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The Read node cannot be created or lacks a parameter.
    """
    name = "Read" + shot.capitalize()
    node = tutorial_project.create(
        app, "fr.inria.built-in.Read", name, "Read (%s)" % shot, x, y
    )
    tutorial_project.param(node, "filename").set(READS[name])
    # Set the frame range, which the reader cannot find when the footage is not
    # there yet, then what the reader would find in the first file;
    # ParamExistingInstance tells it that these are set, so that it does not
    # guess them again.
    first = SHOTS[shot]
    last = first + FRAMES - 1
    tutorial_project.param(node, "originalFrameRange").set(first, last)
    tutorial_project.param(node, "firstFrame").set(first)
    tutorial_project.param(node, "lastFrame").set(last)
    tutorial_project.param(node, "startingTime").set(1)
    tutorial_project.set_params(node, READ_SETTINGS)
    return node


def write(
    app: tutorial_project.App,
    name: str,
    source: tutorial_project.Effect,
    x: float,
    y: float,
    frame: int | None = None,
) -> None:
    """Creates a Write node, which writes PNG frames to renders/.

    Args:
        app: Natron's app.
        name: The name of the files; the node is Write<Name>.
        source: The node to write.
        x: The horizontal position.
        y: The vertical position.
        frame: The only frame that it writes, or None for all of them.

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
        "[Project]/renders/%s_##.png" % name
    )
    if frame is not None:
        tutorial_project.set_params(
            node,
            {"frameRange": "manual", "firstFrame": frame, "lastFrame": frame},
        )
    tutorial_project.connect(node, "Source", source)


def gridwarp(
    app: tutorial_project.App,
    name: str,
    label: str,
    inputs: dict[str, tutorial_project.Effect],
    x: float,
    y: float,
) -> tutorial_project.Effect:
    """Creates a GridWarp node.

    Args:
        app: Natron's app.
        name: The script name.
        label: What the node does, for its label.
        inputs: The nodes connected to its inputs, by input.
        x: The horizontal position.
        y: The vertical position.

    Returns:
        The node.

    Raises:
        SystemExit: The node cannot be created or connected.
    """
    node = tutorial_project.create(
        app,
        "net.sf.openfx.GridWarp",
        name,
        "GridWarp (%s)" % label,
        x,
        y,
    )
    for label_, source in inputs.items():
        tutorial_project.connect(node, label_, source)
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
    turn = read(app, "turn", 200, -300)
    glare = read(app, "glare", 700, -300)
    squirrel = read(app, "squirrel", 900, -300)

    smile = gridwarp(app, "GridWarpSmile", "still", {"Source": turn}, 50, 0)
    set_grids(smile, *smile_grids())
    write(app, "smile", smile, 50, 150, FRAMES)

    follow = gridwarp(
        app, "GridWarpFollow", "animated", {"Source": turn}, 350, 0
    )
    keys = follow_grids()
    set_grids(
        follow,
        {frame: grids[0] for frame, grids in keys.items()},
        {frame: grids[1] for frame, grids in keys.items()},
    )
    write(app, "follow", follow, 350, 150)

    morph = gridwarp(
        app,
        "GridWarpMorph",
        "morph",
        {"Source": glare, "Destination": squirrel},
        800,
        0,
    )
    set_grids(morph, *morph_grids())
    tutorial_project.param(morph, "output").set("morph")
    for name in ("warp", "mix"):
        p = tutorial_project.param(morph, name)
        for frame, value in MORPH_KEYS.items():
            p.setValueAtTime(value, frame, 0)
    write(app, "morph", morph, 800, 150)

    build_advanced(app, turn)


def build_advanced(
    app: tutorial_project.App, turn: tutorial_project.Effect
) -> None:
    """Builds the graphs of the advanced topics, all on the last frame.

    Args:
        app: Natron's app.
        turn: The Read node of the shot "turn".

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    lines = gridwarp(
        app, "GridWarpLines", "default grid", {"Source": turn}, 50, 500
    )
    set_grids(lines, *lines_grids())
    write(app, "lines", lines, 50, 650, FRAMES)

    for i, (name, (one, zero)) in enumerate(MASKS.items()):
        x = 350 + 200 * i
        ramp = tutorial_project.create(
            app, "net.sf.openfx.Ramp", "Ramp" + name, "Ramp", x, 400
        )
        tutorial_project.set_params(
            ramp,
            {
                "point0": (one, 0),
                "color0": (1, 1, 1, 1),
                "point1": (zero, 0),
                "color1": (0, 0, 0, 0),
            },
        )
        masked = gridwarp(
            app,
            "GridWarpMask" + name,
            "masked",
            {"Source": turn, "Mask": ramp},
            x,
            500,
        )
        set_grids(masked, *smile_grids())
        write(app, "mask" + name, masked, x, 650, FRAMES)

    identity = tutorial_project.create(
        app,
        "net.sf.openfx.LensDistortion",
        "IdentityUV",
        "LensDistortion (identity UV map)",
        850,
        400,
    )
    tutorial_project.connect(identity, "Source", turn)
    tutorial_project.param(identity, "outputMode").set("STMap")
    uv = gridwarp(app, "GridWarpUV", "UV map", {"Source": identity}, 850, 500)
    set_grids(uv, *smile_grids())
    stmap = tutorial_project.create(
        app, "net.sf.openfx.STMap", "STMapSmile", "STMap", 850, 600
    )
    tutorial_project.connect(stmap, "Source", turn)
    tutorial_project.connect(stmap, "UV", uv)
    write(app, "stmap", stmap, 850, 700, FRAMES)


def check_project(app: tutorial_project.App, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, or its Read nodes, its output
            format or its frame range are not those that were saved.
    """
    loaded = tutorial_project.load_project(
        app, path, FORMAT.split()[0], (1, FRAMES)
    )
    reads = tutorial_project.read_files(loaded)
    if reads != READS:
        raise SystemExit("%s: unexpected Read nodes %s" % (path, reads))


def main() -> None:
    """Builds the project and saves it, then writes the zip file.

    Raises:
        SystemExit: download-footage.py is missing, the project cannot be
            saved, or one of the steps fails.
    """
    folder = tutorial_project.output_dir("GRIDWARP_OUTDIR")
    downloader = tutorial_project.downloader_path(HERE, "GRIDWARP_DOCDIR")
    folders = ["footage"] + ["footage/" + shot for shot in SHOTS] + ["renders"]
    for sub in folders:
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    tutorial_project.copy_downloader(downloader, folder)
    target = os.path.join(folder, NAME + ".ntp")
    app = tutorial_project.natron_app()
    had_backup = tutorial_project.start_project(app, target)
    app.addFormat(FORMAT)
    output_format = app.getProjectParam("outputFormat")
    if output_format is not None:
        output_format.set(FORMAT.split()[0])
    build(app)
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
