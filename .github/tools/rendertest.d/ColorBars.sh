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
    "ColorBars 1|net.sf.openfx.ColorBars|general|*|nonconst+comps=RGBA||-m 1 -i Source=none"
    "ColorBars 1 40 IRE|net.sf.openfx.ColorBars|general|float|comps=RGBA+mean=0.405,0.405,0.405,1||-m 1 -i Source=none --frames 0 --window 10,400,30,420"
    "ColorBars -I|net.sf.openfx.ColorBars|general|float|tol=1e-4+mean=0,0.0048,0.048,0||-i Source=none --frames 0 --window 0,0,20,20"
    "ColorBars white|net.sf.openfx.ColorBars|general|float|tol=1e-4+mean=0.9911,0.9911,0.9911,0||-i Source=none --frames 0 --window 140,0,160,20"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "ColorBars generator|net.sf.openfx.ColorBars|generator|*|nonconst+bounds=0,0,720,576||-i Source=none"
)
