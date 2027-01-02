# shellcheck shell=bash
# The renders of ErodeCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # ErodeCImg and DilateCImg 3: the default size is 0 (an identity); version 2 erodes or dilates by 1.
    # DilateCImg size (1, 2) spreads the impulse at (32, 24) to (31, 22).
    "CImgErode defaults|net.sf.cimg.CImgErode|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=checker:8 -i Mask=none"
    "CImgErode 2 defaults|net.sf.cimg.CImgErode|filter|float|notidentity+changed:Source||-m 2 -i Source=checker:8 -i Mask=none"

    # ErodeCImg and DilateCImg 3: fractional sizes in canonical units, each radius rounded half away from 0 (x
    # divided by the PAR, 768/720): DilateCImg 0.5 is a radius of 0 in x (0.47) and 1 in y, so the impulse at
    # (32, 24) spreads to (32, 23) but not to (31, 24); a size of 0.4 is an identity (version 2: 0 and 1 are).
    "CImgErode size 0.4|net.sf.cimg.CImgErode|filter|float|identity+mean=0.5,0.5,0.5,0.5||-i Source=checker:8 -i Mask=none size=0.4,0.4"
    "CImgErode tile|net.sf.cimg.CImgErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 --frames 0 --window 100,100,300,250"

    # at render scale 0.5, the radii are the scaled sizes rounded half up (size 3,1: 2,1; ErodeCImg 2.5,-1.5:
    # 1,1 after the PAR); tiles must render as the full image
    "CImgErode scale 0.5 tile|net.sf.cimg.CImgErode|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=2.5,-1.5 --scale 0.5 --frames 0 --window 50,50,150,125"
    # #557: a mask of 1.5 renders as a mask of 1 (the weight mask x Mix is clamped to [0, 1]), -0.5 as the source
    "CImgErode size 1, mask 1|net.sf.cimg.CImgErode|filter|float|mean=0.284,0.284,0.284,0.284||-i Source=checker:8 -i Mask=solid:1,1,1,1 size=1,1"
    "CImgErode size 1, mask 1.5|net.sf.cimg.CImgErode|filter|float|mean=0.284,0.284,0.284,0.284||-i Source=checker:8 -i Mask=solid:1.5,1.5,1.5,1.5 size=1,1"
    "CImgErode size 1, mask -0.5|net.sf.cimg.CImgErode|filter|float|mean=0.5,0.5,0.5,0.5||-i Source=checker:8 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 size=1,1"
)
# #862, a NaN anywhere in the structuring element gives NaN, whatever the render window (erodenan.pfm: G = NaN at
# (10,20); B = +inf at (25,10), -inf at (50,10); R decreasing and G increasing along x). Size 2,0 is a radius of 2 in x
# (1.875 after the PAR): (12,20) has the NaN in its element; -inf spreads to (51,10), and +inf is left out at (25,10).
# The tiles must be the same region of the full render, wherever the NaN falls in them (CImg's erode() kept or
# dropped it depending on its position in the line). Size 3,0 (a radius of 3) on the tile x 0 to 2, whose buffer is
# 5 = radius + 2 pixels wide: (0,y) is the minimum over x 0 to 3, not over the whole buffer (CImg's erode() took the
# whole line there).
_a="--nonfinite-inputs -i Source=file:erodenan.pfm -i Mask=none --frames 0"
tests+=(
    "CImgErode NaN|net.sf.cimg.CImgErode|filter|float|mean=0.78125,nan,0.75,1+tol=1e-6||$_a size=2,0 --window 12,20,13,21"
    "CImgErode -inf|net.sf.cimg.CImgErode|filter|float|mean=0.171875,0.765625,-inf,1+tol=1e-6||$_a size=2,0 --window 51,10,52,11"
    "CImgErode +inf|net.sf.cimg.CImgErode|filter|float|mean=0.578125,0.359375,0.75,1+tol=1e-6||$_a size=2,0 --window 25,10,26,11"
    "CImgErode 2D NaN tile|net.sf.cimg.CImgErode|filter|float|tile||$_a size=2,-1.5 --window 8,16,16,24"
    "CImgErode 2 NaN tile|net.sf.cimg.CImgErode|filter|float|tile||-m 2 $_a size=2,0 --window 11,16,19,24"
    "CImgErode tile of radius + 2 at the edge|net.sf.cimg.CImgErode|filter|float|tile||$_a size=3,0 --window 0,0,2,48"
)
for _x in 10 11 12 13 14; do
    tests+=("CImgErode NaN tile from x $_x|net.sf.cimg.CImgErode|filter|float|tile||$_a size=2,0 --window $_x,16,$((_x + 8)),24")
done
# the same with the NaN at the right end of the tile or of its buffer (tiles ending at x 8 to 12), and along y (size
# 0,2, a radius of 2 in y: tiles from y 18 to 22, the y pass)
for _x in 0 1 2 3 4; do
    tests+=("CImgErode NaN tile to x $((_x + 8))|net.sf.cimg.CImgErode|filter|float|tile||$_a size=2,0 --window $_x,16,$((_x + 8)),24")
done
for _y in 18 19 20 21 22; do
    tests+=("CImgErode NaN tile from y $_y|net.sf.cimg.CImgErode|filter|float|tile||$_a size=0,2 --window 6,$_y,14,$((_y + 8))")
done
unset _a _x _y
# The GPU path's premult, channels, mask and mix (renderGPU(), compared with the CPU render when RENDERTEST_GPU is
# set): mergea.pfm's colours (-1 to 3) and alphas (-0.5 to 1.5, see rendertest.sh) with (Un)premult checked, G not
# processed, Mix 0.5 and 0 (beyond the source, which Size -2 adds to the RoD), Alpha and RGB sources, and the tile x
# 104 to 140, y 104 to 128 under cmmask, 0 over its left columns and bottom rows (the CPU renders a smaller window
# there). Size 1000 (a radius of 938 in x after the PAR, 1000 in y) on 1920x1080 is over the GPU's cost cap
# (kGPUMaxReads): it renders on the CPU, whose time doesn't depend on the radius. Its time limit guards the cap: an
# uncapped GPU render would take minutes on PoCL (it doesn't catch a CPU pass that is O(radius), which would take
# 15 to 30 s here).
_a="-i Source=file:mergea.pfm+mergea.alpha.pfm -i Mask=none --frames 0"
tests+=(
    "CImgErode (Un)premult|net.sf.cimg.CImgErode|filter|float|nonconst||$_a premult=1 size=1.5,1"
    "CImgErode G not processed|net.sf.cimg.CImgErode|filter|float|nonconst||$_a NatronOfxParamProcessG=0 size=1.5,1"
    "CImgErode mix 0.5|net.sf.cimg.CImgErode|filter|float|nonconst||$_a mix=0.5 size=1.5,1"
    "CImgErode mix 0 beyond the source|net.sf.cimg.CImgErode|filter|float|nonconst||$_a mix=0 size=-2,-2 --window -2,-2,8,8"
    "CImgErode Alpha|net.sf.cimg.CImgErode|filter|float|nonconst+comps=Alpha||-i Source=file:mergea.pfm+mergea.alpha.pfm#alpha -i Mask=none --frames 0 size=1.5,1"
    "CImgErode RGB|net.sf.cimg.CImgErode|filter|float|nonconst+comps=RGB||-i Source=file:mergea.pfm+mergea.alpha.pfm#rgb -i Mask=none --frames 0 size=1.5,1"
    "CImgErode masked-out border tile|net.sf.cimg.CImgErode|filter|float|tile||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@84,84 size=2,2 --frames 0 --window 104,104,140,128"
    "CImgErode size 1000|net.sf.cimg.CImgErode|filter|float|maxsec=60||-i Source=rod:0,0,1920,1080 -i Mask=none size=1000,1000 --frames 0 --window 0,0,1920,1080"
)
unset _a

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CImgErode GPU keyed Size|net.sf.cimg.CImgErode|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 -i Mask=none -s size@0=1,2 -s size@4=13,6 --frames 3,0,1"
)
