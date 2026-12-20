# shellcheck shell=bash
# The renders of ColorBars, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # RGB output, on a host that supports it (hostDemo --components: the default is RGBA and Alpha)
    "ColorBars|net.sf.openfx.ColorBars|general|*|nonconst||-i Source=none"

    # ColorBars 2, PAL (#286): the seven bars at intensity 0.5 fill the image, 103 or 102 pixels wide
    # (hostDemo has no RGB output, so it is RGBA, with alpha 0): each of R, G, B is 0.5 in four bars
    # (412 or 411 pixels of 720)
    "ColorBars PAL|net.sf.openfx.ColorBars|general|float|comps=RGBA+mean=0.286,0.286,0.285,0||-i Source=none PAL=1"

    # the obsolete version 1 (Natron 2.5.0)
    "ColorBars 1|net.sf.openfx.ColorBars|general|*|nonconst+comps=RGBA||-m 1 -i Source=none"

    # ColorBars 1: the 40 IRE panel (top left), opaque, in video range (0.0625 + 0.85546875 * 0.4)
    "ColorBars 1 40 IRE|net.sf.openfx.ColorBars|general|float|comps=RGBA+mean=0.405,0.405,0.405,1||-m 1 -i Source=none --frames 0 --window 10,400,30,420"

    # ColorBars 2 defaults: the -I patch and the white patch at the bottom (linear, alpha 0)
    "ColorBars -I|net.sf.openfx.ColorBars|general|float|tol=1e-4+mean=0,0.0048,0.048,0||-i Source=none --frames 0 --window 0,0,20,20"
    "ColorBars white|net.sf.openfx.ColorBars|general|float|tol=1e-4+mean=0.9911,0.9911,0.9911,0||-i Source=none --frames 0 --window 140,0,160,20"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "ColorBars generator|net.sf.openfx.ColorBars|generator|*|nonconst+bounds=0,0,720,576||-i Source=none"

    # the time domain (openfx-supportext#425): From Source is checked by default: a connected Source's frame range
    # (hostDemo's inputs have frames 0 to 25), which Frame Range shows, else 1-1; unchecked, Frame Range (1-1 by default)
    # version 1 has it unchecked by default, and checked, the Source's range
    "ColorBars time domain, Source|net.sf.openfx.ColorBars|general|float|timedomain=0,25||--frames 0"
    "ColorBars time domain, Source, From Source set|net.sf.openfx.ColorBars|general|float|timedomain=0,25+value:frameRange=0,25||frameRangeFromSource=1 --frames 0"
    "ColorBars time domain, no Source|net.sf.openfx.ColorBars|general|float|timedomain=1,1||-i Source=none --frames 1"
    "ColorBars time domain, Source, From Source off|net.sf.openfx.ColorBars|general|float|timedomain=1,1||frameRangeFromSource=0 --frames 1"
    "ColorBars 1 time domain, Source|net.sf.openfx.ColorBars|general|float|timedomain=1,1||-m 1 --frames 1"
    "ColorBars 1 time domain, Source, From Source on|net.sf.openfx.ColorBars|general|float|timedomain=0,25+value:frameRange=0,25||-m 1 frameRangeFromSource=1 --frames 0"
)
