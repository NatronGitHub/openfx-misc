# shellcheck shell=bash
# The renders of GridWarp, sourced by rendertest.sh (see the format of its test list there).
# The default grids are 5 x 5 points over hostDemo's PAL project (768 x 576 canonical, PAR 16/15): the point
# k = j * 5 + i at (192 i, 144 j), with tangents of a third of the spacing (64 along x, 48 along y). Point 12 is the
# centre (384, 288), point 0 the bottom-left corner. hostDemo connects its default image to every input that is not
# given, so the renders disconnect the Mask (-i Mask=none) unless they test it.
tests+=(
    # equal grids give the Source back (an identity), at every depth
    "GridWarp default identity|net.sf.openfx.GridWarp|general|*|identity+mean=0.25,0.5,0.75,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 --frames 0"
    # Output Source and Destination are their inputs, unwarped
    "GridWarp output source|net.sf.openfx.GridWarp|general|float|identity+mean=0.25,0.5,0.75,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 -i Destination=solid:1,0,0,1 output=Source destination_p12=420,300 --frames 0"
    "GridWarp output destination|net.sf.openfx.GridWarp|general|float|identity+mean=1,0,0,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 -i Destination=solid:1,0,0,1 output=Destination destination_p12=420,300 --frames 0"

    # one point moved, on black: the triangles of the destination grid cover the project with no hole (a hole
    # would be black), so a solid Source stays solid inside the grid
    "GridWarp one point moved covers|net.sf.openfx.GridWarp|general|*|notidentity+mean=0.25,0.5,0.75,1+range=0.25,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 destination_p12=440,320 --frames 0 --window 10,10,700,560"
    # the same with the source point moved, and a tangent
    "GridWarp source point moved covers|net.sf.openfx.GridWarp|general|float|notidentity+mean=0.25,0.5,0.75,1+range=0.25,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 source_p12=330,250 --frames 0 --window 10,10,700,560"
    "GridWarp tangent covers|net.sf.openfx.GridWarp|general|float|notidentity+mean=0.25,0.5,0.75,1+range=0.25,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 destination_e12=120,40 destination_n12=-30,90 --frames 0 --window 10,10,700,560"
    # a moved point changes the image, and the tiles are the same region of the full render (the RoI covers the
    # source of each tile), with the sinc filters too
    "GridWarp one point moved tile|net.sf.openfx.GridWarp|general|float|nonconst+tile+changed:Source||-i Mask=none -i Source=checker:3 destination_p12=440,320 --frames 0 --window 300,200,420,330"
    "GridWarp Lanczos6 tile|net.sf.openfx.GridWarp|general|float|nonconst+tile||-i Mask=none -i Source=checker:3 destination_p12=440,320 filter=Lanczos6 --frames 0 --window 330,230,450,350"
    "GridWarp submesh 1 tile|net.sf.openfx.GridWarp|general|float|nonconst+tile||-i Mask=none -i Source=checker:3 destination_p12=440,320 submeshResolution=1 --frames 0 --window 300,200,420,330"
    # the kernels sum to 1, also stretched where the grid shrinks the image (the centre cells shrunk to a third):
    # a solid stays solid
    "GridWarp Sinc4 shrunk solid|net.sf.openfx.GridWarp|general|float|mean=0.25,0.5,0.75,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 source_p6=0,0 source_p7=384,0 source_p8=768,0 source_p11=0,288 source_p13=768,288 source_p16=0,576 source_p17=384,576 source_p18=768,576 filter=Sinc4 --frames 0 --window 300,220,420,330"

    # the background, where the destination grid's corner moved inward (the window, at the bottom-left, is
    # outside the grid): On Black, On Source (the default), On Destination and On Background
    "GridWarp on black|net.sf.openfx.GridWarp|general|*|mean=0,0,0,0||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    "GridWarp on source|net.sf.openfx.GridWarp|general|float|mean=0.25,0.5,0.75,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    "GridWarp on destination|net.sf.openfx.GridWarp|general|float|mean=1,0,0,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 -i Destination=solid:1,0,0,1 background=2 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    "GridWarp on background|net.sf.openfx.GridWarp|general|float|mean=0,1,0,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 -i Background=solid:0,1,0,1 background=3 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    # Background Mix blends the whole output with the background, inside the grid too (the window is inside)
    "GridWarp background mix 0.5|net.sf.openfx.GridWarp|general|float|mean=0.125,0.75,0.375,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 -i Background=solid:0,1,0,1 background=3 backgroundMix=0.5 destination_p12=440,320 --frames 0 --window 300,200,420,330"
    # On Black, the RoD is the destination grid's bounding box plus one pixel: the corner moved out to (-96, -72)
    # (-90 pixels) gives x1 = -91, y1 = -73 (and x2, y2: the project's corner plus one pixel)
    "GridWarp on black bounds|net.sf.openfx.GridWarp|general|float|bounds=-91,-73,721,577||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 destination_p0=-96,-72 --frames 0 --window -200,-200,800,700"

    # where the source grid's corner is outside the Source (moved out to (-96, -72)), the bottom-left of the output
    # samples outside it: the edge pixels repeat (Black Outside off, the default), so a solid stays solid; with
    # Black Outside, it is transparent black there
    "GridWarp edge repeat|net.sf.openfx.GridWarp|general|float|notidentity+mean=0.25,0.5,0.75,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 source_p0=-96,-72 --frames 0 --window 0,0,30,30"
    "GridWarp black outside|net.sf.openfx.GridWarp|general|float|mean=0,0,0,0||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 source_p0=-96,-72 black_outside=1 --frames 0 --window 0,0,30,30"

    # the morph: both solids warped to the grid halfway, then dissolved halfway (point 12 differs in the grids)
    "GridWarp morph|net.sf.openfx.GridWarp|general|*|notidentity+mean=0.625,0.25,0.375,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 -i Destination=solid:1,0,0,1 output=Morph warp=0.5 mix=0.5 destination_p12=440,320 --frames 0 --window 10,10,700,560"
    # Mix 1 gives the Destination alone (hostDemo has no transition context, where Transition drives Warp and Mix)
    "GridWarp morph mix 1|net.sf.openfx.GridWarp|general|float|mean=1,0,0,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 -i Destination=solid:1,0,0,1 output=Morph warp=0.5 mix=1 destination_p12=440,320 --frames 0 --window 10,10,700,560"

    # the mask dissolves the warped image with the unwarped Source: outside the moved corner the warped image is
    # black (On Black), so a mask of 0.25 gives 0.75 of the Source, Invert Mask 0.25, and Fringe 4 m (1 - m) = 0.75,
    # 0.25 of the Source
    "GridWarp mask|net.sf.openfx.GridWarp|general|float|mean=0.1875,0.375,0.5625,0.75||-i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:0.25,0.25,0.25,0.25 background=0 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    "GridWarp mask invert|net.sf.openfx.GridWarp|general|float|mean=0.0625,0.125,0.1875,0.25||-i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:0.25,0.25,0.25,0.25 background=0 maskInvert=1 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    "GridWarp mask fringe|net.sf.openfx.GridWarp|general|float|mean=0.0625,0.125,0.1875,0.25||-i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:0.25,0.25,0.25,0.25 background=0 maskFringe=1 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    # Mask Channel from Source (its alpha, 0.5) takes precedence over the Mask input (0.25)
    "GridWarp mask from source|net.sf.openfx.GridWarp|general|float|mean=0.125,0.25,0.375,0.25||-i Source=solid:0.25,0.5,0.75,0.5 -i Mask=solid:0.25,0.25,0.25,0.25 background=0 maskChannelInput=4 destination_p0=100,100 --frames 0 --window 0,0,30,30"

    # the source transform moves both grids (Use Source Transform): the warp is unchanged and the solid stays
    # solid; the extra matrix too
    "GridWarp source transform|net.sf.openfx.GridWarp|general|float|notidentity+mean=0.25,0.5,0.75,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 sourceTranslate=20,10 sourceRotate=5 destination_p12=440,320 --frames 0 --window 100,100,600,450"
    # the destination transform alone (unlinked) moves the destination grid, on black: its bounds (the RoD is the
    # grid's bounding box plus one pixel). Translate 32 (30 pixels): 29 to 751. Inverted: by -32, -31 to 691.
    "GridWarp destination translate bounds|net.sf.openfx.GridWarp|general|float|notidentity+bounds=29,-1,751,577||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 useSourceTransform=0 destinationTranslate=32,0 --frames 0 --window -50,-50,800,700"
    "GridWarp destination translate inverted bounds|net.sf.openfx.GridWarp|general|float|notidentity+bounds=-31,-1,691,577||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 useSourceTransform=0 destinationTranslate=32,0 destinationInvertMatrix=1 --frames 0 --window -50,-50,800,700"
    # T.C.R.K.S.C^-1, after the extra matrix, about the centre (384, 288), on the project's corners: x + 16 (the extra
    # matrix), then scale 0.5, skew X 0.25 (x + 0.25 y), rotate 90 ((x, y) -> (-y, x)) and translate (10.3, 5.7) give
    # x from 250.3 to 538.3 (234.66 to 504.66 pixels) and y from 73.7 to 529.7
    "GridWarp destination transform bounds|net.sf.openfx.GridWarp|general|float|notidentity+bounds=233,72,506,531||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 useSourceTransform=0 destinationTranslate=10.3,5.7 destinationRotate=90 destinationScale=0.5,0.5 destinationSkewX=0.25 destinationMatrix1=1,0,16 --frames 0 --window -50,-50,800,700"
    # Skew Order: X and Y skews of 0.25 after a scale of 0.5 and before the translate (10.3, 5.7), XY (the matrix
    # Skew X times Skew Y: (1.0625 x + 0.25 y, 0.25 x + y)) and YX ((x + 0.25 y, 0.25 x + 1.0625 y)): x from 154.3 to
    # 634.3 and from 166.3 to 622.3, y from 101.7 to 485.7 and from 92.7 to 494.7
    "GridWarp skew order XY bounds|net.sf.openfx.GridWarp|general|float|notidentity+bounds=143,100,596,487||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 useSourceTransform=0 destinationTranslate=10.3,5.7 destinationScale=0.5,0.5 destinationSkewX=0.25 destinationSkewY=0.25 --frames 0 --window -50,-50,800,700"
    "GridWarp skew order YX bounds|net.sf.openfx.GridWarp|general|float|notidentity+bounds=154,91,585,496||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 useSourceTransform=0 destinationTranslate=10.3,5.7 destinationScale=0.5,0.5 destinationSkewX=0.25 destinationSkewY=0.25 destinationSkewOrder=1 --frames 0 --window -50,-50,800,700"
    # a destination grid smaller than the Source, on black: the RoD is the grid's alone (scale 0.5 and translate
    # (10.3, 5.7): x from 202.3 to 586.3, 189.66 to 549.66 pixels, y from 149.7 to 437.7)
    "GridWarp small grid bounds|net.sf.openfx.GridWarp|general|float|notidentity+bounds=188,148,551,439||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 useSourceTransform=0 destinationTranslate=10.3,5.7 destinationScale=0.5,0.5 --frames 0 --window -50,-50,800,700"
    # both grids moved by half a pixel, on black: their bottom and top edges go through the pixel centres of a row,
    # which is covered whole (a pixel centre on an edge is covered; a solid row, not dotted: the patches keep a
    # straight edge's position exact, with or without fused multiply-adds). Up by half a pixel: the bottom edge at
    # y = 0.5 and the top edge at 576.5; down by 575.5, the top edge at y = 0.5, where the top row of cells starts
    # far below it (y = -143.5), the case that a sum relative to the patch's first corner alone gets wrong
    "GridWarp half-pixel bottom edge|net.sf.openfx.GridWarp|general|float|mean=0.25,0.5,0.75,1+tol=1e-6||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 sourceTranslate=0,0.5 --frames 0 --window 0,0,720,1"
    "GridWarp half-pixel top edge|net.sf.openfx.GridWarp|general|float|mean=0.25,0.5,0.75,1+tol=1e-6||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 sourceTranslate=0,0.5 --frames 0 --window 0,576,720,577"
    "GridWarp half-pixel top edge near 0|net.sf.openfx.GridWarp|general|float|mean=0.25,0.5,0.75,1+tol=1e-6||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 sourceTranslate=0,-575.5 --frames 0 --window 0,0,720,1"
    # Set BBox To Format: the Source's format, though the grid's corner moved out
    "GridWarp bbox format|net.sf.openfx.GridWarp|general|float|bounds=0,0,720,576||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 bbox=1 destination_p0=-96,-72 --frames 0 --window -200,-200,800,700"

    # the RoI covers the source of each tile where the warp turns the image or shears it, which stretches the kernels
    # along other axes than the grid's: the destination grid scaled by 0.1 along x and turned by 90 degrees (the
    # Source's x shrunk tenfold along the output's y), with the source grid scaled by 0.1 along y (the Source's y
    # stretched tenfold along the output's x, where a RoI made of the cells' boxes alone cuts the kernels), or
    # scaled by 0.2 along y and skewed by 3
    "GridWarp turned grid Keys tile|net.sf.openfx.GridWarp|general|float|nonconst+tile||-i Mask=none -i Source=checker:3 useSourceTransform=0 sourceScale=1,0.1 destinationScale=0.1,1 destinationRotate=90 filter=Keys --frames 0 --window 300,265,420,300"
    "GridWarp turned grid Lanczos6 tile|net.sf.openfx.GridWarp|general|float|nonconst+tile||-i Mask=none -i Source=checker:3 useSourceTransform=0 sourceScale=1,0.1 destinationScale=0.1,1 destinationRotate=90 filter=Lanczos6 --frames 0 --window 300,265,420,300"
    "GridWarp sheared grid Lanczos6 tile|net.sf.openfx.GridWarp|general|float|nonconst+tile||-i Mask=none -i Source=checker:3 useSourceTransform=0 destinationScale=1,0.2 destinationSkewX=3 filter=Lanczos6 --frames 0 --window 330,270,450,310"
    # a vertex beyond the int range in pixels (the centre point at x = 3e9): the outer edge of the grid is unchanged,
    # so the triangles still cover it all, and a solid stays solid
    "GridWarp far vertex covers|net.sf.openfx.GridWarp|general|float|mean=0.25,0.5,0.75,1+range=0.25,1||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 destination_p12=3e9,288 --frames 0 --window 10,10,700,560"

    # a point keyed at frames 0 and 10 (the pools animate): the warp changes between them
    "GridWarp keyed point|net.sf.openfx.GridWarp|general|float|framesdiffer+keys:destination_p12=2||-i Mask=none -i Source=checker:3 destination_p12@0=384,288 destination_p12@10=480,360 --frames 0,5"
    # a tile at render scale 0.5 (positions and tangents scaled alike)
    "GridWarp scale 0.5 tile|net.sf.openfx.GridWarp|general|float|nonconst+tile||-i Mask=none -i Source=checker:3 destination_p12=440,320 destination_e12=100,30 --scale 0.5 --frames 0 --window 150,100,210,165"
    # the unprocessed channels are the Source's (R here), the others warped (black outside the moved corner)
    "GridWarp process R off|net.sf.openfx.GridWarp|general|float|mean=0.25,0,0,0||-i Mask=none -i Source=solid:0.25,0.5,0.75,1 background=0 NatronOfxParamProcessR=0 destination_p0=100,100 --frames 0 --window 0,0,30,30"
    # RGB and Alpha inputs (the output takes the Source's components)
    "GridWarp RGB|net.sf.openfx.GridWarp|general|float|comps=RGB+notidentity+mean=0.25,0.5,0.75+range=0.25,0.75||-i Mask=none -i Source=solid:0.25,0.5,0.75,1#rgb background=0 destination_p12=440,320 --frames 0 --window 10,10,700,560"
    "GridWarp Alpha|net.sf.openfx.GridWarp|general|float|comps=Alpha+notidentity+mean=0.5+range=0.5,0.5||-i Mask=none -i Source=solid:0.25,0.5,0.75,0.5#alpha background=0 destination_p12=440,320 --frames 0 --window 10,10,700,560"
)
