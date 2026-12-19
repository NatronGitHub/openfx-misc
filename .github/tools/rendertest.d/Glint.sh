# shellcheck shell=bash
# The renders of Glint, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the rays of the white squares of a checkerboard (above Tolerance): the brightest of the input and of the rays,
    # their sum (Max off), and the rays alone (Effect Only); a solid below Tolerance is an identity of the effect
    "Glint checker|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.5665,0.5665,0.5665,0.5665||-i Source=checker:32 length=20 --frames 0"
    "Glint checker max off|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=1.5666,1.5666,1.5666,1.5666||-i Source=checker:32 length=20 max=0 --frames 0"
    "Glint checker effect only|net.sf.openfx.Glint|filter|float|notidentity+tol=0.001+mean=0.5809,0.5809,0.5809,0.5809||-i Source=checker:32 length=20 effectOnly=1 repeat=4 rotation=45 --frames 0"
    "Glint solid below tolerance|net.sf.openfx.Glint|filter|float|tol=1e-6+mean=0.4,0.4,0.4,0.4||-i Source=solid:0.4,0.4,0.4,0.4 --frames 0"
)
