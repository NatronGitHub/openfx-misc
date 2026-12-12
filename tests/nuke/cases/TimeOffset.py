"""The compatibility cases of TimeOffset (net.sf.openfx.timeOffset)."""

from cases.common import TIME, case, ofx_id, retime_post

CASES = []

CASES += [
    case("TimeOffset 5", ("TimeOffset", {"time_offset": 5}),
         (ofx_id("timeOffset"), {"timeOffset": 5}),
         frames=[0, 3, 10, 25], **TIME),
    # A fractional offset: Whole Frames (the default) truncates it toward
    # zero; Fractional Time uses it (the frame range uses the truncated one).
    case("TimeOffset 5.5, whole frames", ("TimeOffset", {"time_offset": 5.5}),
         (ofx_id("timeOffset"), {"timeOffset": 5.5}),
         frames=[0, 3, 10, 25], **TIME),
    case("TimeOffset -5.5, fractional time",
         ("TimeOffset", {"time_offset": -5.5,
                         "rounding_mode": "Fractional time"}),
         (ofx_id("timeOffset"), {"timeOffset": -5.5,
                                 "roundingMode": "Fractional Time"}),
         frames=[0, 3, 10, 19], **TIME),
    # Fractional output times (motion blur, a retime downstream): a Retime
    # with the None filter samples the node at frame * speed.
    case("TimeOffset 5 at fractional times, whole frames",
         ("TimeOffset", {"time_offset": 5}),
         (ofx_id("timeOffset"), {"timeOffset": 5}),
         nuke_post=retime_post(0.25),
         frames=[41, 42, 43], ofx_times=[10.25, 10.5, 10.75],
         **TIME),
    case("TimeOffset 5.5 at fractional times, whole frames",
         ("TimeOffset", {"time_offset": 5.5}),
         (ofx_id("timeOffset"), {"timeOffset": 5.5}),
         nuke_post=retime_post(0.5),
         frames=[21, 23], ofx_times=[10.5, 11.5], **TIME),
    case("TimeOffset 5.5 at fractional times, fractional time",
         ("TimeOffset", {"time_offset": 5.5,
                         "rounding_mode": "Fractional time"}),
         (ofx_id("timeOffset"), {"timeOffset": 5.5,
                                 "roundingMode": "Fractional Time"}),
         nuke_post=retime_post(0.5),
         frames=[21, 23], ofx_times=[10.5, 11.5], **TIME),
    case("TimeOffset 5, reverse input",
         ("TimeOffset", {"time_offset": 5, "reverse_input": True}),
         (ofx_id("timeOffset"), {"timeOffset": 5, "reverseInput": 1}),
         frames=[0, 4, 10, 17, 25], **TIME),
]
