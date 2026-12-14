"""The compatibility cases of FrameHold (net.sf.openfx.FrameHold)."""

from cases.common import (DOCUMENTED, TIME, case, ofx_id, retime_post,
                          time_offset_post)

CASES = []

# FrameHold holds First Frame, or with an Increment, First Frame plus the
# multiple of Increment given by the floor of (frame - First Frame) /
# Increment: with a positive Increment, the latest of them that is not
# after the frame, with a negative one (#686), the earliest of them that is
# not before it. The Mode (#598) says how First Frame and Increment are
# used: Whole frames (the default) truncates them toward zero, Fractional
# time uses them as they are. In `nuke -t`, a FrameHold sampled at the
# current frame returns its input unchanged, so every case samples it
# through a Retime (WHOLE: speed 1), or a TimeOffset (NEGATIVE). The "frame"
# input renders any time, so a held time may be past hostDemo's 0-25.
FRAMEHOLD = ofx_id("FrameHold")

WHOLE = dict(TIME, nuke_post=retime_post(1))

FRACTIONAL = {"rounding_mode": "Fractional time"}

OFX_FRACTIONAL = {"roundingMode": "Fractional Time"}

# The negative Increment cases at whole frames are sampled through a
# TimeOffset of 1 (the reference's frame f + 1 is our time f): through a
# Retime of speed 1, the reference holds the next multiple at frames 7 and 14
# (Increment -1 holds 8 and 15), as if it were sampled just after them.
NEGATIVE_FRAMES = [0, 1, 4, 7, 8, 9, 10, 11, 12, 13, 14, 16, 19, 22, 25]

NEGATIVE = dict(TIME, frames=[f + 1 for f in NEGATIVE_FRAMES],
                ofx_times=NEGATIVE_FRAMES, nuke_post=time_offset_post(1))

# Fractional output times, through a Retime of speed 0.25 (the reference's
# frame f is our time f / 4), none of them a multiple of Increment.
QUARTERS = dict(TIME, nuke_post=retime_post(0.25),
                frames=[27, 29, 31, 39, 41, 43],
                ofx_times=[6.75, 7.25, 7.75, 9.75, 10.25, 10.75])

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
    # A negative Increment (#686), at frames before and after First Frame.
    case("FrameHold 10, increment -3",
         ("FrameHold", {"firstFrame": 10, "increment": -3}),
         (FRAMEHOLD, {"firstFrame": 10, "increment": -3}), **NEGATIVE),
    # Whole frames: -0.5 is used as 0 (First Frame is held), -2.5 as -2.
    case("FrameHold 10, increment -0.5, whole frames",
         ("FrameHold", {"firstFrame": 10, "increment": -0.5}),
         (FRAMEHOLD, {"firstFrame": 10, "increment": -0.5}), **NEGATIVE),
    case("FrameHold 10, increment -2.5, whole frames",
         ("FrameHold", {"firstFrame": 10, "increment": -2.5}),
         (FRAMEHOLD, {"firstFrame": 10, "increment": -2.5}), **NEGATIVE),
    case("FrameHold 10, increment -2.5, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=10, increment=-2.5)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=10, increment=-2.5)),
         **NEGATIVE),
    case("FrameHold 10.5, increment -3, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=10.5, increment=-3)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=10.5, increment=-3)),
         **NEGATIVE),
    # At fractional output times, in both modes. Whole frames truncates
    # First Frame and Increment, not the time: at 10.25, Increment -3 holds
    # 13 (flooring the time first would hold 10).
    case("FrameHold 10, increment -1 at fractional times, whole frames",
         ("FrameHold", {"firstFrame": 10, "increment": -1}),
         (FRAMEHOLD, {"firstFrame": 10, "increment": -1}), **QUARTERS),
    case("FrameHold 10, increment -3 at fractional times, whole frames",
         ("FrameHold", {"firstFrame": 10, "increment": -3}),
         (FRAMEHOLD, {"firstFrame": 10, "increment": -3}), **QUARTERS),
    case("FrameHold 10, increment -0.5 at fractional times, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=10, increment=-0.5)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=10, increment=-0.5)),
         **QUARTERS),
    case("FrameHold 10, increment -3 at fractional times, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=10, increment=-3)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=10, increment=-3)),
         **QUARTERS),
    # Fractional time at exact multiples of a negative Increment: 21 is
    # 0 - 0.7 * -30, although 21 / -0.7 is just below -30 in floating point;
    # likewise (11 - 0.2) / -0.3, 14 and 17 (the first case is DOCUMENTED,
    # with its bound twin).
    case("FrameHold 0, increment -0.7, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=0, increment=-0.7)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=0, increment=-0.7)),
         **dict(NEGATIVE, frames=[8, 15, 22], ofx_times=[7, 14, 21])),
    case("FrameHold 0.2, increment -0.3, fractional time",
         ("FrameHold", dict(FRACTIONAL, firstFrame=0.2, increment=-0.3)),
         (FRAMEHOLD, dict(OFX_FRACTIONAL, firstFrame=0.2, increment=-0.3)),
         **dict(NEGATIVE, frames=[12, 15, 18], ofx_times=[11, 14, 17])),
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
         {"tolerance": 0.11}),
        # The same with a negative Increment (#686), where the next multiple
        # is one Increment late: Fractional time, First Frame 0 and
        # Increment -0.7, at frames 7, 14 and 21 the reference holds 7.7,
        # 14.7 and 21.7. These frames are First Frame plus a whole multiple
        # of Increment (-10, -20 and -30 times -0.7), so by the rule of the
        # node (the earliest multiple that is not before the frame) they
        # hold themselves. In double precision, (frame - First Frame) /
        # Increment is exactly -10 and -20 at 7 and 14, and just below -30
        # at 21; ours adds the same epsilon before the floor and holds 7,
        # 14 and 21. With First Frame 0.2 and Increment -0.3, at frames 11,
        # 14 and 17, whose quotients are just below -36, -46 and -56 in
        # double precision, the reference and ours both hold the frames
        # themselves. Every pixel differs, by |Increment| (0.7): the twin
        # bounds the difference at 0.71.
        ("FrameHold 0, increment -0.7, fractional time",
         {"tolerance": 0.71})],
}
