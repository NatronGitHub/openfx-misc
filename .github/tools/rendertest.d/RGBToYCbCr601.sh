# shellcheck shell=bash
# The renders of RGBToYCbCr601, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the conventions in the ColorTransform descriptions (#296): HSV of the values as given (no
    # transfer function), hue in [0,1): (0.25,0.5,0.125) -> H = (2 - 1/3)/6, S = 0.375/0.5, V = 0.5;
    # Y'CbCr in the video range: white -> Y' = 235/255 (with the rounded coefficients: 0.921745),
    # Cb = Cr = 128/255 (Cb 0.001 lower); 601 encodes with sRGB: grey 0.5 -> R'G'B' 0.7353570
    "RGBToYCbCr601 grey|net.sf.openfx.RGBToYCbCr601|filter|float|tol=1e-5+mean=0.6944167,0.5019608,0.5019608,1||-i Source=solid:0.5,0.5,0.5,1"
)
