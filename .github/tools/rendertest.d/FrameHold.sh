# shellcheck shell=bash
# The renders of FrameHold, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # FrameHold Set to Current Frame (#307), on the same default input: pressed at t=7, First Frame is 7
    # and every frame shows frame 7; with First Frame animated (keys at 0 and 20), it adds a key at 7.
    # Pressed at t=40, the value is clamped to the last input frame, 25. (Setting First Frame when the Source
    # is connected is only done on Natron >= 2.6, and hostDemo connects no clip.)
    "FrameHold Set to Current Frame|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=7,0,0,1+value:firstFrame=7+keys:firstFrame=0+value:firstFrameInitialised=1||-s setToCurrentFrame@7"
    "FrameHold Set to Current Frame key|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=7,0,0,1+value:firstFrame=3+keys:firstFrame=3+keyrange:firstFrame=0,20||-s firstFrame@0=3 -s firstFrame@20=3 -s setToCurrentFrame@7 --frames 7"
    "FrameHold Set to Current Frame clamped|net.sf.openfx.FrameHold|general|float|identity+value:firstFrame=25||-s setToCurrentFrame@40"

    # animated and clamped: keys at 0 and 50 (value 3), pressed at t=40: a key at 40 (not at 25) with value
    # 25, so the render at t=40 is frame 25 (a key at 25 would give about 11.8 at t=40); the time drawn in
    # black makes the mean of frame 25 24.949
    "FrameHold Set to Current Frame key clamped|net.sf.openfx.FrameHold|general|float|identity+tol=0.005+mean=24.949,0,0,1+keys:firstFrame=3+keyrange:firstFrame=0,50||-s firstFrame@0=3 -s firstFrame@50=3 -s setToCurrentFrame@40 --frames 40"

    # FrameHold 2 Mode (#598), at t=10: Whole Frames (the default) truncates First Frame 5.75 to 5 and
    # Increment 2.75 to 2 (1 + 2 * 4 = 9), Fractional Time uses them as they are (1.25 + 2.75 * 3 = 9.5);
    # FrameHold 1 has integer First Frame and Increment
    "FrameHold whole frames|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=5,0,0,1||firstFrame=5.75 --frames 10"
    "FrameHold fractional time|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=5.75,0,0,1||firstFrame=5.75 roundingMode=1 --frames 10"
    "FrameHold increment whole frames|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=9,0,0,1||firstFrame=1.25 increment=2.75 --frames 10"
    "FrameHold increment fractional time|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=9.5,0,0,1||firstFrame=1.25 increment=2.75 roundingMode=1 --frames 10"
    # Fractional Time at an exact multiple of Increment: 0 + 1.1 * 30 is frame 33, although 33 / 1.1 is just
    # below 30 in floating point (frame 31.9 without the correction); the time drawn in black makes the mean
    # of frame 33 32.934
    "FrameHold increment fractional time exact multiple|net.sf.openfx.FrameHold|general|float|identity+tol=0.005+mean=32.934,0,0,1||increment=1.1 roundingMode=1 --frames 33"
    # A negative Increment (#686) holds the earliest First Frame plus a multiple of Increment that is not
    # before the frame: First Frame 10 and Increment -3 hold 13 at t=11 and 10 at t=8; Whole Frames truncates
    # -2.5 to -2 (12 at t=11), Fractional Time uses it (12.5 at t=11)
    "FrameHold negative increment|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=13,0,0,1||firstFrame=10 increment=-3 --frames 11"
    "FrameHold negative increment before First Frame|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=10,0,0,1||firstFrame=10 increment=-3 --frames 8"
    "FrameHold negative increment whole frames|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=12,0,0,1||firstFrame=10 increment=-2.5 --frames 11"
    "FrameHold negative increment fractional time|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=12.5,0,0,1||firstFrame=10 increment=-2.5 roundingMode=1 --frames 11"
    # Fractional Time at an exact multiple of a negative Increment: 0 - 0.7 * -30 is frame 21, although
    # 21 / -0.7 is just below -30 in floating point (frame 21.7 without the correction)
    "FrameHold negative increment fractional time exact multiple|net.sf.openfx.FrameHold|general|float|identity+tol=0.03+mean=20.96,0,0,1||increment=-0.7 roundingMode=1 --frames 21"
    # The range of Increment: any value in FrameHold 2 (#686), 0 or more in FrameHold 1
    "FrameHold increment range|net.sf.openfx.FrameHold|general|float|min=increment:-1.7976931348623157e308+display=increment:0,100||--frames 0"
    "FrameHold 1 increment range|net.sf.openfx.FrameHold|general|float|min=increment:0||-m 1 --frames 0"
    "FrameHold 1 increment|net.sf.openfx.FrameHold|general|float|identity+tol=0.05+mean=9,0,0,1||-m 1 firstFrame=1 increment=2 --frames 10"
)
