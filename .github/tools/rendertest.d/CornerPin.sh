# shellcheck shell=bash
# The renders of CornerPin, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # CornerPin "Set to input format" (#270): the "from" points are the input format (hostDemo's
    # PAL SD, 768x576 canonical; the project on OFX 1.4 hosts, the same here), not its RoD (rod:);
    # "Set to input rod" still copies the RoD
    "CornerPin set to input format|net.sf.openfx.CornerPinPlugin|filter|float|value:from1=0,0+value:from2=768,0+value:from3=768,576+value:from4=0,576||-i Source=rod:10,20,300,200 -s setToInputFormat --frames 0"

    # a 64x48 PFM at (100,50): its format (in canonical coordinates, x times the PAR 768/720) is not the project's
    "CornerPin set to input format, file|net.sf.openfx.CornerPinPlugin|filter|float|value:from1=106.666667,50+value:from2=174.933333,50+value:from3=174.933333,98+value:from4=106.666667,98||-i Source=file:autocrop.pfm@100,50 -s setToInputFormat --frames 0"
    "CornerPin set to input rod|net.sf.openfx.CornerPinPlugin|filter|float|value:from1=10,20+value:from2=300,20+value:from3=300,200+value:from4=10,200||-i Source=rod:10,20,300,200 -s setToInputRod --frames 0"

    # a constant image stays constant (the weights sum to 1), also through CornerPin, Card3D and Reformat
    "CornerPin Sinc4 solid|net.sf.openfx.CornerPinPlugin|filter|float|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 filter=Sinc4 to2=700,30 --frames 0 --window 200,200,400,300"

    # Downscale Filtering is Exact by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling in DirBlur 1 and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493)
    "CornerPin default prefilter|net.sf.openfx.CornerPinPlugin|filter|float|value:downscaleFiltering=Exact||-i Source=checker:1 --frames 0 --window 300,250,340,290"
    "CornerPin 1 default no prefilter|net.sf.openfx.CornerPinPlugin|filter|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 --frames 0 --window 300,250,340,290"

    # CornerPin with two pins (#270): version 2 maps them with a similarity of the pixel grid, version 1
    # with a similarity of canonical coordinates. (0,0) and (768,0) to (0,0) and (0,768) on the PAL input
    # (PAR 768/720): a rotation by 90 degrees, with a scale of 768/720 in pixels (the output RoD is
    # x -614.4..0, y 0..768 pixels) or of 1 in canonical coordinates (x -540..0 pixels, y 0..768),
    # one more pixel on each side for the filter (except y1, clipped by the window at 0); in pixels, version 1
    # scales the image down along one axis, so with Black Outside its RoD grows by one more pixel on each side,
    # where the edges fade (https://github.com/NatronGitHub/openfx-supportext/pull/387; it was -541,0,1,769)
    "CornerPin two pins pixel similarity|net.sf.openfx.CornerPinPlugin|filter|float|bounds=-616,0,1,769||-i Source=rod:0,0,768,576 enable3=0 enable4=0 from1=0,0 from2=768,0 to1=0,0 to2=0,768 --frames 0 --window -700,0,10,800"
    "CornerPin 1 two pins canonical similarity|net.sf.openfx.CornerPinPlugin|filter|float|bounds=-542,0,2,770||-m 1 -i Source=rod:0,0,768,576 enable3=0 enable4=0 from1=0,0 from2=768,0 to1=0,0 to2=0,768 --frames 0 --window -700,0,10,800"

    # tiled renders are the same as the full render with the prefilter (the RoI covers the widened
    # kernel): anisotropic scale and rotation with the PAR of the PAL input, a perspective CornerPin,
    # DirBlur (always the blurred path), motion blur, Lanczos6 near the image edge, render scale 0.5
    # (the RoI divides by it), Reformat and Card3D (projective: the RoI takes the 16x cap)
    "CornerPin prefilter perspective tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Lanczos4 downscaleFiltering=Exact --frames 0 --window 320,210,440,300"

    # Feline (https://github.com/NatronGitHub/openfx-supportext/pull/332), in tiles: a rotated
    # anisotropic scale (rendered lazily) and a perspective (per pixel); the source RoI grows by its reach
    "CornerPin feline perspective tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Lanczos4 downscaleFiltering=Feline --frames 0 --window 320,210,440,300"

    # Rows (https://github.com/NatronGitHub/openfx-supportext/pull/349), in each plug-in of the family: its
    # kernels sum to 1, so a rotated solid stays solid inside the image, and tiles (rendered from their RoI)
    # match the full render
    "CornerPin rows perspective tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Mitchell downscaleFiltering=Rows --frames 0 --window 320,210,440,300"
    # Box under a perspective integrates the box of each pixel's projected corners
    # (https://github.com/NatronGitHub/openfx-supportext/pull/397). A regression guard of the RoI code (the
    # covering pixels of the RoI): a tile is the same region of the whole render (it was before #397 too, since
    # hostDemo concatenates no upstream transform).
    "CornerPin box perspective tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Box --frames 0 --window 320,210,440,300"
    # The output of Box under a strong perspective (pins narrowing to the top), an 8x8 window where the source is
    # compressed: with the projected-corner box, the mean is 0.511368; with the box of the footprint linearized at
    # the pixel centre (before #397) it was 0.510115, 125 times the tolerance away
    "CornerPin box strong perspective|net.sf.openfx.CornerPinPlugin|filter|float|tol=1e-5+mean=0.511368,0.511368,0.511368,0.511368||-i Source=checker:1 to1=100,100 to2=668,100 to3=420,300 to4=348,300 filter=Box --frames 0 --window 272,173,280,181"

    # Regression (SupportExt #257, fixed in #261): a transform that can't be computed renders black:
    # CornerPin with collinear "to" points (before: every pixel sampled the source at the origin, at
    # its black edge, which gave mean=0.0625,0.125,0.188,0.25 here)
    # https://github.com/NatronGitHub/openfx-supportext/pull/261
    "CornerPin collinear to points|net.sf.openfx.CornerPinPlugin|filter|float|mean=0,0,0,0+range=0,0||-i Source=solid:0.25,0.5,0.75,1 to1=100,100 to2=200,100 to3=300,100 to4=400,100 --frames 0"

    # Downscale Filtering Exact, Lanczos6, tiles against the full render
    # (https://github.com/NatronGitHub/openfx-supportext/issues/281): the source RoI of each tile comes
    # from the effect's own transform (https://github.com/NatronGitHub/openfx-supportext/pull/283).
    # Black Outside on: a tile from the corner of the RoD (black, outside the transformed image) across
    # the image corner (it is clipped to the RoD). Black Outside off: a tile over the image corner.
    # Regression (https://github.com/NatronGitHub/openfx-supportext/issues/273, fixed in
    # https://github.com/NatronGitHub/openfx-supportext/pull/286): with Black Outside off, a tile of
    # the RoD whose source RoI misses the source rendered black instead of repeating the source edge
    # (the RoI now reaches the nearest edge of the source). The CornerPin case is one of the tiles of
    # _tile_renders below ("CornerPin perspective black outside 0 top left corner tile").
    "CornerPin prefilter Lanczos6 black outside tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=250,200 to2=470,190 to3=460,380 to4=260,370 filter=Lanczos6 downscaleFiltering=Exact black_outside=1 --frames 0 --window 0,0,300,250"
    "CornerPin prefilter Lanczos6 edge tile|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+tile||-i Source=checker:3 to1=250,200 to2=470,190 to3=460,380 to4=260,370 filter=Lanczos6 downscaleFiltering=Exact black_outside=0 --frames 0 --window 230,180,330,260"
    # Extend Edges: as in Transform.sh (the RoD, the source's edge pixels repeated over the source RoD); the "to"
    # points at x 200 and 560 are pixels 187.5 and 525 (hostDemo's pixel aspect ratio is 16/15)
    "CornerPin extend edges default off|net.sf.openfx.CornerPinPlugin|filter|float|value:extendEdges=0+bounds=187,150,525,430||-i Source=solid:0.25,0.5,0.75,1 to1=200,150 to2=560,150 to3=560,430 to4=200,430 black_outside=0 --frames 0"
    # Clamp and Deringing, as in Transform 2 (#571, Natron#2865): the impulse of kimpulse.pfm moved up by 0.25 pixel
    # (the four pins translated), Sinc4 overshoots to 1.00962 at row 32 and undershoots to -0.14423 at row 34,
    # -0.20192 at row 31 (see "Transform Sinc4 impulse" in rendertest.d/Transform.sh); in version 2, Clamp sets the negative
    # values to 0 and keeps the overshoot above 1, Deringing clamps each 1D pass to the range of the values it read;
    # in version 1, Clamp limits each 1D pass to its two nearest pixels
    "CornerPin 1 Sinc4 clamp impulse|net.sf.openfx.CornerPinPlugin|filter|float|tol=1e-4+mean=1,1,1,1||-m 1 -i Source=file:kimpulse.pfm from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=0,0.25 to2=768,0.25 to3=768,576.25 to4=0,576.25 filter=Sinc4 clamp=1 --frames 0 --window 32,32,33,33"
    "CornerPin 1 Sinc4 clamp impulse row 31|net.sf.openfx.CornerPinPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-m 1 -i Source=file:kimpulse.pfm from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=0,0.25 to2=768,0.25 to3=768,576.25 to4=0,576.25 filter=Sinc4 clamp=1 --frames 0 --window 32,31,33,32"
    "CornerPin Sinc4 clamp impulse|net.sf.openfx.CornerPinPlugin|filter|float|tol=1e-4+mean=1.00962,1.00962,1.00962,1||-i Source=file:kimpulse.pfm from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=0,0.25 to2=768,0.25 to3=768,576.25 to4=0,576.25 filter=Sinc4 clamp=1 --frames 0 --window 32,32,33,33"
    "CornerPin Sinc4 clamp impulse row 31|net.sf.openfx.CornerPinPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:kimpulse.pfm from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=0,0.25 to2=768,0.25 to3=768,576.25 to4=0,576.25 filter=Sinc4 clamp=1 --frames 0 --window 32,31,33,32"
    "CornerPin Sinc4 deringing impulse|net.sf.openfx.CornerPinPlugin|filter|float|tol=1e-4+mean=1,1,1,1||-i Source=file:kimpulse.pfm from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=0,0.25 to2=768,0.25 to3=768,576.25 to4=0,576.25 filter=Sinc4 deringing=1 --frames 0 --window 32,32,33,33"
    "CornerPin Sinc4 deringing impulse row 31|net.sf.openfx.CornerPinPlugin|filter|float|tol=1e-4+mean=0,0,0,1||-i Source=file:kimpulse.pfm from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=0,0.25 to2=768,0.25 to3=768,576.25 to4=0,576.25 filter=Sinc4 deringing=1 --frames 0 --window 32,31,33,32"
    "CornerPin default clamp deringing|net.sf.openfx.CornerPinPlugin|filter|float|value:clamp=0+value:deringing=0||-i Source=checker:1 --frames 0 --window 300,250,340,290"
    "CornerPin extend edges|net.sf.openfx.CornerPinPlugin|filter|float|bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 to1=200,150 to2=560,150 to3=560,430 to4=200,430 black_outside=0 extendEdges=1 --frames 0"
)
# The tile renders of CornerPin (_tile_renders in rendertest.sh), as Transform's (Transform.sh): a
# perspective CornerPin (the bottom half of the source pinned to a trapezoid, RoD 0,0,675,353 with
# Black Outside off, 0,0,676,354 with it on), with Black Outside off and on, a tile across each side
# of the RoD and across each of its corners; CornerPinMasked.sh renders one edge and one corner
# masked at Mix 0.5. The RoD's left and bottom sides are at 0, the image edge: its left edge, bottom
# edge and bottom corner tiles start on that side instead of crossing it (a window below 0 would be
# clipped to the same tile). The plain tiles are outside the image, except the bottom edge and
# bottom corners (the bottom of the RoD is the bottom of the image). Black Outside off: before
# https://github.com/NatronGitHub/openfx-supportext/pull/286 (#273), the top corner tiles and the
# left, right and top edge tiles, whose source RoI missed the source, were black and failed. The top
# left corner tile, Black Outside off, replaces a former far tile of the table above.
_tile_renders "CornerPin perspective" CornerPinPlugin "from3=720,288 from4=0,288 to1=0,0 to2=720,0 to3=460,300 to4=260,300" \
    "left_edge=0,150,60,210 right_edge=645,150,705,210 bottom_edge=300,0,360,40 top_edge=150,330,210,380 bottom_left_corner=0,0,60,40 bottom_right_corner=616,0,706,40 top_left_corner=0,330,60,380 top_right_corner=616,330,706,380"
# The GPU render (see Transform.sh): a perspective, animated over the shutter for motion blur, and without blur
# with each path but Rows (which renders on the CPU)
_a="-i Source=checker:3 from1=0,0 from2=768,0 from3=768,576 from4=0,576 -s to1@0=300,200 -s to1@2=320,180 -s to2@0=420,180 -s to2@2=460,190 -s to3@0=460,330 -s to3@2=440,360 -s to4@0=330,300 -s to4@2=310,320"
tests+=(
    "CornerPin GPU motion blur 1|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1+gputies=3||$_a motionBlur=1 --frames 1,0 --window 320,210,440,300"
    "CornerPin GPU motion blur 10|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1||$_a motionBlur=10 --frames 1,0 --window 360,240,400,270"
    "CornerPin GPU motion blur NaN and infinities|net.sf.openfx.CornerPinPlugin|filter|float|notidentity+framesdiffer+gpuframes=0,1||--nonfinite-inputs -i Source=file:unnan.pfm from1=0,0 from2=68.26666666666667,0 from3=68.26666666666667,48 from4=0,48 -s to1@0=2,1 -s to1@2=6,3 to2=66,3 to3=64,46 to4=1,47 motionBlur=1 --frames 1,0"
)
for _d in None Supersampling Exact Feline; do
    tests+=("CornerPin GPU perspective $_d|net.sf.openfx.CornerPinPlugin|filter|float|nonconst||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Lanczos4 downscaleFiltering=$_d --frames 0 --window 320,210,440,300")
done
# The GPU render past the horizon: the top edge is a sixth of the bottom one, so the vanishing line is at y = 272 and
# the window's upper rows map from behind the camera (black); and a perspective extra matrix on top of the pins
for _d in Exact Feline; do
    tests+=("CornerPin GPU horizon $_d|net.sf.openfx.CornerPinPlugin|filter|float|nonconst||-i Source=checker:3 to1=300,200 to2=420,200 to3=370,260 to4=350,260 filter=Cubic downscaleFiltering=$_d --frames 0 --window 330,240,390,290")
done
tests+=(
    "CornerPin GPU extra matrix|net.sf.openfx.CornerPinPlugin|filter|float|nonconst||-i Source=checker:3 to1=300,200 to2=420,180 to3=460,330 to4=330,300 transform_row1=1,0.1,0 transform_row2=0,1,0 transform_row3=0.0004,0.0002,1 filter=Cubic --frames 0 --window 280,180,400,280"
)
unset _a _d

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CornerPin GPU keyed corner|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:3 from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=300,200 to2=420,180 -s to3@0=460,330 -s to3@4=420,350 to4=330,300 downscaleFiltering=None --window 320,210,410,300 --frames 3,0,1"
    "CornerPin GPU keyed corner motion blur|net.sf.openfx.CornerPinPlugin|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:3 from1=0,0 from2=768,0 from3=768,576 from4=0,576 to1=300,200 to2=420,180 -s to3@0=460,330 -s to3@4=420,350 to4=330,300 downscaleFiltering=None motionBlur=1 --window 320,210,410,300 --frames 3,0,1"
)
