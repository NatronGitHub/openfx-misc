# shellcheck shell=bash
# The renders of DirBlur2Bare, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # DirBlur2Bare (obsolete): Quality only divides Length and Center, at full resolution: Length 0 is an
    # identity (DirBlur2 shrinks and enlarges, above), and Length 10 with Quality 2 takes 5 samples, the first one
    # black with Pixel Offset 1 (0.8; 10 samples would give 0.9)
    "DirBlur2Bare Quality 2 Length 0|net.sf.openfx.DirBlur2Bare|filter|float|identity||-i Source=file:dirblur2q.pfm length=0 quality=2 --frames 0"
    "DirBlur2Bare pixel offset Quality 2|net.sf.openfx.DirBlur2Bare|filter|float|tol=1e-6+mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 length=10 pixelOffset=1 quality=2 --frames 0 --window 0,0,20,20"
)
