"""The compatibility cases of FrameHold (net.sf.openfx.FrameHold)."""

from cases.common import DOCUMENTED, TIME, case, ofx_id, retime_post

CASES = []

# FrameHold holds First Frame, or with an Increment, the latest First Frame
# plus a multiple of Increment that is not after the frame. The Mode (#598)
# says how First Frame and Increment are used: Whole frames (the default)
# truncates them toward zero, Fractional time uses them as they are. The
# source times stay within the input range (0-25 in hostDemo). In
# `nuke -t`, a FrameHold sampled at the current frame returns its input
# unchanged, so every case samples it through a Retime (WHOLE: speed 1).
FRAMEHOLD = ofx_id("FrameHold")

WHOLE = dict(TIME, nuke_post=retime_post(1))

FRACTIONAL = {"rounding_mode": "Fractional time"}

OFX_FRACTIONAL = {"roundingMode": "Fractional Time"}

CASES += [
    case("FrameHold defaults", ("FrameHold", {}), (FRAMEHOLD, {}),
         frames=[0, 3, 10], **WHOLE),
    case("FrameHold 5, increment 3",
         ("FrameHold", {"firstFrame": 5, "increment": 3}),
         (FRAMEHOLD, {"firstFrame": 5, "increment": 3}),
         frames=[5, 7, 8, 12, 25], **WHOLE),
    # Whole frames: 5.75 and 2.5 are used as 5 and 2.
    case("FrameHold 5.75, increment 2.5, whole frames",
         ("FrameHold", {"firstFrame": 5.75, "increment": 2.5}),
         (FRAMEHOLD, {"firstFrame": 5.75, "increment": 2.5}),
         frames=[5, 6, 7, 12, 25], **WHOLE),
    case("FrameHold 5.75, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=5.75)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=5.75)),
         frames=[0, 10], **WHOLE),
    case("FrameHold 1.25, increment 2.75, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=1.25, increment=2.75)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=1.25, increment=2.75)),
         frames=[2, 4, 9, 12, 25], **WHOLE),
    # Whole frames truncates toward zero: First Frame -0.5 is used as 0
    # (frames 4, 4; flooring it to -1 would give 3, 5), and Increment 0.5
    # as 0 (First Frame is held at every frame).
    case("FrameHold -0.5, increment 2, whole frames",
         ("FrameHold", {"firstFrame": -0.5, "increment": 2}),
         (FRAMEHOLD, {"firstFrame": -0.5, "increment": 2}),
         frames=[4, 5], **WHOLE),
    case("FrameHold 1, increment 0.5, whole frames",
         ("FrameHold", {"firstFrame": 1, "increment": 0.5}),
         (FRAMEHOLD, {"firstFrame": 1, "increment": 0.5}),
         frames=[3, 7], **WHOLE),
    # Fractional time at exact multiples of Increment: 0.1 + 0.1 * 19 is
    # frame 2, although (2 - 0.1) / 0.1 is just below 19 in floating point
    # (DOCUMENTED, with its bound twin).
    case("FrameHold 0.1, increment 0.1, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=0.1, increment=0.1)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=0.1, increment=0.1)),
         frames=[2, 3, 17], **WHOLE),
    # Fractional output times (motion blur, a retime downstream): a Retime
    # with the None filter samples the node at frame * speed.
    # At 9.75, the time is used as it is (frame 5), not rounded (frame 10).
    case("FrameHold 5.5, increment 5 at fractional times, whole frames",
         ("FrameHold", {"firstFrame": 5.5, "increment": 5}),
         (FRAMEHOLD, {"firstFrame": 5.5, "increment": 5}),
         nuke_post=retime_post(0.25), frames=[39, 41, 42, 43],
         ofx_times=[9.75, 10.25, 10.5, 10.75], **TIME),
    case("FrameHold 5.5, increment 5 at fractional times, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=5.5, increment=5)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=5.5, increment=5)),
         nuke_post=retime_post(0.25), frames=[41, 42, 43],
         ofx_times=[10.25, 10.5, 10.75], **TIME),
]

KNOWN = {
    DOCUMENTED: [
        # Fractional time, First Frame 0.1 and Increment 0.1: at frames 2, 3
        # and 17 the reference holds 1.9, 2.9 and 16.9, one Increment early
        # (likewise First Frame 0 and Increment 1.1 at frame 33 hold 31.9,
        # and First Frame 0.5 and Increment 1.1 at frames 17 and 28 hold
        # 15.9 and 26.9). These frames are First Frame plus a whole multiple
        # of Increment, so by the rule of the node (the latest multiple that
        # is not after the frame) they hold themselves, as they do with
        # whole values. In floating point, the quotient (frame - First
        # Frame) / Increment is just below a whole number at these frames;
        # ours adds a small relative epsilon before the floor and holds 2,
        # 3 and 17. Every pixel differs, by the
        # Increment (0.1): the twin bounds the difference at 0.11.
        ("FrameHold 0.1, increment 0.1, fractional time",
         {"tolerance": 0.11})],
}
