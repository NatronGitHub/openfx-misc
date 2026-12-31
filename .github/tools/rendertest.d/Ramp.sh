# shellcheck shell=bash
# The renders of Ramp, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "Ramp|net.sf.openfx.Ramp|general|*|nonconst||-i Source=none -i Mask=none"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Ramp generator|net.sf.openfx.Ramp|generator|*|nonconst||-i Source=none -i Mask=none"

    # The time domain in the general context, where Source is optional (Natron#3010): the connected Source's frame
    # range (hostDemo gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "Ramp range, Source|net.sf.openfx.Ramp|general|float|timedomain=0,25||-i Source=ramp -i Mask=none --frames 0"
    "Ramp range, no input|net.sf.openfx.Ramp|general|float|timedomain=default||-i Source=none -i Mask=none --frames 0"
    "Ramp 2 range, Mask only|net.sf.openfx.Ramp|general|float|timedomain=default||-m 2 -i Source=none -i Mask=ramp --frames 0"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: with both colours 1, a mask of 1.5
    # gives the ramp (1), a mask of -0.5 the input (0.5); the obsolete version extrapolates (0.5 + 1.5 x 0.5)
    "Ramp mask 1.5|net.sf.openfx.Ramp|general|float|mean=1,1,1,1+tol=1e-6||-i Source=solid:0.5,0.5,0.5,0.5 -i Mask=solid:1.5,1.5,1.5,1.5 color0=1,1,1,1 color1=1,1,1,1"
    "Ramp mask -0.5|net.sf.openfx.Ramp|general|float|mean=0.5,0.5,0.5,0.5+tol=1e-6||-i Source=solid:0.5,0.5,0.5,0.5 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 color0=1,1,1,1 color1=1,1,1,1"
    "Ramp 2 mask 1.5|net.sf.openfx.Ramp|general|float|mean=1.25,1.25,1.25,1.25+tol=1e-6||-m 2 -i Source=solid:0.5,0.5,0.5,0.5 -i Mask=solid:1.5,1.5,1.5,1.5 color0=1,1,1,1 color1=1,1,1,1"

    # a connected mask outside the render window: the host has no image for it, and the output is the background
    # (debug builds crashed)
    "Ramp mask without an image|net.sf.openfx.Ramp|general|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=rod:10000,10000,10010,10010 color0=1,1,1,1 color1=1,1,1,1"
)
