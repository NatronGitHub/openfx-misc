# shellcheck shell=bash
# The renders of YCbCrToRGB709, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Y'CbCr and Y'PbPr 709 with Transfer Function sRGB: the exact BT.709 matrix, Cb and Cr centred on 0.5;
    # white -> Y' 235/255; grey 0.5 -> 16/255 + 219/255 * 0.7353570; the sRGB encoding continues below 0
    "YCbCrToRGB709 sRGB grey|net.sf.openfx.YCbCrToRGB709|filter|float|tol=1e-5+mean=0.5,0.5,0.5,1||-i Source=solid:0.6942870,0.5,0.5,1 transferFunction=1"
    "YCbCrToRGB709 sRGB negative|net.sf.openfx.YCbCrToRGB709|filter|float|tol=1e-5+mean=-0.2,0.3,0.5,1||-i Source=solid:-0.0048523,0.8853748,-0.8974637,1 transferFunction=1"
)
