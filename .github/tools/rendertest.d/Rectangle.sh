# shellcheck shell=bash
# The renders of Rectangle, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Extent = Size (issue #287): the output is the area (100-600 x 100-476 pixels), nothing outside it
    "Rectangle|net.sf.openfx.Rectangle|general|*|nonconst||-i Source=none -i Mask=none bottomLeft=100,100 size=300,200"

    # the generator context (hostDemo -c generator): the optional Source is disconnected, and the
    # RoD is the project extent (720x576 pixels), as in the general context without Source
    "Rectangle generator|net.sf.openfx.Rectangle|generator|*|nonconst||-i Source=none -i Mask=none bottomLeft=100,100 size=300,200"
    # the time domain (openfx-supportext#425): version 3 has From Source checked by default: a connected Source's
    # frame range (hostDemo's inputs have frames 0 to 25), else 1-1; version 2 has it unchecked: Frame Range (1-1
    # by default), with or without Source, and checked, the Source's range
    "Rectangle time domain, Source|net.sf.openfx.Rectangle|general|float|timedomain=0,25||-i Mask=none --frames 0"
    "Rectangle time domain, Source, From Source set|net.sf.openfx.Rectangle|general|float|timedomain=0,25+value:frameRange=0,25||-i Mask=none frameRangeFromSource=1 --frames 0"
    "Rectangle time domain, no Source|net.sf.openfx.Rectangle|general|float|timedomain=1,1||-i Source=none -i Mask=none --frames 1"
    "Rectangle time domain, Source, From Source off|net.sf.openfx.Rectangle|general|float|timedomain=1,1||-i Mask=none frameRangeFromSource=0 --frames 1"
    "Rectangle 2 time domain, Source|net.sf.openfx.Rectangle|general|float|timedomain=1,1||-m 2 -i Mask=none --frames 1"
    "Rectangle 2 time domain, no Source|net.sf.openfx.Rectangle|general|float|timedomain=1,1||-m 2 -i Source=none -i Mask=none --frames 1"
    "Rectangle 2 time domain, Source, From Source on|net.sf.openfx.Rectangle|general|float|timedomain=0,25+value:frameRange=0,25||-m 2 -i Mask=none frameRangeFromSource=1 --frames 0"

    # Radial (softness 0) and Rectangle (a 200x200 shape at 100,100) over a solid Source: Invert draws Color 0 (black and
    # transparent) inside and Color 1 (white) outside; Premultiply sets the Source RGB to black outside of the
    # shape (with nothing drawn), or inside with Invert; Replace draws on black in the drawn channels (here inside
    # and outside). With Replace and an opaque Source, the output is premultiplied (UnPremultiplied without Replace).
    # Expand RoD with a connected Source (#533), as Rectangle below: Radial 3 gives the union of the Source RoD and
    # the ellipse's bounding box, with no transparent 1-pixel border; version 2 kept the border
    "Rectangle invert inside|net.sf.openfx.Rectangle|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 invert=1 --frames 0 --window 199,199,201,201"
    "Rectangle invert outside|net.sf.openfx.Rectangle|general|*|mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 invert=1 --frames 0 --window 400,400,410,410"
    "Rectangle premultiply outside|net.sf.openfx.Rectangle|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0,0,0,0 premultiply=1 --frames 0 --window 400,400,410,410"
    "Rectangle premultiply invert inside|net.sf.openfx.Rectangle|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 199,199,201,201"
    "Rectangle premultiply invert outside|net.sf.openfx.Rectangle|general|*|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0,0,0,0 premultiply=1 invert=1 --frames 0 --window 400,400,410,410"

    # Expand RoD with a connected Source (#533): a rectangle that reaches the Source bottom and top edges and passes
    # its right edge (Source canonical 96,100,384,300, rectangle 192,100,480,300; PAR 16/15). Version 3 gives the
    # union of both, with no transparent 1-pixel border around the rectangle; version 2 kept the border
    "Rectangle expand RoD over Source|net.sf.openfx.Rectangle|general|*|bounds=90,100,450,300||-i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Rectangle 2 expand RoD over Source|net.sf.openfx.Rectangle|general|*|bounds=90,99,451,301||-m 2 -i Source=rod:96,100,384,300 -i Mask=none bottomLeft=192,100 size=288,200 --frames 0"
    "Rectangle replace inside|net.sf.openfx.Rectangle|general|*|mean=0.2,0.2,0.2,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 199,199,201,201"
    "Rectangle replace outside|net.sf.openfx.Rectangle|general|*|notidentity+mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 color1=0.2,0.2,0.2,0.5 replace=1 --frames 0 --window 400,400,410,410"
    "Rectangle premultiply replace opaque|net.sf.openfx.Rectangle|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1"
    "Rectangle premultiply opaque|net.sf.openfx.Rectangle|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1"
    # A Mix above 1 renders as Mix 1 (eMixClamp): with an unpremultiplied Source, the output is premultiplied, as at Mix 1
    "Rectangle premultiply replace, Mix 2|net.sf.openfx.Rectangle|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1 mix=2"
    "Rectangle premultiply replace, Mix 1|net.sf.openfx.Rectangle|general|*|premult=PreMultiplied+notidentity||-i Source=file:autocrop.pfm -i Mask=none bottomLeft=10,8 size=32,16 premultiply=1 replace=1"

    # Premultiply in the softness: the Source RGB times the shape weight (0.399 here, the output with Color 1 white)
    "Rectangle 2 softness weight|net.sf.openfx.Rectangle|general|float|mean=0.399,0.399,0.399,0.399||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 --frames 0 --window 110,199,111,201"
    "Rectangle softness weight|net.sf.openfx.Rectangle|general|float|mean=0.4224,0.4224,0.4224,0.4224||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 --frames 0 --window 110,199,111,201"

    # Falloff (#288), Rectangle 2: t = 16.75/37.5 = 0.4467 across the Softness (40 canonical = 37.5 pixels; x 110.5 -
    # 93.75 pixels): Linear t, Smooth0 t^2(2-t), Smooth1 t(1+t(1-t)), Smooth t^2(3-2t) (Quadratic, its default, 2t^2 =
    # 0.399 above). Rectangle 3 spans one more pixel: t = (16.75 + 0.5)/(37.5 + 1) = 0.4481, and Smooth is its default.
    "Rectangle 2 falloff linear|net.sf.openfx.Rectangle|general|float|mean=0.4467,0.4467,0.4467,0.4467+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=1 --frames 0 --window 110,199,111,201"
    "Rectangle falloff linear|net.sf.openfx.Rectangle|general|float|mean=0.4481,0.4481,0.4481,0.4481+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=1 --frames 0 --window 110,199,111,201"
    "Rectangle 2 falloff smooth0|net.sf.openfx.Rectangle|general|float|mean=0.3099,0.3099,0.3099,0.3099+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=2 --frames 0 --window 110,199,111,201"
    "Rectangle falloff smooth0|net.sf.openfx.Rectangle|general|float|mean=0.3116,0.3116,0.3116,0.3116+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=2 --frames 0 --window 110,199,111,201"
    "Rectangle 2 falloff smooth1|net.sf.openfx.Rectangle|general|float|mean=0.5571,0.5571,0.5571,0.5571+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=3 --frames 0 --window 110,199,111,201"
    "Rectangle falloff smooth1|net.sf.openfx.Rectangle|general|float|mean=0.5589,0.5589,0.5589,0.5589+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=3 --frames 0 --window 110,199,111,201"
    "Rectangle 2 falloff smooth|net.sf.openfx.Rectangle|general|float|mean=0.4203,0.4203,0.4203,0.4203+tol=0.0005||-m 2 -i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=4 --frames 0 --window 110,199,111,201"
    "Rectangle falloff smooth|net.sf.openfx.Rectangle|general|float|mean=0.4224,0.4224,0.4224,0.4224+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 falloff=4 --frames 0 --window 110,199,111,201"

    # Invert swaps the colors: 1 - t with Linear (0.79 in Radial 2, 0.795 in Radial 3)
    "Rectangle 2 premultiply softness|net.sf.openfx.Rectangle|general|*|mean=0.1995,0.1995,0.1995,1||-m 2 -i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=40 color1=0,0,0,0 premultiply=1 --frames 0 --window 110,199,111,201"

    # Rectangle 3 with Corner Radius 40 (37.5 x 40 pixels): the straight edges keep the Softness of the rectangle
    # (pixel 110 at mid-height: 0.4224, as without a radius); in the corner, pixel (115, 120) is at d = 0.6435 of the
    # corner ellipse (u = (37.5 - 21.75)/37.5, v = (40 - 20.5)/40), 13.89 pixels inside it along its radius, over a
    # Softness of 38.88 pixels there (37.5 and 40 weighted by |u| r.x and |v| r.y): Smooth((13.89 + 0.5)/(38.88 + 1))
    # = 0.2965, less than the weight of the straight edges (0.3192)
    "Rectangle corner radius edge|net.sf.openfx.Rectangle|general|float|mean=0.4224,0.4224,0.4224,0.4224+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 cornerRadius=40,40 --frames 0 --window 110,199,111,201"
    "Rectangle corner radius corner|net.sf.openfx.Rectangle|general|float|mean=0.2965,0.2965,0.2965,0.2965+tol=0.0005||-i Source=none -i Mask=none bottomLeft=100,100 size=200,200 softness=40 cornerRadius=40,40 --frames 0 --window 115,120,116,121"
    "Rectangle premultiply softness|net.sf.openfx.Rectangle|general|*|mean=0.2112,0.2112,0.2112,1||-i Source=solid:0.5,0.5,0.5,1 -i Mask=none bottomLeft=100,100 size=200,200 softness=40 color1=0,0,0,0 premultiply=1 --frames 0 --window 110,199,111,201"

    # Rectangle: the shape is the format, with a softness so that Invert draws Color 1 near its edges (it was an
    # empty RoD, a constant output). The output format has the PAR of the output, the project's, as in Radial
    "Rectangle format invert|net.sf.openfx.Rectangle|general|*|nonconst+bounds=0,0,600,480+format=0,0,600,480||-i Source=none -i Mask=none extent=0 softness=50 invert=1"

    # a coloured transparent Color 0 (red) is drawn outside: the output is not premultiplied
    "Rectangle premultiply replace red color0|net.sf.openfx.Rectangle|general|*|premult=UnPreMultiplied+notidentity||-i Source=file:autocrop.pfm#opaque -i Mask=none bottomLeft=10,8 size=32,16 color0=1,0,0,0 premultiply=1 replace=1"

    # Rectangle and Radial with Process A on an opaque Source make the Output UnPremultiplied, also
    # with Mix 0 (issue #328)
    "Rectangle opaque mix 0|net.sf.openfx.Rectangle|general|*|notidentity||-i Source=file:convsrc.pfm#opaque -i Mask=none mix=0"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 gives the rectangle (1),
    # a mask of -0.5 the input (0.5); the obsolete version extrapolates (0.5 + 1.5 x 0.5); a pixel inside the
    # default rectangle
    "Rectangle mask 1.5|net.sf.openfx.Rectangle|general|float|mean=1,1,1,1+tol=1e-6||--window 360,288,361,289 -i Source=solid:0.5,0.5,0.5,0.5 -i Mask=solid:1.5,1.5,1.5,1.5"
    "Rectangle mask -0.5|net.sf.openfx.Rectangle|general|float|mean=0.5,0.5,0.5,0.5+tol=1e-6||--window 360,288,361,289 -i Source=solid:0.5,0.5,0.5,0.5 -i Mask=solid:-0.5,-0.5,-0.5,-0.5"
    "Rectangle 2 mask 1.5|net.sf.openfx.Rectangle|general|float|mean=1.25,1.25,1.25,1.25+tol=1e-6||-m 2 --window 360,288,361,289 -i Source=solid:0.5,0.5,0.5,0.5 -i Mask=solid:1.5,1.5,1.5,1.5"

    # a connected mask outside the render window: the host has no image for it, and the output is the background
    # (debug builds crashed)
    "Rectangle mask without an image|net.sf.openfx.Rectangle|general|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=rod:10000,10000,10010,10010"
)
