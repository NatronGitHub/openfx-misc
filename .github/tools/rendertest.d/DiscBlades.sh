# shellcheck shell=bash
# The renders of DiscBlades, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "DiscBlades|net.sf.openfx.DiscBlades|general|*|nonconst||-i Source=none"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "DiscBlades generator|net.sf.openfx.DiscBlades|generator|*|nonconst||-i Source=none"

    # the time domain (openfx-supportext#425): From Source is checked by default: a connected Source's frame range
    # (hostDemo's inputs have frames 0 to 25), which Frame Range shows, else 1-1; unchecked, Frame Range (1-1 by default)
    "DiscBlades time domain, Source|net.sf.openfx.DiscBlades|general|float|timedomain=0,25||--frames 0"
    "DiscBlades time domain, Source, From Source set|net.sf.openfx.DiscBlades|general|float|timedomain=0,25+value:frameRange=0,25||frameRangeFromSource=1 --frames 0"
    "DiscBlades time domain, no Source|net.sf.openfx.DiscBlades|general|float|timedomain=1,1||-i Source=none --frames 1"
    "DiscBlades time domain, Source, From Source off|net.sf.openfx.DiscBlades|general|float|timedomain=1,1||frameRangeFromSource=0 --frames 1"
)
