# shellcheck shell=bash
# The renders of AppendClip, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # AppendClip (issue #319), on hostDemo's default pattern (clip 1, frames 0 to 25: red = t except
    # the text, 0.002 at t=0, 1 - 0.002 at t=1, float only above 1) then a solid (clip 2): the first
    # frame of the first clip is at First Frame (frame 1 shows its frame 0), clip 2 follows its last
    # frame (frame 26 shows frame 25 of clip 1, frame 27 frame 0 of clip 2).
    "AppendClip first frame|net.sf.openfx.AppendClip|general|float|identity+mean=0.002,0,0,1+framesdiffer||-i 1=default -i 2=solid:0.5,0.5,0.5,1 --frames 1,2,26"
    "AppendClip first frame 5|net.sf.openfx.AppendClip|general|float|identity+mean=0.002,0,0,1+framesdiffer||-i 1=default -i 2=solid:0.5,0.5,0.5,1 firstFrame=5 --frames 5,6,30"
    "AppendClip end of clip 1|net.sf.openfx.AppendClip|general|float|identity+mean=24.949,0,0,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 --frames 26"
    "AppendClip start of clip 2|net.sf.openfx.AppendClip|general|*|identity+mean=0.5,0.5,0.5,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 --frames 27"

    # clip 2 unconnected (#535): debug builds asserted on its components when the instance was created
    "AppendClip clip 2 disconnected|net.sf.openfx.AppendClip|general|*|identity+mean=1,1,1,1||-i 1=solid:1,1,1,1 -i 2=none --frames 1"
    "AppendClip fade in 3 first|net.sf.openfx.AppendClip|general|*|mean=0.0625,0.0625,0.0625,0.0625||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 1"
    "AppendClip fade in 3 last|net.sf.openfx.AppendClip|general|*|mean=0.5625,0.5625,0.5625,0.5625||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 3"
    "AppendClip fade in 3 after|net.sf.openfx.AppendClip|general|*|identity+mean=1,1,1,1||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 4"
    "AppendClip 1 fade in 3 first|net.sf.openfx.AppendClip|general|*|mean=0.25,0.25,0.25,0.25||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 1"
    "AppendClip 1 fade in 3 last|net.sf.openfx.AppendClip|general|*|mean=0.75,0.75,0.75,0.75||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeIn=3 --frames 3"
    "AppendClip fade out 2 before|net.sf.openfx.AppendClip|general|*|identity+mean=0.5,0.5,0.5,1||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 50"
    "AppendClip fade out 2 first|net.sf.openfx.AppendClip|general|*|mean=0.2222,0.2222,0.2222,0.4444||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 51"
    "AppendClip fade out 2 last|net.sf.openfx.AppendClip|general|*|mean=0.0556,0.0556,0.0556,0.1111||-i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 52"
    "AppendClip 1 fade out 2 first|net.sf.openfx.AppendClip|general|*|mean=0.3333,0.3333,0.3333,0.6667||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 51"
    "AppendClip 1 fade out 2 last|net.sf.openfx.AppendClip|general|*|mean=0.1667,0.1667,0.1667,0.3333||-m 1 -i 1=solid:1,1,1,1 -i 2=solid:0.5,0.5,0.5,1 fadeOut=2 --frames 52"
    "AppendClip dissolve 4 first|net.sf.openfx.AppendClip|general|float|mean=19.725,0.052,0.052,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 23"
    "AppendClip dissolve 4 last|net.sf.openfx.AppendClip|general|float|mean=3.043,0.448,0.448,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 26"
    "AppendClip 1 dissolve 4 first|net.sf.openfx.AppendClip|general|float|mean=17.665,0.1,0.1,1||-m 1 -i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 23"
    "AppendClip 1 dissolve 4 last|net.sf.openfx.AppendClip|general|float|mean=5.390,0.4,0.4,1||-m 1 -i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 26"

    # Center Rows in 4 rows of 33.5 pixels (cells of 34): the 2 images from the top are shifted down by
    # one row, in rows 1 and 2 from the bottom; row 3 (from y = 101) shows the empty top cell.
    "AppendClip dissolve 4 after|net.sf.openfx.AppendClip|general|*|identity+mean=0.5,0.5,0.5,1||-i 1=default -i 2=solid:0.5,0.5,0.5,1 crossDissolve=4 --frames 27"
)
