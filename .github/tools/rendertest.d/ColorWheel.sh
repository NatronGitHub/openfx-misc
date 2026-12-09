# shellcheck shell=bash
# The renders of ColorWheel, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ColorBars 2 defaults: the -I patch and the white patch at the bottom (linear, alpha 0)
    "ColorWheel|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none"

    # ColorWheel 1 (obsolete): the released wheel, radius half the height minus 1 pixel: the whole image, and the
    # bottom row, outside the wheel. Version 2 (half a pixel, as the reference) covers part of that row.
    "ColorWheel 1 released|net.sf.openfx.ColorWheel|general|float|tol=1e-5+mean=0.316015,0.316015,0.316015,0.584964||-m 1 -i Source=none --frames 0"
    "ColorWheel 1 bottom row|net.sf.openfx.ColorWheel|general|float|tol=1e-6+mean=0,0,0,0||-m 1 -i Source=none --frames 0 --window 359,0,361,1"
    "ColorWheel 2 bottom row|net.sf.openfx.ColorWheel|general|float|tol=1e-5+mean=0.09979,0.465747,-5.48e-05,0.465747||-i Source=none --frames 0 --window 359,0,361,1"
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "ColorWheel extent size, bounds|net.sf.openfx.ColorWheel|general|*|bounds=100,100,600,476||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 0,0,720,576"
    "ColorWheel extent size, inside|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 250,190,450,390"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "ColorWheel generator|net.sf.openfx.ColorWheel|generator|*|nonconst||-i Source=none"
)
