"""The compatibility cases of FrameRange (net.sf.openfx.FrameRange)."""

from cases.common import TIME, case, ofx_id, twin

CASES = []

CASES += [
    # FrameHold is not compared: in `nuke -t`, sampling FrameHold returns
    # its input unchanged, so the reference cannot be rendered.
    case("FrameRange 10-20", ("FrameRange", {"first_frame": 10,
                                             "last_frame": 20}),
         (ofx_id("FrameRange"), {"frameRange": [10, 20]}),
         frames=[5, 15, 25], **dict(
             TIME, known=318, twin=twin(2069, 26.0))),
    case("FrameRange 10-20, before/after Original",
         ("FrameRange", {"first_frame": 10, "last_frame": 20}),
         (ofx_id("FrameRange"), {"frameRange": [10, 20],
                                 "before": "Original",
                                 "after": "Original"}),
         frames=[5, 15, 25], **TIME),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"frameRange": "first_frame"}
