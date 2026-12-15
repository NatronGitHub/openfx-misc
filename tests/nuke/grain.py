"""The statistical comparison of a grain node ("compare": "grain").

A grain is random, and its pattern depends on the noise's hash, so the
renders are never compared pixel by pixel: the statistics of the grain,
the output minus the input, are, per channel (red, green and blue), per
brightness level and per seed:
- its histogram ("histogram"): the mean and the standard deviation (the
  intensity), and the shape, the quantiles of the grain minus its mean,
  divided by its standard deviation;
- its power spectrum ("spectrum"): the radial average of the squared
  modulus of its Fourier transform, normalised to a sum of 1. Its
  centroid, the mean spatial frequency, gives the grain size, and the L1
  distance between two normalised spectra the difference of their shapes;
- optionally, its autocorrelation at given pixel lags ("lags", e.g. a
  spatial repeat), the correlation of the grain of two frames
  ("frame_pairs", at each seed, e.g. a temporal repeat) and of two seeds
  ("seed_pairs", at each frame);
- optionally, the seed pairs that must repeat ("seed_repeats"): their
  correlation is at least REPEAT on each side, at each frame.
SupportExt's parity/grainstats.py measures these statistics and compares
them (with numpy); this module renders the cases (with OpenImageIO) and
chooses what to compare.

Each case renders, for each level of case["grain"]["levels"], a flat
image of that level (alpha case["grain"]["alpha"], or no alpha with
"rgb") through the reference's node (case["nuke"]) and through the
plug-in in hostDemo (case["ofx"]), at each seed of "seeds" and each frame
of "frames". The seeds of one side differ only by the sampling of the
grain, so the statistics are averaged over the seeds, and each may differ
between the sides by its floor (grainstats.SPREAD_TOLERANCES, or the
floors given in case["grain"]["floors"]) plus its number of standard
errors of the difference, from the spread of the seeds on each side (of
the frames, for the seed pairs). run_case() returns the largest ratio of
a difference to its allowed difference, which the case's "tolerance" (1)
bounds. Both sides are deterministic for a seed, so the measured
differences don't change from run to run.

A case with "fails" expects both sides to fail to render (the reference
gives an error, so the plug-in must refuse to render too).
"""

import json
import math
import os
import sys

import cases
import harness

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                os.pardir, os.pardir, "SupportExt", "parity"))
try:
    import numpy as np
    import OpenImageIO as oiio
    import grainstats  # pylint: disable=wrong-import-position
except ImportError:  # the grain cases are skipped (run_case raises)
    np = oiio = grainstats = None

WIDTH, HEIGHT = cases.PROJECT  # hostDemo's project, in pixels
SEEDS = (134, 7, 31, 1000)  # the default seed, then others
CHANNELS = "rgb"
CHECKS = {"histogram": ("mean", "intensity", "shape"),
          "spectrum": ("size", "spectrum")}


class GrainUnavailable(harness.PluginMissing):
    """numpy, OpenImageIO or SupportExt's grainstats.py is missing: the case
    is skipped, as for a plug-in that is not installed."""


def spec(case):
    """The grain spec of a case, with its defaults."""
    result = {"levels": (.1, .25, .5, 1.), "seeds": SEEDS, "frames": (1,),
              "alpha": 1., "rgb": False, "checks": tuple(CHECKS),
              "lags": (), "frame_pairs": (), "seed_pairs": (),
              "seed_repeats": (), "fails": False,
              "floors": {}}
    result.update(case["grain"])
    return result


def read_pfm(path):
    """A PFM file as an array of rows from the bottom (h, w, components)."""
    with open(path, "rb") as f:
        kind = f.readline().strip()
        width, height = (int(v) for v in f.readline().split())
        scale = float(f.readline())
        components = 3 if kind == b"PF" else 1
        data = np.fromfile(f, ("<" if scale < 0 else ">") + "f4",
                           width * height * components)
    return data.reshape(height, width, components)


def write_pfm(path, pixels):
    """Writes rows from the bottom (h, w, 3) or (h, w) as a PFM file."""
    height, width = pixels.shape[:2]
    kind = b"PF" if pixels.ndim == 3 else b"Pf"
    with open(path, "wb") as f:
        f.write(b"%s\n%d %d\n-1\n" % (kind, width, height))
        f.write(np.ascontiguousarray(pixels, "<f4").tobytes())


def read_exr(path):
    """The RGB of an EXR file as rows from the bottom (h, w, 3)."""
    image = oiio.ImageInput.open(path)
    if image is None:
        raise harness.CaseError("cannot read %s: %s" % (path,
                                                        oiio.geterror()))
    try:
        s = image.spec()
        pixels = image.read_image(0, 0, 0, 3, "float")
    finally:
        image.close()
    if (s.x, s.y, s.width, s.height) != (0, 0, WIDTH, HEIGHT):
        raise harness.CaseError("%s: the data window is %r, not the project"
                                % (path, (s.x, s.y, s.width, s.height)))
    return np.asarray(pixels)[::-1]


# The script of the reference: the case's node on a Constant of each level,
# at each seed and frame, written by a Write node (32-bit float OpenEXR,
# raw). A failed render (an error of the node) is recorded, not raised.
NUKE_SCRIPT = """\
import json
import nuke

cfg = %r
nuke.addFormat("%%d %%d %%r grain" %% (cfg["w"], cfg["h"], cfg["par"]))
root = nuke.root()
root["format"].setValue("grain")
root["first_frame"].setValue(0)
root["last_frame"].setValue(100)
constant = nuke.nodes.Constant(format="grain", first=0, last=100)
if cfg["rgb"]:
    constant["channels"].setValue("rgb")
n = nuke.nodes.%s(inputs=[constant])
for knob, value in cfg["knobs"]:
    n[knob].fromScript(value)
write = nuke.nodes.Write(inputs=[n], file_type="exr",
                         datatype="32 bit float", raw=True, channels="rgb")
failed = []
for level in cfg["levels"]:
    constant["color"].fromScript("{%%r} {%%r} {%%r} {%%r}"
                                 %% (level, level, level, cfg["alpha"]))
    for seed in cfg["seeds"]:
        n["seed"].setValue(seed)
        for frame in cfg["frames"]:
            write["file"].setValue(cfg["files"] %% (level, seed, frame))
            try:
                nuke.execute(write, frame, frame)
            except RuntimeError as ex:
                failed.append([level, seed, frame, str(ex)])
with open(cfg["result"], "w") as f:
    json.dump({"failed": failed}, f)
"""


def _knob_script(value):
    """A knob value as Nuke's fromScript takes it."""
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, (list, tuple)):
        # (in braces, the values would be one expression)
        return " ".join(repr(float(v)) for v in value)
    return repr(value)


def run_nuke(nuke, case, case_dir, grain):
    """Renders a case with the reference.

    Returns:
        {(level, seed, frame): rows from the bottom (h, w, 3)}, or None if
        every render failed.
    """
    node_class, knobs = case["nuke"]
    files = os.path.join(case_dir, "nuke_%g_%d_%g.exr")
    result = os.path.join(case_dir, "reference.json")
    for path in [result] + [files % (level, seed, frame)
                            for level in grain["levels"]
                            for seed in grain["seeds"]
                            for frame in grain["frames"]]:
        if os.path.exists(path):
            os.remove(path)
    cfg = {"w": WIDTH, "h": HEIGHT, "par": cases.PAR, "rgb": grain["rgb"],
           "alpha": grain["alpha"], "levels": list(grain["levels"]),
           "seeds": list(grain["seeds"]), "frames": list(grain["frames"]),
           "knobs": sorted((k, _knob_script(v)) for k, v in knobs.items()),
           "files": files, "result": result}
    script = os.path.join(case_dir, "reference.py")
    with open(script, "w") as f:
        f.write(NUKE_SCRIPT % (cfg, node_class))
    log = os.path.join(case_dir, "reference.log")
    status = harness.run_command([nuke] + harness.NUKE_ARGS + [script], log,
                                 harness.NUKE_TIMEOUT, cwd=case_dir)
    if status != 0 or not os.path.exists(result):
        raise harness.CaseError("Nuke failed (exit status %d), see %s"
                                % (status, log))
    with open(result) as f:
        failed = json.load(f)["failed"]
    total = (len(grain["levels"]) * len(grain["seeds"])
             * len(grain["frames"]))
    if len(failed) == total:
        return None
    if failed:
        raise harness.CaseError("Nuke failed %d of %d renders, see %s"
                                % (len(failed), total, result))
    return {(level, seed, frame): read_exr(files % (level, seed, frame))
            for level in grain["levels"] for seed in grain["seeds"]
            for frame in grain["frames"]}


def run_ofx(prefix, case, case_dir, grain):
    """Renders a case with hostDemo.

    Returns:
        {(level, seed, frame): rows from the bottom (h, w, 3)}, or None if
        every render failed.
    """
    plugin, params = case["ofx"]
    command, env = harness.hostdemo_command(prefix, plugin)
    renders, failures = {}, 0
    for level in grain["levels"]:
        rgb = os.path.join(case_dir, "in_%g.pfm" % level)
        write_pfm(rgb, np.full((HEIGHT, WIDTH, 3), level, np.float32))
        write_pfm(rgb + ".alpha.pfm",
                  np.full((HEIGHT, WIDTH), grain["alpha"], np.float32))
        # (relative to the directory of each render)
        source = "file:../%s+../%s.alpha.pfm" % (os.path.basename(rgb),
                                                  os.path.basename(rgb))
        if grain["rgb"]:
            source += "#rgb"
        for seed in grain["seeds"]:
            run_dir = os.path.join(case_dir, "ofx_%g_%d" % (level, seed))
            os.makedirs(run_dir, exist_ok=True)
            for old in os.listdir(run_dir):
                os.remove(os.path.join(run_dir, old))
            args = ["-p", plugin, "-c", "filter", "-d", "float",
                    "--format", "pfm", "--frames",
                    ",".join("%g" % t for t in grain["frames"]),
                    "--window", "0,0,%d,%d" % (WIDTH, HEIGHT),
                    "--report", "report.json", "-o", "out",
                    "-i", "Source=" + source]
            for name, value in dict(params, seed=seed).items():
                values = value if isinstance(value, list) else [value]
                args += ["-s", "%s=%s" % (name, ",".join(
                    v if isinstance(v, str) else repr(v) for v in values))]
            status = harness.run_command(
                command + args, os.path.join(run_dir, "hostdemo.log"),
                harness.HOSTDEMO_TIMEOUT, cwd=run_dir, env=env)
            report = os.path.join(run_dir, "report.json")
            outputs = {}
            if os.path.exists(report):
                with open(report) as f:
                    for render in json.load(f).get("renders", []):
                        output = render.get("output") or {}
                        if (render.get("render", {}).get("ok", True)
                                and output.get("files")):
                            outputs[float(render["time"])] = output
            for frame in grain["frames"]:
                output = outputs.get(float(frame))
                if status != 0 or output is None:
                    failures += 1
                    continue
                if tuple(output["bounds"]) != (0, 0, WIDTH, HEIGHT):
                    raise harness.CaseError(
                        "hostDemo rendered the bounds %r, not the project, "
                        "in %s" % (output["bounds"], run_dir))
                pixels = read_pfm(os.path.join(run_dir, output["files"][0]))
                renders[level, seed, frame] = pixels[..., :3]
    total = (len(grain["levels"]) * len(grain["seeds"])
             * len(grain["frames"]))
    if failures == total:
        return None
    if failures:
        raise harness.CaseError("hostDemo failed %d of %d renders, in %s"
                                % (failures, total, case_dir))
    return renders


def _statistics(renders, grain):
    """{(level, seed, frame, channel): grain_statistics()} of renders."""
    return {(level, seed, frame, c): grainstats.grain_statistics(
        pixels[..., i].astype(np.float64) - level, grain["lags"])
        for (level, seed, frame), pixels in renders.items()
        for i, c in enumerate(CHANNELS)}


def _pairs(renders, grain):
    """The correlations of the grain of two renders.

    Returns:
        {(level, seed, (frame a, frame b), channel):
        grainstats.pair_correlation()} for the "frame_pairs" at each seed,
        and {(level, (seed a, seed b), frame, channel): the same} for the
        "seed_pairs" at each frame.
    """
    def grain_of(level, seed, frame, i):
        return renders[level, seed, frame][..., i].astype(np.float64) - level
    result = {(level, seed, pair, c): grainstats.pair_correlation(
        grain_of(level, seed, pair[0], i), grain_of(level, seed, pair[1], i))
        for level in grain["levels"] for seed in grain["seeds"]
        for pair in grain["frame_pairs"] for i, c in enumerate(CHANNELS)}
    result.update({(level, pair, frame, c): grainstats.pair_correlation(
        grain_of(level, pair[0], frame, i), grain_of(level, pair[1], frame, i))
        for level in grain["levels"]
        for pair in tuple(grain["seed_pairs"]) + tuple(grain["seed_repeats"])
        for frame in grain["frames"] for i, c in enumerate(CHANNELS)})
    return result


def _statistic_names(grain):
    """The compared statistics of a case."""
    names = [s for check in grain["checks"] for s in CHECKS[check]]
    if grain["lags"]:
        names.append("lag")
    if grain["frame_pairs"] or grain["seed_pairs"]:
        names.append("pair")
    if grain["seed_repeats"]:
        names.append("repeat")
    return names


def compare(grain, nuke_renders, ofx_renders):
    """Compares the grain statistics of both sides.

    Each statistic, averaged over the seeds, may differ between the sides by
    its floor (grainstats.SPREAD_TOLERANCES, or grain["floors"]) plus its
    standard errors of the difference (from the spread of the seeds of each
    side, of the frames for the seed pairs): grainstats.compare() and
    compare_correlation(). A seed repeat must correlate at least
    grainstats.REPEAT on each side.
    A side with no grain (a flat output) matches only the other side with
    none and the same mean.

    Returns:
        (worst, where): the largest ratio of a difference to its allowed
        difference, and the worst difference of each statistic, its allowed
        difference and where it is.
    """
    names = _statistic_names(grain)
    tolerances = grainstats.SPREAD_TOLERANCES._replace(floors=dict(
        grainstats.SPREAD_TOLERANCES.floors, **grain["floors"]))
    compared = [k for k in names if k not in ("pair", "repeat")]
    ref, ours = (_statistics(nuke_renders, grain),
                 _statistics(ofx_renders, grain))
    worst = {k: (0., 0., 0., "nowhere") for k in names}

    def update(check, place):
        if check.ratio > worst[check.statistic][0] or (
                worst[check.statistic][3] == "nowhere"):
            worst[check.statistic] = (check.ratio, check.difference,
                                      check.bound, place)

    for level in grain["levels"]:
        for frame in grain["frames"]:
            for c in CHANNELS:
                place = "%s at level %g, frame %g" % (c, level, frame)
                r = [ref[level, s, frame, c] for s in grain["seeds"]]
                o = [ours[level, s, frame, c] for s in grain["seeds"]]
                checks = grainstats.compare(r, o, tolerances, compared)
                flat = [x["sigma"] < grainstats.FLAT for x in r + o]
                if all(flat):
                    place += " (flat)"
                elif any(flat):
                    place += ": one side has no grain"
                    # every statistic fails, the pairs and repeats too
                    checks += [grainstats.Check(k, None, None, None,
                                                math.inf, 0., math.inf,
                                                False)
                               for k in names if k not in compared]
                for check in checks:
                    update(check, place)
    if "pair" in names or "repeat" in names:
        ref_p, ours_p = (_pairs(nuke_renders, grain),
                         _pairs(ofx_renders, grain))
        repeats = set(tuple(p) for p in grain["seed_repeats"])
        groups = {}
        for key in ref_p:
            level, seed, pair, c = key
            if seed in repeats:  # a seed repeat, checked on each side
                for side, values in (("reference", ref_p), ("ours", ours_p)):
                    ratio = (max(0., 1. - values[key])
                             / (1. - grainstats.REPEAT))
                    if ratio > worst["repeat"][0] or (
                            worst["repeat"][3] == "nowhere"):
                        worst["repeat"] = (
                            ratio, values[key], grainstats.REPEAT,
                            "%s at level %g, seeds %r, frame %g: %s"
                            % (c, level, seed, pair, side))
                continue
            if isinstance(seed, tuple):  # a seed pair, over the frames
                group = (level, "seeds %r" % (seed,), c)
            else:  # a frame pair, over the seeds
                group = (level, "frames %r" % (pair,), c)
            groups.setdefault(group, []).append(key)
        for (level, what, c), keys in groups.items():
            update(grainstats.compare_correlation(
                "pair", [ref_p[k] for k in keys], [ours_p[k] for k in keys],
                tolerances),
                   "%s at level %g, %s: reference %.3f, ours %.3f"
                   % (c, level, what, np.mean([ref_p[k] for k in keys]),
                      np.mean([ours_p[k] for k in keys])))
    ratio = max(w[0] for w in worst.values())
    where = "; ".join(
        ("repeat: correlation %.3f (at least %.2f; %s)" if k == "repeat"
         else k + " %.3g (allowed %.3g; %s)") % w[1:]
        for k, w in worst.items())
    return ratio, where


def run_case(nuke, prefix, case, work):
    """Renders a "grain" case on both sides and compares the statistics.

    Returns:
        (worst, where), as compare(); for a "fails" case, 0 if both sides
        failed to render, else inf.

    Raises:
        GrainUnavailable: numpy or OpenImageIO is missing.
        harness.CaseError: a side could not be run.
    """
    if grainstats is None:
        raise GrainUnavailable("the grain cases need numpy, OpenImageIO and"
                               " SupportExt's parity/grainstats.py")
    grain = spec(case)
    case_dir = os.path.join(work, harness.case_slug(case))
    os.makedirs(case_dir, exist_ok=True)
    # the plug-in first, so that a missing plug-in skips before Nuke runs
    harness.describe(prefix, case["ofx"][0], work)
    ofx_renders = run_ofx(prefix, case, case_dir, grain)
    nuke_renders = run_nuke(nuke, case, case_dir, grain)
    if grain["fails"] or nuke_renders is None or ofx_renders is None:
        both = nuke_renders is None and ofx_renders is None
        where = ("the reference %s, the plug-in %s"
                 % ("failed" if nuke_renders is None else "rendered",
                    "failed" if ofx_renders is None else "rendered"))
        if grain["fails"] and both:
            return 0., where
        return math.inf, where
    worst, where = compare(grain, nuke_renders, ofx_renders)
    with open(os.path.join(case_dir, "statistics.txt"), "w") as f:
        f.write("%.3g of the allowed difference; %s\n" % (worst, where))
    return worst, where
