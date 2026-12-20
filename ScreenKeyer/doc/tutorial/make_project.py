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
"""Makes the Natron project of ScreenKeyer-tutorial.md and its zip file.

The project is screenkeyer-tutorial.ntp, and the zip file
screenkeyer-tutorial.zip.

NatronRenderer 2.6.0 or later runs this script headless, without network access,
from the folder where the project goes (the folder that holds, or will hold, the
footage/ folder of the plates):

    NatronRenderer -t <path to>/make_project.py </dev/null

It builds the node graphs of the tutorial, one Backdrop per section, and saves
them in Natron's default project format, the binary one, as
screenkeyer-tutorial.ntp. Every file path in the project is relative to it,
through the [Project] variable: the plates are read from
footage/<shot>/<shot>_00010.exr next to the .ntp, and the background is a Ramp
node, so the project holds no image of its own, and the plates need not exist
when it is made. The script loads the saved project again to check it, then
writes screenkeyer-tutorial.zip, the file that is downloaded: the .ntp and
download-footage.py at its top, and the empty footage/<shot>/ folders, where
download-footage.py puts the plates. It also copies download-footage.py and
makes the empty footage/<shot>/ folders next to the .ntp.

download-footage.py is the one next to this script, found through the script's
path on NatronRenderer's command line, or in the folder that the environment
variable SCREENKEYER_DOCDIR names. The helpers that this script shares with the
other tutorials' generators are doc/tutorial_project.py at the top of
openfx-misc, found the same way, so the script runs from a checkout of
openfx-misc.

The output folder is the one that the environment variable SCREENKEYER_OUTDIR
names, or else the current folder. NatronRenderer -t does not pass the arguments
after the script to sys.argv
(https://github.com/NatronGitHub/Natron/issues/3096); once it does, the folder
can also be given as the argument after the script, NatronRenderer -t
make_project.py <outdir>, which then comes first.

The OpenFX plug-ins of openfx-misc (ScreenKeyer, Ramp) and openfx-io (the
reader) must be in the plug-in path.
"""

from __future__ import annotations

import os
import shutil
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
# the script on NatronRenderer's command line, or else $SCREENKEYER_DOCDIR.
HERE = script_folder() or os.environ.get("SCREENKEYER_DOCDIR", "")
if not HERE:
    raise SystemExit(
        "no download-footage.py: set SCREENKEYER_DOCDIR to the folder of "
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

NAME = "screenkeyer-tutorial"
DOWNLOADER = "download-footage.py"
SHOTS = ("02_3a", "02_3c", "04_2a", "04_5a")
FOOTAGE = "[Project]/footage/%s/%s_00010.exr"
HEIGHT = 1012  # the plates are 1920 by 1012 pixels; Natron's y axis points up
FORMAT = "TearsOfSteel 1920x1012 1"

# The settings of each section, as in doc/tutorial_figures.py (the final ones of
# each section).
WALK_THROUGH = {
    "screenColor": (0.027, 0.25, 0.056),
    "screenGain": 1.1,
    "screenClipMin": 0.1,
    "screenClipMax": 0.85,
    "screenPreBlur": 1.5,
}
UNEVEN = {"screenColor": (0.128, 0.245, 0.080), "screenGain": 1.3}
MARKERS = {
    "screenColor": (0.0071, 0.1824, 0.0139),
    "screenClipMin": 0.1,
    "screenClipMax": 0.9,
    "screenDespotWhite": 20.0,
}
MOTION = {
    "screenColor": (0.149, 0.274, 0.0875),
    "screenClipMin": 0.15,
    "screenClipMax": 0.9,
    "screenPreBlur": 1.5,
}
# The curtain of 04_2a, which belongs to the screen: the polygon of the inside
# mask of the tutorial's exercise, which keeps the curtain as if it were a green
# object of the foreground; (x, y) in pixels from the top left of the plate.
CURTAIN_POLYGON = [
    (488.0, 536.0),
    (497.0, 540.0),
    (619.0, 1012.0),
    (488.0, 1012.0),
]
# The background: a vertical dusk gradient (linear values), as in
# doc/tutorial_figures.py.
SKY_TOP = (0.05, 0.09, 0.22)
SKY_BOTTOM = (0.55, 0.30, 0.16)

# The View, InM Component and Inside Replace option indices of ScreenKeyer.
VIEW_STATUS = 6
VIEW_COMPOSITE = 9
COMPONENT_ALPHA = 3
REPLACE_SOURCE = 1


def keyer(
    app: tutorial_project.App,
    shot: str,
    values: dict[str, Any],
    view: int,
    background: tutorial_project.Effect,
    x: float,
    y: float,
) -> tutorial_project.Effect:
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
    read = tutorial_project.create(
        app, "fr.inria.built-in.Read", None, "Plate %s" % shot, x, y
    )
    tutorial_project.param(read, "filename").set(FOOTAGE % (shot, shot))
    key = tutorial_project.create(
        app,
        "net.sf.openfx.ScreenKeyer",
        None,
        "ScreenKeyer %s" % shot,
        x,
        y + 150,
    )
    tutorial_project.connect(key, "Source", read)
    tutorial_project.connect(key, "Bg", background)
    tutorial_project.set_params(key, values)
    tutorial_project.param(key, "show").set(view)
    return key


def build(app: tutorial_project.App) -> None:
    """Builds the graphs of the tutorial's sections.

    Args:
        app: Natron's app.

    Raises:
        SystemExit: A node cannot be created, set or connected.
    """
    background = tutorial_project.create(
        app, "net.sf.openfx.Ramp", None, "Background (dusk gradient)", 0, -200
    )
    tutorial_project.set_params(
        background,
        {
            "point0": (0.0, 0.0),
            "color0": (*SKY_BOTTOM, 1.0),
            "point1": (0.0, float(HEIGHT)),
            "color1": (*SKY_TOP, 1.0),
        },
    )

    tutorial_project.section(
        app, None, "A walk-through on shot 02_3c", -100, -50, 300, 400
    )
    keyer(app, "02_3c", WALK_THROUGH, VIEW_COMPOSITE, background, 0, 0)

    tutorial_project.section(
        app, None, "An uneven screen: shot 02_3a", 250, -50, 300, 400
    )
    keyer(app, "02_3a", UNEVEN, VIEW_STATUS, background, 350, 0)

    tutorial_project.section(
        app,
        None,
        "Tracking markers and a green curtain: shot 04_2a",
        600,
        -50,
        450,
        400,
    )
    curtain = keyer(
        app,
        "04_2a",
        {
            **MARKERS,
            "insideComponent": COMPONENT_ALPHA,
            "insideReplace": REPLACE_SOURCE,
        },
        VIEW_COMPOSITE,
        background,
        700,
        0,
    )
    roto = tutorial_project.create(
        app,
        "fr.inria.built-in.Roto",
        None,
        "Curtain (inside mask, exercise)",
        900,
        0,
    )
    context = roto.getRotoContext()
    if context is None:
        raise SystemExit("the Roto node has no Roto context")
    (x0, y0), *rest = CURTAIN_POLYGON
    shape = context.createBezier(x0, HEIGHT - y0, 0)
    for x, y in rest:
        shape.addControlPoint(x, HEIGHT - y)
    shape.setCurveFinished(True)
    shape.setScriptName("Curtain")
    tutorial_project.connect(curtain, "InM", roto)

    tutorial_project.section(
        app, None, "Motion blur and spill: shot 04_5a", 1100, -50, 300, 400
    )
    keyer(app, "04_5a", MOTION, VIEW_COMPOSITE, background, 1200, 0)


def check_project(app: tutorial_project.App, path: str) -> None:
    """Loads the saved project again and checks it.

    Args:
        app: Natron's app.
        path: The .ntp file.

    Raises:
        SystemExit: The project does not load, its Read nodes are not those of
            the four plates, its output format is not the plates' or Natron
            did not set [Project] again.
    """
    loaded = tutorial_project.load_project(app, path, FORMAT.split()[0])
    reads = sorted(tutorial_project.read_files(loaded).values())
    if reads != sorted(FOOTAGE % (shot, shot) for shot in SHOTS):
        raise SystemExit("%s: unexpected Read nodes %s" % (path, reads))


def output_dir(argv: list[str]) -> str:
    """Returns the folder where the project and the zip file go.

    Args:
        argv: The command line, which Natron gives as sys.argv:
            NatronRenderer -t make_project.py [<outdir>].

    Returns:
        The folder: the argument after the script, if NatronRenderer passed
        one; otherwise $SCREENKEYER_OUTDIR, or the current folder.

    Raises:
        SystemExit: The folder does not exist.
    """
    # NatronRenderer -t does not pass the arguments after the script to sys.argv
    # (https://github.com/NatronGitHub/Natron/issues/3096): until it does,
    # $SCREENKEYER_OUTDIR or the current folder is used. Once it is fixed, the
    # argument is the way to name the folder, and this note goes.
    rest: list[str] = []
    for option in ("-t", "--interpreter"):
        if option in argv:
            rest = argv[argv.index(option) + 2 :]
            break
    folder = os.path.abspath(
        rest[0] if rest else os.environ.get("SCREENKEYER_OUTDIR", ".")
    )
    if not os.path.isdir(folder):
        raise SystemExit("no folder %s" % folder)
    return folder


def main() -> None:
    """Builds the project and saves it, then writes the zip file.

    Raises:
        SystemExit: download-footage.py is missing, the project cannot be
            saved, or one of the steps fails.
    """
    folder = output_dir(sys.argv)
    downloader = tutorial_project.downloader_path(HERE, "SCREENKEYER_DOCDIR")
    for shot in SHOTS:
        os.makedirs(os.path.join(folder, "footage", shot), exist_ok=True)
    copy = os.path.join(folder, DOWNLOADER)
    if os.path.abspath(copy) != os.path.abspath(downloader):
        shutil.copyfile(downloader, copy)
        os.chmod(copy, 0o755)
    target = os.path.join(folder, NAME + ".ntp")
    app = tutorial_project.natron_app()
    had_backup = tutorial_project.start_project(app, target)
    app.addFormat(FORMAT)
    output_format = app.getProjectParam("outputFormat")
    if output_format is not None:
        output_format.set(FORMAT.split()[0])
    build(app)
    tutorial_project.finish_project(app, target, had_backup)
    check_project(app, target)
    archive = os.path.join(folder, NAME + ".zip")
    tutorial_project.write_zip(
        target,
        downloader,
        ["footage"] + ["footage/" + shot for shot in SHOTS],
        archive,
    )
    print("saved %s and %s" % (target, archive))


# NatronRenderer -t runs the script as __main__.
if __name__ == "__main__":
    main()
