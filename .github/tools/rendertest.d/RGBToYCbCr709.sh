# shellcheck shell=bash
# The renders of RGBToYCbCr709, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the conventions in the ColorTransform descriptions (#296): Y'CbCr in the video range: white ->
    # Y' = 235/255 (with the rounded coefficients: 0.921745), Cb = Cr = 128/255 (Cb 0.001 lower)
    "RGBToYCbCr709 white|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=0.921745,0.5009608,0.5019608,1||-i Source=solid:1,1,1,1"

    # Y'CbCr and Y'PbPr 709 with Transfer Function sRGB: the exact BT.709 matrix, Cb and Cr centred on 0.5;
    # white -> Y' 235/255; grey 0.5 -> 16/255 + 219/255 * 0.7353570; the sRGB encoding continues below 0
    "RGBToYCbCr709 sRGB white|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=0.9215686,0.5,0.5,1||-i Source=solid:1,1,1,1 transferFunction=1"
    "RGBToYCbCr709 sRGB grey|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=0.6942870,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 transferFunction=1"
    "RGBToYCbCr709 sRGB negative|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-5+mean=-0.0048523,0.8853748,-0.8974637,1||-i Source=solid:-0.2,0.3,0.5,1 transferFunction=1"

    # an infinite grey (openfx-supportext#496): pixel (0,0) of infgrey.pfm unpremultiplies to (inf, inf, inf), whose
    # colour differences are those of a grey, Cb = Cr = 128/255, not NaN (inf - inf); every other pixel is grey too.
    # A NaN fails the render.
    "RGBToYCbCr709 infinite grey|net.sf.openfx.RGBToYCbCr709|filter|float|tol=1e-3+mean=inf,0.5019608,0.5019608,1||-i Source=file:infgrey.pfm+infsrc.alpha.pfm premult=1 --frames 0"
)
