# shellcheck shell=bash
# The renders of DilateCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ErodeCImg and DilateCImg 3: the default size is 0 (an identity); version 2 erodes or dilates by 1.
    # DilateCImg size (1, 2) spreads the impulse at (32, 24) to (31, 22).
    "CImgDilate defaults|net.sf.cimg.CImgDilate|filter|float|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "CImgDilate 2 defaults|net.sf.cimg.CImgDilate|filter|float|notidentity+changed:Source||-m 2 -i Source=checker:8 -i Mask=none"
    "CImgDilate size 1,2|net.sf.cimg.CImgDilate|filter|float|mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=1,2 --frames 0 --window 31,22,32,23"

    # ErodeCImg and DilateCImg 3: fractional sizes in canonical units, each radius rounded half away from 0 (x
    # divided by the PAR, 768/720): DilateCImg 0.5 is a radius of 0 in x (0.47) and 1 in y, so the impulse at
    # (32, 24) spreads to (32, 23) but not to (31, 24); a size of 0.4 is an identity (version 2: 0 and 1 are).
    "CImgDilate size 0.5 y|net.sf.cimg.CImgDilate|filter|float|mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 32,23,33,24"
    "CImgDilate size 0.5 x|net.sf.cimg.CImgDilate|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 31,24,32,25"
    "CImgDilate size -1.5 erodes|net.sf.cimg.CImgDilate|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=-1.5,-1.5 --frames 0 --window 32,24,33,25"
)
