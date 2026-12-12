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
    "Constant Alpha tile|net.sf.openfx.ConstantPlugin|general|*|comps=Alpha+mean=0.5+tile||-i Source=none color=1,0,1,0.5 outputComponents=Alpha --frames 0 --window 100,100,300,250"
    "Constant RGB|net.sf.openfx.ConstantPlugin|general|*|comps=RGB+mean=1,0,1||--components rgba,rgb,alpha -i Source=none color=1,0,1,0.5 outputComponents=RGB"

    # Constant 1.1, Infinite (#284): an infinite RoD, so a window out of the format (as in
    # "AdjustRoD out of Source") is filled too; without Infinite it is out of the RoD
    "Constant infinite|net.sf.openfx.ConstantPlugin|general|*|mean=1,0,1,0.5||-i Source=none color=1,0,1,0.5 infinite=1 --frames 0 --window -90,-90,-10,-10"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Constant generator|net.sf.openfx.ConstantPlugin|generator|*|mean=1,0,1,0.5+bounds=0,0,720,576||-i Source=none color=1,0,1,0.5"
)
