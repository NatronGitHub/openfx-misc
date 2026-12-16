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
)
