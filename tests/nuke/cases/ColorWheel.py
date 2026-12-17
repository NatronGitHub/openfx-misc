"""The compatibility cases of ColorWheel (net.sf.openfx.ColorWheel)."""

from cases.common import GEN, PARAM_AREA, case, cx, ofx_id

CASES = []

# ColorWheel's area (#287), the reference node's and ours: fill format off
# and an area, Extent = Size with the same rectangle (canonical in x).
_COLORWHEEL_AREA = (
    ("ColorWheel", {"fillFormat": False, "area": [100, 100, 600, 476]}),
    (ofx_id("ColorWheel"), {"extent": "Size", "bottomLeft": [cx(100), 100],
                            "size": [cx(500), 376]}))

CASES += [
    # Inside the disc. With the knob defaults, both gammas are 0.45.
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
    # (black outside the area).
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

# Parameter order (test_param_order.py).
PARAM_NAMES = PARAM_AREA
