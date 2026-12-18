# shellcheck shell=bash
# The renders of Constant, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # generators. The byte and short outputs of Constant are sRGB and Rec.709:
    # 1 and 0 are the same in all three.
    "Constant|net.sf.openfx.ConstantPlugin|general|*|mean=1,0,1,0.5||-i Source=none color=1,0,1,0.5"
    "Constant float|net.sf.openfx.ConstantPlugin|general|float|mean=0.25,0.5,0.75,1||-i Source=none color=0.25,0.5,0.75,1"

    # Output Components Alpha: the colour's alpha only
    "Constant Alpha|net.sf.openfx.ConstantPlugin|general|*|comps=Alpha+mean=0.5||-i Source=none color=1,0,1,0.5 outputComponents=Alpha"

    # a tile of an Alpha output (one-channel files: the tile check, #503)
    "Constant Alpha tile|net.sf.openfx.ConstantPlugin|general|*|comps=Alpha+mean=0.5+tile||-i Source=none color=1,0,1,0.5 outputComponents=Alpha --frames 0 --window 100,100,300,250"

    # RGB output, on a host that supports it (hostDemo --components: the default is RGBA and Alpha)
    "Constant RGB|net.sf.openfx.ConstantPlugin|general|*|comps=RGB+mean=1,0,1||--components rgba,rgb,alpha -i Source=none color=1,0,1,0.5 outputComponents=RGB"

    # Constant 1.1, Infinite (#284): an infinite RoD, so a window out of the format (as in
    # "AdjustRoD out of Source") is filled too; without Infinite it is out of the RoD
    "Constant infinite|net.sf.openfx.ConstantPlugin|general|*|mean=1,0,1,0.5||-i Source=none color=1,0,1,0.5 infinite=1 --frames 0 --window -90,-90,-10,-10"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Constant generator|net.sf.openfx.ConstantPlugin|generator|*|mean=1,0,1,0.5+bounds=0,0,720,576||-i Source=none color=1,0,1,0.5"

    # the time domain (openfx-supportext#425): version 1 is in Natron 2.5.0, so From Source is unchecked by default
    # and Frame Range (1-1 by default) sets it, Source connected or not; checked, a connected Source's frame range
    # (hostDemo's inputs have frames 0 to 25), which Frame Range shows
    "Constant time domain, Source|net.sf.openfx.ConstantPlugin|general|float|timedomain=1,1||--frames 1"
    "Constant time domain, no Source|net.sf.openfx.ConstantPlugin|general|float|timedomain=1,1||-i Source=none --frames 1"
    "Constant time domain, Source, From Source on|net.sf.openfx.ConstantPlugin|general|float|timedomain=0,25+value:frameRange=0,25||frameRangeFromSource=1 --frames 0"
)
