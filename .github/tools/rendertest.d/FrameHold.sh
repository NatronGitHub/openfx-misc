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
)
