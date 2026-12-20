"""The compatibility cases of ConvolveCImg (net.sf.cimg.CImgConvolve)."""

from cases.common import CIMG, DOCUMENTED, case, twin

CASES = []

CASES += [
    case("Convolve2 3x3 kernel, edges", ("Convolve2", {}),
         (CIMG + "CImgConvolve", {}), nuke_inputs=["ramp", "kernel"],
         clips={"Source": "ramp", "Filter": "kernel"}, channels="rgba",
         tolerance=1e-3),
    case("Convolve2 3x3 kernel (ConvolveCImg)", ("Convolve2", {}),
         (CIMG + "CImgConvolve", {}), nuke_inputs=["ramp", "kernel"],
         clips={"Source": "ramp", "Filter": "kernel"}, channels="rgba",
         region=(2, 2, 30, 30), tolerance=1e-3),
    # The reference's default filter channel is rgba.alpha: a single kernel
    # for all channels, as ConvolveCImg's default Filter Channel (Alpha).
    case("Convolve2 coloured kernel (Filter Channel Alpha by default)",
         ("Convolve2", {}), (CIMG + "CImgConvolve", {}),
         nuke_inputs=["checker", "kernel_rgb"],
         clips={"Source": "checker", "Filter": "kernel_rgb"},
         channels="rgba",
         region=(2, 2, 30, 30), tolerance=1e-3),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Edges: the reference host repeats the edge pixels of the input
        # outside its bounding box, ours filters them against black (#318):
        # the note is in cases/Transform.py
        ("Convolve2 3x3 kernel, edges", twin(126, 1.9))],
}
