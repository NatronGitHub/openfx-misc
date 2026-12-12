"""The compatibility cases of SideBySide (net.sf.openfx.sideBySidePlugin)."""

from cases.common import VIEWS, VIEWS3, case, ofx_id, sized

CASES = []

CASES += [
    # SideBySide: the inputs have different sizes (Nuke WIDTH x HEIGHT,
    # hostDemo the PAL project), so the second view starts at a different
    # x: the compared WIDTH x HEIGHT region shows View 1 (on the left), or
    # View 2 (at the bottom) when vertical.
    case("SideBySide defaults", ("SideBySide", {}),
         (ofx_id("sideBySidePlugin"), {}), **VIEWS),
    case("SideBySide view1 right view2 left",
         ("SideBySide", {"view1": "right", "view2": "left"}),
         (ofx_id("sideBySidePlugin"), {"view1": 1, "view2": 0}), **VIEWS),
    # The reference's swap button can't be pressed in `nuke -t` (execute()
    # does nothing there): its side sets the swapped views instead.
    case("SideBySide swap",
         ("SideBySide", {"view1": "right", "view2": "left"}),
         (ofx_id("sideBySidePlugin"), {"swap": None}), **VIEWS),
    case("SideBySide vertical view2 at the bottom",
         ("SideBySide", {"vertical": True, "view1": "left",
                         "view2": "right"}),
         (ofx_id("sideBySidePlugin"), {"vertical": 1}), **VIEWS),
]

CASES += [
    case("SideBySide 3 views, center right",
         ("SideBySide", {"view1": "center", "view2": "right"}),
         (ofx_id("sideBySidePlugin"), {"view1": 2, "view2": 1}),
         **VIEWS3),
    case("SideBySide 3 views, vertical, left center",
         ("SideBySide", {"vertical": True, "view1": "left",
                         "view2": "center"}),
         (ofx_id("sideBySidePlugin"), {"vertical": 1, "view1": 0,
                                       "view2": 2}),
         **VIEWS3),
]

CASES +=       sized("SideBySide sizes, center right",
             ("SideBySide", {"view1": "center", "view2": "right"}),
             (ofx_id("sideBySidePlugin"), {"view1": 2, "view2": 1}),
             (0, 0, 30, 16)) +       sized("SideBySide sizes, right center",
             ("SideBySide", {"view1": "right", "view2": "center"}),
             (ofx_id("sideBySidePlugin"), {"view1": 1, "view2": 2}),
             (0, 0, 60, 16)) +       sized("SideBySide sizes, vertical, center right",
             ("SideBySide", {"vertical": True, "view1": "center",
                             "view2": "right"}),
             (ofx_id("sideBySidePlugin"), {"vertical": 1, "view1": 2,
                                           "view2": 1}),
             [(0, 0, 15, 24), (0, 25, 15, 32)]) +       sized("SideBySide sizes, vertical, right center",
             ("SideBySide", {"vertical": True, "view1": "right",
                             "view2": "center"}),
             (ofx_id("sideBySidePlugin"), {"vertical": 1, "view1": 1,
                                           "view2": 2}),
             [(0, 0, 15, 16), (0, 17, 45, 41)])
