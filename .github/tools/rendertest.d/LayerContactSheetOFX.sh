# shellcheck shell=bash
# The renders of LayerContactSheetOFX, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # LayerContactSheet 2 (#547), on a multiplane hostDemo: the colour layer (1), then the forward (0.4)
    # and backward (0.3) motion vectors, whatever the order of the host (backward first), their two
    # channels in red and green. 2x2 cells of 32x32 from the top, the 720x576 input across the bottom
    # of each cell: forward at the top right; backward at the bottom left, or bottom right with
    # Snake. The defaults: Automatic makes 2 columns of 1536x2048 cells in the 3072x2048 sheet, and
    # the input fills the width of the first one (version 1: one cell, the input 2560 pixels wide).
    "LayerContactSheet order|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0.4,0.4,0,0||--multiplane -i Source=solid:1,1,1,1 -i Source@BackMotionVector=solid:0.3,0.3,0,0 -i Source@ForwardMotionVector=solid:0.4,0.4,0,0 resolution=64,64 rowsColumns=2,2 autoDims=0 --frames 0 --window 36,36,44,44"
    "LayerContactSheet Snake|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0.3,0.3,0,0||--multiplane -i Source=solid:1,1,1,1 -i Source@BackMotionVector=solid:0.3,0.3,0,0 -i Source@ForwardMotionVector=solid:0.4,0.4,0,0 resolution=64,64 rowsColumns=2,2 autoDims=0 colOrder=2 --frames 0 --window 36,4,44,12"
    # The GetClipComponents action returns kOfxStatOK, so that the host reads the planes that it sets
    # (every layer of the input, the colour layer of the output) and its pass-through clip (none),
    # which are checked: it returned kOfxStatReplyDefault, and the host used its defaults.
    "LayerContactSheet planes|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1+planes=Source:Colour,BackMotionVector,ForwardMotionVector;Output:Colour+passthrough=none||--multiplane -i Source=solid:1,1,1,1 -i Source@BackMotionVector=solid:0.3,0.3,0,0 -i Source@ForwardMotionVector=solid:0.4,0.4,0,0 resolution=64,64 rowsColumns=2,2 autoDims=0 --frames 0 --window 4,36,12,44"
    "LayerContactSheet defaults|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0 --window 100,100,108,108"
    "LayerContactSheet defaults second column|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 --frames 0 --window 1600,100,1608,108"

    # Columns and rows that the cells don't divide (2.1), as in ContactSheet: 16 cells of 33 pixels; the
    # only image fills its cell (x or y 495 to 520), and the cell next to it is empty.
    "LayerContactSheet column that the cells don't divide|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 resolution=520,32 rowsColumns=1,16 autoDims=0 colOrder=1 --frames 0 --window 500,8,504,16"
    "LayerContactSheet column that the cells don't divide, next cell|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 resolution=520,32 rowsColumns=1,16 autoDims=0 colOrder=1 --frames 0 --window 488,8,492,16"
    "LayerContactSheet column that the cells don't divide, next cell scale 0.5|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 resolution=520,32 rowsColumns=1,16 autoDims=0 colOrder=1 --frames 0 --scale 0.5 --window 244,4,246,8"
    "LayerContactSheet row that the cells don't divide, next cell scale 0.5|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 resolution=64,520 rowsColumns=16,1 autoDims=0 --frames 0 --scale 0.5 --window 2,244,6,246"
)
