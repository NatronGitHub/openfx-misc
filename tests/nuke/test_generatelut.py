"""GenerateLUT's LUT files, applied by the reference host.

The reference host's own GenerateLUT can't run in the Non-Commercial
session of the tests, so the test checks what matters to a user: that the
file that GenerateLUT writes, from the reference's CMSTestPattern run
through a colour correction, reproduces that correction when the
reference host applies it. For each correction (TRANSFORMS) and each file
format (FORMATS):

1. the reference renders its CMSTestPattern of cube size CUBE through the
   correction; the colour of each patch, sampled at its centre, makes the
   PFM image that GenerateLUT reads (7x7 patches, as the pattern has them);
2. GenerateLUT, on hostDemo, writes the LUT file from that image (its
   Generate button);
3. the reference applies the file with its OCIOFileTransform to a test
   image of colours inside the cube (TEST_IMAGE), and its result must be
   that of the correction itself, within the tolerance of the correction:
   1e-5 for a correction that is linear in each cell of the cube, where
   the trilinear interpolation of the LUT is exact, larger for a curve.

No twin, no expected failure: GenerateLUT has no known difference.
"""

import json
import os
import typing

import pytest

import harness

PLUGIN = "net.sf.openfx.GenerateLUT"
CUBE = 9
PATCH = 7
FORMATS = ("cube", "csp")
SIZE = 16  # the test image, SIZE x SIZE pixels

# name: (node class, knobs, tolerance)
TRANSFORMS = {
    # an affine map in each channel: exact (without the black clamp, which
    # bends it at 0)
    "grade": ("Grade", {"multiply": [1.2, 0.9, 0.7, 1.],
                        "add": [0.05, -0.02, 0.1, 0.],
                        "black_clamp": False}, 1e-5),
    # a 3x3 matrix, which mixes the channels: exact
    "saturation": ("Saturation", {"saturation": 0.4}, 1e-5),
    # a curve, x^(1/0.6): the linear interpolation between 9 nodes is off by
    # up to 0.0058
    "gamma": ("Grade", {"gamma": 0.6}, 0.01),
}

# The colours of the test image, inside the cube: r along x, g along y, b
# along the diagonal.
TEST_IMAGE = ("(x + 0.5) / %d" % SIZE, "(y + 0.5) / %d" % SIZE,
              "fmod(x + y, %d) / %d" % (SIZE, SIZE - 1), "1")

_SCRIPT = """import json
import nuke
nuke.addFormat("%(size)d %(size)d 1 gl")
nuke.root()["format"].setValue("gl")
def corrected(node):
    t = nuke.nodes.%(cls)s(inputs=[node])
    for k, v in %(knobs)r.items():
        t[k].setValue(v)
    return t
pattern = corrected(nuke.nodes.CMSTestPattern(cube_size=%(cube)d))
test = nuke.nodes.Expression(inputs=[nuke.nodes.Constant(format="gl")],
                             expr0=%(e0)r, expr1=%(e1)r, expr2=%(e2)r,
                             expr3=%(e3)r)
expected = corrected(test)
lut = nuke.nodes.OCIOFileTransform(inputs=[test], file=%(lut)r)
chans = ("rgba.red", "rgba.green", "rgba.blue")
res = {}
if %(stage)r == "pattern":
    res["patches"] = [[pattern.sample(c, x + 0.5, y + 0.5) for c in chans]
                      for x, y in %(centres)r]
else:
    pixels = [(x, y) for y in range(%(size)d) for x in range(%(size)d)]
    res["expected"] = [[expected.sample(c, x + 0.5, y + 0.5) for c in chans]
                       for x, y in pixels]
    res["lut"] = [[lut.sample(c, x + 0.5, y + 0.5) for c in chans]
                  for x, y in pixels]
    res["error"] = lut.hasError()
with open(%(result)r, "w") as f:
    json.dump(res, f)
"""


def _layout() -> tuple[int, int]:
    """Returns the patches per row and the rows of the pattern of CUBE."""
    columns = 1
    while columns * columns < CUBE ** 3:
        columns += 1
    return columns, -(-CUBE ** 3 // columns)


def _nuke(renderer: typing.Any, work: str, stage: str, transform: str,
          lut: str = "") -> dict:
    """Runs a stage of the reference's script.

    Args:
        renderer: the session's renderer fixture (its nuke and prefix).
        work: the directory of the script, its log and its result.
        stage: "pattern" samples the corrected pattern at the patch
            centres; "apply" renders the test image through the correction
            and through OCIOFileTransform of lut.
        transform: the correction, a key of TRANSFORMS.
        lut: the LUT file, for the "apply" stage.

    Returns:
        The script's result: "patches" (the RGB of each patch, in entry
        order) for "pattern"; "expected", "lut" (the RGB of each pixel of
        the test image) and "error" (whether OCIOFileTransform failed) for
        "apply".

    Raises:
        harness.CaseError: the reference host failed or wrote no result.
    """
    cls, knobs, _ = TRANSFORMS[transform]
    columns, _ = _layout()
    centres = [((i % columns) * PATCH + PATCH // 2,
                (i // columns) * PATCH + PATCH // 2)
               for i in range(CUBE ** 3)]
    result = os.path.join(work, stage + ".json")
    script = os.path.join(work, stage + ".py")
    e0, e1, e2, e3 = TEST_IMAGE
    with open(script, "w") as f:
        f.write(_SCRIPT % dict(size=SIZE, cls=cls, knobs=knobs, cube=CUBE,
                               e0=e0, e1=e1, e2=e2, e3=e3, lut=lut,
                               stage=stage, centres=centres, result=result))
    command, kwargs = harness.nuke_command(renderer.nuke, [cls], work, script)
    status = harness.run_command(command, script[:-3] + ".log",
                                 harness.NUKE_TIMEOUT, cwd=work, **kwargs)
    if status != 0 or not os.path.exists(result):
        raise harness.CaseError("Nuke failed (exit status %d), see %s.log"
                                % (status, script[:-3]))
    with open(result) as f:
        return json.load(f)


def _generate(renderer: typing.Any, work: str, patches: list,
              fmt: str) -> str:
    """Writes the LUT file of the patches with GenerateLUT on hostDemo.

    Skips the test when the prefix has no GenerateLUT.

    Args:
        renderer: the session's renderer fixture (its prefix).
        work: the directory of the pattern image, the LUT and the log.
        patches: the RGB of each patch, in entry order (red fastest).
        fmt: the file format, "cube" or "csp" (the file's extension).

    Returns:
        The path of the LUT file.

    Raises:
        harness.CaseError: hostDemo failed or wrote no file.
    """
    columns, rows = _layout()

    def pixel(x: int, y: int) -> tuple:
        i = (y // PATCH) * columns + x // PATCH
        return tuple(patches[i]) + (1.,) if i < CUBE ** 3 else (0., 0., 0., 1.)

    pixels = [[pixel(x, y) for x in range(columns * PATCH)]
              for y in range(rows * PATCH)]
    harness.write_pfm(os.path.join(work, "pattern.pfm"), pixels, 3)
    lut = os.path.join(work, "lut." + fmt)
    try:
        harness.describe(renderer.prefix, PLUGIN, work)
    except harness.PluginMissing as ex:
        pytest.skip(str(ex))
    command, env = harness.hostdemo_command(renderer.prefix, PLUGIN)
    command += ["-p", PLUGIN, "-c", "filter", "-d", "float", "--frames", "0",
                "--report", "report.json", "-o", "out",
                "-i", "Source=file:pattern.pfm",
                "-s", "file=" + lut, "-s", "generate"]
    status = harness.run_command(command, os.path.join(work, "hostdemo.log"),
                                 120, cwd=work, env=env)
    if status != 0 or not os.path.exists(lut):
        raise harness.CaseError("hostDemo wrote no LUT (exit status %d), see %s"
                                % (status, work))
    return lut


@pytest.mark.nuke
@pytest.mark.parametrize("fmt", FORMATS)
@pytest.mark.parametrize("transform", sorted(TRANSFORMS))
def test_lut_reproduces_correction(transform: str, fmt: str,
                                   renderer: typing.Any) -> None:
    """The reference's OCIOFileTransform of our LUT gives the correction."""
    work = os.path.join(renderer.work, "generatelut_%s_%s" % (transform, fmt))
    os.makedirs(work, exist_ok=True)
    patches = _nuke(renderer, work, "pattern", transform)["patches"]
    lut = _generate(renderer, work, patches, fmt)
    res = _nuke(renderer, work, "apply", transform, lut)
    assert not res["error"], ("the reference's OCIOFileTransform refused %s"
                              % lut)
    worst = max(abs(a - b) for p, q in zip(res["expected"], res["lut"])
                for a, b in zip(p, q))
    assert worst <= TRANSFORMS[transform][2], "largest difference %g" % worst

