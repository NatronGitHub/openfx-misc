# shellcheck shell=bash
# The renders of SharpenCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    "CImgSharpen FIR impulse|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.11111,1.11111,1.11111,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"
    "CImgSharpen maximum|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.05,1.05,1.05,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 maximum=0.05 --frames 0 --window 32,24,33,25"
    "CImgSharpen minimum|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.01111,1.01111,1.01111,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 minimum=0.1 --frames 0 --window 32,24,33,25"
    "CImgSharpen 4 box|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=1.66667,1.66667,1.66667,1||-m 4 -i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"

    # a difference of 3 - 1 = 2 (box of 3 on a peak of 3): clamped to the Maximum 1 in version 5, not in version 4
    "CImgSharpen box above 1|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=4,4,4,1||-i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSharpen 4 box above 1|net.sf.cimg.CImgSharpen|filter|float|tol=1e-4+mean=5,5,5,1||-m 4 -i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"

    # the default FIR Gaussian does not blur below size 2/3 (an identity); the IIR Gaussian of version 4 does
    "CImgSharpen FIR small|net.sf.cimg.CImgSharpen|filter|float|identity+tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 32,24,33,25"
    "CImgSharpen 4 small|net.sf.cimg.CImgSharpen|filter|float|notidentity||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"
    # Quality (Blur 5's, see LaplacianCImg.sh): a tile must match the full render
    "CImgSharpen Box Quality tile|net.sf.cimg.CImgSharpen|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=2 quality=5 --frames 0 --window 100,100,300,250"
    "CImgSharpen Triangle Quality tile|net.sf.cimg.CImgSharpen|filter|float|nonconst+tile||-i Source=checker:8 -i Mask=none size=40,40 filter=3 quality=5 --frames 0 --window 100,100,300,250"
    "CImgSharpen maximum 0|net.sf.cimg.CImgSharpen|filter|float|identity+tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none maximum=0 --frames 0 --window 32,24,33,25"

    # values near FLT_MAX (oppbig.pfm, see LaplacianCImg.sh): the difference with the blur overflows the float range in
    # the column x = 32, far beyond Maximum 1, so 3e38 changes by 1 (and stays 3e38, as in the CPU's double)
    "CImgSharpen difference beyond FLT_MAX|net.sf.cimg.CImgSharpen|filter|float|mean=3e38,-3e38,0.5,1+tol=1e-6+rtol=1e-6||--nonfinite-inputs -i Source=file:oppbig.pfm -i Mask=none size=10,10 --frames 0 --window 32,20,33,21"
)
# Non-finite samples (nfblur.pfm, see BlurCImg.sh) through the FIR Gaussian of size 10 (Quality 15 and 3): the change
# is NaN where the blur is NaN ((18,8) and (39,40)); where the blur is +inf and the image 0.5 ((24,40)), the difference
# is -inf, whose change is the Maximum: 0.5 - 1 (and 0.5 + 1 for -inf, at (55,40))
for _q in 15 3; do
    _a="--nonfinite-inputs -i Source=file:nfblur.pfm -i Mask=none size=10,10 quality=$_q --frames 0"
    tests+=(
        "CImgSharpen non-finite, Quality $_q, NaN|net.sf.cimg.CImgSharpen|filter|float|mean=nan,0.5,0.5,1+tol=1e-6||$_a --window 18,8,19,9"
        "CImgSharpen non-finite, Quality $_q, opposite infinities|net.sf.cimg.CImgSharpen|filter|float|mean=0.5,nan,0.5,1+tol=1e-6||$_a --window 39,40,40,41"
        "CImgSharpen non-finite, Quality $_q, +inf|net.sf.cimg.CImgSharpen|filter|float|mean=0.5,-0.5,0.5,1+tol=1e-6||$_a --window 24,40,25,41"
        "CImgSharpen non-finite, Quality $_q, -inf|net.sf.cimg.CImgSharpen|filter|float|mean=0.5,1.5,0.5,1+tol=1e-6||$_a --window 55,40,56,41"
    )
done
unset _q _a

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CImgSharpen GPU keyed Amount|net.sf.cimg.CImgSharpen|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:8 -i Mask=none filter=5 size=6,6 -s amount@0=0.5 -s amount@4=2 --frames 3,0,1"
)
