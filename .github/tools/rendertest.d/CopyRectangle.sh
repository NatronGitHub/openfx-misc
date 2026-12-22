# shellcheck shell=bash
# The renders of CopyRectangle, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # CopyRectangle softness (#282), white A over transparent B, softness 4, at the row 101 of a rectangle from
    # y = 100 (d = 1.5): version 3, smoothstep((1.5 + 0.5) / 5) = smoothstep(0.4) = 0.352; version 2, 1 pixel
    # from the edge pixel: 1/4
    "CopyRectangle softness|net.sf.openfx.CopyRectanglePlugin|general|*|mean=0.352,0.352,0.352,0.352||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,101,301,102"
    "CopyRectangle v2 softness|net.sf.openfx.CopyRectanglePlugin|general|*|mean=0.25,0.25,0.25,0.25||-m 2 -i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,101,301,102"

    # the default rectangle: the middle half of the project in version 3 (pixels 180 to 540 in x), the whole
    # project in version 2
    "CopyRectangle default outside|net.sf.openfx.CopyRectanglePlugin|general|*|mean=0,0,0,0||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none --frames 0 --window 100,288,101,289"
    "CopyRectangle default inside|net.sf.openfx.CopyRectanglePlugin|general|*|mean=1,1,1,1||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none --frames 0 --window 360,288,361,289"
    "CopyRectangle v2 default|net.sf.openfx.CopyRectanglePlugin|general|*|mean=1,1,1,1||-m 2 -i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=none --frames 0 --window 100,288,101,289"

    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "CopyRectangle RGB with mask|net.sf.openfx.CopyRectanglePlugin|general|*|comps=RGB+mean=1,1,1||--components rgba,rgb,alpha -i A=solid:1,1,1,1#rgb -i B=solid:0,0,0,1#rgb -i Mask=solid:1,1,1,1 --frames 0 --window 360,288,361,289"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 applies the effect
    # fully, a mask of -0.5 leaves the source; the obsolete version extrapolates (source + 1.5 (effect - source))
    "CopyRectangle mask 1.5|net.sf.openfx.CopyRectanglePlugin|general|float|mean=1,1,1,1||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=solid:1.5,1.5,1.5,1.5 bottomLeft=0,0 size=720,576 --frames 0 --window 360,288,361,289"
    "CopyRectangle mask 1, mix 2|net.sf.openfx.CopyRectanglePlugin|general|float|mean=1,1,1,1||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=solid:1,1,1,1 bottomLeft=0,0 size=720,576 mix=2 --frames 0 --window 360,288,361,289"
    "CopyRectangle mask -0.5|net.sf.openfx.CopyRectanglePlugin|general|float|mean=0,0,0,0||-i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 bottomLeft=0,0 size=720,576 --frames 0 --window 360,288,361,289"
    "CopyRectangle 2 mask 1.5|net.sf.openfx.CopyRectanglePlugin|general|float|mean=1.5,1.5,1.5,1.5||-m 2 -i A=solid:1,1,1,1 -i B=solid:0,0,0,0 -i Mask=solid:1.5,1.5,1.5,1.5 bottomLeft=0,0 size=720,576 --frames 0 --window 360,288,361,289"
)
