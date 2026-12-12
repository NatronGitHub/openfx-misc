# shellcheck shell=bash
# The renders of TimeOffset, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # TimeOffset (#306), version 2, offset 5.5 at t = 10: Whole Frames (the default) truncates it to 5, frame 5;
    # Fractional Time gives 4.5. Version 1 (an integer offset): 5 gives frame 5
    "TimeOffset Whole Frames|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5,0,0,1||timeOffset=5.5 --frames 10"
    "TimeOffset Fractional Time|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=4.5,0,0,1||timeOffset=5.5 roundingMode=1 --frames 10"
    "TimeOffset v1|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5,0,0,1||-m 1 timeOffset=5 --frames 10"

    # at a fractional time (motion blur, a retime downstream), Whole Frames does not round the time: offset 5
    # at t = 10.25 shows the input at 5.25 (as version 1)
    "TimeOffset fractional time|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5.25,0,0,1||timeOffset=5 --frames 10.25"
    "TimeOffset v1 fractional time|net.sf.openfx.timeOffset|general|float|identity+tol=0.05+mean=5.25,0,0,1||-m 1 timeOffset=5 --frames 10.25"
)
