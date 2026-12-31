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
"""Tests of tutorial_project.py, the helpers of the tutorials' scripts.

They need no Natron: small fakes stand in for Natron's objects. Each script
that imports the helpers is also loaded, without running it, to check that
it finds them from its path on NatronRenderer's command line. Run them with

    python3 -m pytest doc/test_tutorial_project.py

or python3 doc/test_tutorial_project.py.
"""

from __future__ import annotations

import glob
import os
import re
import runpy
import sys
import tempfile
import unittest
import zipfile
from typing import Any, cast

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
# As the scripts do: no __pycache__ in the checkout.
sys.dont_write_bytecode = True
import tutorial_project  # noqa: E402

TOP = os.path.dirname(HERE)


def _read(path: str) -> str:
    """The text of a file."""
    with open(path) as f:
        return f.read()


# The scripts of the tutorials that import the helpers.
SCRIPTS = sorted(
    path
    for pattern in ("*/doc/*tutorial/*.py", "*/*/doc/*tutorial/*.py")
    for path in glob.glob(os.path.join(TOP, pattern))
    if re.search(r"^import tutorial_project\b", _read(path), re.M)
)
# The figure scripts that import tutorial_figures_common.py.
FIGURE_SCRIPTS = sorted(
    path
    for pattern in (
        "*/doc/*tutorial_figures.py",
        "*/*/doc/*tutorial_figures.py",
    )
    for path in glob.glob(os.path.join(TOP, pattern))
    if re.search(r"^import tutorial_figures_common\b", _read(path), re.M)
)
# The names that tutorial_figures_common.py defines (read from its text: it
# needs NumPy and OpenImageIO, which these tests don't).
FIGURE_SHARED = sorted(
    re.findall(
        r"^def (\w+)\(",
        _read(os.path.join(HERE, "tutorial_figures_common.py")),
        re.M,
    )
)
# The names that tutorial_project.py defines (functions and classes).
SHARED = sorted(
    name
    for name, value in vars(tutorial_project).items()
    if getattr(value, "__module__", "") == "tutorial_project"
)
PATHS = (
    "<Name>OCIO</Name><Value>/a/ocio</Value>"
    "<Name>Project</Name><Value>/home/me/project</Value>"
)


class FakeParam:
    """A parameter of a given number of dimensions."""

    def __init__(self, dimensions: int = 1, value: Any = None) -> None:
        """Makes the parameter.

        Args:
            dimensions: The number of dimensions.
            value: The value.
        """
        self.values: list[Any] = [value] * dimensions
        self.value = value

    def set(self, *values: Any) -> None:
        """Sets the value."""
        self.value = values[0] if len(values) == 1 else values

    def getValue(self, *dimension: int) -> Any:
        """Returns the value, or that of one dimension."""
        return self.values[dimension[0]] if dimension else self.value

    def getValueID(self) -> str:
        """Returns the value as an option ID."""
        return str(self.value)

    def setValue(self, value: Any, dimension: int) -> None:
        """Sets one dimension."""
        self.values[dimension] = value

    def getNumDimensions(self) -> int:
        """Returns the number of dimensions."""
        return len(self.values)

    def getValueAtTime(self, time: float, *dimension: int) -> Any:
        """Returns the value (not animated)."""
        return self.getValue(*dimension)

    def setValueAtTime(self, value: Any, time: float, dimension: int) -> None:
        """Sets one dimension (not animated)."""
        self.setValue(value, dimension)

    def trigger(self) -> None:
        """Does nothing: not a button."""


class FakeChoiceParam(FakeParam):
    """A choice parameter, which keeps its value when set to no option."""

    def __init__(self, options: list[str]) -> None:
        """Makes the parameter, set to its first option.

        Args:
            options: The option IDs.
        """
        super().__init__(1, options[0])
        self.options = options

    def set(self, *values: Any) -> None:
        """Sets the option of that ID or index, if there is one."""
        if isinstance(values[0], int):
            if 0 <= values[0] < len(self.options):
                self.value = self.options[values[0]]
        elif values[0] in self.options:
            self.value = values[0]

    def getNumOptions(self) -> int:
        """Returns the number of options."""
        return len(self.options)


class FakeEffect:
    """A node with parameters and labelled inputs."""

    def __init__(self, plugin_id: str, params: dict[str, FakeParam]) -> None:
        """Makes the node.

        Args:
            plugin_id: The plug-in identifier.
            params: The parameters, by script name.
        """
        self.plugin_id = plugin_id
        self.params = params
        self.name = plugin_id + "1"
        self.label = ""
        self.position = (0.0, 0.0)
        self.size = (0.0, 0.0)
        self.inputs: dict[int, FakeEffect] = {}
        self.input_labels = ["Source", "Bg"]

    def getParam(self, name: str) -> FakeParam | None:
        """Returns a parameter."""
        return self.params.get(name)

    def getScriptName(self) -> str:
        """Returns the script name."""
        return self.name

    def setScriptName(self, name: str) -> bool:
        """Sets the script name; "taken" is refused."""
        if name == "taken":
            return False
        self.name = name
        return True

    def setLabel(self, label: str) -> None:
        """Sets the label."""
        self.label = label

    def setPosition(self, x: float, y: float) -> None:
        """Moves the node."""
        self.position = (x, y)

    def setSize(self, w: float, h: float) -> None:
        """Resizes the node."""
        self.size = (w, h)

    def getMaxInputCount(self) -> int:
        """Returns the number of inputs."""
        return len(self.input_labels)

    def getInputLabel(self, index: int) -> str:
        """Returns the label of an input."""
        return self.input_labels[index]

    def connectInput(self, index: int, node: FakeEffect) -> bool:
        """Connects an input."""
        self.inputs[index] = node
        return True

    def getPluginID(self) -> str:
        """Returns the plug-in identifier."""
        return self.plugin_id

    def getInput(self, index: int) -> FakeEffect | None:
        """Returns the node connected to an input."""
        return self.inputs.get(index)

    def getRotoContext(self) -> None:
        """Returns None: not a Roto node."""
        return None

    def destroy(self) -> None:
        """Does nothing."""


class FakeApp:
    """An app that creates FakeEffect nodes and loads itself."""

    def __init__(self) -> None:
        """Makes the app, with the project parameters that the checks read."""
        self.nodes: list[FakeEffect] = []
        self.project = {
            "outputFormat": FakeParam(1, "HD"),
            "frameRange": FakeParam(2, None),
            "projectPaths": FakeParam(1, PATHS),
        }
        self.project["frameRange"].values = [1, 48]
        self.saved: list[str] = []
        self.loads = True
        self.errors = False

    def createNode(self, plugin_id: str) -> FakeEffect | None:
        """Creates a node, or returns None for an unknown plug-in."""
        if plugin_id == "unknown":
            return None
        node = FakeEffect(
            plugin_id, {"filename": FakeParam(), "c": FakeParam(3)}
        )
        self.nodes.append(node)
        return node

    def getProjectParam(self, name: str) -> FakeParam | None:
        """Returns a project parameter."""
        return self.project.get(name)

    def saveProjectAs(self, filename: str, file_format: Any) -> bool:
        """Saves a binary project file holding the projectPaths string."""
        data = str(self.project["projectPaths"].getValue()).encode()
        with open(filename, "wb") as f:
            f.write(
                b"head"
                + tutorial_project.encode_length(len(data))
                + data
                + b"tail"
            )
        self.saved.append(filename)
        return True

    def loadProject(self, filename: str) -> FakeApp | None:
        """Returns this app, as if it had loaded the project."""
        return self if self.loads else None

    def projectLoadedWithErrors(self) -> bool:
        """Returns whether the project loaded with errors."""
        return self.errors

    def getChildren(self) -> list[FakeEffect]:
        """Returns the nodes."""
        return self.nodes

    def getNode(self, name: str) -> FakeEffect | None:
        """Returns a node by script name."""
        return next((n for n in self.nodes if n.name == name), None)

    def addFormat(self, spec: str) -> None:
        """Does nothing."""

    def timelineSetTime(self, frame: int) -> None:
        """Does nothing."""

    def render(self, write: FakeEffect, first: int, last: int) -> None:
        """Does nothing."""


class FakeEngine:
    """The part of the NatronEngine module that the helpers use."""

    ChoiceParam = FakeChoiceParam

    class Natron:
        """Natron's enums."""

        class ProjectFileFormatEnum:
            """The project file formats."""

            eProjectFileFormatBinary = "binary"


class TutorialProjectTest(unittest.TestCase):
    """The helpers, on fakes of Natron's objects."""

    def setUp(self) -> None:
        """Gives each test a folder and the NatronEngine module."""
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        sys.modules["NatronEngine"] = FakeEngine  # type: ignore[assignment]
        self.addCleanup(sys.modules.pop, "NatronEngine", None)

    def test_encode_length(self) -> None:
        """Lengths are a byte count then the little-endian magnitude."""
        self.assertEqual(tutorial_project.encode_length(0), b"\x00")
        self.assertEqual(tutorial_project.encode_length(66), b"\x01\x42")
        self.assertEqual(tutorial_project.encode_length(300), b"\x02\x2c\x01")

    def test_create_names_only_when_asked(self) -> None:
        """A script name of None keeps Natron's name; a taken one stops."""
        app = FakeApp()
        node = cast(
            FakeEffect, tutorial_project.create(app, "p", None, "Label", 1, 2)
        )
        self.assertEqual(
            (node.name, node.label, node.position), ("p1", "Label", (1, 2))
        )
        node = cast(
            FakeEffect,
            tutorial_project.create(app, "p", "Named", "Label", 1, 2),
        )
        self.assertEqual(node.name, "Named")
        with self.assertRaises(SystemExit):
            tutorial_project.create(app, "p", "taken", "Label", 1, 2)
        with self.assertRaises(SystemExit):
            tutorial_project.create(app, "unknown", None, "Label", 1, 2)

    def test_set_params(self) -> None:
        """Tuples go one per dimension, a number to all of them."""
        node = FakeEffect("p", {"c": FakeParam(3), "s": FakeParam()})
        tutorial_project.set_params(node, {"c": (1.0, 2.0, 3.0), "s": True})
        self.assertEqual(node.params["c"].values, [1.0, 2.0, 3.0])
        self.assertIs(node.params["s"].value, True)
        tutorial_project.set_params(node, {"c": 0.5})
        self.assertEqual(node.params["c"].values, [0.5, 0.5, 0.5])
        tutorial_project.set_params(node, {"c": [4.0, 5.0, 6.0]})
        self.assertEqual(node.params["c"].values, [4.0, 5.0, 6.0])
        with self.assertRaises(SystemExit):
            tutorial_project.set_params(node, {"missing": 1})
        for wrong in ((1.0, 2.0), [1.0, 2.0, 3.0, 4.0]):
            with self.subTest(value=wrong), self.assertRaises(SystemExit):
                tutorial_project.set_params(node, {"c": wrong})

    def test_set_params_choice_index(self) -> None:
        """A choice is set by option index; an index it lacks stops."""
        node = FakeEffect("p", {"m": FakeChoiceParam(["a", "b"])})
        tutorial_project.set_params(node, {"m": 1})
        self.assertEqual(node.params["m"].value, "b")
        for wrong in (2, -1):
            with self.subTest(value=wrong), self.assertRaises(SystemExit):
                tutorial_project.set_params(node, {"m": wrong})
        self.assertEqual(node.params["m"].value, "b")

    def test_set_params_choice(self) -> None:
        """A choice is set by option ID; an ID it lacks stops."""
        node = FakeEffect("p", {"m": FakeChoiceParam(["a", "b"])})
        tutorial_project.set_params(node, {"m": "b"})
        self.assertEqual(node.params["m"].value, "b")
        with self.assertRaises(SystemExit):
            tutorial_project.set_params(node, {"m": "z"})
        self.assertEqual(node.params["m"].value, "b")

    def test_set_params_choice_type(self) -> None:
        """A choice given neither an option ID nor an index stops."""
        node = FakeEffect("p", {"m": FakeChoiceParam(["a", "b"])})
        tutorial_project.set_params(node, {"m": "b"})
        for wrong in (True, 1.0, (1,), [0]):
            with self.subTest(value=wrong), self.assertRaises(SystemExit):
                tutorial_project.set_params(node, {"m": wrong})
            self.assertEqual(node.params["m"].value, "b")

    def test_connect_by_label(self) -> None:
        """Inputs are found by label; an unknown label stops."""
        node, source = FakeEffect("a", {}), FakeEffect("b", {})
        tutorial_project.connect(node, "Bg", source)
        self.assertIs(node.inputs[1], source)
        with self.assertRaises(SystemExit):
            tutorial_project.connect(node, "Mask", source)

    def test_saved_project_holds_no_folder(self) -> None:
        """The saved project holds no [OCIO] or [Project] folder."""
        app = FakeApp()
        target = os.path.join(self.tmp.name, "p.ntp")
        had_backup = tutorial_project.start_project(app, target)
        self.assertFalse(had_backup)
        with open(target + ".~1~", "w"):
            pass  # what Natron's second save leaves
        tutorial_project.finish_project(app, target, had_backup)
        self.assertFalse(os.path.exists(target + ".~1~"))
        empty = tutorial_project.EMPTY_PATHS
        with open(target, "rb") as f:
            self.assertEqual(
                f.read(),
                b"head"
                + tutorial_project.encode_length(len(empty))
                + empty
                + b"tail",
            )

    def test_backup_kept_if_there_before(self) -> None:
        """A backup that was there before is the user's: it stays."""
        app = FakeApp()
        target = os.path.join(self.tmp.name, "p.ntp")
        with open(target + ".~1~", "w"):
            pass
        had_backup = tutorial_project.start_project(app, target)
        tutorial_project.finish_project(app, target, had_backup)
        self.assertTrue(os.path.exists(target + ".~1~"))

    def test_clear_project_path_checks_the_length(self) -> None:
        """A projectPaths string without its length before it stops."""
        target = os.path.join(self.tmp.name, "p.ntp")
        with open(target, "wb") as f:
            f.write(
                b"x<Name>OCIO</Name><Value></Value>"
                b"<Name>Project</Name><Value>/p</Value>"
            )
        with self.assertRaises(SystemExit):
            tutorial_project.clear_project_path(target)

    def test_clear_project_path_without_project(self) -> None:
        """A file with no [Project] entry, as Natron now saves, is kept."""
        target = os.path.join(self.tmp.name, "p.ntp")
        data = b"head\x01\x20<Name>OCIO</Name><Value></Value>tail"
        with open(target, "wb") as f:
            f.write(data)
        tutorial_project.clear_project_path(target)
        with open(target, "rb") as f:
            self.assertEqual(f.read(), data)

    def test_clear_project_path_stops_on_other_entries(self) -> None:
        """Two projectPaths strings, or a [Project] entry of another form."""
        paths = (
            b"<Name>OCIO</Name><Value></Value>"
            b"<Name>Project</Name><Value>/p</Value>"
        )
        one = tutorial_project.encode_length(len(paths)) + paths
        target = os.path.join(self.tmp.name, "p.ntp")
        for data in (
            one + one,
            b"<Name>OCIO</Name><Value>/a</Value>"
            b"<Name>Project</Name><Value>/p</Value>",
        ):
            with self.subTest(data=data):
                with open(target, "wb") as f:
                    f.write(data)
                with self.assertRaises(SystemExit):
                    tutorial_project.clear_project_path(target)

    def test_load_project(self) -> None:
        """The format, the frame range and [Project] are checked."""
        app = FakeApp()
        path = "p.ntp"
        self.assertIs(
            tutorial_project.load_project(app, path, "HD", (1, 48)), app
        )
        self.assertIs(tutorial_project.load_project(app, path, "HD"), app)
        with self.assertRaises(SystemExit):
            tutorial_project.load_project(app, path, "PAL")
        with self.assertRaises(SystemExit):
            tutorial_project.load_project(app, path, "HD", (1, 2))
        app.project[
            "projectPaths"
        ].value = tutorial_project.EMPTY_PATHS.decode()
        with self.assertRaises(SystemExit):
            tutorial_project.load_project(app, path, "HD")
        app.loads = False
        with self.assertRaises(SystemExit):
            tutorial_project.load_project(app, path, "HD")

    def test_load_project_with_errors(self) -> None:
        """A project that loads with errors stops."""
        app = FakeApp()
        app.errors = True
        with self.assertRaises(SystemExit):
            tutorial_project.load_project(app, "p.ntp", "HD")

    def test_read_files(self) -> None:
        """Only the Read nodes are listed, by script name."""
        app = FakeApp()
        read = tutorial_project.create(
            app, "fr.inria.built-in.Read", "R", "", 0, 0
        )
        tutorial_project.param(read, "filename").set("[Project]/a.exr")
        tutorial_project.create(app, "other", None, "", 0, 0)
        self.assertEqual(
            tutorial_project.read_files(app), {"R": "[Project]/a.exr"}
        )

    def test_write_zip(self) -> None:
        """Fixed dates, Unix modes, the folders last and in order."""
        ntp = os.path.join(self.tmp.name, "t.ntp")
        downloader = os.path.join(self.tmp.name, "download-footage.py")
        for path in (ntp, downloader):
            with open(path, "w") as f:
                f.write(path)
        archive = os.path.join(self.tmp.name, "t.zip")
        tutorial_project.write_zip(
            ntp, downloader, ["footage", "footage/a/"], archive
        )
        with zipfile.ZipFile(archive) as z:
            entries = [
                (i.filename, i.external_attr >> 16, i.date_time)
                for i in z.infolist()
            ]
        date = tutorial_project.ZIP_DATE
        self.assertEqual(
            entries,
            [
                ("t.ntp", 0o100644, date),
                ("download-footage.py", 0o100755, date),
                ("footage/", 0o40755, date),
                ("footage/a/", 0o40755, date),
            ],
        )

    def test_downloader_path(self) -> None:
        """The script's folder, or the variable's, must hold the script."""
        with open(os.path.join(self.tmp.name, "download-footage.py"), "w"):
            pass
        self.assertEqual(
            tutorial_project.downloader_path(self.tmp.name, "TP_TEST_DOCDIR"),
            os.path.join(self.tmp.name, "download-footage.py"),
        )
        with self.assertRaises(SystemExit):
            tutorial_project.downloader_path(HERE, "TP_TEST_DOCDIR")

    def test_output_dir(self) -> None:
        """The variable's folder, else the current one; it must exist."""
        cwd = os.getcwd()
        self.addCleanup(os.chdir, cwd)
        self.addCleanup(os.environ.pop, "TP_TEST_OUTDIR", None)
        os.environ.pop("TP_TEST_OUTDIR", None)
        os.chdir(self.tmp.name)
        self.assertEqual(
            os.path.realpath(tutorial_project.output_dir("TP_TEST_OUTDIR")),
            os.path.realpath(self.tmp.name),
        )
        os.environ["TP_TEST_OUTDIR"] = HERE
        self.assertEqual(tutorial_project.output_dir("TP_TEST_OUTDIR"), HERE)
        os.environ["TP_TEST_OUTDIR"] = os.path.join(self.tmp.name, "none")
        with self.assertRaises(SystemExit):
            tutorial_project.output_dir("TP_TEST_OUTDIR")

    def test_copy_downloader(self) -> None:
        """An executable copy next to the project, none onto itself."""
        source = os.path.join(self.tmp.name, "src")
        folder = os.path.join(self.tmp.name, "out")
        os.mkdir(source)
        os.mkdir(folder)
        downloader = os.path.join(source, "download-footage.py")
        with open(downloader, "w") as f:
            f.write("print('fetch')\n")
        copy = tutorial_project.copy_downloader(downloader, folder)
        self.assertEqual(copy, os.path.join(folder, "download-footage.py"))
        with open(copy) as f:
            self.assertEqual(f.read(), "print('fetch')\n")
        if os.name == "posix":
            self.assertEqual(os.stat(copy).st_mode & 0o777, 0o755)
        self.assertEqual(
            tutorial_project.copy_downloader(downloader, source), downloader
        )
        if hasattr(os, "symlink") and os.name == "posix":
            # the script's own folder through a link: no copy onto itself
            link = os.path.join(self.tmp.name, "link")
            os.symlink(source, link)
            self.assertEqual(
                tutorial_project.copy_downloader(downloader, link),
                os.path.join(link, "download-footage.py"),
            )
            with open(downloader) as f:
                self.assertEqual(f.read(), "print('fetch')\n")


def _resolves_to_here(entry: str) -> bool:
    """Whether a sys.path entry is this folder ("" is the current folder)."""
    return os.path.realpath(entry or os.curdir) == os.path.realpath(HERE)


class ScriptsTest(unittest.TestCase):
    """Each script finds the helpers, as under NatronRenderer."""

    def test_scripts_found(self) -> None:
        """The generators of the five tutorials and MatchGrade's panels."""
        self.assertEqual(
            [os.path.relpath(p, TOP) for p in SCRIPTS],
            [
                os.path.join("CImg", "ZDefocus", "doc", "tutorial", n)
                for n in ("make_project.py",)
            ]
            + [
                os.path.join("Distortion", "doc", n, "make_project.py")
                for n in ("lens-tutorial", "tutorial")
            ]
            + [
                os.path.join("MatchGrade", "doc", "tutorial", n)
                for n in ("make_project.py", "render_panels.py")
            ]
            + [
                os.path.join(
                    "ScreenKeyer", "doc", "tutorial", "make_project.py"
                )
            ],
        )

    def load(self, script: str, relative: bool) -> dict[str, Any]:
        """Loads a script as NatronRenderer -t does, without running main.

        The script runs from an empty folder, with no entry of sys.path that
        leads to doc/, so that it can only find the helpers itself, and with
        bytecode writing on, so that the script must turn it off.

        Args:
            script: The script.
            relative: Whether its path on the command line is relative to the
                current folder.

        Returns:
            The script's globals.
        """
        argv, cwd, path = sys.argv, os.getcwd(), list(sys.path)
        bytecode = sys.dont_write_bytecode
        with tempfile.TemporaryDirectory() as tmp:
            try:
                os.chdir(tmp)
                rel = os.path.relpath(script, os.getcwd())
                sys.argv = ["NatronRenderer", "-t", rel if relative else script]
                sys.path[:] = [p for p in sys.path if not _resolves_to_here(p)]
                sys.modules.pop("tutorial_project", None)
                sys.dont_write_bytecode = False
                names = runpy.run_path(script, run_name="tutorial_script")
                self.assertTrue(sys.dont_write_bytecode)
                self.assertEqual(os.listdir(tmp), [])
            finally:
                os.chdir(cwd)
                sys.argv, sys.path[:] = argv, path
                sys.dont_write_bytecode = bytecode
                sys.modules["tutorial_project"] = tutorial_project
        return names

    def test_scripts_import_the_helpers(self) -> None:
        """From another folder, by an absolute and by a relative path."""
        for script in SCRIPTS:
            for relative in (False, True):
                with self.subTest(script=script, relative=relative):
                    pycache = os.path.join(HERE, "__pycache__")
                    before = sorted(
                        glob.glob(os.path.join(pycache, "tutorial_project.*"))
                    )
                    names = self.load(script, relative)
                    self.assertEqual(os.path.normpath(names["HELPERS"]), HERE)
                    self.assertEqual(
                        os.path.dirname(names["tutorial_project"].__file__),
                        HERE,
                    )
                    self.assertEqual(
                        sorted(
                            glob.glob(
                                os.path.join(pycache, "tutorial_project.*")
                            )
                        ),
                        before,
                    )

    def test_no_helper_left_in_the_scripts(self) -> None:
        """The shared helpers are defined only in tutorial_project.py."""
        pattern = re.compile(r"^(?:def|class) (%s)\b" % "|".join(SHARED), re.M)
        self.assertIn("load_project", SHARED)
        self.assertIn("Effect", SHARED)
        for script in SCRIPTS:
            with open(script) as f:
                self.assertEqual(pattern.findall(f.read()), [], script)


class FigureScriptsTest(unittest.TestCase):
    """The figure scripts share their image helpers."""

    def test_figure_scripts_found(self) -> None:
        """The figure scripts that use the module."""
        self.assertEqual(
            [os.path.relpath(p, TOP) for p in FIGURE_SCRIPTS],
            [
                os.path.join("CImg", "ZDefocus", "doc", "tutorial_figures.py"),
                os.path.join("Distortion", "doc", "lens_tutorial_figures.py"),
                os.path.join("Distortion", "doc", "tutorial_figures.py"),
                os.path.join("MatchGrade", "doc", "tutorial_figures.py"),
            ],
        )

    def test_no_figure_helper_left_in_the_scripts(self) -> None:
        """The shared image helpers are defined only in the module."""
        self.assertEqual(FIGURE_SHARED, ["read_rgb", "resize", "srgb"])
        pattern = re.compile(r"^def (%s)\b" % "|".join(FIGURE_SHARED), re.M)
        for script in FIGURE_SCRIPTS:
            with open(script) as f:
                self.assertEqual(pattern.findall(f.read()), [], script)

    def test_module_found_from_the_scripts(self) -> None:
        """The folder that each script puts on sys.path holds the module."""
        for script in FIGURE_SCRIPTS:
            with open(script) as f:
                ups = re.search(r"\*\[os\.pardir\] \* (\d+)", f.read())
            self.assertIsNotNone(ups, script)
            folder = os.path.join(
                os.path.dirname(script),
                *[os.pardir] * int(cast(Any, ups).group(1)),
                "doc",
            )
            self.assertEqual(os.path.realpath(folder), os.path.realpath(HERE))


if __name__ == "__main__":
    unittest.main()
