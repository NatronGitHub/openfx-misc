# shellcheck shell=bash
# The renders of SoftenCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the default FIR Gaussian does not blur below size 2/3 (an identity); the IIR Gaussian of version 4 does
    "CImgSoften FIR impulse|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=0.94444,0.94444,0.94444,1||-i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,1 --frames 0 --window 32,24,33,25"
    "CImgSoften 4 box|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=0.66667,0.66667,0.66667,1||-m 4 -i Source=file:impulse.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSoften box above 1|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=2.5,2.5,2.5,1||-i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSoften 4 box above 1|net.sf.cimg.CImgSoften|filter|float|tol=1e-4+mean=2,2,2,1||-m 4 -i Source=file:impulse3.pfm -i Mask=none uniform=0 size=0,3 filter=2 --frames 0 --window 32,24,33,25"
    "CImgSoften FIR small|net.sf.cimg.CImgSoften|filter|float|identity+tol=1e-4+mean=1,1,1,1||-i Source=file:impulse.pfm -i Mask=none size=0.5,0.5 --frames 0 --window 32,24,33,25"
    "CImgSoften 4 small|net.sf.cimg.CImgSoften|filter|float|notidentity||-m 4 -i Source=file:impulse.pfm -i Mask=none size=0.5,0.5"

    # Non-finite samples (nfblur.pfm, see SharpenCImg.sh), Amount 1: the opposite change of Sharpen's
    "CImgSoften non-finite, +inf|net.sf.cimg.CImgSoften|filter|float|mean=0.5,1.5,0.5,1+tol=1e-6||--nonfinite-inputs -i Source=file:nfblur.pfm -i Mask=none size=10,10 amount=1 --frames 0 --window 24,40,25,41"
    "CImgSoften non-finite, NaN|net.sf.cimg.CImgSoften|filter|float|mean=nan,0.5,0.5,1+tol=1e-6||--nonfinite-inputs -i Source=file:nfblur.pfm -i Mask=none size=10,10 amount=1 --frames 0 --window 18,8,19,9"
)

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CImgSoften GPU keyed Amount|net.sf.cimg.CImgSoften|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:8 -i Mask=none filter=5 size=6,6 -s amount@0=0.2 -s amount@4=1 --frames 3,0,1"
)
