# shellcheck shell=bash
# The renders of CheckerBoard, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # RGB output, on a host that supports it (hostDemo --components: the default is RGBA and Alpha)
    "CheckerBoard RGB|net.sf.openfx.CheckerBoardPlugin|general|*|comps=RGB+nonconst||--components rgba,rgb,alpha -i Source=none outputComponents=RGB"
    "CheckerBoard|net.sf.openfx.CheckerBoardPlugin|general|*|nonconst||-i Source=none"
    "CheckerBoard grid origin bottom left|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 0,0,32,32"

    # at render scale 0.5 (boxes of 30x32 pixels): the bottom-left 16x16 pixels are Color 0
    "CheckerBoard grid origin bottom left scale 0.5|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --scale 0.5 --frames 0 --window 0,0,16,16"
    "CheckerBoard grid origin center, Source RoD|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=rod:100,100,400,300 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 124,164,156,196"
    "CheckerBoard grid origin bottom left, Source RoD|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=rod:100,100,400,300 gridOrigin=1 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 96,102,128,134"
    "CheckerBoard 1|net.sf.openfx.CheckerBoardPlugin|general|*|nonconst||-m 1 -i Source=none"
    "CheckerBoard 1 box 50, not rounded|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-m 1 -i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --frames 0 --window 31,300,32,301"
    "CheckerBoard box 50, rounded|net.sf.openfx.CheckerBoardPlugin|general|*|mean=0,1,0,1||-i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --frames 0 --window 31,300,32,301"
    "CheckerBoard box 50, rounded, scale 0.5|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none boxSize=50,50 lineWidth=0 centerlineWidth=0 color0=1,0,0,1 color1=0,1,0,1 --scale 0.5 --frames 0 --window 39,150,40,151"
    "CheckerBoard bottom left box 10, box (0,0)|net.sf.openfx.CheckerBoardPlugin|general|*|mean=1,0,0,1||-i Source=none gridOrigin=1 boxSize=10,10 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 0,0,9,10"
    "CheckerBoard bottom left box 10, box (1,0)|net.sf.openfx.CheckerBoardPlugin|general|*|mean=0,1,0,1||-i Source=none gridOrigin=1 boxSize=10,10 lineWidth=0 color0=1,0,0,1 color1=0,1,0,1 color2=0,0,1,1 color3=1,1,0,1 --frames 0 --window 9,0,18,10"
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
