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
    "LayerContactSheet defaults|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0 --window 100,100,108,108"
    "LayerContactSheet defaults second column|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 --frames 0 --window 1600,100,1608,108"

    # Columns that the cells don't divide (#562), at render scales 1 and 0.5: 16 cells of 33 pixels
    # ((520 - 0) / 16 rounded) in columns of 32.5, right to left. The only image is in the rightmost
    # cell (x 495 to 528, clipped at 520), whose column starts at x = 487 (520 - 32.5, rounded down)
    # and shows the end of the cell there: the right part of the image, which fills the cell width.
    "LayerContactSheet wrapped column|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 resolution=520,32 rowsColumns=1,16 autoDims=0 colOrder=1 --frames 0 --window 488,8,492,16"
    "LayerContactSheet wrapped column scale 0.5|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 resolution=520,32 rowsColumns=1,16 autoDims=0 colOrder=1 --frames 0 --scale 0.5 --window 244,4,246,8"
    "LayerContactSheet wrapped row scale 0.5|net.sf.openfx.LayerContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 resolution=64,520 rowsColumns=16,1 autoDims=0 --frames 0 --scale 0.5 --window 2,244,6,246"
)
