# shellcheck shell=bash
# The renders of Crop, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Source and Output are RGBA only (issue #474): the host converts RGB and Alpha inputs to RGBA,
    # and Premult and Unpremult set Output to RGBA only in the general context. hostDemo, as Natron,
    # gives an RGB input an alpha of 1 (Opaque: passed through) and puts an Alpha input in all four
    # channels, so R, G and B are multiplied (Premult: alpha squared) or divided (Unpremult: 1) by it.
    "Crop|net.sf.openfx.CropPlugin|filter|*|nonconst+changed:Source||-i Source=ramp bottomLeft=100,100 size=400,300"

    # Crop with the Format extent (640x480, PAR 1) and Reformat on a host without multiple clip PARs
    # (#435): Crop doesn't set the output PAR, and the format keeps its canonical size, 600x480 pixels
    # of the PAR of Source (768/720)
    "Crop format, single clip PAR|net.sf.openfx.CropPlugin|filter|*|multipar=false+bounds=0,0,600,480+mean=1,1,1,1||-i Source=solid:1,1,1,1 extent=0 reformat=1 blackOutside=0 --frames 0"

    # a Format with PAR 2: 1280 canonical, 1200 pixels. The softness at x = 0 was computed with PAR 2:
    # 0.163 (a pixel is the PAR wide in canonical x; 0.114 with 768/720)
    "Crop format PAR 2 softness, single clip PAR|net.sf.openfx.CropPlugin|filter|float|mean=0.1143,0.1143,0.1143,0.1143||-i Source=solid:1,1,1,1 extent=0 NatronParamFormatPar=2 reformat=1 softness=4 --frames 0 --window 0,100,1,101"
    "Crop out of Source|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-i Source=ramp bottomLeft=-100,-100 size=920,776 --frames 0 --window -90,-90,-10,-10"
    "Crop softness|net.sf.openfx.CropPlugin|filter|*|mean=0.648,0.648,0.648,0.648||-i Source=solid:1,1,1,1 bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,102,301,103"
    "Crop v1 softness|net.sf.openfx.CropPlugin|filter|*|mean=0.719,0.719,0.719,0.719||-m 1 -i Source=solid:1,1,1,1 bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,102,301,103"
    "Crop softness fractional edge|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-i Source=solid:1,1,1,1 bottomLeft=100,100.99 size=400,300 softness=1 --frames 0 --window 300,100,301,101"
    "Crop v1 softness fractional edge|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-m 1 -i Source=solid:1,1,1,1 bottomLeft=100,100.99 size=400,300 softness=1 --frames 0 --window 300,100,301,101"
)
