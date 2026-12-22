# shellcheck shell=bash
# The renders of ErodeCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ErodeCImg and DilateCImg 3: the default size is 0 (an identity); version 2 erodes or dilates by 1.
    # DilateCImg size (1, 2) spreads the impulse at (32, 24) to (31, 22).
    "CImgErode defaults|net.sf.cimg.CImgErode|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgErode 2 defaults|net.sf.cimg.CImgErode|filter|float|notidentity+changed:Source||-m 2 -i Source=checker:8 -i Mask=none"

    # ErodeCImg and DilateCImg 3: fractional sizes in canonical units, each radius rounded half away from 0 (x
    # divided by the PAR, 768/720): DilateCImg 0.5 is a radius of 0 in x (0.47) and 1 in y, so the impulse at
    # (32, 24) spreads to (32, 23) but not to (31, 24); a size of 0.4 is an identity (version 2: 0 and 1 are).
    "CImgErode size 0.4|net.sf.cimg.CImgErode|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none size=0.4,0.4"
    "CImgErode tile|net.sf.cimg.CImgErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 --frames 0 --window 100,100,300,250"

    # at render scale 0.5, the radii are the scaled sizes rounded half up (size 3,1: 2,1; ErodeCImg 2.5,-1.5:
    # 1,1 after the PAR); tiles must render as the full image
    "CImgErode scale 0.5 tile|net.sf.cimg.CImgErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 --scale 0.5 --frames 0 --window 50,50,150,125"
    # #557: a mask of 1.5 renders as a mask of 1 (the weight mask x Mix is clamped to [0, 1]), -0.5 as the source
    "CImgErode size 1, mask 1|net.sf.cimg.CImgErode|filter|float|mean=0.284,0.284,0.284,0.284||-i Source=checker:8 -i Mask=solid:1,1,1,1 size=1,1"
    "CImgErode size 1, mask 1.5|net.sf.cimg.CImgErode|filter|float|mean=0.284,0.284,0.284,0.284||-i Source=checker:8 -i Mask=solid:1.5,1.5,1.5,1.5 size=1,1"
    "CImgErode size 1, mask -0.5|net.sf.cimg.CImgErode|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=checker:8 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 size=1,1"
)
