# shellcheck shell=bash
# The renders of Flare, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # a ring added to a grey input (alpha kept), a pentagon, random flares, and the light out of the frame (no flare)
    "Flare default ring|net.sf.openfx.Flare|filter|float|notidentity+tol=0.001+mean=0.1572,0.1572,0.1572,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 --frames 0"
    "Flare pentagon|net.sf.openfx.Flare|filter|float|notidentity+tol=0.001+mean=0.1433,0.1433,0.1433,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 flattening=1 sharpness=1 --frames 0"
    # three random flares (Repeat 3): the reference's random flares are elsewhere (cases/Flare.py), this checks ours
    "Flare repeat 3|net.sf.openfx.Flare|filter|float|notidentity+tol=0.001+mean=0.3015,0.3015,0.3015,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=250,200 multNum=3 multSize=0.5 --frames 0"
    # the visibility mask at a low render scale (Mask Blur 1 is an eighth of a pixel there: the nearest pixel)
    "Flare mask scale 1/8|net.sf.openfx.Flare|filter|float|notidentity+tol=0.001+mean=0.1286,0.1286,0.1286,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=360,288 visMask=4 visMaskSize=1 --scale 0.125 --frames 0"
    "Flare light outside|net.sf.openfx.Flare|filter|float|tol=1e-6+mean=0.1,0.1,0.1,0.5||-i Source=solid:0.1,0.1,0.1,0.5 position=3000,288 --frames 0"
    # The time domain in the general context, where Source is optional
    # (https://github.com/NatronGitHub/Natron/issues/3010): the connected Source's frame range (hostDemo gives every
    # connected input the frames 0-25), else the host's default
    "Flare range, Source|net.sf.openfx.Flare|general|float|timedomain=0,25||-i Source=ramp --frames 0"
    "Flare range, no input|net.sf.openfx.Flare|general|float|timedomain=default||-i Source=none --frames 0"
)
