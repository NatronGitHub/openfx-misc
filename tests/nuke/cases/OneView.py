"""The compatibility cases of OneView (net.sf.openfx.oneViewPlugin)."""

from cases.common import VIEWS, VIEWS3, case, ofx_id

CASES = []

CASES += [
    # OneView: the view taken, in both output views.
    case("OneView defaults", ("OneView", {}),
         (ofx_id("oneViewPlugin"), {}), **VIEWS),
    case("OneView view right", ("OneView", {"view": "right"}),
         (ofx_id("oneViewPlugin"), {"view": 1}), **VIEWS),
]

CASES += [
    case("OneView 3 views, center", ("OneView", {"view": "center"}),
         (ofx_id("oneViewPlugin"), {"view": 2}), **VIEWS3),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "one param in common (view)"
