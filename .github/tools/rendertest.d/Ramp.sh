# shellcheck shell=bash
# The renders of Ramp, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "Ramp|net.sf.openfx.Ramp|general|*|nonconst||-i Source=none -i Mask=none"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Ramp generator|net.sf.openfx.Ramp|generator|*|nonconst||-i Source=none -i Mask=none"
)
