# shellcheck shell=bash
# The renders of FrameRange, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # FrameRange (#400): a Frame Range set by the user, or by Reset (the input range, 0 to 25), is marked as
    # set, so that connecting the Source never replaces it (only done on Natron >= 2.6)
    "FrameRange set|net.sf.openfx.FrameRange|general|float|value:frameRange=10,20+value:frameRangeInitialised=1||-s frameRange=10,20 --frames 15"
    "FrameRange Reset|net.sf.openfx.FrameRange|general|float|value:frameRange=0,25+value:frameRangeInitialised=1||-s reset --frames 15"

    # (hostDemo never sends the clip changed action, so the update on connect is not exercised here: the range
    # stays at its default, not marked as set)
    "FrameRange default|net.sf.openfx.FrameRange|general|float|value:frameRange=1,1+value:frameRangeInitialised=0||--frames 1"
)
