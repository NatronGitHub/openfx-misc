"""Measure the curves of the reference host's Sampler, in its interface.

The reference's Sampler fills its curves when its panel is open (when a param changes, and when
its Sample button is pressed); in a headless session (``-t``) they stay empty. This script runs
inside the reference host's interface, as the startup script of ``~/ff9/nuke-run.sh`` with
``NUKE_GUI=1``, under the shared reference lock::

    cp tests/nuke/sampler/measure_reference.py $DIR/run.py   # DIR under /tmp/ff9
    NUKE_GUI=1 NUKE_TIMEOUT=280 /usr/bin/lockf -k /tmp/ff9/openfx-misc-ee-nuke.lock \
        ~/ff9/nuke-run.sh $DIR/run.py
    cp $DIR/reference.json tests/nuke/sampler/reference.json

It is black-box: for each case of CASES it builds Constant -> Expression -> [Crop or Transform]
-> Sampler (the menu's node, created with its panel open), sets the case's knobs, presses the
Sample button through its knob's execute(), pumps the events, and records the keys (x, value) of
the three curves.  It takes no screenshot, answers no dialog but the non-commercial notice
(any other modal dialog is recorded and closed, and ends the run), and quits through
nuke_run_quit() (the wrapper's clean exit, no save prompt).  test_sampler.py builds the same
images in NumPy (PATTERNS) and compares the plug-in's curves with these.
"""

import json
import os
import time
import traceback

import nuke

try:
    from PySide6 import QtCore, QtWidgets
except ImportError:
    from PySide2 import QtCore, QtWidgets

OUT = os.path.dirname(os.path.abspath(__file__))
APP = QtWidgets.QApplication.instance()

# the Expression node's expressions (red, green, blue, alpha) of each input pattern: x and y are
# the pixel's indices (its lower-left corner) at full resolution
PATTERNS = {
    "xy": ["x", "y", "x*1000+y", "0.5+x*0.01"],
    "frame": ["frame", "y", "x*1000+y", "frame*0.1"],
    "smooth": ["sin(x*0.3)*0.5+0.5", "pow(x/40,2.2)+y*0.01", "1-x/40", "0.25"],
    "nonfinite": ["x<5?1/0:x", "x>30?sqrt(-1):y", "x*1000+y", "1"],
}


def case(name, y, pattern="xy", size=(40, 30), **kw):
    """A case: the Sampler's point at (0, y), its other knobs, the input."""
    c = {"name": name, "pattern": pattern, "size": list(size),
         "knobs": dict({"sampler": [0., float(y)]}, **kw.pop("knobs", {}))}
    c.update(kw)
    return c


CASES = [
    case("defaults", 0),
    case("row 10", 10),
    case("row 10, point x 7", 10, knobs={"sampler": [7., 10.]}),
    case("y 9.5", 9.5), case("y 9.75", 9.75), case("y 10.5", 10.5), case("y 10.999", 10.999),
    case("y -0.5", -0.5), case("y -5", -5), case("y 29", 29), case("y 29.9", 29.9),
    case("y 30", 30), case("y 35", 35),
    case("not normalized", 10, knobs={"normalize_x": False}),
    case("smooth values", 10, pattern="smooth"),
    case("smooth values, not normalized", 20, pattern="smooth", knobs={"normalize_x": False}),
    case("wide 1000", 5, size=(1000, 10)),
    case("width 1", 5, size=(1, 10)),
    case("width 1, not normalized", 5, size=(1, 10), knobs={"normalize_x": False}),
    case("width 2", 5, size=(2, 10)),
    case("height 1", 3, size=(40, 1)),
    case("crop", 10, extra=[["Crop", {"box": "5 3 30 25"}]]),
    case("crop, not normalized", 10, extra=[["Crop", {"box": "5 3 30 25"}]],
         knobs={"normalize_x": False}),
    case("crop, y below", 1, extra=[["Crop", {"box": "5 3 30 25"}]]),
    case("crop without black outside, y below", 0, extra=[["Crop", {"box": "5 3 30 25", "crop": False}]]),
    case("crop without black outside, y above", 29, extra=[["Crop", {"box": "5 3 30 25", "crop": False}]]),
    case("translate 10 5", 10, extra=[["Transform", {"translate": "10 5"}]]),
    case("translate 10 5, y 33", 33, extra=[["Transform", {"translate": "10 5"}]]),
    case("translate 10 5, not normalized", 10, extra=[["Transform", {"translate": "10 5"}]],
         knobs={"normalize_x": False}),
    case("translate -10 0", 10, extra=[["Transform", {"translate": "-10 0"}]]),
    case("proxy 0.5", 10, proxy=0.5),
    case("proxy 0.5, y 13", 13, proxy=0.5),
    case("proxy 0.5, not normalized", 10, proxy=0.5, knobs={"normalize_x": False}),
    case("frame 7", 10, pattern="frame", frame=7,
         steps=[{"frame": 9}, {"press": True}, {"knobs": {"sampler": [0., 11.]}},
                {"frame": 3, "knobs": {"normalize_x": False}}]),
    case("channels rgba", 10, knobs={"channels": "rgba"}),
    case("channels alpha", 10, knobs={"channels": "alpha"}),
    case("channels green", 10, knobs={"channels": "rgba.green"}),
    case("channels red blue", 10, knobs={"channels": "-rgba.green rgba.red rgba.blue"}),
    case("channels none", 10, knobs={"channels": "none"}),
    case("non-finite values", 10, pattern="nonfinite"),
]

RESULT = {"host": nuke.NUKE_VERSION_STRING, "date": time.strftime("%Y-%m-%d %H:%M %Z"),
          "interpolations": {k: getattr(nuke, k) for k in ("SMOOTH", "LINEAR", "CONSTANT", "CUBIC")
                             if hasattr(nuke, k)},
          "patterns": PATTERNS, "cases": [], "modal": []}


def pump(sec):
    """Processes the interface's events for sec seconds, dismissing any modal dialog."""
    t = time.time()
    while time.time() - t < sec:
        APP.processEvents(QtCore.QEventLoop.AllEvents, 50)
        watch_modal()
        time.sleep(0.02)


def watch_modal():
    """Records and rejects any visible modal dialog but the non-commercial licence notice."""
    for w in APP.topLevelWidgets():
        try:
            if isinstance(w, QtWidgets.QDialog) and w.isVisible() and w.isModal():
                text = " | ".join([w.windowTitle()] + [label.text() for label in w.findChildren(QtWidgets.QLabel)])
                if "non-commercial" in text.lower() or "non commercial" in text.lower():
                    continue
                RESULT["modal"].append(text[:500])
                w.reject()
        except RuntimeError:
            pass


def save():
    """Writes RESULT, one case per line (small diffs when a measurement is redone)."""
    with open(os.path.join(OUT, "reference.json"), "w") as f:
        f.write("{\n")
        for k in sorted(RESULT):
            if k != "cases":
                f.write(" %s: %s,\n" % (json.dumps(k), json.dumps(RESULT[k], sort_keys=True)))
        f.write(' "cases": [\n')
        f.write(",\n".join("  " + json.dumps(c, sort_keys=True, separators=(",", ":")) for c in RESULT["cases"]))
        f.write("\n ]\n}\n")


def set_knob(node, name, value):
    """Sets a knob of node from a value, or from its script if value is a string."""
    if isinstance(value, str):
        node[name].fromScript(value)
    else:
        node[name].setValue(value)


def curves(script):
    """The keys [[x, value], ...] of each curve of the lut knob's script, read through a knob."""
    out = {}
    tmp = nuke.nodes.NoOp()
    knob = nuke.Double_Knob("parse")
    tmp.addKnob(knob)
    for line in script.splitlines():
        name, _, body = line.partition(" ")
        body = body.strip()[1:-1].strip()  # {curve ...} or {}
        keys = []
        if body:
            knob.clearAnimated()
            knob.fromScript("{" + body + "}")
            keys = [[k.x, k.y, k.interpolation] for k in knob.animation(0).keys()]
        out[name] = keys
    nuke.delete(tmp)
    return out


def snapshot(s):
    """The keys of the curves of the Sampler node s."""
    return curves(s["lut"].toScript())


def run_case(c):
    """Measures case c: builds its input and a Sampler with its panel open, presses Sample Current Frame,
    reads the curves, then runs its steps (a frame change, knob changes, a press) and reads them after each.
    Appends the result to RESULT and saves it."""
    for n in nuke.allNodes():
        if n.Class() != "Viewer":
            nuke.delete(n)
    w, h = c["size"]
    fmt = "sampler%dx%d" % (w, h)
    nuke.addFormat("%d %d 0 0 %d %d 1 %s" % (w, h, w, h, fmt))
    root = nuke.root()
    root["format"].setValue(fmt)
    root["proxy_type"].setValue("scale")
    root["proxy_scale"].setValue(c.get("proxy", 1.))
    root["proxy"].setValue("proxy" in c)
    nuke.frame(c.get("frame", 1))
    k = nuke.nodes.Constant(format=fmt, color="0 0 0 0")
    e = nuke.nodes.Expression()
    e.setInput(0, k)
    for i, ex in enumerate(PATTERNS[c["pattern"]]):
        e["expr%d" % i].setValue(ex)
    last = e
    for cls, knobs in c.get("extra", []):
        x = getattr(nuke.nodes, cls)()
        for name, v in knobs.items():
            set_knob(x, name, v)
        x.setInput(0, last)
        last = x
    for n in nuke.selectedNodes():
        n.setSelected(False)
    s = nuke.createNode("Sampler", inpanel=True)
    s.setInput(0, last)
    for name, v in c["knobs"].items():
        set_knob(s, name, v)
    pump(1.)
    s["sample_current"].execute()
    pump(1.)
    b = last.bbox()
    r = dict(c, bbox=[b.x(), b.y(), b.x() + b.w(), b.y() + b.h()], curves=snapshot(s))
    steps = []
    for st in c.get("steps", []):
        if "frame" in st:
            nuke.frame(st["frame"])
        for name, v in st.get("knobs", {}).items():
            set_knob(s, name, v)
        if st.get("press"):
            s["sample_current"].execute()
        pump(1.)
        steps.append(dict(st, curves=snapshot(s)))
    if steps:
        r["steps"] = steps
    s.hideControlPanel()
    RESULT["cases"].append(r)
    save()


def main():
    """Measures every case, stops at the first modal dialog, saves the results and quits."""
    try:
        for c in CASES:
            try:
                run_case(c)
            except Exception:
                RESULT["cases"].append(dict(c, error=traceback.format_exc()))
                save()
            if RESULT["modal"]:
                break
    finally:
        save()
        nuke_run_quit(0)  # noqa: F821 (given by nuke-run.sh's GUI wrapper)


QtCore.QTimer.singleShot(3000, main)
