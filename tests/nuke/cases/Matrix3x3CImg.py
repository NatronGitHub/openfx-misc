"""The compatibility cases of Matrix3x3CImg (eu.cimg.CImgMatrix3x3)."""

from cases.common import MASKED, Script, case

CASES = []

CASES += [
    case("Matrix defaults (MatrixCImg 3x3)", ("Matrix", {}),
         ("eu.cimg.CImgMatrix3x3", {}), input="ramp", channels="rgba"),
    # The first matrix row of the reference is MatrixCImg's matrix3x.
    case("Matrix element 0 = 1 (matrix31)",
         ("Matrix", {"matrix": Script("{1 0 0} {0 0 0} {0 0 0}")}),
         ("eu.cimg.CImgMatrix3x3", {"matrix31": 1}), input="impulse",
         channels="rgba"),
    case("Matrix Laplacian, normalize off",
         ("Matrix", {"matrix": Script("{0 -1 0} {-1 4 -1} {0 -1 0}")}),
         ("eu.cimg.CImgMatrix3x3", {"matrix12": -1, "matrix21": -1,
                                    "matrix22": 4, "matrix23": -1,
                                    "matrix32": -1}),
         input="ramp", channels="rgba", tolerance=1e-4),
    # the weight mask x Mix is clamped to [0, 1] (#557)
    case("Matrix Laplacian, normalize off, mask -0.5 to 1.5",
         ("Matrix", dict(MASKED,
                         matrix=Script("{0 -1 0} {-1 4 -1} {0 -1 0}"))),
         ("eu.cimg.CImgMatrix3x3", {"matrix12": -1, "matrix21": -1,
                                    "matrix22": 4, "matrix23": -1,
                                    "matrix32": -1}),
         nuke_inputs=["checker", "mask_beyond"],
         clips={"Source": "checker", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "matrix%d%d" % (_i, _j): "matrix"
    for _i in range(1, 4) for _j in range(1, 4)}
