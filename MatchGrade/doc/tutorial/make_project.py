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
is downloaded: the .ntp, download-footage.py and the empty footage folders.
It also copies download-footage.py and makes the empty footage folders next to
the .ntp.

download-footage.py is the one next to this script, found through the script's
path on NatronRenderer's command line, or in the folder that MATCHGRADE_DOCDIR
names. The helpers that this script shares with the other tutorials'
generators are doc/tutorial_project.py at the top of openfx-misc, found the
same way, so the script runs from a checkout of openfx-misc. NatronRenderer
-t does not pass the arguments after the script to sys.argv
(https://github.com/NatronGitHub/Natron/issues/3096), hence the environment
variables.

The OpenFX plug-ins of openfx-misc (MatchGrade, Grade, ColorCorrect, Transform,
Crop, Merge) and openfx-io (the reader) must be in the plug-in path.
doc/tutorial_figures.py renders the figures of the tutorial from this project.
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
# the script on NatronRenderer's command line, or else $MATCHGRADE_DOCDIR.
HERE = script_folder() or os.environ.get("MATCHGRADE_DOCDIR", "")
if not HERE:
    raise SystemExit(
        "no download-footage.py: set MATCHGRADE_DOCDIR to the folder of "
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

NAME = "matchgrade-tutorial"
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

# Walk-through 1: the 2012 release graded to the 2013 regrade, on three
# reference frames of the church scene.
WT1_MATCHGRADE: dict[str, Any] = {"sourceRefFrames": "3700 3850 4000"}
# Walk-through 2: the grade that we make on shot 01_2a (the truth), then the
# reframing. The Grade parameters are RGBA: the alpha keeps its default.
WT2_GRADE: dict[str, Any] = {
    "white": (1.3, 1.05, 0.8, 1.0),
    "black": (0.002, 0.002, 0.002, 0.0),
    "gamma": (1.0, 1.0, 1.1, 1.0),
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
    "matchGradeTask": "matchdifferentclip",
    "sourceRefFrames": "3850",
    "targetRefFrames": "4000",
}
WT3_PITIE: dict[str, Any] = {
    "matchGradeTask": "matchdifferentclippitie",
    "sourceRefFrames": "3850",
    "targetRefFrames": "4000",
}


def read(
    app: tutorial_project.App, script_name: str, label: str, x: float, y: float
) -> tutorial_project.Effect:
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
    node = tutorial_project.create(
        app, "fr.inria.built-in.Read", script_name, label, x, y
    )
    tutorial_project.param(node, "filename").set(READS[script_name])
    # Set the frame range, which the reader cannot find when the footage is not
    # there yet. Setting the original range also sets the first and last
    # frames and the starting time, and the project keeps them.
    first, last = FRAME_RANGES[script_name]
    tutorial_project.param(node, "originalFrameRange").set(first, last)
    tutorial_project.param(node, "firstFrame").set(first)
    tutorial_project.param(node, "lastFrame").set(last)
    tutorial_project.param(node, "startingTime").set(first)
    # And what the reader would find in the first file: RGB, opaque, in sRGB
    # (PNG) or scene-linear (EXR) values; ParamExistingInstance tells it that
    # these are set, so that it does not guess them again.
    pattern = READS[script_name]
    tutorial_project.set_params(node, READ_SETTINGS)
    tutorial_project.param(node, "ocioInputSpace").set(
        "scene_linear" if pattern.endswith(".exr") else "sRGB"
    )
    first_file = os.path.basename(pattern).replace("#####", "%05d" % first)
    tutorial_project.param(node, "userTextArea").set(
        "<Natron>(%s)</Natron>" % first_file
    )
    return node


def difference(
    app: tutorial_project.App,
    script_name: str,
    a: tutorial_project.Effect,
    b: tutorial_project.Effect,
    x: float,
    y: float,
) -> tutorial_project.Effect:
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
    node = tutorial_project.create(
        app, "net.sf.openfx.MergePlugin", script_name, "Difference", x, y
    )
    tutorial_project.param(node, "operation").set("difference")
    tutorial_project.connect(node, "A", a)
    tutorial_project.connect(node, "B", b)
    return node


def build(app: tutorial_project.App) -> None:
    """Builds the three walk-throughs' graphs.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    tutorial_project.section(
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
    mg1 = tutorial_project.create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade1",
        "MatchGrade (Match Graded Source)",
        0,
        150,
    )
    tutorial_project.connect(mg1, "Source", r12)
    tutorial_project.connect(mg1, "Target", r13)
    tutorial_project.set_params(mg1, WT1_MATCHGRADE)
    difference(app, "Difference1", mg1, r13, 100, 300)

    tutorial_project.section(
        app,
        "WalkThrough2",
        "Walk-through 2: a scene-linear plate and a reframed grade",
        400,
        -100,
        450,
        800,
    )
    plate = read(app, "ReadPlate", "Shot 01_2a", 450, 0)
    grade = tutorial_project.create(
        app,
        "net.sf.openfx.GradePlugin",
        "Grade2",
        "Grade (our grade)",
        650,
        100,
    )
    tutorial_project.connect(grade, "Source", plate)
    tutorial_project.set_params(grade, WT2_GRADE)
    cc = tutorial_project.create(
        app,
        "net.sf.openfx.ColorCorrectPlugin",
        "ColorCorrect2",
        "ColorCorrect (the truth)",
        650,
        200,
    )
    tutorial_project.connect(cc, "Source", grade)
    tutorial_project.set_params(cc, WT2_COLORCORRECT)
    xf = tutorial_project.create(
        app,
        "net.sf.openfx.TransformPlugin",
        "Transform2",
        "Transform (reframing)",
        650,
        300,
    )
    tutorial_project.connect(xf, "Source", cc)
    tutorial_project.set_params(xf, WT2_TRANSFORM)
    crop = tutorial_project.create(
        app, "net.sf.openfx.CropPlugin", "Crop2", "Crop", 650, 400
    )
    tutorial_project.connect(crop, "Source", xf)
    tutorial_project.set_params(crop, WT2_CROP)
    mg2 = tutorial_project.create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade2",
        "MatchGrade (scene-linear, aligned)",
        450,
        500,
    )
    tutorial_project.connect(mg2, "Source", plate)
    tutorial_project.connect(mg2, "Target", crop)
    tutorial_project.set_params(mg2, WT2_MATCHGRADE)
    difference(app, "Difference2", mg2, cc, 550, 650)

    tutorial_project.section(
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
    mg3 = tutorial_project.create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade3",
        "MatchGrade (Match Different Clip)",
        950,
        150,
    )
    tutorial_project.connect(mg3, "Source", r12b)
    tutorial_project.connect(mg3, "Target", r13b)
    tutorial_project.set_params(mg3, WT3_MATCHGRADE)
    mg3p = tutorial_project.create(
        app,
        "net.sf.openfx.MatchGrade",
        "MatchGrade3Pitie",
        "MatchGrade (Pitié)",
        1150,
        150,
    )
    tutorial_project.connect(mg3p, "Source", r12b)
    tutorial_project.connect(mg3p, "Target", r13b)
    tutorial_project.set_params(mg3p, WT3_PITIE)


def check_project(app: tutorial_project.App, path: str) -> tutorial_project.App:
    """Loads the saved project again and checks it.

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
    loaded = tutorial_project.load_project(
        app, path, FORMAT.split()[0], PROJECT_RANGE
    )
    reads = tutorial_project.read_files(loaded)
    if reads != READS:
        raise SystemExit("%s: unexpected Read nodes %s" % (path, reads))
    for name, (first, last) in FRAME_RANGES.items():
        node = loaded.getNode(name)
        if node is None:
            raise SystemExit("%s: %s is missing" % (path, name))
        got = (
            tutorial_project.param(node, "firstFrame").getValue(),
            tutorial_project.param(node, "lastFrame").getValue(),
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
            p = tutorial_project.param(node, key)
            # The Task by its option ID, the frames as their text.
            got = p.getValueID() if key == "matchGradeTask" else p.getValue()
            if isinstance(expected, str):
                got = str(got)
            if got != expected:
                raise SystemExit(
                    "%s: %s has %s %r, expected %r"
                    % (path, name, key, got, expected)
                )
    return loaded


def main() -> None:
    """Builds the project and saves it, then writes the zip file.

    Raises:
        SystemExit: The output folder or download-footage.py is missing, the
            project cannot be saved, or one of the steps fails.
    """
    folder = tutorial_project.output_dir("MATCHGRADE_OUTDIR")
    downloader = tutorial_project.downloader_path(HERE, "MATCHGRADE_DOCDIR")
    for footage in FOOTAGE_DIRS:
        os.makedirs(os.path.join(folder, footage), exist_ok=True)
    tutorial_project.copy_downloader(downloader, folder)
    target = os.path.join(folder, NAME + ".ntp")
    app = tutorial_project.natron_app()
    had_backup = tutorial_project.start_project(app, target)
    app.addFormat(FORMAT)
    build(app)
    output_format = app.getProjectParam("outputFormat")
    if output_format is not None:
        output_format.set(FORMAT.split()[0])
    frame_range = app.getProjectParam("frameRange")
    if frame_range is not None:
        frame_range.setValue(PROJECT_RANGE[0], 0)
        frame_range.setValue(PROJECT_RANGE[1], 1)
    tutorial_project.finish_project(app, target, had_backup)
    check_project(app, target)
    archive = os.path.join(folder, NAME + ".zip")
    tutorial_project.write_zip(
        target, downloader, ("footage",) + FOOTAGE_DIRS, archive
    )
    print("saved %s and %s" % (target, archive))


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
