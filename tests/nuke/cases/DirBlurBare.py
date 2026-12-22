"""The compatibility cases of DirBlurBare (net.sf.openfx.DirBlurBare)."""

from cases.common import (DB_C, DB_DEFPOS, DB_LIN, DB_RAD, DOCUMENTED,
    PARAM_DIRBLUR_NAMES, db, db_rod, quality_twin, twin, value_twin)

CASES = []

CASES += [
    # the defaults (Quality 1: as DirBlur), the probe case of
    # test_param_ranges (its other cases are known differences or few
    # samples)
    db("defaults", {}, input="hash_holdout", node="DirBlur", **DB_DEFPOS),
    # DirBlurBare: Quality divides Length (Linear, Zoom) and the
    # centre (Zoom, Radial), at full resolution
    db("zoom, length 13, Quality 2.7",
        dict(DB_C, BlurLength=13, Quality=2.7), node="DirBlur"),
    db("radial, length 20, Quality 2",
        dict(DB_RAD, BlurLength=20, BlurCenter=[21, 41], Quality=2),
        node="DirBlur"),
    db("linear, UseTarget, Target on Center, samples 4, Quality 2, "
        "PixelAspect 2",
        dict(DB_LIN, UseTarget=True, BlurCenter=[5, 25], target=[5, 25],
             Samples=4, Quality=2, PixelAspect=2), input="hash_alpha_ramp",
        node="DirBlur"),
    db("linear, Quality 2, samples 2",
        dict(DB_LIN, BlurAngle=30, Quality=2, Samples=2), node="DirBlur"),
    db_rod("zoom, centre 100,80, length 10, Quality 2",
            {"BlurLength": 10, "BlurCenter": [100, 80], "Quality": 2},
            node="DirBlur"),
    db_rod("radial, Quality 3.5",
            dict(DB_RAD, BlurCenter=[16, 16], Quality=3.5), node="DirBlur"),
    db_rod("linear, length 100, Quality 2",
            dict(DB_LIN, BlurLength=100, Quality=2), node="DirBlur"),
    db_rod("zoom, length -10, centre 100,80, Quality 2",
            {"BlurLength": -10, "BlurCenter": [100, 80], "Quality": 2},
            node="DirBlur"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # The notes are in cases/DirBlur.py, next to the same cases of
        # DirBlurWrapper: Linear with Use Target and the Target on the Center
        # (no direction), the shift of the blur's centre at a Quality other
        # than 1 (the note that gives DirBlurBare's values; the half-pixel
        # shift of an even Quality is the wrapper's, not DirBlurBare's),
        # the Radial region at Quality 3.5, and the Zoom region with a
        # negative Length
        ("DirBlur linear, UseTarget, Target on Center, samples 4, Quality 2, "
         "PixelAspect 2",
         twin(1002, 0.97)),
        ("DirBlur zoom, length 13, Quality 2.7", quality_twin(0.25, 0.003)),
        ("DirBlur radial, length 20, Quality 2", quality_twin(0.077, 0.0054)),
        ("DirBlur radial, Quality 3.5, RoD", value_twin(1.1)),
        ("DirBlur zoom, length -10, centre 100,80, Quality 2, RoD",
         value_twin(3.1))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = PARAM_DIRBLUR_NAMES
