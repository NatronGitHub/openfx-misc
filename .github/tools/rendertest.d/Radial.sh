# shellcheck shell=bash
# The renders of Radial, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "Radial|net.sf.openfx.Radial|general|*|nonconst||-i Source=none -i Mask=none"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Radial generator|net.sf.openfx.Radial|generator|*|nonconst||-i Source=none -i Mask=none"
    # the time domain (openfx-supportext#425): version 3 has From Source checked by default: a connected Source's
    # frame range (hostDemo's inputs have frames 0 to 25), else 1-1; version 2 has it unchecked: Frame Range (1-1
    # by default), with or without Source, and checked, the Source's range
    "Radial time domain, Source|net.sf.openfx.Radial|general|float|timedomain=0,25||-i Mask=none --frames 0"
    "Radial time domain, Source, From Source set|net.sf.openfx.Radial|general|float|timedomain=0,25+value:frameRange=0,25||-i Mask=none frameRangeFromSource=1 --frames 0"
    "Radial time domain, no Source|net.sf.openfx.Radial|general|float|timedomain=1,1||-i Source=none -i Mask=none --frames 1"
    "Radial time domain, Source, From Source off|net.sf.openfx.Radial|general|float|timedomain=1,1||-i Mask=none frameRangeFromSource=0 --frames 1"
    "Radial 2 time domain, Source|net.sf.openfx.Radial|general|float|timedomain=1,1||-m 2 -i Mask=none --frames 1"
    "Radial 2 time domain, no Source|net.sf.openfx.Radial|general|float|timedomain=1,1||-m 2 -i Source=none -i Mask=none --frames 1"
    "Radial 2 time domain, Source, From Source on|net.sf.openfx.Radial|general|float|timedomain=0,25+value:frameRange=0,25||-m 2 -i Mask=none frameRangeFromSource=1 --frames 0"

    # render scale 0.5 (the means are those of the full-scale renders), tiles
    # (--window: the same pixels as the full render), and a fractional time
    "Radial 2 scale 0.5|net.sf.openfx.Radial|general|*|mean=0.231,0.231,0.231,0.231||-m 2 -i Source=none -i Mask=none --scale 0.5"
    "Radial scale 0.5|net.sf.openfx.Radial|general|*|nonconst||-i Source=none -i Mask=none --scale 0.5"

    # Radial (softness 0) and Rectangle (a 200x200 shape at 100,100) over a solid Source: Invert draws Color 0 (black and
    # transparent) inside and Color 1 (white) outside; Premultiply sets the Source RGB to black outside of the
    # shape (with nothing drawn), or inside with Invert; Replace draws on black in the drawn channels (here inside
    # and outside). With Replace and an opaque Source, the output is premultiplied (UnPremultiplied without Replace).
    # Expand RoD with a connected Source (#533), as Rectangle below: Radial 3 gives the union of the Source RoD and
    # the ellipse's bounding box, with no transparent 1-pixel border; version 2 kept the border
    "Radial expand RoD over Source|net.sf.openfx.Radial|general|*|bounds=90,100,450,300||-i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Radial 2 expand RoD over Source|net.sf.openfx.Radial|general|*|bounds=90,99,451,301||-m 2 -i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Radial invert inside|net.sf.openfx.Radial|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 invert=1 --frames 0 --window 199,199,201,201"
    "Radial invert outside|net.sf.openfx.Radial|general|*|mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 invert=1 --frames 0 --window 400,400,410,410"
    "Radial premultiply outside|net.sf.openfx.Radial|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0,0,0,0 premultiply=1 --frames 0 --window 400,400,410,410"
    "Radial premultiply invert inside|net.sf.openfx.Radial|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 199,199,201,201"
    "Radial premultiply invert outside|net.sf.openfx.Radial|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 400,400,410,410"
    "Radial replace inside|net.sf.openfx.Radial|general|*|mean=0.2,0.2,0.2,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 199,199,201,201"
    "Radial replace outside|net.sf.openfx.Radial|general|*|notidentity+mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=0 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 400,400,410,410"
    "Radial premultiply replace opaque|net.sf.openfx.Radial|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1"
    "Radial premultiply opaque|net.sf.openfx.Radial|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1"
    # A Mix above 1 renders as Mix 1 (eMixClamp): with an unpremultiplied Source, the output is premultiplied, as at Mix 1
    "Radial premultiply replace, Mix 2|net.sf.openfx.Radial|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1 mix=2"
    "Radial premultiply replace, Mix 1|net.sf.openfx.Radial|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1"

    # Radial, center (187, 199.5) and radius (93.75, 100) in pixels: Radial 2 takes pixel (187, 279) at the normalized
    # distance 0.79 (its corner nearest to the center, 278.5 - 199.5 = 79), t = (1 - 0.79) / Softness 1 = 0.21;
    # Radial 3 at its center, 0.795, t = 0.205: Quadratic 2t^2, Linear t, Smooth0 t^2(2-t), Smooth1 t(1+t(1-t)),
    # Smooth t^2(3-2t) (the default of Radial 3)
    "Radial 2 falloff quadratic|net.sf.openfx.Radial|general|float|mean=0.0882,0.0882,0.0882,0.0882+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 --frames 0 --window 187,279,188,280"
    "Radial falloff default|net.sf.openfx.Radial|general|float|mean=0.1088,0.1088,0.1088,0.1088+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 --frames 0 --window 187,279,188,280"
    "Radial falloff quadratic|net.sf.openfx.Radial|general|float|mean=0.0841,0.0841,0.0841,0.0841+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=0 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff linear|net.sf.openfx.Radial|general|float|mean=0.21,0.21,0.21,0.21+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 --frames 0 --window 187,279,188,280"
    "Radial falloff linear|net.sf.openfx.Radial|general|float|mean=0.205,0.205,0.205,0.205+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff smooth0|net.sf.openfx.Radial|general|float|mean=0.0789,0.0789,0.0789,0.0789+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=2 --frames 0 --window 187,279,188,280"
    "Radial falloff smooth0|net.sf.openfx.Radial|general|float|mean=0.0754,0.0754,0.0754,0.0754+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=2 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff smooth1|net.sf.openfx.Radial|general|float|mean=0.2448,0.2448,0.2448,0.2448+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=3 --frames 0 --window 187,279,188,280"
    "Radial falloff smooth1|net.sf.openfx.Radial|general|float|mean=0.2384,0.2384,0.2384,0.2384+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=3 --frames 0 --window 187,279,188,280"

    # Invert swaps the colors: 1 - t with Linear (0.79 in Radial 2, 0.795 in Radial 3)
    "Radial 2 falloff linear invert|net.sf.openfx.Radial|general|float|mean=0.79,0.79,0.79,0.79+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 invert=1 --frames 0 --window 187,279,188,280"
    "Radial falloff linear invert|net.sf.openfx.Radial|general|float|mean=0.795,0.795,0.795,0.795+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=1 invert=1 --frames 0 --window 187,279,188,280"
    "Radial 2 falloff smooth|net.sf.openfx.Radial|general|float|mean=0.1138,0.1138,0.1138,0.1138+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=4 --frames 0 --window 187,279,188,280"
    "Radial falloff smooth|net.sf.openfx.Radial|general|float|mean=0.1088,0.1088,0.1088,0.1088+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 falloff=4 --frames 0 --window 187,279,188,280"

    # Extent = Format with no Source: the RoD is the format, also when only Color 0 is not black (here with Invert).
    # The output keeps the PAR of the project (16/15), since hostDemo has no multiple clip PARs, and the output format
    # is the 640x480 format at that PAR: 600x480 pixels
    "Radial 2 format invert|net.sf.openfx.Radial|general|*|nonconst+bounds=0,0,600,480+format=0,0,600,480+mean=0.769,0.769,0.769,0.769||-m 2 -i Source=none -i Mask=none extent=0 invert=1"
    "Radial format invert|net.sf.openfx.Radial|general|*|nonconst+bounds=0,0,600,480+format=0,0,600,480||-i Source=none -i Mask=none extent=0 invert=1"

    # a coloured transparent Color 0 (red) is drawn outside: the output is not premultiplied
    "Radial premultiply replace red color0|net.sf.openfx.Radial|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1"

    # with Invert, Color 0 (red) is drawn inside, where the alpha is 0: not premultiplied; a red Color 1 is drawn
    # outside, where the alpha is 1: premultiplied
    "Radial premultiply replace invert red color0|net.sf.openfx.Radial|general|*|premult=UnPreMultiplied||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1 invert=1"
    "Radial premultiply replace invert red color1|net.sf.openfx.Radial|general|*|premult=PreMultiplied||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color1=1,0,0,1 premultiply=1 replace=1 invert=1"

    # R is not drawn: the red of Color 0 does not count
    "Radial premultiply replace red color0 R off|net.sf.openfx.Radial|general|*|premult=PreMultiplied||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1 NatronOfxParamProcessR=0"

    # Rectangle and Radial with Process A on an opaque Source make the Output UnPremultiplied, also
    # with Mix 0 (issue #328)
    "Radial opaque mix 0|net.sf.openfx.Radial|general|*|notidentity||-i Source=file:convsrc.pfm#opaque -i Mask=none mix=0"

    # a connected mask outside the render window: the host has no image for it, and the output is the background
    # (debug builds crashed)
    "Radial mask without an image|net.sf.openfx.Radial|general|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=rod:10000,10000,10010,10010"
)
