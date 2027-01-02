# shellcheck shell=bash
# The renders of LaplacianCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Quality (Blur 5's): Box, Triangle and Quadratic (filter=2, 3, 4) and the FIR Gaussian are blurred on the
    # image reduced by an integer factor (8 at size 40, Quality 5), which reads two reduced pixels more than the
    # kernel: a tile must match the full render, also at render scale 1/2
    "CImgLaplacian Box Quality tile|net.sf.cimg.CImgLaplacian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 --frames 0 --window 100,100,300,250"
    "CImgLaplacian Quadratic Quality tile|net.sf.cimg.CImgLaplacian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=4 quality=5 --frames 0 --window 100,100,300,250"
    "CImgLaplacian FIR Quality tile, scale 1/2|net.sf.cimg.CImgLaplacian|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 quality=5 --scale 0.5 --frames 0 --window 50,50,150,125"
    "CImgLaplacian FIR impulse|net.sf.cimg.CImgLaplacian|filter|float|tol=1e-4+mean=0.11111,0.11111,0.11111,0||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"

    # below size 2/3, the FIR Gaussian does not blur: Laplacian 5 is 0 everywhere, while Laplacian 4 (IIR) is not
    "CImgLaplacian FIR small|net.sf.cimg.CImgLaplacian|filter|float|tol=1e-6+max=0,0,0,0||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    "CImgLaplacian size 0 identity|net.sf.cimg.CImgLaplacian|filter|float|identity||-i Source=file:impulse.pfm -i Mask=none size=0,0"
    "CImgLaplacian 4 small|net.sf.cimg.CImgLaplacian|filter|float|nonconst||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"

    # the difference of values near FLT_MAX (oppbig.pfm, R 3e38 in the column x = 32, -3e38 elsewhere; G the
    # opposite): 3e38 minus its blurred value, about -2.5e38, overflows the float range to +inf in R (-inf in G), as
    # the CPU's float difference; the next column is a finite difference of about -5.8e37
    "CImgLaplacian difference beyond FLT_MAX|net.sf.cimg.CImgLaplacian|filter|float|mean=inf,-inf,0,0+tol=1e-6||--nonfinite-inputs -i Source=file:oppbig.pfm -i Mask=none size=10,10 --frames 0 --window 32,20,33,21"
    "CImgLaplacian difference near FLT_MAX|net.sf.cimg.CImgLaplacian|filter|float|mean=-5.827211e37,5.827211e37,0,0+tol=1e-6+rtol=1e-6||--nonfinite-inputs -i Source=file:oppbig.pfm -i Mask=none size=10,10 --frames 0 --window 31,20,32,21"
)
# Non-finite samples (nfblur.pfm, see BlurCImg.sh) through the FIR Gaussian of size 10, at full resolution (Quality
# 15) and reduced by 4 (Quality 3): the image minus its blur, in float, is NaN where the blur is (a NaN sample, or
# opposite infinities in the support: (18,8) and (39,40)), and the opposite infinity where the blur is infinite and
# the image finite ((24,40): -inf, (55,40): +inf)
for _q in 15 3; do
    _a="--nonfinite-inputs -i Source=file:nfblur.pfm -i Mask=none size=10,10 quality=$_q --frames 0"
    tests+=(
        "CImgLaplacian non-finite, Quality $_q, NaN|net.sf.cimg.CImgLaplacian|filter|float|mean=nan,0,0,0+tol=1e-6||$_a --window 18,8,19,9"
        "CImgLaplacian non-finite, Quality $_q, opposite infinities|net.sf.cimg.CImgLaplacian|filter|float|mean=0,nan,0,0+tol=1e-6||$_a --window 39,40,40,41"
        "CImgLaplacian non-finite, Quality $_q, +inf|net.sf.cimg.CImgLaplacian|filter|float|mean=0,-inf,0,0+tol=1e-6||$_a --window 24,40,25,41"
        "CImgLaplacian non-finite, Quality $_q, -inf|net.sf.cimg.CImgLaplacian|filter|float|mean=0,inf,0,0+tol=1e-6||$_a --window 55,40,56,41"
    )
done
unset _q _a

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CImgLaplacian GPU keyed Size|net.sf.cimg.CImgLaplacian|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:8 -i Mask=none filter=5 -s size@0=4,4 -s size@4=32,32 --frames 3,0,1"
)
