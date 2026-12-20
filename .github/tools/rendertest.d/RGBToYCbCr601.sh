# shellcheck shell=bash
# The renders of RGBToYCbCr601, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the conventions in the ColorTransform descriptions (#296): Y'CbCr in the video range, Cb = Cr =
    # 128/255 for a grey; 601 encodes with sRGB: grey 0.5 -> R'G'B' 0.7353570
    "RGBToYCbCr601 grey|net.sf.openfx.RGBToYCbCr601|filter|float|tol=1e-5+mean=0.6944167,0.5019608,0.5019608,1||-i Source=solid:0.5,0.5,0.5,1"
)
