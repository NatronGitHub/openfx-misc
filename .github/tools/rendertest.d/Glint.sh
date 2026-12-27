# shellcheck shell=bash
# The renders of Glint, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the rays of the white squares of a checkerboard (above Tolerance): the brightest of the input and of the rays,
    # their sum (Max off), and the rays alone (Effect Only); a solid below Tolerance is an identity of the effect
    "Glint checker|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.5665,0.5665,0.5665,0.5665||-i Source=checker:32 length=20 --frames 0"
    "Glint checker max off|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=1.5666,1.5666,1.5666,1.5666||-i Source=checker:32 length=20 max=0 --frames 0"
    "Glint checker effect only|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.5809,0.5809,0.5809,0.5809||-i Source=checker:32 length=20 effectOnly=1 repeat=4 rotation=45 --frames 0"
    # a huge To Color over From Color 0 (its floor, 0.001): their ratio overflows, and the colors stay finite (at the
    # Length of 2e5 pixels, the copies within the frame are at most 2/1024 of the length from their source, where the
    # color is 0.004): the input, and the rays over its black squares
    "Glint to color 1e306|net.sf.openfx.Glint|filter|float|notidentity+tol=1e-4+mean=0.5003,0.5003,0.5003,0.5003+max=1,1,1,1||-i Source=checker:32 length=200000 steps=10 fromColor=0,0,0,0 toColor=1e306,1e306,1e306,1e306 --frames 0"
    "Glint solid below tolerance|net.sf.openfx.Glint|filter|float|tol=1e-6+mean=0.4,0.4,0.4,0.4||-i Source=solid:0.4,0.4,0.4,0.4 --frames 0"
)
