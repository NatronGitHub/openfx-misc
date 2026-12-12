# shellcheck shell=bash
# The renders of ReConverge, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ReConverge (checked on view 0, the left view): Shift Both, disparity 11 and offset 3: each
    # half is truncated separately (trunc(5.5) + trunc(1.5) = 6, where
    # trunc((11 + 3) / 2) would give 7), so the left view is shifted right by 6 pixels: the first
    # 6 of the 10 columns are black (mean 0.3 with 7). The disparity is a float image. Then tiles,
    # with a disparity (the source RoI is the horizontal band) and without one (the RoI is the
    # shifted render window).
    "ReConverge both per half|net.sf.openfx.reConvergePlugin|general|float|mean=0.4,0.4,0.4,0.4||-i Source=solid:1,1,1,1 -i Disparity=solid:11,0,0,1 convergeMode=2 offset=3 --frames 0 --window 0,0,10,10"
    "ReConverge tile|net.sf.openfx.reConvergePlugin|general|float|nonconst+tile||-i Source=ramp -i Disparity=solid:-2.75,0,0,1 convergeMode=2 offset=-3 --frames 0 --window 100,60,300,200"
    "ReConverge tile no disparity|net.sf.openfx.reConvergePlugin|general|*|nonconst+tile||-i Source=ramp -i Disparity=none convergeMode=1 offset=37.5 --frames 0 --window 100,60,300,200"
)
