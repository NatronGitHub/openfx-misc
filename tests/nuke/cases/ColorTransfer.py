"""The compatibility cases of ColorTransfer (net.sf.openfx.ColorTransfer).

Measured black-box: each channel x of B (input 0) becomes
mean(A) + (x - mean(B)) * sd(A) / sd(B), per channel (rgba), with the mean
and the sample standard deviation (divided by N - 1) of B over its whole
image and of A (input 1) inside the ROI box (pixels x1 <= x < x2,
y1 <= y < y2): with B the ramp and A the hash image, a linear fit of each
output channel on B's channels has no residual, and its slope is the ratio
of the standard deviations (0.24133 for an ROI of 128 pixels, against
0.2405 with the population standard deviation).

Two things of the reference's scripting interface shape the cases:
- sample() on the node gives the statistics of the first channel that it
  is asked for to all the others (a red, then green sample gives green
  red's slope; the other channels are NaN or 0): the cases sample the
  image that a Write of all the channels renders, read back (_RENDER);
- a node made by nuke.nodes sets its ROI, on its first render, to the whole
  format of A (the menu's node starts with the middle half of the format):
  the cases set the ROI after a first sample.
"""

from cases.common import DOCUMENTED, case, cx, ofx_id

CASES = []

COLORTRANSFER = ofx_id("ColorTransfer")


def _render(roi):
    """The nuke_post of a case: sets the ROI (x1, y1, x2, y2) after the
    first render, and replaces n by the read-back of its Write."""
    return "\n".join([
        "import os, tempfile",
        "n.sample('rgba.red', 0.5, 0.5)",
        "n['ROI'].setValue(%r)" % (list(roi),),
        "_path = os.path.join(tempfile.mkdtemp(prefix='colortransfer'),"
        " 'out.exr')",
        "_w = nuke.nodes.Write(inputs=[n], file=_path, file_type='exr',"
        " channels='rgba')",
        "_w['datatype'].setValue('32 bit float')",
        "nuke.execute(_w, 0, 0)",
        "n = nuke.nodes.Read(file=_path)",
    ])


def _case(name, roi, b="ramp", a="hash", **kwargs):
    """A case: B and A are the images of the inputs, roi the region of
    interest of A in pixels (x1, y1, x2, y2)."""
    x1, y1, x2, y2 = roi
    return case(
        "ColorTransfer " + name, ("ColorTransfer", {}),
        (COLORTRANSFER, {"bottomLeft": [cx(x1), y1],
                         "size": [cx(x2 - x1), y2 - y1]}),
        nuke_inputs=[b, a], clips={"B": b, "A": a}, nuke_post=_render(roi),
        **kwargs)


CASES += [
    _case("ROI whole image", (0, 0, 32, 32)),
    _case("ROI 4,8-20,16", (4, 8, 20, 16)),
    _case("ROI 10,2-12,30, inputs swapped", (10, 2, 12, 30), b="hash",
          a="ramp"),
    # the alphas vary too: they are matched like the colours (the blues of
    # these images are constant, see the last case)
    _case("ROI 0,8-32,32, alphas", (0, 8, 32, 32), b="Ba", a="Aa",
          channels="rga"),
    # A constant channel of B (the alphas of 1): the reference divides by its
    # standard deviation of 0, and renders NaN in every pixel of that
    # channel; ours shifts it by mean(A) - mean(B), 1 - 1 here, so that the
    # alpha stays 1. A NaN output is a defect, not copied; no twin, since
    # every compared pixel is NaN on the reference side.
    _case("ROI whole image, constant alphas", (0, 0, 32, 32),
          channels="a", known=DOCUMENTED, twin=None),
]

# Parameter order (test_param_order.py): the reference's only knob is ROI.
PARAM_EXCLUDED = "one param in common (ROI)"
