"""The compatibility cases of FrameRange (net.sf.openfx.FrameRange)."""

from cases.common import TIME, case, ofx_id, twin

CASES = []

CASES += [
    # Outside the range (frames 5 and 25), the reference passes the input
    # through, as if Before and After were Original; ours renders black,
    # its default Before and After (the plug-in description: "By default
    # (Before and After: Black), frames outside the range render black"),
    # which Natron 2.5.0 shipped: a new default would change the saved
    # projects that rely on it, so it is a difference kept by design, and
    # Before/After Original matches (the next case). The frame input's
    # values are the frame number: frames 5 and 25 differ on all their
    # 1024 pixels, by 5 and 25, and frame 15 matches; the twin allows
    # exactly those pixels, with no margin (README.md), each within 26.
    case("FrameRange 10-20", ("FrameRange", {"first_frame": 10,
                                             "last_frame": 20}),
         (ofx_id("FrameRange"), {"frameRange": [10, 20]}),
         frames=[5, 15, 25], **dict(
             TIME, known=318, twin=twin(2048, 26.0))),
    case("FrameRange 10-20, before/after Original",
         ("FrameRange", {"first_frame": 10, "last_frame": 20}),
         (ofx_id("FrameRange"), {"frameRange": [10, 20],
                                 "before": "Original",
                                 "after": "Original"}),
         frames=[5, 15, 25], **TIME),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"frameRange": "first_frame"}
