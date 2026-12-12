# shellcheck shell=bash
# The renders of ColorWheel, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ColorBars 2 defaults: the -I patch and the white patch at the bottom (linear, alpha 0)
    "ColorWheel|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none"

    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "ColorWheel extent size, bounds|net.sf.openfx.ColorWheel|general|*|bounds=100,100,600,476||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 0,0,720,576"
    "ColorWheel extent size, inside|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 250,190,450,390"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "ColorWheel generator|net.sf.openfx.ColorWheel|generator|*|nonconst||-i Source=none"
)
