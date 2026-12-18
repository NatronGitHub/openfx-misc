# shellcheck shell=bash
# The renders of MedianCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # MedianCImg 3: the size is a radius per axis, default 3 (a 7x7 box), rounded half up (0.4 is an identity);
    # version 2: one integer radius, default 1.
    "CImgMedian defaults|net.sf.cimg.CImgMedian|filter|float|notidentity+changed:Source||-i Source=file:impulse.pfm -i Mask=none"
    "CImgMedian impulse|net.sf.cimg.CImgMedian|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=0,1 --frames 0 --window 32,24,33,25"
    "CImgMedian size 0.4|net.sf.cimg.CImgMedian|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none size=0.4,0.4"

    # 0.5 rounds up to a radius of 1 (no PAR): a 1x3 box removes the impulse at (32, 24)
    "CImgMedian size 0.5 impulse|net.sf.cimg.CImgMedian|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=0,0.5 --frames 0 --window 32,24,33,25"
    "CImgMedian tile|net.sf.cimg.CImgMedian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=3,1 threshold=0.5 --frames 0 --window 100,100,300,250"

    # at render scale 0.5, the radii are the scaled sizes rounded half up (size 3,1: 2,1; ErodeCImg 2.5,-1.5:
    # 1,1 after the PAR); tiles must render as the full image
    "CImgMedian scale 0.5 tile|net.sf.cimg.CImgMedian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=3,1 --scale 0.5 --frames 0 --window 50,50,150,125"

    # (no NaN or infinite input: hostDemo rejects non-finite solids and PFM files; the MedianCImg history
    # comment documents NaNs)
    "CImgMedian 2 defaults|net.sf.cimg.CImgMedian|filter|float|notidentity+changed:Source||-m 2 -i Source=file:impulse.pfm -i Mask=none"
    "CImgMedian 2 size 1 impulse|net.sf.cimg.CImgMedian|filter|float|mean=0,0,0,1||-m 2 -i Source=file:impulse.pfm -i Mask=none --frames 0 --window 32,24,33,25"
)
