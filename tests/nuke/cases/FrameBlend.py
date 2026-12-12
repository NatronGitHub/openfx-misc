"""The compatibility cases of FrameBlend (net.sf.openfx.FrameBlend)."""

from cases.common import TIME, case, ofx_id

CASES = []

CASES += [
    # FrameBlend's defaults: ours blends 6 frames (Frame Range -5 to 0, kept
    # by design, #624), the reference's 5, so the reference is set to ours
    case("FrameBlend defaults",
         ("FrameBlend", {"numframes": 6}), (ofx_id("FrameBlend"), {}),
         frames=[10], **TIME),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "frameRange": "startframe", "inputRange": "getinputrange"}
