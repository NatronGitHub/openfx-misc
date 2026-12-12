"""The compatibility cases of ColorWheel (net.sf.openfx.ColorWheel)."""

from cases.common import DOCUMENTED, GEN, PARAM_AREA, case, cx, ofx_id, twin

CASES = []

# ColorWheel's area (#287), the reference node's and ours: fill format off
# and an area, Extent = Size with the same rectangle (canonical in x).
_COLORWHEEL_AREA = (
    ("ColorWheel", {"fillFormat": False, "area": [100, 100, 600, 476]}),
    (ofx_id("ColorWheel"), {"extent": "Size", "bottomLeft": [cx(100), 100],
                            "size": [cx(500), 376]}))

CASES += [
    # Inside the disc (its anti-aliased edge differs, see the whole disc
    # cases). With the knob defaults, both gammas are 0.45.
    case("ColorWheel defaults", ("ColorWheel", {}),
         (ofx_id("ColorWheel"), {}),
         **dict(GEN, region=(232, 160, 488, 416, 8), tolerance=5e-3)),
    # Inside the disc too.
    case("ColorWheel gamma 1", ("ColorWheel", {"gamma": 1.}),
         (ofx_id("ColorWheel"), {"gamma": 1.}),
         **dict(GEN, region=(232, 160, 488, 416, 8), tolerance=5e-3)),
    # Inside the disc too.
    case("ColorWheel gamma 0.45", ("ColorWheel", {"gamma": .45}),
         (ofx_id("ColorWheel"), {"gamma": .45}),
         **dict(GEN, region=(232, 160, 488, 416, 8), tolerance=5e-3)),
    case("ColorWheel defaults, whole disc", ("ColorWheel", {}),
         (ofx_id("ColorWheel"), {}), **dict(GEN, tolerance=5e-3)),
    case("ColorWheel gamma 1, whole disc", ("ColorWheel", {"gamma": 1.}),
         (ofx_id("ColorWheel"), {"gamma": 1.}), **dict(GEN, tolerance=5e-3)),
    # The area (_COLORWHEEL_AREA): inside the disc, then the whole project
    # (black outside the area; the disc edge differs, as in the whole disc
    # cases).
    case("ColorWheel area 100,100-600,476",
         *_COLORWHEEL_AREA,
         **dict(GEN, region=(248, 192, 448, 384, 8), tolerance=5e-3)),
] +     [
    case("ColorWheel area 100,100-600,476, outside %s" % _where,
         *_COLORWHEEL_AREA,
         **dict(GEN, region=_region, tolerance=1e-6))
    for _where, _region in (("left", (0, 0, 96, 576, 8)),
                            ("above", (0, 480, 720, 576, 8)))
] + [
    case("ColorWheel area 100,100-600,476, whole project",
         *_COLORWHEEL_AREA,
         **dict(GEN, tolerance=5e-3)),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # ColorWheel: the disc's edge. Ours anti-aliases it (#318); 38 of
        # the 6480 compared pixels (one in 8x8 of the project), all on the
        # edge, differ by up to 0.16, where the reference is darker or black
        # (e.g. at 224,536: 0 for the reference, an alpha of 0.16 for ours).
        # Inside the disc both match ("ColorWheel defaults", "ColorWheel
        # area 100,100-600,476").
        ("ColorWheel defaults, whole disc", twin(40, 0.17)),
        ("ColorWheel gamma 1, whole disc", twin(40, 0.17)),
        ("ColorWheel area 100,100-600,476, whole project", twin(21, 0.18))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = PARAM_AREA
