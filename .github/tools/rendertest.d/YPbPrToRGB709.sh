# shellcheck shell=bash
# The renders of YPbPrToRGB709, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # the default Transfer Function (None, Rec.709) keeps the output: Y'PbPr 709 from the primaries
    # (Kr 0.2126390058, Kb 0.07219231534), Rec.709 OETF; the inverses give the colours back
    "YPbPrToRGB709 blue|net.sf.openfx.YPbPrToRGB709|filter|float|tol=1e-5+mean=0,0,1,1||-i Source=solid:0.0721923,0.5,-0.0458445,1"

    # Y'CbCr and Y'PbPr 709 with Transfer Function sRGB: the exact BT.709 matrix, Cb and Cr centred on 0.5;
    # white -> Y' 235/255; grey 0.5 -> 16/255 + 219/255 * 0.7353570; the sRGB encoding continues below 0
    "YPbPrToRGB709 sRGB blue|net.sf.openfx.YPbPrToRGB709|filter|float|tol=1e-5+mean=0,0,1,1||-i Source=solid:0.0722,0.5,-0.0458471,1 transferFunction=1"
)
