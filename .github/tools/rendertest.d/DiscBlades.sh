# shellcheck shell=bash
# The renders of DiscBlades, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "DiscBlades|net.sf.openfx.DiscBlades|general|*|nonconst||-i Source=none"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "DiscBlades generator|net.sf.openfx.DiscBlades|generator|*|nonconst||-i Source=none"
)
