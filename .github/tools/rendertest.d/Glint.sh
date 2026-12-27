# shellcheck shell=bash
# The renders of Glint, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the rays of the white squares of a checkerboard (above Tolerance): the brightest of the input and of the rays,
    # their sum (Max off), and the rays alone (Effect Only); a solid below Tolerance is an identity of the effect
    "Glint checker|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.5665,0.5665,0.5665,0.5665||-i Source=checker:32 length=20 --frames 0"
    "Glint checker max off|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=1.5666,1.5666,1.5666,1.5666||-i Source=checker:32 length=20 max=0 --frames 0"
    "Glint checker effect only|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.5809,0.5809,0.5809,0.5809||-i Source=checker:32 length=20 effectOnly=1 repeat=4 rotation=45 --frames 0"
    # "Glint checker" at a render scale of 1/4: the rays are 5 pixels long, so their geometric fade from 1 to 0.001
    # is sampled at 5 pixels instead of 20, from 1/5 of the length (instead of 1/20) from its source on: the
    # rays' part of the mean is 0.048 instead of 0.0665 (0.0578 at a scale of 1/2)
    "Glint checker scale 1/4|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.5482,0.5482,0.5482,0.5482||-i Source=checker:32 length=20 --scale 0.25 --frames 0"
    # a tile of that render must be the same region of the full render: its bottom and top edges are on the edges of
    # the squares (8 pixels at that scale), so that the rays that enter it from the white squares outside it come from
    # sources outside the tile (the passes' regions and the region of interest, planned at the scale)
    "Glint checker scale 1/4 tile|net.sf.openfx.Glint|filter|float|notidentity+tile||-i Source=checker:32 length=20 --scale 0.25 --frames 0 --window 36,32,100,88"
    # a mask of 0.5: half way between the input (mean 0.5) and "Glint checker" (0.5665)
    "Glint checker mask 0.5|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.53325,0.53325,0.53325,0.53325||-i Source=checker:32 -i Mask=solid:0.5,0.5,0.5,0.5 length=20 --frames 0"
    # a huge To Color over From Color 0 (its floor, 0.001): their ratio overflows, and the colors stay finite (at the
    # Length of 2e5 pixels, the copies within the frame are at most 2/1024 of the length from their source, where the
    # color is 0.004): the input, and the rays over its black squares
    "Glint to color 1e306|net.sf.openfx.Glint|filter|float|notidentity+tol=1e-4+mean=0.5003,0.5003,0.5003,0.5003+max=1,1,1,1||-i Source=checker:32 length=200000 steps=10 fromColor=0,0,0,0 toColor=1e306,1e306,1e306,1e306 --frames 0"
    "Glint solid below tolerance|net.sf.openfx.Glint|filter|float|tol=1e-6+mean=0.4,0.4,0.4,0.4||-i Source=solid:0.4,0.4,0.4,0.4 --frames 0"
)
