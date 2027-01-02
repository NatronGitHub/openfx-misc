# shellcheck shell=bash
# The renders of DilateCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ErodeCImg and DilateCImg 3: the default size is 0 (an identity); version 2 erodes or dilates by 1.
    # DilateCImg size (1, 2) spreads the impulse at (32, 24) to (31, 22).
    "CImgDilate defaults|net.sf.cimg.CImgDilate|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=checker:8 -i Mask=none"
    "CImgDilate 2 defaults|net.sf.cimg.CImgDilate|filter|float|notidentity+changed:Source||-m 2 -i Source=checker:8 -i Mask=none"
    "CImgDilate size 1,2|net.sf.cimg.CImgDilate|filter|float|mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=1,2 --frames 0 --window 31,22,32,23"

    # ErodeCImg and DilateCImg 3: fractional sizes in canonical units, each radius rounded half away from 0 (x
    # divided by the PAR, 768/720): DilateCImg 0.5 is a radius of 0 in x (0.47) and 1 in y, so the impulse at
    # (32, 24) spreads to (32, 23) but not to (31, 24); a size of 0.4 is an identity (version 2: 0 and 1 are).
    "CImgDilate size 0.5 y|net.sf.cimg.CImgDilate|filter|float|mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 32,23,33,24"
    "CImgDilate size 0.5 x|net.sf.cimg.CImgDilate|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 31,24,32,25"
    "CImgDilate size -1.5 erodes|net.sf.cimg.CImgDilate|filter|float|mean=0,0,0,1||-i Source=file:impulse.pfm -i Mask=none size=-1.5,-1.5 --frames 0 --window 32,24,33,25"
)
# #862, a NaN anywhere in the structuring element gives NaN, whatever the render window (erodenan.pfm, see
# ErodeCImg.sh): size 2,0 is a radius of 2 in x; (12,20) has the NaN in its element; +inf spreads to (26,10), and
# -inf is left out at (50,10). Size 100,0 (a radius of 94, beyond the image) makes the whole row 20 NaN in G. Size
# 3,0 without Expand RoD on the tile x 62 to 64, whose buffer is radius + 2 pixels wide: (63,y) is the maximum over x
# 60 to 63.
_a="--nonfinite-inputs -i Source=file:erodenan.pfm -i Mask=none --frames 0"
tests+=(
    "CImgDilate NaN|net.sf.cimg.CImgDilate|filter|float|mean=0.84375,nan,0.75,1+tol=1e-6||$_a size=2,0 --window 12,20,13,21"
    "CImgDilate +inf|net.sf.cimg.CImgDilate|filter|float|mean=0.625,0.4375,inf,1+tol=1e-6||$_a size=2,0 --window 26,10,27,11"
    "CImgDilate -inf|net.sf.cimg.CImgDilate|filter|float|mean=0.25,0.8125,0.75,1+tol=1e-6||$_a size=2,0 --window 50,10,51,11"
    "CImgDilate NaN beyond the image|net.sf.cimg.CImgDilate|filter|float|mean=1,nan,0.75,1+tol=1e-6||$_a size=100,0 --window 30,20,40,21"
    "CImgDilate NaN beyond the image tile|net.sf.cimg.CImgDilate|filter|float|tile||$_a size=100,0 --window 30,16,40,24"
    "CImgDilate 2D NaN tile|net.sf.cimg.CImgDilate|filter|float|tile||$_a size=-1.5,2 --window 8,16,16,24"
    "CImgDilate 2 NaN tile|net.sf.cimg.CImgDilate|filter|float|tile||-m 2 $_a size=2,0 --window 12,16,20,24"
    "CImgDilate tile of radius + 2 at the edge|net.sf.cimg.CImgDilate|filter|float|tile||$_a size=3,0 expandRoD=0 --window 62,0,64,48"
)
for _x in 10 11 12 13 14; do
    tests+=("CImgDilate NaN tile from x $_x|net.sf.cimg.CImgDilate|filter|float|tile||$_a size=2,0 --window $_x,16,$((_x + 8)),24")
done
# the same with the NaN at the right end of the tile or of its buffer (tiles ending at x 8 to 12), and along y (size
# 0,2, a radius of 2 in y: tiles from y 18 to 22, the y pass)
for _x in 0 1 2 3 4; do
    tests+=("CImgDilate NaN tile to x $((_x + 8))|net.sf.cimg.CImgDilate|filter|float|tile||$_a size=2,0 --window $_x,16,$((_x + 8)),24")
done
for _y in 18 19 20 21 22; do
    tests+=("CImgDilate NaN tile from y $_y|net.sf.cimg.CImgDilate|filter|float|tile||$_a size=0,2 --window 6,$_y,14,$((_y + 8))")
done
unset _a _x _y
# the GPU path's premult and mask (see ErodeCImg.sh)
tests+=(
    "CImgDilate (Un)premult|net.sf.cimg.CImgDilate|filter|float|nonconst||-i Source=file:mergea.pfm+mergea.alpha.pfm -i Mask=none --frames 0 premult=1 size=1.5,1"
    "CImgDilate masked-out border tile|net.sf.cimg.CImgDilate|filter|float|tile||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=2,2 --frames 0 --window 104,104,140,128"
)
# outside the source (pe.pfm@100,100, in the margin that Expand RoD adds), the unprocessed channels are black, as the
# source is there, and the processed ones are dilated with the Nearest boundary of version 3 (CImgFilter.h); on the
# GPU too (RENDERTEST_GPU)
_a="-i Source=file:pe.pfm@100,100 -i Mask=none size=5,5 premult=0 --frames 0 --window 97,110,99,111"
tests+=(
    "CImgDilate unprocessed RGB margin|net.sf.cimg.CImgDilate|filter|float|tol=1e-6+mean=0,0,0,1||$_a NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=1"
    "CImgDilate unprocessed A margin|net.sf.cimg.CImgDilate|filter|float|tol=1e-6+mean=0.2,0.4,0.6,0||$_a NatronOfxParamProcessA=0"
    # a tile across the source's edge (x = 100) gives the same pixels as the full render
    "CImgDilate unprocessed A tile across the edge|net.sf.cimg.CImgDilate|filter|float|tile||-i Source=file:pe.pfm@100,100 -i Mask=none size=5,5 premult=0 NatronOfxParamProcessA=0 --frames 0 --window 96,104,104,120"
)
unset _a

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CImgDilate GPU keyed Size|net.sf.cimg.CImgDilate|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 -i Mask=none -s size@0=1,2 -s size@4=13,6 --window 105,103,145,129 --frames 3,0,1"
)
