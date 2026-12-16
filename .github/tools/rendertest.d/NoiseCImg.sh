# shellcheck shell=bash
# The renders of NoiseCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # The time domain in the general context, where Source is optional (Natron#3010): the connected Source's frame
    # range (hostDemo gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "NoiseCImg range, Source|net.sf.cimg.CImgNoise|general|float|timedomain=0,25||-i Source=ramp -i Mask=none --frames 0"
    "NoiseCImg range, Mask only|net.sf.cimg.CImgNoise|general|float|timedomain=default||-i Source=none -i Mask=ramp --frames 0"
    "NoiseCImg range, no input|net.sf.cimg.CImgNoise|general|float|timedomain=default||-i Source=none -i Mask=none --frames 0"
    "NoiseCImg 2 range, Source|net.sf.cimg.CImgNoise|general|float|timedomain=0,25||-m 2 -i Source=ramp -i Mask=none --frames 0"
)
