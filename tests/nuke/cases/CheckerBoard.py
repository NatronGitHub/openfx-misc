"""The compatibility cases of CheckerBoard (net.sf.openfx.CheckerBoardPlugin)."""

from cases.common import case, ofx_id

CASES = []

# CheckerBoard: every pixel around the centre and in the bottom-left
# corner (lines are thinner than the 8-pixel steps). Both box sizes are
# in square pixels (divided by the PAR in x).
CHECKER_REGIONS = {"centre": (328, 256, 392, 320), "corner": (0, 0, 64, 64)}

for _where, _region in sorted(CHECKER_REGIONS.items()):
    CASES += [
        case("CheckerBoard defaults, %s" % _where, ("CheckerBoard2", {}),
             (ofx_id("CheckerBoardPlugin"), {}), region=_region,
             channels="rgba"),
        case("CheckerBoard centerline 1, %s" % _where,
             ("CheckerBoard2", {"centerlinewidth": 1}),
             (ofx_id("CheckerBoardPlugin"), {"centerlineWidth": 1}),
             region=_region, channels="rgba"),
        case("CheckerBoard box 10, no centerline, four colours, %s" % _where,
             ("CheckerBoard2", {"boxsize": 10, "centerlinewidth": 0,
                                "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                                "color2": [0, 0, 1, 1],
                                "color3": [1, 1, 0, 1]}),
             (ofx_id("CheckerBoardPlugin"), {
                 "boxSize": [10, 10], "centerlineWidth": 0,
                 "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                 "color2": [0, 0, 1, 1], "color3": [1, 1, 0, 1]}),
             region=_region, channels="rgba"),
    ]
    CASES += [
        # The boxes (45x48 pixels) tile each half of the frame an even
        # number of times, so a grid from the bottom-left corner is the same
        # as from the centre.
        case("CheckerBoard box 48, four colours, grid origin %s, %s"
             % (_origin_name, _where),
             ("CheckerBoard2", {"boxsize": 48, "centerlinewidth": 0,
                                "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                                "color2": [0, 0, 1, 1],
                                "color3": [1, 1, 0, 1]}),
             (ofx_id("CheckerBoardPlugin"), {
                 "boxSize": [48, 48], "centerlineWidth": 0,
                 "gridOrigin": _origin,
                 "color0": [1, 0, 0, 1], "color1": [0, 1, 0, 1],
                 "color2": [0, 0, 1, 1], "color3": [1, 1, 0, 1]}),
             region=_region, channels="rgba")
        for _origin, _origin_name in ((0, "centre"), (1, "bottom left"))
    ]

# The probe case of Line Width, Line Color and Box Size (test_param_ranges):
# a line of 2 pixels at the box edges of the corner (x = 0 and y = 48),
# where the centerline is not.
CASES += [
    case("CheckerBoard line width 2, corner",
         ("CheckerBoard2", {"linewidth": 2}),
         (ofx_id("CheckerBoardPlugin"), {"lineWidth": 2}),
         region=CHECKER_REGIONS["corner"], channels="rgba"),
]
