"""The compatibility cases of JoinViews (net.sf.openfx.joinViewsPlugin)."""

from cases.common import VIEWS, VIEWS3, case, ofx_id

CASES = []

CASES += [
    # PFM inputs are the same in both views.
    case("JoinViews", ("JoinViews", {}), (ofx_id("joinViewsPlugin"), {}),
         nuke_inputs=["keymix_A", "keymix_B"],
         clips={"Left": "keymix_A", "Right": "keymix_B"},
         **dict(VIEWS, input=None)),
]

CASES += [
    # JoinViews: the reference has one input per view; ours gives its Right
    # input to every view but the first.
    case("JoinViews 3 views", ("JoinViews", {}),
         (ofx_id("joinViewsPlugin"), {}),
         nuke_inputs=["keymix_A", "keymix_B", "keymix_B"],
         clips={"Left": "keymix_A", "Right": "keymix_B"},
         **dict(VIEWS3, input=None)),
]
