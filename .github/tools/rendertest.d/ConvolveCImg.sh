# shellcheck shell=bash
# The renders of ConvolveCImg, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # FFT convolution of a 720x576 image (not a power of two: with FFTW or pocketfft, the FFT is
    # not padded to 1024x1024) by a 7x5 kernel, different in each channel (Filter Channel RGBA):
    # the exact linear convolution, without a CImg "non 2^N dimension" error, whatever the FFT
    # library (CImgFFTConvolve.h)
    "CImgConvolve 720x576|net.sf.cimg.CImgConvolve|filter|float|conv=convsrc.pfm,convk.pfm||--frames 0 -i Source=file:convsrc.pfm -i Filter=file:convk.pfm -i Mask=none filterCenter=2 filterChannel=0"

    # The default Filter Channel is Alpha: a single kernel for all channels. The 7x5 kernel above
    # has a different colour in each channel and an alpha of 1, so the impulse becomes a 7x5 box
    # of 1/35 = 0.028571 in every channel (with RGBA, the centers of the normalized colour
    # kernels: 0.0439, 0.0240 and 0.0047)
    "CImgConvolve default Filter Channel|net.sf.cimg.CImgConvolve|filter|float|tol=1e-6+mean=0.028571,0.028571,0.028571,1||--frames 0 -i Source=file:impulse.pfm -i Filter=file:convk.pfm -i Mask=none filterCenter=2 --window 32,24,33,25"

    # Two FLT_MAX pixels (big64.pfm, at x = 10 and 12), whose sum overflows the FFT (which gave NaN
    # everywhere), only reach the pixels whose kernel weight for them is not zero: with the taps of
    # ends17.pfm at dx = -8 and +8 (normalized, 1/2 each), (18,24) is (FLT_MAX + 0.5)/2, and
    # (19,24), whose taps are 11 and 27, stays 0.5
    "CImgConvolve two FLT_MAX pixels, tap|net.sf.cimg.CImgConvolve|filter|float|tol=1e-6+rtol=1e-6+mean=1.701412e38,1.701412e38,1.701412e38,1||--frames 0 -i Source=file:big64.pfm -i Filter=file:ends17.pfm -i Mask=none filterCenter=2 filterChannel=0 --window 18,24,19,25"
    "CImgConvolve two FLT_MAX pixels, no tap|net.sf.cimg.CImgConvolve|filter|float|tol=1e-6+mean=0.5,0.5,0.5,1||--frames 0 -i Source=file:big64.pfm -i Filter=file:ends17.pfm -i Mask=none filterCenter=2 filterChannel=0 --window 19,24,20,25"
)
