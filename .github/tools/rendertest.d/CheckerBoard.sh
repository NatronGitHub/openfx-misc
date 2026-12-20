# shellcheck shell=bash
# The renders of CheckerBoard, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # RGB output, on a host that supports it (hostDemo --components: the default is RGBA and Alpha)
    "CheckerBoard RGB|net.sf.openfx.CheckerBoardPlugin|general|*|comps=RGB+nonconst||--components rgba,rgb,alpha -i Source=none outputComponents=RGB"
    "CheckerBoard|net.sf.openfx.CheckerBoardPlugin|general|*|nonconst||-i Source=none"

    # CheckerBoard 2, Grid Origin Bottom Left (#285): the bottom-left 32x32 pixels are in box (0,0),
    # Color 0 (with Center, boxes of 60x64 pixels from (360,288), they are in box (-6,-5): Color 3)
    "CheckerBoard grid origin bottom left|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 0,0,32,32"

    # at render scale 0.5 (boxes of 30x32 pixels): the bottom-left 16x16 pixels are Color 0
    "CheckerBoard grid origin bottom left scale 0.5|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --scale 0.5 --frames 0 --window 0,0,16,16"

    # Extent Default with Source connected: the RoD is Source's (canonical 100,100,400,300), so box
    # (0,0) starts at pixel (93.75,100); anchored to the project corner, this window would span
    # four boxes, from (1,1) to (2,2)
    # Center with Source connected, as in 1.0: the grid is still centred on the project (360,288):
    # this window is box (-4,-2), Color 0 (centred on the Source RoD, it would be Color 3)
    "CheckerBoard grid origin center, Source RoD|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=rod:100,100,400,300 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 124,164,156,196"
    "CheckerBoard grid origin bottom left, Source RoD|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=rod:100,100,400,300 gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 96,102,128,134"

    # the obsolete version 1 (Natron 2.5.0)
    "CheckerBoard 1|net.sf.openfx.CheckerBoardPlugin|general|*|nonconst||-m 1 -i Source=none"

    # windows that tell the versions apart (#285, #286). CheckerBoard 2 rounds the box size to whole
    # pixels at full size: 50/(768/720) = 46.875 pixels (version 1) or 47 (version 2), so pixel x=31
    # is 7.02 boxes left of the centre (360) in version 1 (box -8: Color 0) and 7 in version 2 (box
    # -7: Color 1)
    "CheckerBoard 1 box 50, not rounded|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-m 1 -i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --frames 0 --window 31,300,32,301"
    "CheckerBoard box 50, rounded|net.sf.openfx.CheckerBoardPlugin|general|*|mean=0,1,0,1||-i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --frames 0 --window 31,300,32,301"

    # at render scale 0.5, the rounded boxes are 23.5 pixels wide (47 at full size, so the grid does
    # not drift): pixel x=39 is 6 boxes left of the centre (180), box -6, Color 0 (23.4375 without
    # rounding would give box -7)
    "CheckerBoard box 50, rounded, scale 0.5|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --scale 0.5 --frames 0 --window 39,150,40,151"

    # Bottom Left with box 10: boxes of 9 (rounded) x 10 pixels from the corner, each window is one box
    "CheckerBoard bottom left box 10, box (0,0)|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 boxSize=10,10 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 0,0,9,10"
    "CheckerBoard bottom left box 10, box (1,0)|net.sf.openfx.CheckerBoardPlugin|general|*|mean=0,1,0,1||-i Source=none gridOrigin=1 boxSize=10,10 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 9,0,18,10"

    # the center line: 3 pixels wide by default in version 2 (x 359..361), 1 in version 1 (x 360);
    # next to it, the default boxes (gray 0.5 in version 2 at x=362, 0.1 in version 1 at x=359)
    "CheckerBoard centre line|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,1,0,1||-i Source=none --frames 0 --window 359,10,362,11"
    "CheckerBoard next to the centre line|net.sf.openfx.CheckerBoardPlugin|general|float|mean=0.5,0.5,0.5,1||-i Source=none --frames 0 --window 362,10,363,11"
    "CheckerBoard 1 centre line|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,1,0,1||-m 1 -i Source=none --frames 0 --window 360,10,361,11"
    "CheckerBoard centre line over the lines|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,1,0,1||-i Source=none lineWidth=10 --frames 0 --window 360,0,361,576"
    "CheckerBoard 1 next to the centre line|net.sf.openfx.CheckerBoardPlugin|general|float|mean=0.1,0.1,0.1,1||-m 1 -i Source=none --frames 0 --window 359,10,360,11"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "CheckerBoard generator|net.sf.openfx.CheckerBoardPlugin|generator|*|nonconst+bounds=0,0,720,576||-i Source=none"

    # the time domain (openfx-supportext#425): From Source is checked by default: a connected Source's frame range
    # (hostDemo's inputs have frames 0 to 25), which Frame Range shows, else 1-1; unchecked, Frame Range (1-1 by default)
    # version 1 has it unchecked by default, and checked, the Source's range
    "CheckerBoard time domain, Source|net.sf.openfx.CheckerBoardPlugin|general|float|timedomain=0,25||--frames 0"
    "CheckerBoard time domain, Source, From Source set|net.sf.openfx.CheckerBoardPlugin|general|float|timedomain=0,25+value:frameRange=0,25||frameRangeFromSource=1 --frames 0"
    "CheckerBoard time domain, no Source|net.sf.openfx.CheckerBoardPlugin|general|float|timedomain=1,1||-i Source=none --frames 1"
    "CheckerBoard time domain, Source, From Source off|net.sf.openfx.CheckerBoardPlugin|general|float|timedomain=1,1||frameRangeFromSource=0 --frames 1"
    "CheckerBoard 1 time domain, Source|net.sf.openfx.CheckerBoardPlugin|general|float|timedomain=1,1||-m 1 --frames 1"
    "CheckerBoard 1 time domain, Source, From Source on|net.sf.openfx.CheckerBoardPlugin|general|float|timedomain=0,25+value:frameRange=0,25||-m 1 frameRangeFromSource=1 --frames 0"
)
