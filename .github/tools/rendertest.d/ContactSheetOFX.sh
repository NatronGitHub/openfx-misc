# shellcheck shell=bash
# The renders of ContactSheetOFX, sourced by rendertest.sh (see the format of its test
# list there).
# ContactSheet (filter context): hostDemo connects every clip that has no -i, so the inputs
# after the last one of a test are disconnected with -i N=none (Center Rows depends on the last
# connected input). The clips of inputs 10 to 15 are named 10 to 15; in ContactSheet 1, they are
# named 01, 11, 21, 31, 41 and 51 (it wrote the digits in reverse order, #401).
cs_none10="10 11 12 13 14 15"
cs_none1=$(for i in $(seq 1 9) $cs_none10; do printf -- ' -i %s=none' "$i"; done)
cs1_none1=$(for i in $(seq 1 9) 01 11 21 31 41 51; do printf -- ' -i %s=none' "$i"; done)
cs_none2=$(for i in $(seq 2 9) $cs_none10; do printf -- ' -i %s=none' "$i"; done)
cs_none3=$(for i in $(seq 3 9) $cs_none10; do printf -- ' -i %s=none' "$i"; done)
# input 10 only (with Source), in ContactSheet 2 and 1
cs_only10=$(for i in $(seq 1 9) 11 12 13 14 15; do printf -- ' -i %s=none' "$i"; done)
cs1_only10=$(for i in $(seq 1 9) 11 21 31 41 51; do printf -- ' -i %s=none' "$i"; done)
tests+=(
    # ContactSheet, 2x2 cells of 32x32 pixels (#305). The 720x576 inputs fit the width of a cell,
    # at its bottom left: the 8x8 windows are inside the image of a cell. Two inputs, top to
    # bottom: they fill the top row, and the bottom row is empty; with Center Rows, the row of
    # images is in the middle (y 16 to 48)
    "ContactSheet top row|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 --frames 0 --window 36,36,44,44"
    "ContactSheet bottom row empty|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 --frames 0 --window 4,4,12,12"
    "ContactSheet Center Rows|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 centerRows=1 --frames 0 --window 4,20,12,28"
    "ContactSheet Center Rows right|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,64 rowsColumns=2,2 rowOrder=0 centerRows=1 --frames 0 --window 36,20,44,28"

    # Snake, bottom to top: inputs 0 and 1 in the bottom row from left to right, input 2 at the
    # right of the second row
    "ContactSheet Snake|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.25,0.25,0.25,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1 -i 2=solid:0.25,0.25,0.25,1${cs_none3} resolution=64,64 rowsColumns=2,2 colOrder=2 --frames 0 --window 36,36,44,44"

    # the first row goes from left to right (RightLeft would put input 1, 0.5, at the bottom left)
    "ContactSheet Snake first row|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1 -i 2=solid:0.25,0.25,0.25,1${cs_none3} resolution=64,64 rowsColumns=2,2 colOrder=2 --frames 0 --window 4,4,12,12"
    "ContactSheet Snake empty|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1 -i 2=solid:0.25,0.25,0.25,1${cs_none3} resolution=64,64 rowsColumns=2,2 colOrder=2 --frames 0 --window 4,36,12,44"

    # Gap (#305): in ContactSheet 2, the 2x2 cells are 28x28 pixels ((64 - 8) / 2), with the gap on their
    # left and bottom sides: the image of Source starts at x = 8 (it fits 20 pixels, scaled by the
    # cubic filter). ContactSheet 1 put half the gap on each side of 32x32 cells: it starts at x = 4.
    "ContactSheet gap|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1${cs_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --window 2,12,6,16"
    "ContactSheet gap image|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --window 10,12,14,16"

    # the same at render scale 0.5 (the image is x 4 to 14, y 4 to 12 there), which checks the RoI
    "ContactSheet gap image scale 0.5|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --scale 0.5 --window 6,6,12,10"
    # A one-pixel checker magnified by 2.4: output pixel (42, 42) samples the input at about 17.71, between
    # the pixel centres 17.5 and 18.5, so the cubic weights are about 0.888 and 0.112 along each axis, and
    # the value 2 x 0.888 x 0.112 = 0.199 (the exact sample position; 2.0 rounded it to 1/64 of a pixel).
    "ContactSheet magnified 2.4|net.sf.openfx.ContactSheetOFX|filter|float|tol=0.002+mean=0.1991,0.1991,0.1991,0.1991||-i Source=checker:1${cs_none1} resolution=1728,1383 rowsColumns=1,1 --frames 0 --window 42,42,43,43"
    "ContactSheet 1 gap|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-m 1 -i Source=solid:1,1,1,1${cs1_none1} resolution=64,64 rowsColumns=2,2 gap=8 --frames 0 --window 4,12,8,16"

    # input 10 (#401): 4x4 cells of 32x32 pixels, top to bottom: input 10 is in the third row from the
    # top (y 32 to 64) and the third column (x 64 to 96). Its clip is "10" in ContactSheet 2, "01" in 1.
    "ContactSheet input 10|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-i Source=solid:1,1,1,1 -i 10=solid:0.5,0.5,0.5,1${cs_only10} resolution=128,128 rowsColumns=4,4 rowOrder=0 --frames 0 --window 68,36,76,44"
    "ContactSheet 1 input 10|net.sf.openfx.ContactSheetOFX|filter|float|mean=0.5,0.5,0.5,1||-m 1 -i Source=solid:1,1,1,1 -i 01=solid:0.5,0.5,0.5,1${cs1_only10} resolution=128,128 rowsColumns=4,4 rowOrder=0 --frames 0 --window 68,36,76,44"

    # Columns that the cells don't divide, at render scales 1 and 0.5 (2.1): 16 cells of 33 pixels
    # ((520 - 0) / 16 rounded), right to left. The only image is in the rightmost cell (x 495 to 528,
    # clipped at 520), which it fills, and the cell next to it (x 462 to 495) is empty: the image is
    # drawn in its cell only (2.0 split the sheet into columns of 32.5 pixels and showed the end of
    # the cell from x = 487, the cell's gap and image edge shown twice, as the tests/nuke reference
    # shows them).
    "ContactSheet column that the cells don't divide|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=520,32 rowsColumns=1,16 colOrder=1 --frames 0 --window 500,8,504,16"
    "ContactSheet column that the cells don't divide, next cell|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1${cs_none1} resolution=520,32 rowsColumns=1,16 colOrder=1 --frames 0 --window 488,8,492,16"
    "ContactSheet column that the cells don't divide, next cell scale 0.5|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1${cs_none1} resolution=520,32 rowsColumns=1,16 colOrder=1 --frames 0 --scale 0.5 --window 244,4,246,8"
    # Rows that the cells don't divide: 16 rows of 33 pixels, from the top. The image, which fills the
    # cell height, is in the top cell (y 495 to 528, clipped at 520); the cell below it is empty.
    "ContactSheet row that the cells don't divide|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1${cs_none1} resolution=64,520 rowsColumns=16,1 rowOrder=0 --frames 0 --window 4,500,12,504"
    "ContactSheet row that the cells don't divide, next cell|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1${cs_none1} resolution=64,520 rowsColumns=16,1 rowOrder=0 --frames 0 --window 4,488,12,492"
    "ContactSheet row that the cells don't divide, next cell scale 0.5|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1${cs_none1} resolution=64,520 rowsColumns=16,1 rowOrder=0 --frames 0 --scale 0.5 --window 2,244,6,246"
    # Center Rows with cells of 34 pixels ((134 - 0) / 4 rounded): the 2 images from the top are shifted
    # down by one row, the first in the cell from y = 68 to 102, which it fills (its top pixel row
    # is filtered against the black outside the image); nothing above it.
    "ContactSheet Center Rows, rows that don't divide|net.sf.openfx.ContactSheetOFX|filter|float|mean=1,1,1,1||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,134 rowsColumns=4,1 rowOrder=0 centerRows=1 --frames 0 --window 4,99,12,100"
    "ContactSheet Center Rows, rows that don't divide, empty row|net.sf.openfx.ContactSheetOFX|filter|float|mean=0,0,0,0||-i Source=solid:1,1,1,1 -i 1=solid:0.5,0.5,0.5,1${cs_none2} resolution=64,134 rowsColumns=4,1 rowOrder=0 centerRows=1 --frames 0 --window 4,102,12,103"

    # The time domain in the general context (Natron#3010): the union of the connected inputs' frame ranges (hostDemo
    # gives every connected input the frames 0-25), else the host's default
    "ContactSheet range, 1 only|net.sf.openfx.ContactSheetOFX|general|float|timedomain=0,25||-i 0=none -i 1=ramp${cs_none2} --frames 0"
    "ContactSheet range, no input|net.sf.openfx.ContactSheetOFX|general|float|timedomain=default||-i 0=none${cs_none1} --frames 0"
)
unset cs_none10 cs_none1 cs1_none1 cs_none2 cs_none3 cs_only10 cs1_only10
