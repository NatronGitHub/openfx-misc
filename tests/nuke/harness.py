"""Renders compatibility test cases with Nuke and hostDemo, and compares.

Each case renders the same small synthetic images through a Nuke node (in
Nuke's terminal mode, `nuke --nc --safe -t`, one process per case: a Nuke
Non-Commercial session allows only 10 node objects) and through the
matching openfx-misc plug-in (with openfx's hostDemo), and compares the
pixel values. The cases and the input images are in cases/ (one module per
plug-in, see cases/__init__.py).

hostDemo's project is PAL SD (768x576 canonical, 720x576 pixels, pixel
aspect ratio 768/720), so the Nuke formats get the same pixel aspect ratio:
OFX positions are canonical (x in pixels times the PAR), Nuke's in pixels.

$HOSTDEMO, if set, is used to run hostDemo (e.g. a wrapper), with
$HOSTDEMO_REAL as the real binary.
"""

import glob
import inspect
import json
import math
import os
import re
import struct
import subprocess

import cases

CHANNEL_INDEX = {"r": 0, "g": 1, "b": 2, "a": 3}
NUKE_TIMEOUT = 300  # seconds, per case
# Nuke's terminal mode, Non-Commercial; --safe skips the user's init files
# (~/.nuke, $NUKE_PATH), which could set knob defaults or callbacks of
# their own, but keeps Nuke's own plugins/knobdefaults.py.
NUKE_ARGS = ["--nc", "--safe", "-t"]
# The node classes of Nuke's own OFX plug-ins (e.g. its keyers) start with
# "OFX": --safe does not load them, so those runs drop --safe and get an
# empty HOME and no $NUKE_PATH or $OFX_PLUGIN_PATH instead, which keeps the
# user's init files and plug-ins out as well (and a Non-Commercial session
# loads no third-party OFX plug-in).
OFX_NODE_PREFIX = "OFX"
# Nuke's NukeX-only node classes: their processes run with --nukex (a NukeX session, which Nuke
# Non-Commercial includes)
NUKEX_NODE_CLASSES = {"MatchGrade"}
HOSTDEMO_TIMEOUT = 300  # seconds, per case
FIRST_FRAME, LAST_FRAME = 0, 25  # hostDemo's clip frame range
PROJECT_STEP = 8  # compare one pixel in 8x8 over the project area
# The first frame change goes this far before the first compared frame, to
# a frame that no case compares (see nuke_script).
FRAME_CHANGE_OFFSET = 1000


class CaseError(Exception):
    """A case could not be run (Nuke or hostDemo failed)."""


class NukeUnavailable(CaseError):
    """Nuke cannot run (not installed, or not signed in)."""


class PluginMissing(CaseError):
    """The plug-in is not in the install (e.g. a Debug-only plug-in)."""


class RenderFailed(CaseError):
    """The plug-in failed an action cleanly (kOfxStatFailed): hostDemo
    exited with status 1 and wrote its report. Not a crash or a timeout."""


def _failed_cleanly(report):
    """Some action or render of a hostDemo report returned kOfxStatFailed."""
    if isinstance(report, dict):
        return (report.get("status") == "kOfxStatFailed"
                or any(_failed_cleanly(v) for v in report.values()))
    if isinstance(report, list):
        return any(_failed_cleanly(v) for v in report)
    return False


def case_slug(case):
    """A file-name-safe version of the case name (keeping "-" and ".")."""
    return re.sub(r"[^A-Za-z0-9.-]+", "_", case["name"]).strip("_")


def case_images(case):
    """The images of a case's inputs.

    Returns:
        (nuke_inputs, ofx_clips): the image name (or None) of each Nuke
        input, and a dict from OFX clip name to image name.
    """
    single = case.get("input")
    nuke_inputs = case.get("nuke_inputs", [single] if single else [])
    clips = case.get("clips", {"Source": single} if single else {})
    return nuke_inputs, clips


def case_planes(case):
    """The extra layers of a case's only input ("planes"), or [].

    Raises:
        CaseError: more than four layers (the slots of the Expression that
            makes them in Nuke), or a case with another input than "input".
    """
    planes = case.get("planes") or []
    if len(planes) > 4:
        raise CaseError("at most four planes: %d" % len(planes))
    nuke_inputs, clips = case_images(case)
    if planes and (len(nuke_inputs) != 1 or len(clips) != 1):
        raise CaseError("planes need a case with one input (\"input\")")
    return planes


def case_region(case):
    """The compared pixels: (x1, y1, x2, y2, step)."""
    region = case.get("region")
    if region == "project":
        return (0, 0, cases.PROJECT[0], cases.PROJECT[1], PROJECT_STEP)
    if region:
        return tuple(region) + ((1,) if len(region) == 4 else ())
    return (0, 0, cases.WIDTH, cases.HEIGHT, 1)


def case_points(case):
    """The (x, y) pixel indices that are compared.

    A case whose "compare" is "rod" compares one value: the region of
    definition (Nuke's bounding box), in pixels, as (x1, y1, x2, y2) in r,
    g, b and a.
    """
    if case.get("compare") == "rod":
        return [(0, 0)]
    x1, y1, x2, y2, step = case_region(case)
    return [(x, y) for y in range(y1, y2, step)
            for x in range(x1, x2, step)]


def case_frames(case):
    """The frames to compare (whole frames: Nuke's sample() can't do others).

    Raises:
        CaseError: a frame is not a whole number.
    """
    frames = case.get("frames", [0])
    if any(f != int(f) for f in frames):
        raise CaseError("frames must be whole numbers: %r" % (frames,))
    return [int(f) for f in frames]


def case_ofx_times(case):
    """The times hostDemo renders, one per frame of case_frames(case).

    They are the frames, unless the case has "ofx_times": then the Nuke side
    samples each whole frame through a time node of "nuke_post" (e.g. a
    Retime) that asks the node for the matching, maybe fractional, time.

    Args:
        case: a case dict (cases/common.py).

    Returns:
        A list of times (float), one per frame.

    Raises:
        CaseError: "ofx_times" does not have one time per frame.
    """
    frames = case_frames(case)
    times = case.get("ofx_times")
    if times is None:
        return [float(f) for f in frames]
    if len(times) != len(frames):
        raise CaseError("ofx_times must have one time per frame: %r, %r"
                        % (times, frames))
    return [float(t) for t in times]


def case_views(case):
    """The views to compare: names of case_project_views(case).

    By default, the first project view.
    """
    return case.get("views", case_project_views(case)[:1])


def case_project_views(case):
    """The views of the project (Nuke's root views, hostDemo --views)."""
    return case.get("project_views", ["left", "right"])


def case_multiview(case):
    """Whether the Nuke script needs several views."""
    nuke_inputs, _ = case_images(case)
    return (case_views(case) != ["left"] or "project_views" in case
            or any(cases.IMAGES[i].get("views")
                   or cases.IMAGES[i].get("view_pattern")
                   for i in nuke_inputs if i))


def case_view_size(case, view):
    """The (width, height) in pixels of the inputs in a view, or None."""
    return case.get("view_sizes", {}).get(view)


def hostdemo_views(case):
    """The hostDemo --views option of a case, or None (left and right).

    Its sizes are canonical (x in pixels times PAR): a width of
    "view_sizes" times PAR must be a whole number.
    """
    if "project_views" not in case:
        return None
    specs = []
    for view in case_project_views(case):
        size = case_view_size(case, view)
        if size:
            width = size[0] * cases.PAR
            if abs(width - round(width)) > 1e-9:
                raise CaseError("view %s: its width %d times PAR is not a "
                                "whole number" % (view, size[0]))
            specs.append("%s:%dx%d" % (view, round(width), size[1]))
        else:
            specs.append(view)
    return "--views=" + ",".join(specs)


def write_pfm(path, pixels, components):
    """Writes rows of (r, g, b, a) tuples as a little-endian PFM file.

    Args:
        path: the file to write.
        pixels: rows of (r, g, b, a), bottom row first.
        components: 3 (the RGB file, "PF") or 1 (the alpha file, "Pf").
    """
    height, width = len(pixels), len(pixels[0])
    with open(path, "wb") as f:
        f.write(("PF\n" if components == 3 else "Pf\n").encode())
        f.write(("%d %d\n-1.0\n" % (width, height)).encode())
        for row in pixels:
            for p in row:
                values = p[:3] if components == 3 else (p[3],)
                f.write(struct.pack("<%df" % len(values), *values))


def read_pfm(path):
    """Reads a PFM file.

    Returns:
        (width, height, components, rows): rows bottom to top, of tuples
        of `components` floats.
    """
    with open(path, "rb") as f:
        kind = f.readline().strip()
        width, height = (int(v) for v in f.readline().split())
        scale = float(f.readline())
        components = 3 if kind == b"PF" else 1
        endian = "<" if scale < 0 else ">"
        count = width * components
        rows = []
        for _ in range(height):
            values = struct.unpack(endian + "%df" % count,
                                   f.read(4 * count))
            rows.append([values[i * components:(i + 1) * components]
                         for i in range(width)])
    return width, height, components, rows


def nuke_script(case, result_path):
    """A Python script for `nuke -t` that builds a case and samples it.

    The script writes to result_path a JSON dict from "<frame> <view>" to
    the list of [r, g, b, a] at case_points(case). Pixels outside the
    node's bounding box are 0, as Nuke's Viewer shows them, unless the case
    has "nuke_edges" (then they are what sample() gives: the edge pixels,
    as the nodes downstream see them).
    """
    nuke_inputs, _ = case_images(case)
    node_class, knobs = case["nuke"]
    # Generators and project-sized cases render the PAL project format.
    project = (case.get("region") == "project" or not any(nuke_inputs)
               or case.get("project_format"))
    multiview = case_multiview(case)
    par = case.get("nuke_par", cases.PAR)
    lines = [
        "import json",
        "import nuke",
        "nuke.addFormat('%d %d %r nukecompare')"
        % (cases.WIDTH, cases.HEIGHT, par),
        "nuke.addFormat('%d %d %r nukecompare_project')"
        % (cases.PROJECT[0], cases.PROJECT[1], par),
        "fmt = %r" % ("nukecompare_project" if project else "nukecompare"),
        "root = nuke.root()",
        "root['format'].setValue(fmt)",
        "root['first_frame'].setValue(%d)" % FIRST_FRAME,
        "root['last_frame'].setValue(%d)" % LAST_FRAME,
    ]
    if multiview:
        lines.append("root['views'].fromScript(%r)" % "\n".join(
            "%s #%06x" % (view, 0x3f3f3f * (i + 1) & 0xffffff)
            for i, view in enumerate(case_project_views(case))))
    lines += [
        "c = nuke.nodes.Constant(format=fmt, color=0, first=%d, last=%d)"
        % (FIRST_FRAME, LAST_FRAME),
        "images = {}",
    ]
    constant = ("nuke.nodes.Constant(format=fmt, first=%d, last=%d)"
                % (FIRST_FRAME, LAST_FRAME))
    for name in sorted(set(i for i in nuke_inputs if i)):
        image = cases.IMAGES[name]
        if image.get("view_pattern"):
            # hostDemo's default pattern with --views: the frame times the
            # colour of the view (cases.VIEW_COLOURS), one Constant per view,
            # joined in the order of the views
            views = case_project_views(case)
            for i, view in enumerate(views):
                size = case_view_size(case, view)
                if size:
                    lines.append("nuke.addFormat('%d %d %r nukecompare_%s')"
                                 % (size[0], size[1], par, view))
                lines += [
                    "v%d = %s" % (i, constant if not size else
                                  "nuke.nodes.Constant(format=%r, first=%d,"
                                  " last=%d)" % ("nukecompare_" + view,
                                                 FIRST_FRAME, LAST_FRAME)),
                    "v%d['color'].fromScript(%r)" % (i, " ".join(
                        "{%s}" % ("frame" if c else "0")
                        for c in cases.VIEW_COLOURS[i]) + " {1}"),
                ]
            lines.append("images[%r] = nuke.nodes.JoinViews(inputs=[%s])"
                         % (name, ", ".join("v%d" % i
                                            for i in range(len(views)))))
        elif image.get("views"):
            left, right = image["views"]
            lines += [
                "l = " + constant,
                "l['color'].fromScript(%r)" % " ".join(
                    "{%s}" % e for e in left),
                "r = " + constant,
                "r['color'].fromScript(%r)" % " ".join(
                    "{%s}" % e for e in right),
                "images[%r] = nuke.nodes.JoinViews(inputs=[l, r])" % name,
            ]
        elif image.get("color"):
            lines += [
                "images[%r] = %s" % (name, constant),
                "images[%r]['color'].fromScript(%r)" % (name, " ".join(
                    "{%s}" % e for e in image["color"])),
            ]
        else:
            source = "c"
            box = image.get("box")
            if box and (box[2] > cases.WIDTH or box[3] > cases.HEIGHT):
                # a box beyond the format: the Expression is computed on a
                # Constant that covers the box (else the reference repeats
                # the edge of the format beyond it)
                lines += [
                    "nuke.addFormat('%d %d %r nukecompare_box_%s')"
                    % (box[2], box[3], par, name),
                    "cbox = nuke.nodes.Constant(format=%r, color=0, "
                    "first=%d, last=%d)" % ("nukecompare_box_" + name,
                                            FIRST_FRAME, LAST_FRAME)]
                source = "cbox"
            lines.append("images[%r] = nuke.nodes.Expression(inputs=[%s], "
                         "expr0=%r, expr1=%r, expr2=%r, expr3=%r)"
                         % ((name, source) + image["nuke"]))
            if image.get("rgb"):
                # an RGB image: no alpha channel
                lines.append("images[%r] = nuke.nodes.Remove(inputs=[images[%r]],"
                             " channels='alpha')" % (name, name))
            elif image.get("alpha"):
                # an Alpha image: no colour channels
                lines.append("images[%r] = nuke.nodes.Remove(inputs=[images[%r]],"
                             " channels='rgb')" % (name, name))
            if image.get("box"):
                # "black": black outside the box (the reference's Crop adds a
                # black border), as an OFX host gives no pixels there; else
                # the reference repeats the box's edge pixels beyond it
                lines += [
                    "images[%r] = nuke.nodes.Crop(inputs=[images[%r]],"
                    " reformat=False, crop=%r)"
                    % (name, name, bool(image.get("black"))),
                    "images[%r]['box'].setValue(%r)"
                    % (name, list(image["box"]))]
    planes = case_planes(case)
    if planes:
        # the extra layers of the input: one Expression slot each
        name = nuke_inputs[0]
        lines.append("images[%r] = nuke.nodes.Expression(inputs=[images[%r]])"
                     % (name, name))
        for i, (_, layer, value) in enumerate(planes):
            lines += ["images[%r]['channel%d'].setValue(%r)" % (name, i, layer),
                      "images[%r]['expr%d'].setValue(%r)"
                      % (name, i, repr(value))]
    # getattr: the classes of Nuke's OFX plug-ins have dots in their names
    lines.append("n = getattr(nuke.nodes, %r)()" % node_class)
    # nuke.nodes skips the knob defaults (nuke.knobDefault, e.g. Nuke's
    # plugins/knobdefaults.py), which createNode applies to the node a user
    # creates: apply them to the node under test, before the case's knobs.
    # Only the class-qualified defaults ("Class.knob") are applied, not the
    # unqualified ones ("knob", which createNode applies to every class):
    # Nuke's own files set only localizationPolicy (Read nodes), and
    # `nuke --safe` (NUKE_ARGS) keeps the user's init files from setting
    # any. nuke.knobDefault returns None, never "", when there is no
    # default: setting "" removes it.
    lines += [
        "for knob_name in n.knobs():",
        "    knob_default = nuke.knobDefault(n.Class() + '.' + knob_name)",
        "    if knob_default is not None:",
        "        n[knob_name].fromScript(knob_default)",
    ]
    for i, name in enumerate(nuke_inputs):
        if name:
            lines.append("n.setInput(%d, images[%r])" % (i, name))
    for knob, value in knobs.items():
        if isinstance(value, cases.Script):
            lines.append("n[%r].fromScript(%r)" % (knob, str(value)))
        else:
            lines.append("n[%r].setValue(%r)" % (knob, value))
    if case.get("nuke_post"):
        lines.append(case["nuke_post"])
    if case.get("compare") == "stats":
        return "\n".join(lines + _nuke_stats_lines(case, result_path)) + "\n"
    lines += [
        # In `nuke -t`, samples taken at the initial frame (0) before any
        # frame change come back once more at the next frame (frame 1
        # sampled right after frame 0 gives frame 0): change the frame
        # first.
        "nuke.frame(%d)" % (min(case_frames(case)) - FRAME_CHANGE_OFFSET),
        "points = %r" % (case_points(case),),
        "results = {}",
        # one OneView for all the views: a Non-Commercial session allows
        # only 10 nodes
        "one = nuke.nodes.OneView(inputs=[n]) if %r else None" % multiview,
        "for view in %r:" % (case_views(case),),
        "    out = n",
        "    if one is not None:",
        "        one['view'].setValue(view)",
        "        out = one",
        "    for frame in %r:" % (case_frames(case),),
        "        nuke.frame(frame)",  # sample()'s frame argument is ignored
        "        b = out.bbox()",
    ]
    channels = "('rgba.red', 'rgba.green', 'rgba.blue', 'rgba.alpha')"
    warmup = case.get("nuke_warmup")
    if warmup:
        # A first pass, whose values are kept apart: the first samples of a
        # ColorCorrect with Mix Luminance differ (see cases/ColorCorrect.py).
        lines += [
            "        warm = [[out.sample(ch, x + 0.5, y + 0.5) for ch in %s]"
            % channels,
            "                for x, y in points]",
        ]
    if case.get("compare") == "rod":
        lines += [
            "        values = [[b.x(), b.y(), b.x() + b.w(), b.y() + b.h()]]",
            "        results['%s %s' % (frame, view)] = values",
            "with open(%r, 'w') as f:" % result_path,
            "    json.dump(results, f)",
        ]
        return "\n".join(lines) + "\n"
    lines += [
        "        bx, by, bw, bh = b.x(), b.y(), b.w(), b.h()",
        "        values = []",
        "        for x, y in points:",
        "            inside = %s or (bx <= x < bx + bw and by <= y < by + bh)"
        % bool(case.get("nuke_edges")),
        "            values.append([out.sample(ch, x + 0.5, y + 0.5)"
        " if inside else 0. for ch in",
        "                           %s])" % channels,
    ]
    if warmup:
        # In the log (kept with --keep): shows whether the warm-up is still
        # needed (0 if the first pass gives the same values).
        lines += [
            "        print('warm-up: largest difference with the compared"
            " values: %g' % max(abs(a - c) for w, v in zip(warm, values)"
            " for a, c in zip(w, v)))",
        ]
    lines += [
        "        results['%s %s' % (frame, view)] = values",
        "with open(%r, 'w') as f:" % result_path,
        "    json.dump(results, f)",
    ]
    return "\n".join(lines) + "\n"


# Statistical comparison ("compare": "stats"), for a node whose pattern
# can't match pixel for pixel (a noise): the moments of the pixel values
# over several renders, each one translated to its own tile of a grid
# (STATS_OFFSET pixels apart, STATS_COLUMNS per row: the reference's lattice
# points are in single precision, so the translations stay small enough that
# the cases test the noise rather than the rounding), and their
# autocorrelations at a lag of "lag" pixels along x and y, must agree.
# Each statistic may differ by the case's tolerance (STATS_TOLERANCE by
# default; relative for std) plus STATS_SIGMAS standard errors of the
# difference (jackknife over the renders, on each side): its allowed
# difference. The ratio of each difference to its allowed difference must be
# within the case's "tolerance" (1), or, for the twin of a known difference,
# within its "stats_tolerance" for that statistic.
#
# A case with "histogram" also compares the distribution of the values: a
# histogram of STATS_HISTOGRAM bins gives the STATS_QUANTILES and the
# largest difference of the cumulative distributions (the Kolmogorov-
# Smirnov distance "ks", at the bin edges). Their standard errors are batch
# means over STATS_BATCHES groups of renders.
#
# The offsets are larger than the projects of the cases, and not whole
# numbers of lattice cells at the usual sizes, so that each render has other
# sub-cell phases.
STATS_OFFSET = (1031.37, 1047.71)
STATS_COLUMNS = 16
STATS_SIGMAS = 4.
STATS_TOLERANCE = {"mean": 1e-3, "std": 5e-3, "skew": 0.02,
                   "kurtosis": 0.02, "acf_x": 0.02, "acf_y": 0.02}
STATS_HISTOGRAM = (-0.5, 0.0025, 1200)  # the first edge, the width, bins
STATS_QUANTILES = (0.01, 0.05, 0.25, 0.5, 0.75, 0.95, 0.99)
STATS_HISTOGRAM_TOLERANCE = {"quantile": 5e-3, "ks": 1e-2}
STATS_BATCHES = 16


def stats_spec(case):
    """The renders of a "stats" case.

    case["stats"] has "samples" (the number of renders, default 16), "step"
    (the pixel step of the grid, over the project, default 2), "lag" (in
    pixels, a multiple of the step, default 8), "tolerance" (overrides of
    STATS_TOLERANCE and STATS_HISTOGRAM_TOLERANCE), "histogram" (True to
    compare the distributions too, default False) and "translate" (the
    Nuke knob and the OFX param that translate the pattern, default
    translate and transformTranslate), or "seed" instead (the Nuke knob, the
    OFX param and the default value of a seed, a number that render k sets
    to the case's value, or the default, plus k, for a pattern that has no
    translation).

    Returns:
        (nuke knob, OFX param, base, offsets, step, lag, histogram): base is
        the case's translate in pixels (its Nuke knob value), offsets the
        offset of each render in pixels, histogram STATS_HISTOGRAM or None;
        with "seed", base is the seed and offsets are (k, None).
    """
    spec = case["stats"]
    if "seed" in spec:
        nuke_knob, ofx_param, default = spec["seed"]
        base = case["nuke"][1].get(nuke_knob, default)
        offsets = [(k, None) for k in range(spec.get("samples", 16))]
    else:
        nuke_knob, ofx_param = spec.get("translate",
                                        ("translate", "transformTranslate"))
        base = tuple(case["nuke"][1].get(nuke_knob, (0., 0.)))
        offsets = [(STATS_OFFSET[0] * (k % STATS_COLUMNS),
                    STATS_OFFSET[1] * (k // STATS_COLUMNS))
                   for k in range(spec.get("samples", 16))]
    step, lag = spec.get("step", 2), spec.get("lag", 8)
    if lag % step:
        raise CaseError("the lag %d is not a multiple of the step %d"
                        % (lag, step))
    histogram = STATS_HISTOGRAM if spec.get("histogram") else None
    return nuke_knob, ofx_param, base, offsets, step, lag, histogram


def _grid_sums(rows, lag, histogram=None):
    """The sums of a "stats" render: [n, s1, s2, s3, s4, nx, sxx, ny, syy].

    rows is the grid of values (a list of rows), lag in grid cells; sxx
    (syy) sums the products of the values lag cells apart along x (y), nx
    (ny) counts them. With a histogram (first edge, width, bins), the
    counts of the bins follow, with the values below the first edge in the
    first bin and those beyond the last edge in the last one. The same code
    runs in Nuke's Python and here.
    """
    s = [0.] * (9 + (histogram[2] if histogram else 0))
    for j, row in enumerate(rows):
        for i, v in enumerate(row):
            s[0] += 1.
            s[1] += v
            s[2] += v * v
            s[3] += v * v * v
            s[4] += v * v * v * v
            if i + lag < len(row):
                s[5] += 1.
                s[6] += v * row[i + lag]
            if j + lag < len(rows):
                s[7] += 1.
                s[8] += v * rows[j + lag][i]
            if histogram:
                b = int((v - histogram[0]) // histogram[1])
                s[9 + min(max(b, 0), histogram[2] - 1)] += 1.
    return s


def _nuke_stats_lines(case, result_path):
    """The end of the Nuke script of a "stats" case (see nuke_script).

    For each render, it writes the _grid_sums of the red channel, and the
    largest difference between red and the other channels on a sparser
    grid.
    """
    knob, _, base, offsets, step, lag, histogram = stats_spec(case)
    frame = case_frames(case)[0]
    return inspect.getsource(_grid_sums).splitlines() + [
        # change the frame first (see the end of nuke_script)
        "nuke.frame(%d)" % (frame - FRAME_CHANGE_OFFSET),
        "nuke.frame(%d)" % frame,
        "results = {}",
        "for k, (dx, dy) in enumerate(%r):" % (offsets,),
        ("    n[%r].setValue(%r + dx)" % (knob, base)
         if "seed" in case["stats"] else
         "    n[%r].setValue([%r + dx, %r + dy])" % (knob, base[0], base[1])),
        "    rows = [[n.sample('rgba.red', x + 0.5, y + 0.5)",
        "             for x in range(0, %d, %d)]" % (cases.PROJECT[0], step),
        "            for y in range(0, %d, %d)]" % (cases.PROJECT[1], step),
        "    others = max(abs(n.sample('rgba.' + ch, x + 0.5, y + 0.5)"
        " - n.sample('rgba.red', x + 0.5, y + 0.5))",
        "                 for ch in ('green', 'blue', 'alpha')",
        "                 for y in range(0, %d, 32) for x in range(0, %d, 32))"
        % (cases.PROJECT[1], cases.PROJECT[0]),
        "    results[str(k)] = [_grid_sums(rows, %d, %r), others]"
        % (lag // step, histogram),
        "with open(%r, 'w') as f:" % result_path,
        "    json.dump(results, f)",
    ]


def run_ofx_stats(prefix, case, work):
    """The sums of a "stats" case's hostDemo renders, as in Nuke.

    Returns:
        A list of (_grid_sums, others), one per render.
    """
    _, param, base, offsets, step, lag, histogram = stats_spec(case)
    plugin, params = case["ofx"]
    case_dir = os.path.join(work, case_slug(case))
    os.makedirs(case_dir, exist_ok=True)
    results = []
    for dx, dy in offsets:
        value = (base + dx if dy is None
                 else [cases.cx(base[0] + dx), base[1] + dy])
        render = dict(case, region="project",
                      ofx=(plugin, dict(params, **{param: value})))
        del render["compare"]
        for old in glob.glob(os.path.join(case_dir, "out.*")):
            os.remove(old)
        command = ofx_command(prefix, render, work, case_dir)
        _, env = hostdemo_command(prefix)
        status = run_command(command, os.path.join(case_dir, "hostdemo.log"),
                             HOSTDEMO_TIMEOUT, cwd=case_dir, env=env)
        report_path = os.path.join(case_dir, "report.json")
        if status != 0 or not os.path.exists(report_path):
            raise CaseError("hostDemo failed (exit status %d), see %s"
                            % (status, case_dir))
        with open(report_path) as f:
            output = json.load(f)["renders"][0]["output"]
        if tuple(output["bounds"]) != (0, 0) + tuple(cases.PROJECT):
            raise CaseError("the output bounds %r are not the project"
                            % (output["bounds"],))
        _, _, _, color = read_pfm(os.path.join(case_dir, output["files"][0]))
        alpha = read_pfm(os.path.join(case_dir, output["files"][1]))[3]
        rows = [[p[0] for p in row[::step]] for row in color[::step]]
        others = max(abs(c - color[y][x][0])
                     for y in range(0, cases.PROJECT[1], 32)
                     for x in range(0, cases.PROJECT[0], 32)
                     for c in color[y][x][1:] + alpha[y][x])
        results.append((_grid_sums(rows, lag // step, histogram), others))
    return results


def _statistics(sums):
    """The STATS_TOLERANCE statistics from the _grid_sums."""
    n, s1, s2, s3, s4, nx, sxx, ny, syy = sums[:9]
    m = s1 / n
    var = max(s2 / n - m * m, 1e-300)
    c3 = s3 / n - 3. * m * s2 / n + 2. * m ** 3
    c4 = s4 / n - 4. * m * s3 / n + 6. * m * m * s2 / n - 3. * m ** 4
    return {"mean": m, "std": math.sqrt(var),
            "skew": c3 / var ** 1.5, "kurtosis": c4 / (var * var),
            "acf_x": (sxx / nx - m * m) / var,
            "acf_y": (syy / ny - m * m) / var}


def _pooled(renders, skip=None):
    """The statistics of the sums of all the renders but one (skip)."""
    total = [0.] * len(renders[0][0])
    for k, (sums, _) in enumerate(renders):
        if k != skip:
            total = [t + s for t, s in zip(total, sums)]
    return _statistics(total)


def _jackknife_se(renders):
    """The jackknife standard error of each statistic over the renders."""
    count = len(renders)
    leave = [_pooled(renders, k) for k in range(count)]
    se = {}
    for stat in STATS_TOLERANCE:
        values = [m[stat] for m in leave]
        mean = sum(values) / count
        se[stat] = math.sqrt((count - 1.) / count
                             * sum((v - mean) ** 2 for v in values))
    return se


def _cdf(renders):
    """The cumulative distribution at the upper bin edges of the renders."""
    counts = [sum(c) for c in zip(*(sums[9:] for sums, _ in renders))]
    total, cdf = sum(counts), []
    for c in counts:
        cdf.append((cdf[-1] if cdf else 0.) + c / total)
    return cdf


def _quantile(cdf, p):
    """The quantile p of a _cdf, linear in its bin."""
    first, width, _ = STATS_HISTOGRAM
    for b, f in enumerate(cdf):
        if f >= p:
            below = cdf[b - 1] if b else 0.
            return first + width * (b + (p - below) / (f - below))
    return first + width * len(cdf)


def _distribution(renders):
    """The quantiles ("q1"...) and the _cdf of the renders."""
    cdf = _cdf(renders)
    result = {"q%g" % (100 * p): _quantile(cdf, p) for p in STATS_QUANTILES}
    result["cdf"] = cdf
    return result


def _batches_se(renders):
    """The standard errors of the _distribution, by batch means."""
    size = len(renders) // STATS_BATCHES
    if size < 1:
        raise CaseError("a histogram needs at least %d renders"
                        % STATS_BATCHES)
    batches = [_distribution(renders[k * size:(k + 1) * size])
               for k in range(STATS_BATCHES)]

    def se(values):
        mean = sum(values) / len(values)
        return math.sqrt(sum((v - mean) ** 2 for v in values)
                         / (len(values) - 1.) / len(values))
    result = {q: se([b[q] for b in batches]) for q in batches[0]
              if q != "cdf"}
    result["cdf"] = [se(list(v)) for v in zip(*(b["cdf"] for b in batches))]
    return result


def compare_histograms(case, nuke_renders, ofx_renders):
    """Compares the quantiles and the cumulative distributions.

    Returns:
        (worst, where), as compare_stats.
    """
    tolerance = dict(STATS_HISTOGRAM_TOLERANCE,
                     **case["stats"].get("tolerance", {}))
    nuke_d, ofx_d = _distribution(nuke_renders), _distribution(ofx_renders)
    nuke_se, ofx_se = _batches_se(nuke_renders), _batches_se(ofx_renders)
    worst, where = 0., []
    for q in nuke_d:
        if q == "cdf":
            continue
        diff = ofx_d[q] - nuke_d[q]
        allowed = (tolerance["quantile"]
                   + STATS_SIGMAS * math.hypot(nuke_se[q], ofx_se[q]))
        worst = max(worst, abs(diff) / allowed)
        where.append("%s: Nuke %.5g, openfx-misc %.5g (+-%.2g)"
                     % (q, nuke_d[q], ofx_d[q], allowed))
    ratio, ks, floor = 0., 0., 0.
    for n, o, n_se, o_se in zip(nuke_d["cdf"], ofx_d["cdf"],
                                nuke_se["cdf"], ofx_se["cdf"]):
        sigmas = STATS_SIGMAS * math.hypot(n_se, o_se)
        ratio = max(ratio, abs(o - n) / (tolerance["ks"] + sigmas))
        ks, floor = max(ks, abs(o - n)), max(floor, sigmas)
    worst = max(worst, ratio)
    where.append("ks: %.3g (%.3g of its allowed difference; the largest "
                 "%g standard errors %.2g)" % (ks, ratio, STATS_SIGMAS, floor))
    return worst, "; ".join(where)


def compare_stats(case, nuke_renders, ofx_renders):
    """Compares the statistics of a "stats" case.

    Returns:
        (worst, where): the largest ratio of a statistic's difference to its
        allowed difference (1 at the limit: use a case tolerance of 1), and
        all the statistics. With "stats_tolerance" (statistic -> its largest
        ratio), a statistic's allowed difference is scaled by its own
        bound over the case's tolerance, so that worst stays within the
        case's tolerance when each statistic is within its bound; the
        histogram's quantiles and distance stay at the case's tolerance.
        `where` gives each statistic's ratio, against its bound.

    Raises:
        CaseError: a channel differs from red on one side (all the channels
            must hold the same value), a side has fewer than 2 renders, or
            "stats_tolerance" names an unknown statistic.
    """
    bounds = case.get("stats_tolerance", {})
    if set(bounds) - set(STATS_TOLERANCE):
        raise CaseError("stats_tolerance: unknown statistics %s"
                        % ", ".join(sorted(set(bounds) - set(STATS_TOLERANCE))))
    for side, renders in (("Nuke", nuke_renders),
                          ("openfx-misc", ofx_renders)):
        if len(renders) < 2:
            raise CaseError("%s: %d renders, at least 2 are needed"
                            % (side, len(renders)))
        others = max(o for _, o in renders)
        if others > 1e-6:
            raise CaseError("%s: the channels differ from red by up to %g"
                            % (side, others))
    tolerance = dict(STATS_TOLERANCE, **case["stats"].get("tolerance", {}))
    nuke_s, ofx_s = _pooled(nuke_renders), _pooled(ofx_renders)
    nuke_se, ofx_se = _jackknife_se(nuke_renders), _jackknife_se(ofx_renders)
    worst, where = 0., []
    for stat in STATS_TOLERANCE:
        diff = ofx_s[stat] - nuke_s[stat]
        allowed = tolerance[stat] * (nuke_s["std"] if stat == "std" else 1.)
        allowed += STATS_SIGMAS * math.hypot(nuke_se[stat], ofx_se[stat])
        ratio = abs(diff) / allowed  # against the statistic's bound
        scale = bounds.get(stat, case["tolerance"]) / case["tolerance"]
        worst = max(worst, ratio / scale)
        where.append("%s: Nuke %.5g, openfx-misc %.5g (+-%.2g, ratio %.3g)"
                     % (stat, nuke_s[stat], ofx_s[stat], allowed * scale,
                        ratio))
    if case["stats"].get("histogram"):
        ratio, more = compare_histograms(case, nuke_renders, ofx_renders)
        worst = max(worst, ratio)
        where.append(more)
    return worst, "; ".join(where)


# Slide comparison ("compare": "slide"), for a node whose pattern can't match
# pixel for pixel (a noise) but moves in a way that a knob change predicts:
# each side renders the case's region (step 1) at each of the two values of
# case["slide"]["knob"] (the OFX param "param", by default the same name),
# and the lag of the second render from the first, the whole-pixel shift at
# the peak of their normalized cross-correlation within "max_lag" pixels,
# must be the same on both sides, to the case's tolerance (in pixels). The
# peak must be clear on each side (a correlation of at least
# SLIDE_MIN_PEAK), so that the case tests the slide and not the noise.
SLIDE_MIN_PEAK = 0.9


def slide_lag(first, second, max_lag):
    """The lag of second from first.

    The lag (dx, dy) maximizes the normalized correlation of second(x, y)
    with first(x - dx, y - dy) over their overlap: the pattern moved by
    (dx, dy). Each grid is normalized by its own mean and deviation, so
    the correlation at the peak may be a little over 1.

    Args:
        first: a grid of values (a list of rows, y up).
        second: a grid of the same size.
        max_lag: the largest |dx| and |dy| searched, in pixels.

    Returns:
        (dx, dy, correlation) at the peak.
    """
    def normalized(rows):
        values = [v for row in rows for v in row]
        mean = sum(values) / len(values)
        std = math.sqrt(max(sum((v - mean) ** 2 for v in values)
                            / len(values), 1e-300))
        return [[(v - mean) / std for v in row] for row in rows]

    a, b = normalized(first), normalized(second)
    height, width = len(a), len(a[0])
    best = (0, 0, -math.inf)
    for dy in range(-max_lag, max_lag + 1):
        rows = range(max(dy, 0), height + min(dy, 0))
        for dx in range(-max_lag, max_lag + 1):
            x1, x2 = max(dx, 0), width + min(dx, 0)
            total = sum(sum(map(float.__mul__, b[y][x1:x2],
                                a[y - dy][x1 - dx:x2 - dx])) for y in rows)
            r = total / (len(rows) * (x2 - x1))
            if r > best[2]:
                best = (dx, dy, r)
    return best


def run_slide_case(nuke, prefix, case, work):
    """Renders a "slide" case on both sides and compares the lags.

    Args:
        nuke: the reference host's runner (run_nuke_probes).
        prefix: the OFX install prefix of the plug-ins.
        case: the case, whose "slide" entry gives the knob (and param)
            and its two values, and the max_lag of the search.
        work: the work directory.

    Returns:
        (worst, where), as compare(): worst is the largest difference of
        the lags along x and y, in pixels.

    Raises:
        CaseError: the case does not have two values, a render failed, or
            a side's peak is not clear or is at the edge of the search.
    """
    spec = case["slide"]
    if len(spec["values"]) != 2:
        raise CaseError("a slide case has two values, not %d"
                        % len(spec["values"]))
    knob, param = spec["knob"], spec.get("param", spec["knob"])
    x1, _, x2, _, step = case_region(case)
    if step != 1:
        raise CaseError("a slide case compares every pixel (step 1)")
    width = x2 - x1
    key = (float(case_frames(case)[0]), case_views(case)[0])

    def grid(values):
        return [[p[0] for p in values[j * width:(j + 1) * width]]
                for j in range(len(values) // width)]

    probes = [(str(k), knob, v) for k, v in enumerate(spec["values"])]
    nuke_results = run_nuke_probes(nuke, case, probes, work)
    renders = {"Nuke": [], "openfx-misc": []}
    for k, value in enumerate(spec["values"]):
        result = nuke_results[str(k)]
        if isinstance(result, str):
            raise CaseError("Nuke, %s %r: %s" % (knob, value, result))
        renders["Nuke"].append(grid(result[key]))
        result = run_ofx_probe(prefix, probe_case(case, param, [value],
                                                  False), work)
        if isinstance(result, str):
            raise CaseError("openfx-misc, %s %r: %s" % (param, value, result))
        renders["openfx-misc"].append(grid(result[key]))
    lags, where = {}, []
    for side, (first, second) in renders.items():
        lags[side] = slide_lag(first, second, spec["max_lag"])
        where.append("%s: lag (%d, %d), correlation %.3f"
                     % ((side,) + lags[side]))
        if lags[side][2] < SLIDE_MIN_PEAK:
            raise CaseError("no clear peak: %s" % where[-1])
        # a peak at the edge of the search may be past it
        if max(abs(lags[side][0]), abs(lags[side][1])) >= spec["max_lag"]:
            raise CaseError("the peak is at max_lag: %s" % where[-1])
    worst = max(abs(o - n) for o, n in zip(lags["openfx-misc"][:2],
                                           lags["Nuke"][:2]))
    return worst, "; ".join(where)


def find_nuke():
    """The Nuke executable: $NUKE, or the newest one in /Applications."""
    if os.environ.get("NUKE"):
        return os.environ["NUKE"]
    versions = []
    for path in glob.glob("/Applications/Nuke*/Nuke*.app/Contents/MacOS/*"):
        match = re.match(r"Nuke(\d+)\.(\d+)(?:v(\d+))?$",
                         os.path.basename(path))
        if match and os.access(path, os.X_OK):
            versions.append((tuple(int(v or 0) for v in match.groups()),
                             path))
    return max(versions)[1] if versions else None


def run_command(command, log, timeout, **kwargs):
    """Runs a command with its output in the file log.

    Returns:
        The exit status.

    Raises:
        CaseError: the command could not be run, or timed out.
    """
    try:
        with open(log, "w") as out:
            return subprocess.run(command, stdin=subprocess.DEVNULL,
                                  stdout=out, stderr=subprocess.STDOUT,
                                  timeout=timeout, check=False,
                                  **kwargs).returncode
    except subprocess.TimeoutExpired as ex:
        raise CaseError("%s timed out, see %s" % (command[0], log)) from ex
    except OSError as ex:
        raise CaseError("cannot run %s: %s" % (command[0], ex)) from ex


def nuke_command(nuke, node_classes, work, *args, threads=None):
    """The Nuke command line that runs args, and its run_command kwargs.

    Nodes of Nuke's own OFX plug-ins (OFX_NODE_PREFIX) need a run without
    --safe, in an empty HOME (a directory of work). threads, if given, is
    the number of render threads (Nuke's -m). NukeX-only nodes
    (NUKEX_NODE_CLASSES) run in a NukeX session (--nukex).
    """
    if threads is not None:
        nuke = [nuke, "-m", str(int(threads))]
    else:
        nuke = [nuke]
    if any(c in NUKEX_NODE_CLASSES for c in node_classes):
        nuke.append("--nukex")
    if not any(c.startswith(OFX_NODE_PREFIX) for c in node_classes):
        return nuke + NUKE_ARGS + list(args), {}
    home = os.path.join(work, "nuke_home")
    os.makedirs(home, exist_ok=True)
    env = {k: v for k, v in os.environ.items()
           if k not in ("NUKE_PATH", "OFX_PLUGIN_PATH")}
    env["HOME"] = home
    return (nuke + [a for a in NUKE_ARGS if a != "--safe"] + list(args),
            {"env": env})


def run_nuke(nuke, case, work):
    """Renders a case with Nuke, in its own process.

    Nuke Non-Commercial allows only 10 node objects per Python session.

    Returns:
        A dict from (frame, view) to the list of [r, g, b, a] at
        case_points(case); for a "stats" case, the list of (sums, others)
        of each render (_nuke_stats_lines): sums as _grid_sums gives them
        (9 sums, then the histogram's bins).
    """
    name = case_slug(case)
    script = os.path.join(work, name + ".nuke.py")
    result_path = os.path.join(work, name + ".nuke.json")
    if os.path.exists(result_path):
        os.remove(result_path)
    with open(script, "w") as f:
        f.write(nuke_script(case, result_path))
    log = os.path.join(work, name + ".nuke.log")
    command, kwargs = nuke_command(nuke, [case["nuke"][0]], work, script,
                                   threads=case.get("nuke_threads"))
    status = run_command(command, log, NUKE_TIMEOUT, cwd=work, **kwargs)
    if status != 0 or not os.path.exists(result_path):
        raise CaseError("Nuke failed (exit status %d), see %s: are you "
                        "signed in to Nuke Non-Commercial (or licensed)?"
                        % (status, log))
    with open(result_path) as f:
        results = json.load(f)
    if case.get("compare") == "stats":  # one entry per render
        return [results[str(k)] for k in range(len(results))]
    return {(float(k.split()[0]), k.split()[1]): v
            for k, v in results.items()}


# The plug-ins whose describeInContext needs the parametric parameter suite,
# which hostDemo offers only with --parametric (#569). The cases of most use
# the default curves (https://github.com/NatronGitHub/openfx/issues/578);
# AddMix's and Crosstalk's set the control points of a curve with the param name
# "name:curve" and the list x0, y0, x1, y1... (hostDemo -s name:curve=...).
PARAMETRIC_PLUGINS = {"net.sf.openfx.AddMix", "net.sf.openfx.ColorLookupPlugin",
                      "net.sf.openfx.Crosstalk", "net.sf.openfx.HueCorrect",
                      "net.sf.openfx.HueKeyer"}


def hostdemo_command(prefix, plugin=None):
    """The command that runs hostDemo (for plugin), and its environment."""
    hostdemo = (os.environ.get("HOSTDEMO")
                or os.path.join(prefix, "bin", "hostDemo"))
    env = dict(os.environ,
               OFX_PLUGIN_PATH=os.path.join(prefix, "OFX", "Plugins"))
    if os.environ.get("HOSTDEMO") and not env.get("HOSTDEMO_REAL"):
        env["HOSTDEMO_REAL"] = os.path.join(prefix, "bin", "hostDemo")
    command = [hostdemo, "--no-std-paths", "--no-cache", "--quiet"]
    if plugin in PARAMETRIC_PLUGINS:
        command.append("--parametric")
    return command, env


# hostDemo --describe results by plug-in identifier, for the process (one
# pytest session or xdist worker): the contexts that it describes, or the
# PluginMissing error of a plug-in that is not installed.
_DESCRIPTIONS = {}


def _describe_contexts(prefix, plugin, work):
    """The contexts of a plug-in that hostDemo --describe can describe.

    Args:
        prefix: the openfx-misc install prefix.
        plugin: the OFX plug-in identifier.
        work: the directory of the describe files.

    Returns:
        A dict from context ("filter", "general", ...) to its --describe
        JSON object (with "clips" and "params").
    """
    key = plugin
    if key in _DESCRIPTIONS:
        if isinstance(_DESCRIPTIONS[key], CaseError):
            raise _DESCRIPTIONS[key]
        return _DESCRIPTIONS[key]
    command, env = hostdemo_command(prefix, plugin)
    describe_dir = os.path.join(work, "describe")
    os.makedirs(describe_dir, exist_ok=True)
    path = os.path.join(describe_dir, "%s.%d.json" % (plugin, os.getpid()))
    status = run_command(command + ["-p", plugin, "--describe", path],
                         path + ".log", HOSTDEMO_TIMEOUT, cwd=work, env=env)
    if status != 0 or not os.path.exists(path):
        with open(path + ".log") as f:
            missing = 'plug-in "%s" not found' % plugin in f.read()
        if missing:
            _DESCRIPTIONS[key] = PluginMissing(
                "%s is not in %s" % (plugin, prefix))
            raise _DESCRIPTIONS[key]
        raise CaseError("hostDemo --describe %s failed, see %s.log"
                        % (plugin, path))
    with open(path) as f:
        contexts = json.load(f)["contexts"]
    result = {name.replace("OfxImageEffectContext", "").lower(): context
              for name, context in contexts.items() if context.get("ok")}
    if not result:
        raise CaseError("hostDemo cannot describe %s in any context"
                        % plugin)
    _DESCRIPTIONS[key] = result
    return result


def describe(prefix, plugin, work):
    """The clips of a plug-in's contexts, from hostDemo --describe.

    Args:
        prefix: the openfx-misc install prefix.
        plugin: the OFX plug-in identifier.
        work: the directory of the describe files.

    Returns:
        A dict from context ("filter", "general", ...) to a dict from clip
        name to its "optional" flag (Output excluded).
    """
    return {short: {c["name"]: c["optional"] for c in context["clips"]
                    if c["name"] != "Output"}
            for short, context in _describe_contexts(
                prefix, plugin, work).items()}


def pick_context(plugin, contexts, wanted=None):
    """The OFX context of a case.

    Args:
        plugin: the OFX plug-in identifier (for the error message).
        contexts: the plug-in's contexts ("filter", "general", ...).
        wanted: the case's "context", or None for the default: filter,
            else general, else generator, else the first one.

    Returns:
        The context name.

    Raises:
        CaseError: the plug-in has no such context.
    """
    if wanted:
        if wanted not in contexts:
            raise CaseError("%s has no %s context" % (plugin, wanted))
        return wanted
    return next((c for c in ("filter", "general", "generator")
                 if c in contexts), next(iter(contexts)))


def describe_params(prefix, plugin, work, context=None):
    """The visible params of a plug-in, in definition order.

    hostDemo --describe lists the params in definition order. Pages,
    groups and secret params are left out.

    Args:
        prefix: the openfx-misc install prefix.
        plugin: the OFX plug-in identifier.
        work: the work directory.
        context: the OFX context, or None for the default (pick_context).

    Returns:
        A list of the params' --describe JSON objects (with "name", "type",
        "min", "max", "displayMin", "displayMax"...).
    """
    contexts = _describe_contexts(prefix, plugin, work)
    context = pick_context(plugin, contexts, context)
    return [p for p in contexts[context]["params"]
            if p["type"] not in ("OfxParamTypePage", "OfxParamTypeGroup")
            and not p["secret"]]


def ofx_input_spec(name, case_dir):
    """The hostDemo -i spec of an image, writing its PFM files."""
    image = cases.IMAGES[name]
    if "ofx" in image:
        return image["ofx"]
    function = image["py"]
    x1, y1, x2, y2 = image.get("box", (0, 0, cases.WIDTH, cases.HEIGHT))
    pixels = [[function(x, y) for x in range(x1, x2)] for y in range(y1, y2)]
    rgb = name + ".pfm"
    write_pfm(os.path.join(case_dir, rgb), pixels, 3)
    write_pfm(os.path.join(case_dir, name + ".alpha.pfm"), pixels, 1)
    spec = "file:%s+%s.alpha.pfm" % (rgb, name)
    if (x1, y1) != (0, 0):
        spec += "@%d,%d" % (x1, y1)
    if image.get("format"):
        spec += "%%%d,%d,%d,%d" % image["format"]
    if image.get("premult"):
        spec += "#premult"
    if image.get("rgb"):
        spec += "#rgb"
    elif image.get("alpha"):
        spec += "#alpha"
    return spec


def ofx_command(prefix, case, work, case_dir):
    """The hostDemo command line of a case."""
    _, clips = case_images(case)
    plugin, params = case["ofx"]
    contexts = describe(prefix, plugin, work)
    context = pick_context(plugin, contexts, case.get("context"))
    for clip in clips:
        if clip not in contexts[context]:
            raise CaseError("%s has no clip %s in the %s context"
                            % (plugin, clip, context))
    command, _ = hostdemo_command(prefix, plugin)
    x1, y1, x2, y2, _ = case_region(case)
    command += ["-p", plugin, "-c", context, "-d", "float",
                "--format", "pfm", "--frames",
                ",".join("%.12g" % t for t in case_ofx_times(case)),
                "--window", "%d,%d,%d,%d" % (x1, y1, x2, y2),
                "--report", "report.json", "-o", "out"]
    views = hostdemo_views(case)
    if views:
        command.append(views)
    for clip, optional in contexts[context].items():
        image = clips.get(clip)
        if image:
            command += ["-i", "%s=%s" % (clip,
                                         ofx_input_spec(image, case_dir))]
        elif optional:
            command += ["-i", "%s=none" % clip]
        else:
            raise CaseError("no input for the mandatory clip %s" % clip)
    planes = case_planes(case)
    if planes:
        (clip,) = clips  # the only clip (case_planes checks it)
        command.append("--multiplane")
        for plane, _, value in planes:
            command += ["-i", "%s@%s=solid:%r,%r,0,0"
                        % (clip, plane, value, value)]
    for name, value in params.items():
        if value is None:  # a push button
            command += ["-s", name]
            continue
        values = value if isinstance(value, list) else [value]
        command += ["-s", "%s=%s" % (name, ",".join(
            v if isinstance(v, str) else repr(v) for v in values))]
    return command


def _whole_rod_render(render):
    """True if the plug-in or its output clip has no tiles.

    hostDemo then renders the whole RoD, whatever the window (hostDemo.cpp,
    kOfxImageEffectPropSupportsTiles).
    """
    tiles = render.get("supportsTiles") or {}
    return (tiles.get("effect") is False
            or (tiles.get("clips") or {}).get("Output") is False)


def read_render(case, case_dir, render):
    """The [r, g, b, a] at case_points(case) of one hostDemo render.

    Pixels outside the output bounds are 0, and so is the alpha of an RGB
    output.
    """
    output = render["output"]
    x1, y1, x2, y2, _ = case_region(case)
    files = output["files"]
    bx1, by1, bx2, by2 = output["bounds"]
    width, height, _, color = read_pfm(os.path.join(case_dir, files[0]))
    if (width, height) != (bx2 - bx1, by2 - by1):
        raise CaseError("%s is %dx%d, but its bounds are %r"
                        % (files[0], width, height, output["bounds"]))
    # Bounds larger than the window are only accepted for a plug-in without
    # tiles, which hostDemo renders in its whole RoD (e.g. CImgExpression,
    # whose RoD is the project since hostDemo pads its inputs, openfx #359).
    if ((bx1 < x1 or by1 < y1 or bx2 > x2 or by2 > y2)
            and not _whole_rod_render(render)):
        raise CaseError("the output bounds %r exceed the window"
                        % (output["bounds"],))
    alpha = None
    if len(files) > 1:
        alpha = read_pfm(os.path.join(case_dir, files[1]))[3]
    values = []
    for x, y in case_points(case):
        if not (bx1 <= x < bx2 and by1 <= y < by2):
            values.append([0.] * 4)
            continue
        p = color[y - by1][x - bx1]
        if len(p) == 1:  # an Alpha output
            values.append([0., 0., 0., p[0]])
        else:
            values.append(list(p) + [alpha[y - by1][x - bx1][0]
                                     if alpha else 0.])
    return values


def run_ofx(prefix, case, work):
    """Renders a case with hostDemo.

    Returns:
        A dict from (frame, view) to the list of [r, g, b, a] at
        case_points(case).
    """
    case_dir = os.path.join(work, case_slug(case))
    os.makedirs(case_dir, exist_ok=True)
    for old in glob.glob(os.path.join(case_dir, "out.*")):
        os.remove(old)
    command = ofx_command(prefix, case, work, case_dir)
    _, env = hostdemo_command(prefix)
    status = run_command(command, os.path.join(case_dir, "hostdemo.log"),
                         HOSTDEMO_TIMEOUT, cwd=case_dir, env=env)
    report_path = os.path.join(case_dir, "report.json")
    report = None
    if os.path.exists(report_path):
        with open(report_path) as f:
            report = json.load(f)
    if status == 1 and report is not None and _failed_cleanly(report):
        raise RenderFailed("the plug-in failed (kOfxStatFailed), see %s"
                           % case_dir)
    if status != 0 or report is None:
        raise CaseError("hostDemo failed (exit status %d), see %s"
                        % (status, case_dir))
    results = {}
    project_views = case_project_views(case)
    for render in report.get("renders", []):
        view = project_views[render.get("view", 0)]
        output = render.get("output") or {}
        key = (float(render["time"]), view)
        if case.get("compare") == "rod":
            # canonical to pixels (render scale 1): x divided by PAR
            x1, y1, x2, y2 = render["regionOfDefinition"]["rod"]
            results[key] = [[x1 / cases.PAR, y1, x2 / cases.PAR, y2]]
        elif output.get("files"):
            results[key] = read_render(case, case_dir, render)
        else:  # an empty render window: all black
            results[key] = [[0.] * 4 for _ in case_points(case)]
    return results


def difference(ref, ours, relative=False, nuke_inf_finite=False):
    """The difference between a reference value ref and our value ours.

    NaN on both sides counts as equal; NaN on one side only is an infinite
    difference, and so is an infinite value on one side only, or of
    different signs, unless nuke_inf_finite and ref is infinite and ours
    finite (then 0). If relative, the difference of values larger than 1 in
    magnitude is divided by |ref|.
    """
    if math.isnan(ref) and math.isnan(ours):
        return 0.
    if math.isnan(ref) or math.isnan(ours):
        return math.inf
    if math.isinf(ref) or math.isinf(ours):
        return (0. if ref == ours or (nuke_inf_finite and math.isfinite(ours))
                else math.inf)
    d = abs(ref - ours)
    return d / max(1., abs(ref)) if relative else d


def pixel_differences(case, nuke_results, ofx_results):
    """The difference of each pixel of two renders, as compare() takes it.

    Returns:
        A list of (difference, where): the difference of the pixel's worst
        channel, and a description of it.

    Raises:
        CaseError: a render is missing, or nothing was compared.
    """
    compared = 0
    nuke_inf_finite = case.get("nuke_inf_finite", False)
    pixels = []  # (difference, where) of each pixel: its worst channel
    points = case_points(case)
    several = len(nuke_results) > 1
    for key in sorted(nuke_results):
        frame, view = key
        if key not in ofx_results:
            raise CaseError("hostDemo rendered no %s view at frame %g"
                            % (view, frame))
        nuke_values, ofx_values = nuke_results[key], ofx_results[key]
        for i, (x, y) in enumerate(points):
            pixel, pixel_where = 0., None
            for c in case["channels"]:
                compared += 1
                n = nuke_values[i][CHANNEL_INDEX[c]]
                o = ofx_values[i][CHANNEL_INDEX[c]]
                nan_ours_fails = case.get("nan_ours_inf") and math.isnan(o)
                if math.isnan(n) and math.isnan(o) and not nan_ours_fails:
                    continue
                relative = c in case.get("relative", "")
                if nan_ours_fails:
                    d = math.inf  # a NaN of ours fails, even against NaN
                elif (case.get("finite_ours") and not math.isfinite(n)
                        and math.isfinite(o)
                        and (math.isnan(n) or o * n > 0.)):
                    d = 0.  # ours stays finite where Nuke overflows
                elif (case.get("nan_ours_inf") and math.isnan(n)
                      and math.isinf(o)):
                    d = 0.  # Nuke's NaN where our formula overflows to inf
                elif (relative and case.get("relative_tolerance")
                      and math.isfinite(n) and math.isfinite(o)
                      and abs(n) > 1.):
                    # within max(tolerance, relative_tolerance |n|)
                    d = abs(n - o)
                    d = min(d, d / abs(n) * case["tolerance"]
                            / case["relative_tolerance"])
                else:
                    d = difference(n, o, relative, nuke_inf_finite)
                if case.get("encloses") and math.isfinite(d):
                    # a region that contains the reference's: only the
                    # sides inside it count (x1, y1 in r, g; x2, y2 in b, a)
                    d = max(0., (o - n) if c in "rg" else (n - o))
                if d > pixel or pixel_where is None:
                    pixel = max(pixel, d)
                    pixel_where = ("%sx=%d y=%d %s: Nuke %.6g, openfx-misc %.6g"
                                   % (("t=%g %s " % (frame, view))
                                      if several else "", x, y, c, n, o))
            if pixel_where is None:
                pixel_where = ("%sx=%d y=%d: NaN on both sides"
                               % (("t=%g %s " % (frame, view))
                                  if several else "", x, y))
            pixels.append((pixel, pixel_where))
    if not compared:
        raise CaseError("nothing was compared (no frame, view, pixel or "
                        "channel)")
    return pixels


def compare(case, nuke_results, ofx_results):
    """Compares the Nuke and openfx-misc renders of a case.

    Each value as difference(), relative in the channels of "relative"
    (e.g. "g"); with "encloses" (a "rod" case), only by how much each side
    of the region is inside the reference's (it overrides
    "nuke_inf_finite": a side of the reference's region that is infinite
    outwards still fails). A pixel's difference is that of its worst
    channel.

    With "outliers": N (the bound twin of an expected failure), up to N
    pixels may be past "tolerance", and each of them must still be within
    "outlier_tolerance"; an infinite difference (NaN or inf on one side) is
    never allowed. With "nuke_inf_finite" (a twin too), an infinite Nuke
    value against a finite openfx-misc one counts as equal.

    With "relative_tolerance", a difference in the "relative" channels is
    scaled so that it compares with the case's tolerance as it compares
    with max(tolerance, relative_tolerance |n|): the allowance never falls
    below the case's tolerance. With "finite_ours", a finite value of ours
    matches Nuke's NaN, and Nuke's inf or -inf if it has the same sign (not
    0): ours stays finite where Nuke overflows (FLT_MAX, or the value of
    the formula's finite limit). With "nan_ours_inf", our inf or -inf
    matches Nuke's NaN: where both formulas overflow, ours to inf (the
    float result, the project's overflow rule) and Nuke to NaN; and a NaN
    of ours always fails, even where Nuke renders NaN.

    Returns:
        (max difference, where): the largest absolute difference (relative
        in the "relative" channels) over the pixels, or, when the outliers
        are allowed, over the pixels within the tolerance; `where`
        describes that pixel, and the pixels past the tolerance.

    Raises:
        CaseError: a render is missing, nothing was compared, "outliers"
            has no "outlier_tolerance", or it allows every pixel.
    """
    pixels = pixel_differences(case, nuke_results, ofx_results)
    tolerance = case["tolerance"]
    outliers = case.get("outliers", 0)
    if outliers and "outlier_tolerance" not in case:
        raise CaseError('"outliers" needs an "outlier_tolerance"')
    if outliers >= len(pixels):
        raise CaseError("%d outliers allow every pixel" % outliers)
    past = sorted((p for p in pixels if p[0] > tolerance), reverse=True)
    if (past and len(past) <= outliers
            and math.isfinite(past[0][0])
            and past[0][0] <= case["outlier_tolerance"]):
        worst, where = max(p for p in pixels if p[0] <= tolerance)
        return worst, where + (" (%d pixels past the tolerance, up to %.3g)"
                               % (len(past), past[0][0]))
    worst, where = max(pixels)
    if past:
        where += " (%d of %d pixels past the tolerance" % (len(past),
                                                           len(pixels))
        if outliers:
            where += ", %d allowed up to %.3g" % (outliers,
                                                  case["outlier_tolerance"])
        where += ")"
    return worst, where


def distances(case, a_results, b_results):
    """The largest and the mean absolute difference between two renders.

    Over the points and channels of the case, each pixel as difference()
    (absolute: a case with "relative" is refused).

    Returns:
        (max difference, mean difference).

    Raises:
        CaseError: a render is missing, the case has "relative", or nothing
        was compared.
    """
    if case.get("relative"):
        raise CaseError("distances() has no relative channels")
    total, worst, compared = 0., 0., 0
    for key in sorted(a_results):
        if key not in b_results:
            raise CaseError("no render at frame %g, view %s" % key)
        for a, b in zip(a_results[key], b_results[key], strict=True):
            for c in case["channels"]:
                d = difference(a[CHANNEL_INDEX[c]], b[CHANNEL_INDEX[c]])
                compared += 1
                total += d
                worst = max(worst, d)
    if not compared:
        raise CaseError("nothing was compared (no frame, view, pixel or "
                        "channel)")
    return worst, total / compared


def quality_reference(case):
    """The case as the reference renders it at the reference sample count.

    case["quality"] gives the reference's knob ("knob") and the sample
    count ("samples") that stands for the converged result.
    """
    quality = case["quality"]
    node_class, knobs = case["nuke"]
    knobs = dict(knobs)
    knobs[quality["knob"]] = quality["samples"]
    return dict(case, name="%s, at %s %g" % (case["name"], quality["knob"],
                                              quality["samples"]),
                nuke=(node_class, knobs))


def flat_renders(results, black=False):
    """Flat images the size of the renders: each channel at its mean, or 0.

    The quality check asserts that these fail it (see run_quality_case()).
    """
    flat = {}
    for key, pixels in results.items():
        means = ([0.] * 4 if black else
                 [sum(p[i] for p in pixels) / len(pixels) for i in range(4)])
        flat[key] = [list(means) for _ in pixels]
    return flat


def run_quality_case(nuke, prefix, case, work, shared=None):
    """Renders a case with few samples and measures both sides' error.

    With few samples, a point-sampling blur only approximates its converged
    result, and how the samples are placed is a choice, not a feature:
    openfx-misc, at a given sample count, must be at the same distance from
    the reference's converged render (the reference at
    case["quality"]["samples"]) as the reference at the same sample count,
    or closer, in max and in mean (the maintainer's decision, 2026-12-10).
    This only holds for a knob that changes the density of the samples of
    the same blur, and only says something where a wrong render would fail
    it: so the flat images of flat_renders() (each channel at the converged
    render's mean, and black) are measured too, and the caller asserts that
    they fail the check; a case where one passes belongs to the equal check.
    With shared (a SharedRenders), a twin reuses its case's renders.

    Returns:
        {"ours": (max, mean), "reference": (max, mean),
         "flat": (max, mean), "black": (max, mean)}: the distances (see
        distances()) of the openfx-misc render, of the reference's render
        and of the two flat images to the reference's converged render.

    Raises:
        CaseError: the case has "ofx_times" or "relative", or a render
        failed.
    """
    if "ofx_times" in case:
        raise CaseError("a quality case cannot have ofx_times")
    ofx_results = _render(shared, case, "ofx",
                          lambda: run_ofx(prefix, case, work))
    nuke_results = _render(shared, case, "nuke",
                           lambda: run_nuke(nuke, case, work))
    converged = _render(shared, case, "nuke converged",
                        lambda: run_nuke(nuke, quality_reference(case), work))
    return {"ours": distances(case, converged, ofx_results),
            "reference": distances(case, converged, nuke_results),
            "flat": distances(case, converged, flat_renders(converged)),
            "black": distances(case, converged,
                               flat_renders(converged, black=True))}


# The short name of a plug-in, for test ids (e.g. Merge, BlurCImg): that of
# the modules of cases.
plugin_name = cases.plugin_name


def case_id(case):
    """The test id of a case: "<plug-in>/<case name>" (see plugin_name)."""
    plugin = plugin_name(case["ofx"][0])
    name = case["name"].replace("[0, 1]", "0-1")
    first, _, rest = name.partition(" ")
    nuke_class = re.sub(r"\d+$", "", case["nuke"][0]).lower()
    if rest and first.lower() in (nuke_class, plugin.lower(),
                                  plugin.lower().replace("cimg", "")):
        name = rest
    name = re.sub(r"[\[\]]", "", name)
    name = re.sub(r" +", " ", name.replace(",", " "))
    return "%s/%s" % (plugin, name)


# The Nuke knobs that are not parameters of the node, by knob class: tabs,
# group and line separators, labels, obsolete and Python callback knobs.
NOT_PARAM_KNOBS = ("Tab_Knob", "Text_Knob", "Obsolete_Knob", "PythonKnob")
# Nuke's tab of the knobs that every node has (name, label, lifetime...).
COMMON_TAB = "Node"

# The flags of Nuke's numeric knobs (DDImage/Knob.h; the nuke module has no
# names for them): a slider is shown, it is logarithmic, the value is an
# integer, the stored value is clamped to the range.
KNOB_FLAGS = {"slider": 0x2, "log_slider": 0x4, "integer": 0x8,
              "force_range": 0x10}

# A Python script for `nuke -t SCRIPT ARGS`, where ARGS is a JSON file with
# "node_classes", "result_path", "common_tab", "not_param_knobs" and
# "flags" (KNOB_FLAGS). It creates one node of each class and writes to
# result_path a JSON dict from node class to its knobs in panel order,
# without the knobs of the common tab, the hidden ones (nuke.INVISIBLE),
# and those that are not parameters. Each knob is a dict with its "name"
# and "class"; a numeric knob (an Array_Knob) also has its range ("min",
# "max": Nuke has one range per knob) and a boolean for each flag.
KNOB_SCRIPT = """\
import json
import sys

import nuke

with open(sys.argv[1]) as f:
    args = json.load(f)
results = {}
for node_class in args["node_classes"]:
    node = getattr(nuke.nodes, node_class)()
    heading = ""  # the label of the last tab or group knob
    knobs = []
    for knob in node.allKnobs():
        if knob.Class() == "Tab_Knob" and knob.label():
            heading = knob.label()
        if (heading == args["common_tab"]
                or knob.Class() in args["not_param_knobs"]
                or not knob.name() or knob.getFlag(nuke.INVISIBLE)):
            continue
        info = {"name": knob.name(), "class": knob.Class()}
        if isinstance(knob, nuke.Array_Knob):
            info.update(min=knob.min(), max=knob.max())
            info.update((name, bool(knob.getFlag(flag)))
                        for name, flag in args["flags"].items())
        knobs.append(info)
    results[node_class] = knobs
with open(args["result_path"], "w") as f:
    json.dump(results, f)
"""


def nuke_knobs(nuke, node_classes, work):
    """The knobs of Nuke nodes in panel order, from one Nuke process.

    A Nuke Non-Commercial session allows only 10 node objects: pass at
    most about 8 classes.

    Args:
        nuke: the Nuke executable.
        node_classes: the Nuke node classes.
        work: the directory of the script, its arguments and its log.

    Returns:
        A dict from node class to a list of knob dicts (see KNOB_SCRIPT).

    Raises:
        CaseError: Nuke failed.
    """
    name = "knobs_" + "_".join(node_classes)
    script = os.path.join(work, "knobs.nuke.py")
    args_path = os.path.join(work, name + ".args.json")
    result_path = os.path.join(work, name + ".nuke.json")
    if os.path.exists(result_path):
        os.remove(result_path)
    with open(script, "w") as f:
        f.write(KNOB_SCRIPT)
    with open(args_path, "w") as f:
        json.dump({"node_classes": list(node_classes),
                   "result_path": result_path, "common_tab": COMMON_TAB,
                   "not_param_knobs": list(NOT_PARAM_KNOBS),
                   "flags": KNOB_FLAGS}, f)
    log = os.path.join(work, name + ".nuke.log")
    command, kwargs = nuke_command(nuke, node_classes, work, script,
                                   args_path)
    status = run_command(command, log, NUKE_TIMEOUT, cwd=work, **kwargs)
    if status != 0 or not os.path.exists(result_path):
        raise CaseError("Nuke failed (exit status %d), see %s"
                        % (status, log))
    with open(result_path) as f:
        return json.load(f)


def check_nuke(nuke, work):
    """Raises NukeUnavailable unless Nuke renders a one-node script."""
    if not nuke or not os.access(nuke, os.X_OK):
        raise NukeUnavailable("no Nuke executable: use --nuke or $NUKE")
    script = os.path.join(work, "check_nuke.py")
    result = os.path.join(work, "check_nuke.json")
    with open(script, "w") as f:
        f.write("import json\nimport nuke\n"
                "c = nuke.nodes.Constant(color=0.5)\n"
                "with open(%r, 'w') as f:\n"
                "    json.dump(c.sample('rgba.red', 0.5, 0.5), f)\n" % result)
    if os.path.exists(result):
        os.remove(result)
    status = run_command([nuke] + NUKE_ARGS + [script],
                         os.path.join(work, "check_nuke.log"), 120,
                         cwd=work)
    if status != 0 or not os.path.exists(result):
        raise NukeUnavailable(
            "%s %s failed (exit status %d, see %s): sign in to Nuke "
            "Non-Commercial (or use a licensed Nuke)"
            % (nuke, " ".join(NUKE_ARGS), status,
               os.path.join(work, "check_nuke.log")))


def ofx_by_frame(case, ofx_results):
    """hostDemo's results by Nuke frame (see a case's "ofx_times")."""
    if "ofx_times" not in case:
        return ofx_results
    # each Nuke frame is compared with the hostDemo render at its time
    frame_of = dict(zip(case_ofx_times(case), case_frames(case)))
    unmatched = sorted(t for t, _ in ofx_results if t not in frame_of)
    if unmatched:
        raise CaseError("hostDemo rendered times not in ofx_times: %r"
                        % (unmatched,))
    return {(float(frame_of[t]), view): values
            for (t, view), values in ofx_results.items()}


class SharedRenders:
    """The renders of the last case, for the twins that follow it.

    A twin whose keys only change the comparison has its case's name in
    "renders" (cases/__init__.py): it gets the renders that its case made
    just before, instead of making them again. A twin that doesn't run
    right after its case (-k, pytest-xdist) renders them itself.
    """

    def __init__(self):
        self._name = None
        self._renders = {}

    def get(self, case, kind, render):
        """The render `kind` of case: render() unless its case made it.

        Args:
            case: the case (or the twin).
            kind: the name of the render, e.g. "ofx" or "nuke".
            render: the function that makes it, without arguments.
        """
        name = case.get("renders", case["name"])
        if name != self._name:
            self._name, self._renders = name, {}
        if kind not in self._renders:
            self._renders[kind] = render()
        return self._renders[kind]


def _render(shared, case, kind, render):
    """render(), or the shared render of the case's renders (see
    SharedRenders), when shared is not None."""
    return render() if shared is None else shared.get(case, kind, render)


def run_case(nuke, prefix, case, work, shared=None):
    """Renders a case on both sides and compares them.

    hostDemo runs first, so that a case whose plug-in is not installed
    raises PluginMissing without starting Nuke. With shared (a
    SharedRenders), a twin reuses its case's renders.

    Returns:
        (max difference, where), as compare(): absolute, or relative in
        the case's "relative" channels; for a "stats" or "grain" case,
        the largest ratio of a statistic's difference to its allowed
        difference, and where (compare_stats(), grain.run_case()).
    """
    if case.get("compare") == "grain":
        import grain  # pylint: disable=import-outside-toplevel
        return grain.run_case(nuke, prefix, case, work)
    if case.get("compare") == "stats":
        ofx_renders = _render(shared, case, "ofx stats",
                              lambda: run_ofx_stats(prefix, case, work))
        worst, where = compare_stats(
            case, _render(shared, case, "nuke",
                          lambda: run_nuke(nuke, case, work)), ofx_renders)
        # the statistics, for inspection (--keep)
        with open(os.path.join(work, case_slug(case) + ".stats.txt"),
                  "w") as f:
            f.write("%.3g of the allowed difference; %s\n" % (worst, where))
        return worst, where
    if case.get("compare") == "slide":
        return run_slide_case(nuke, prefix, case, work)
    try:
        ofx_results = ofx_by_frame(case, _render(
            shared, case, "ofx", lambda: run_ofx(prefix, case, work)))
    except RenderFailed:
        if not case.get("render_fails"):
            raise
        ofx_results = None
    else:
        if case.get("render_fails"):
            raise CaseError("hostDemo rendered, but the render must fail")
    nuke_results = _render(shared, case, "nuke",
                           lambda: run_nuke(nuke, case, work))
    if ofx_results is None:  # "render_fails": no image, 0 as in the reference
        ofx_results = {key: [[0.] * 4 for _ in case_points(case)]
                       for key in nuke_results}
    return compare(case, nuke_results, ofx_results)


# A probe sets one knob (or param) of a case to one value, None for its
# default (the value before the case sets it): see probe_case and
# run_nuke_probes.

def probe_case(case, param, value, integer):
    """The case with one OFX param set to a probe value.

    Args:
        case: the case.
        param: the OFX param name.
        value: the list of the values of its dimensions, or None for the
            default.
        integer: an Integer param (the values are rounded).

    Returns:
        A new case, with its own name (and so its own work directory).
    """
    plugin, params = case["ofx"]
    params = dict(params)
    params.pop(param, None)
    if value is not None:
        values = [int(round(v)) if integer else v for v in value]
        params[param] = values if len(values) > 1 else values[0]
    label = ("default" if value is None else
             ",".join("%g" % v for v in value).replace("-", "m"))
    return dict(case, ofx=(plugin, params),
                name="%s probe %s=%s" % (case["name"], param, label))


def run_ofx_probe(prefix, case, work):
    """A probe render with hostDemo: its results, or the error message of a
    clean render failure (RenderFailed). A crash or a timeout raises."""
    try:
        return ofx_by_frame(case, run_ofx(prefix, case, work))
    except PluginMissing:
        raise
    except RenderFailed as ex:
        return str(ex)


# Appended to nuke_script(case): renders each probe of PROBES, a list of
# (key, knob, value), value None for the knob's default (DEFAULTS, saved
# before the case sets its knobs), and writes to PROBE_RESULT a JSON dict
# from key to the "<frame> <view>" results, or to the error message.
PROBE_SCRIPT = """\
def _probe_sample():
    out = n
    results = {}
    for view in VIEWS:
        if one is not None:
            one['view'].setValue(view)
            out = one
        for frame in FRAMES:
            nuke.frame(frame - %(offset)d)
            nuke.frame(frame)
            b = out.bbox()
            bx, by, bw, bh = b.x(), b.y(), b.w(), b.h()
            values = []
            for x, y in points:
                inside = EDGES or (bx <= x < bx + bw and by <= y < by + bh)
                values.append([out.sample(ch, x + 0.5, y + 0.5)
                               if inside else 0. for ch in CHANNELS])
            results['%%s %%s' %% (frame, view)] = values
    return results


probe_results = {}
for key, knob, value in PROBES:
    saved = n[knob].toScript()
    try:
        if value is None:
            n[knob].fromScript(DEFAULTS[knob])
        else:
            # every component (setValue(v) leaves the alpha of a colour)
            for i in range(n[knob].arraySize()):
                n[knob].setValue(value, i)
    except Exception as ex:
        # not a render error: the test fails (run_nuke_probes)
        probe_results[key] = 'script error: %%s' %% ex
        n[knob].fromScript(saved)
        continue
    try:
        probe_results[key] = _probe_sample()
        if n.hasError():
            probe_results[key] = 'node error'
    except Exception as ex:
        probe_results[key] = 'render error: %%s' %% ex
    n[knob].fromScript(saved)
with open(PROBE_RESULT, 'w') as f:
    json.dump(probe_results, f)
""" % {"offset": FRAME_CHANGE_OFFSET}


def run_nuke_probes(nuke, case, probes, work):
    """Renders the probes of a case with Nuke, in one process.

    Args:
        nuke: the Nuke executable.
        case: the case (its node, inputs, points, frames and views).
        probes: a list of (key, knob, value): value None for the knob's
            default.
        work: the work directory.

    Returns:
        A dict from key to a dict from (frame, view) to the list of
        [r, g, b, a] at case_points(case), or to the error message of the
        render ("node error", or "render error: ...").

    Raises:
        CaseError: Nuke failed, or could not set a probe's value (an error
            of the probe, not of the render).
    """
    name = case_slug(case) + ".probes"
    result_path = os.path.join(work, name + ".nuke.json")
    if os.path.exists(result_path):
        os.remove(result_path)
    knobs = sorted(set(k for _, k, _ in probes))
    node_class, case_knobs = case["nuke"]
    # the defaults are saved before the case sets its knobs (nuke_post)
    setters = ["DEFAULTS = {k: n[k].toScript() for k in %r}" % (knobs,)]
    for knob, value in case_knobs.items():
        if isinstance(value, cases.Script):
            setters.append("n[%r].fromScript(%r)" % (knob, str(value)))
        else:
            setters.append("n[%r].setValue(%r)" % (knob, value))
    if case.get("nuke_post"):
        setters.append(case["nuke_post"])
    base = dict(case, nuke=(node_class, {}), nuke_post="\n".join(setters))
    script = os.path.join(work, name + ".nuke.py")
    with open(script, "w") as f:
        f.write(nuke_script(base, os.path.join(work, name + ".base.json")))
        f.write("PROBES = %r\n" % ([list(p) for p in probes],))
        f.write("PROBE_RESULT = %r\n" % result_path)
        f.write("VIEWS = %r\nFRAMES = %r\nEDGES = %r\n"
                % (case_views(case), case_frames(case),
                   bool(case.get("nuke_edges"))))
        f.write("CHANNELS = ('rgba.red', 'rgba.green', 'rgba.blue', "
                "'rgba.alpha')\n")
        f.write(PROBE_SCRIPT)
    log = os.path.join(work, name + ".nuke.log")
    command, kwargs = nuke_command(nuke, [node_class], work, script,
                                   threads=case.get("nuke_threads"))
    status = run_command(command, log, NUKE_TIMEOUT * 4, cwd=work, **kwargs)
    if status != 0 or not os.path.exists(result_path):
        raise CaseError("Nuke failed (exit status %d), see %s"
                        % (status, log))
    with open(result_path) as f:
        results = json.load(f)
    bad = sorted(key for key, value in results.items()
                 if isinstance(value, str) and value.startswith("script "))
    if bad:
        raise CaseError("Nuke could not set the probes %s, see %s"
                        % (" ".join(bad), result_path))
    return {key: value if isinstance(value, str) else
            {(float(k.split()[0]), k.split()[1]): v
             for k, v in value.items()}
            for key, value in results.items()}
