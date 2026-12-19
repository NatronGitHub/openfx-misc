"""MatchGrade's panel states against the reference's (cases/MatchGrade.py, PANEL_OPENED).

For each state (a fresh node, and one set to Match Different Clip), the enabled and visible states
of the compared knobs (PANEL_KNOBS) of a node made by a script: on the reference host, headless, a
node made by createNode with its inputs connected, read through its Python API; on hostDemo,
MatchGrade's params at a @dump-params checkpoint, after the same values (visible: not secret).

- test_panel_script compares them with each other. The reference applies its states only once
  its panel has been opened (MatchGrade-compat.md, section 2.17), so its script-made node has every
  knob enabled and visible: in the default build, which applies them from the start, a strict
  expected failure; in the compatibility build (MATCHGRADE_NX_COMPAT=1), with no begin-edit
  action, a pass but for Error (cdlError), a read-only display in both builds, which the
  reference's script-made node leaves enabled: a strict expected failure there.
  test_panel_script_bound is its twin: in the default build, on the knobs that the opened panel
  also has enabled and visible; in the compatibility build, on every knob but the displays.
- test_panel_opened compares ours with the reference's states after its panel was opened,
  recorded on its interface for the same values (PANEL_OPENED): a pass in the default build, the
  strict expected failure in the compatibility build, which waits for a begin-edit action.
  test_panel_opened_edit is its twin: the same comparison after a begin-edit action
  (@begin-edit), when the compatibility build applies its states; it passes in both builds.
"""

import json
import os
import typing

import pytest

import cases
import harness
from cases import MatchGrade as mg

STATES = sorted(mg.PANEL_OPENED)

States = dict[str, tuple[bool, bool]]  # knob: (enabled, visible)

_SCRIPT = """import json
import nuke
a = nuke.nodes.Constant(color=0.3)
b = nuke.nodes.Constant(color=0.5)
res = {}
for state, values in %r.items():
    n = nuke.createNode("MatchGrade", inpanel=False)
    n.setInput(0, a)
    n.setInput(1, b)
    for k, v in values.items():
        n[k].setValue(v)
    res[state] = {k: [n[k].enabled(), n[k].visible()] for k in %r}
    nuke.delete(n)
with open(%r, "w") as f:
    json.dump(res, f)
"""

_REFERENCE: dict[str, States] = {}


def _reference(renderer: typing.Any) -> dict[str, States]:
    """The reference's script-made states, one process for every state."""
    if not _REFERENCE:
        work = renderer.work
        result = os.path.join(work, "matchgrade_panel.nuke.json")
        script = os.path.join(work, "matchgrade_panel.nuke.py")
        with open(script, "w") as f:
            f.write(_SCRIPT % ({s: v for s, (v, _) in mg.PANEL_OPENED.items()}, mg.PANEL_KNOBS, result))
        command, kwargs = harness.nuke_command(renderer.nuke, [mg.NODE], work, script, threads=1)
        status = harness.run_command(command, script[:-3] + ".log", harness.NUKE_TIMEOUT, cwd=work, **kwargs)
        if status != 0 or not os.path.exists(result):
            raise harness.CaseError("Nuke failed (exit status %d), see %s.log" % (status, script[:-3]))
        with open(result) as f:
            _REFERENCE.update({s: {k: tuple(v) for k, v in d.items()} for s, d in json.load(f).items()})
    return _REFERENCE


def _ours(renderer: typing.Any, state: str, begin_edit: bool = False) -> States:
    """MatchGrade's states on hostDemo after the state's values (and a begin-edit action)."""
    values, _ = mg.PANEL_OPENED[state]
    work = os.path.join(renderer.work, "matchgrade_panel_" + state.replace(" ", "_") + ("_edit" if begin_edit else ""))
    os.makedirs(work, exist_ok=True)
    command, env = harness.hostdemo_command(renderer.prefix, mg.PLUGIN)
    command += ["-p", mg.PLUGIN, "-c", "general", "--frames", "0", "--query", "--report", "report.json",
                "-i", "Source=solid:0.3,0.3,0.3,1", "-i", "Target=solid:0.5,0.5,0.5,1"]
    if begin_edit:
        command += ["-s", "@begin-edit"]
    for k, v in values.items():
        command += ["-s", "%s=%d" % (k, mg._ofx_value(k, v))]
    command += ["-s", "@dump-params"]
    status = harness.run_command(command, os.path.join(work, "hostdemo.log"), 120, cwd=work, env=env)
    report = os.path.join(work, "report.json")
    if status != 0 or not os.path.exists(report):
        raise harness.CaseError("hostDemo failed (exit status %d), see %s" % (status, work))
    with open(report) as f:
        params = json.load(f)["paramCheckpoints"][-1]["params"]
    return {k: (params[k]["enabled"], not params[k]["secret"]) for k in mg.PANEL_KNOBS}


def _diff(ours: States, theirs: States, skip: typing.Collection[str] = ()) -> list[str]:
    """The knobs whose states differ, but those of skip."""
    return ["%s: ours %s, the reference's %s" % (k, ours[k], theirs[k])
            for k in mg.PANEL_KNOBS if k not in skip and ours[k] != theirs[k]]


def _xfail(expected: bool, issue: int = cases.common.DOCUMENTED) -> list[typing.Any]:
    """The marks of a case: a strict expected failure if expected, citing the issue."""
    return [pytest.mark.nuke] + ([pytest.mark.xfail(
        strict=True, raises=AssertionError, reason="#%d: %s" % (issue, cases.ISSUES[issue]))] if expected else [])


# the compatibility build's difference: Error is a read-only display (see the docstring)
_DISPLAYS = ("cdlError",)


@pytest.mark.parametrize("state", [pytest.param(s, marks=_xfail(True, cases.common.DOCUMENTED if not mg.COMPAT
                                                                  else mg.ISSUE_MATCHGRADE))
                                   for s in STATES])
def test_panel_script(state: str, renderer: typing.Any) -> None:
    """A script-made node: ours against the reference's (every knob enabled and visible)."""
    diffs = _diff(_ours(renderer, state), _reference(renderer)[state])
    assert not diffs, "; ".join(diffs)


def _shown_when_opened(state: str) -> list[str]:
    """The knobs that the opened panel has enabled and visible, as a script-made node has them all."""
    return [k for k in mg.PANEL_KNOBS if mg.PANEL_OPENED[state][1][k] == (True, True)]


@pytest.mark.parametrize("state", [pytest.param(s, marks=[pytest.mark.nuke]) for s in STATES])
def test_panel_script_bound(state: str, renderer: typing.Any) -> None:
    """The twin of test_panel_script: the knobs that the known difference leaves alike."""
    if mg.COMPAT:
        skip = _DISPLAYS
    else:
        skip = [k for k in mg.PANEL_KNOBS if k not in _shown_when_opened(state)]
    diffs = _diff(_ours(renderer, state), _reference(renderer)[state], skip=skip)
    assert not diffs, "; ".join(diffs)


@pytest.mark.parametrize("state", [pytest.param(s, marks=_xfail(mg.COMPAT)) for s in STATES])
def test_panel_opened(state: str, renderer: typing.Any) -> None:
    """Ours against the reference's states after its panel was opened (recorded)."""
    diffs = _diff(_ours(renderer, state), mg.PANEL_OPENED[state][1])
    assert not diffs, "; ".join(diffs)


@pytest.mark.parametrize("state", [pytest.param(s, marks=[pytest.mark.nuke]) for s in STATES])
def test_panel_opened_edit(state: str, renderer: typing.Any) -> None:
    """The twin of test_panel_opened: ours after a begin-edit action, against the opened panel."""
    diffs = _diff(_ours(renderer, state, begin_edit=True), mg.PANEL_OPENED[state][1])
    assert not diffs, "; ".join(diffs)
