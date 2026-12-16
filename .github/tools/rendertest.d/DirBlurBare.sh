# shellcheck shell=bash
# The renders of DirBlurBare, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # DirBlurBare (obsolete): Quality only divides Length and Center, at full resolution: Length 0 is an
    # identity (DirBlur shrinks and enlarges, above), and Length 10 with Quality 2 takes 5 samples, the first one
    # black with Pixel Offset 1 (0.8; 10 samples would give 0.9)
    "DirBlurBare Quality 2 Length 0|net.sf.openfx.DirBlurBare|filter|float|identity||-i Source=file:dirblurq.pfm length=0 quality=2 --frames 0"
    "DirBlurBare pixel offset Quality 2|net.sf.openfx.DirBlurBare|filter|float|tol=1e-6+mean=0.8,0.8,0.8,1||-i Source=solid:1,1,1,1 length=10 pixelOffset=1 quality=2 --frames 0 --window 0,0,20,20"
)
