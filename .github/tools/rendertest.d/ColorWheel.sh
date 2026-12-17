# shellcheck shell=bash
# The renders of ColorWheel, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ColorBars 2 defaults: the -I patch and the white patch at the bottom (linear, alpha 0)
    "ColorWheel|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none"

    # ColorWheel 1 (obsolete): the released wheel, radius half the height minus 1 pixel: the whole image, and the
    # bottom row, outside the wheel. Version 2 (radius half the height minus half a pixel width, as the reference,
    # and an alpha ramp over the last pixel width inside it) leaves that row black too (pixel centres at 287.5005
    # from the centre, past the radius 287.4667), and the next row has an alpha of (287.4667 - 286.5005) / 1.0667.
    "ColorWheel 1 released|net.sf.openfx.ColorWheel|general|float|tol=1e-5+mean=0.316015,0.316015,0.316015,0.584964||-m 1 -i Source=none --frames 0"
    "ColorWheel 1 bottom row|net.sf.openfx.ColorWheel|general|float|tol=1e-6+mean=0,0,0,0||-m 1 -i Source=none --frames 0 --window 359,0,361,1"
    "ColorWheel 2 bottom row|net.sf.openfx.ColorWheel|general|float|tol=1e-6+mean=0,0,0,0||-i Source=none --frames 0 --window 359,0,361,1"
    "ColorWheel 2 second row|net.sf.openfx.ColorWheel|general|float|tol=1e-5+mean=0.195576,0.905785,2.88591e-06,0.905785||-i Source=none --frames 0 --window 359,1,361,2"
    # at render scale 0.5, the border and the ramp are in pixels of that scale: radius 288 - 1.0667 = 286.9333,
    # alpha (286.9333 - 285.0020) / (2 * 1.0667) on the second row
    "ColorWheel 2 second row, scale 0.5|net.sf.openfx.ColorWheel|general|float|tol=1e-5+mean=0.196946,0.905314,1.34991e-05,0.905314||-i Source=none --scale 0.5 --frames 0 --window 179,1,181,2"
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "ColorWheel extent size, bounds|net.sf.openfx.ColorWheel|general|*|bounds=100,100,600,476||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 0,0,720,576"
    "ColorWheel extent size, inside|net.sf.openfx.ColorWheel|general|*|nonconst||-i Source=none extent=1 bottomLeft=106.6667,100 size=533.3333,376 --frames 0 --window 250,190,450,390"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "ColorWheel generator|net.sf.openfx.ColorWheel|generator|*|nonconst||-i Source=none"

    # the time domain (openfx-supportext#425): From Source is checked by default: a connected Source's frame range
    # (hostDemo's inputs have frames 0 to 25), which Frame Range shows, else 1-1; unchecked, Frame Range (1-1 by default)
    # version 1 has it unchecked by default, and checked, the Source's range
    "ColorWheel time domain, Source|net.sf.openfx.ColorWheel|general|float|timedomain=0,25||--frames 0"
    "ColorWheel time domain, Source, From Source set|net.sf.openfx.ColorWheel|general|float|timedomain=0,25+value:frameRange=0,25||frameRangeFromSource=1 --frames 0"
    "ColorWheel time domain, no Source|net.sf.openfx.ColorWheel|general|float|timedomain=1,1||-i Source=none --frames 1"
    "ColorWheel time domain, Source, From Source off|net.sf.openfx.ColorWheel|general|float|timedomain=1,1||frameRangeFromSource=0 --frames 1"
    "ColorWheel 1 time domain, Source|net.sf.openfx.ColorWheel|general|float|timedomain=1,1||-m 1 --frames 1"
    "ColorWheel 1 time domain, Source, From Source on|net.sf.openfx.ColorWheel|general|float|timedomain=0,25+value:frameRange=0,25||-m 1 frameRangeFromSource=1 --frames 0"
)
