# shellcheck shell=bash
# The renders of Crop, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    "Crop|net.sf.openfx.CropPlugin|filter|*|nonconst+changed:Source||-i Source=ramp bottomLeft=100,100 size=400,300"

    # Crop with the Format extent (640x480, PAR 1) and Reformat on a host without multiple clip PARs
    # (#435): Crop doesn't set the output PAR, and the format keeps its canonical size, 600x480 pixels
    # of the PAR of Source (768/720)
    "Crop format, single clip PAR|net.sf.openfx.CropPlugin|filter|*|multipar=false+bounds=0,0,600,480+mean=1,1,1,1||-i Source=solid:1,1,1,1 extent=0 reformat=1 blackOutside=0 --frames 0"

    # a Format with PAR 2: 1280 canonical, 1200 pixels. The softness at x = 0 was computed with PAR 2:
    # 0.163 (a pixel is the PAR wide in canonical x; 0.114 with 768/720)
    "Crop format PAR 2 softness, single clip PAR|net.sf.openfx.CropPlugin|filter|float|mean=0.1143,0.1143,0.1143,0.1143||-i Source=solid:1,1,1,1 extent=0 NatronParamFormatPar=2 reformat=1 softness=4 --frames 0 --window 0,100,1,101"
    "Crop out of Source|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-i Source=ramp bottomLeft=-100,-100 size=920,776 --frames 0 --window -90,-90,-10,-10"

    # Crop softness (#298), 4 at the row 102 of a crop from y = 100 (pixel centre at d = 2.5): version 2,
    # smoothstep((d + 0.5) / (4 + 1)) = smoothstep(0.6) = 0.648; version 1, 1 - 2 (1 - d/4)^2 = 0.71875
    "Crop softness|net.sf.openfx.CropPlugin|filter|*|mean=0.648,0.648,0.648,0.648||-i Source=solid:1,1,1,1 bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,102,301,103"
    "Crop v1 softness|net.sf.openfx.CropPlugin|filter|*|mean=0.719,0.719,0.719,0.719||-m 1 -i Source=solid:1,1,1,1 bottomLeft=100,100 size=400,300 softness=4 --frames 0 --window 300,102,301,103"

    # a fractional edge, y = 100.99, softness 1: the row 100 is in the RoD (enclosing), but its centre is outside
    # the crop rectangle (d = -0.49). Version 2: smoothstep(0.01 / 2), about 0; version 1 without Black Outside:
    # black (it gave 2 (d/1)^2 = 0.48 before 1.1)
    "Crop softness fractional edge|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-i Source=solid:1,1,1,1 bottomLeft=100,100.99 size=400,300 softness=1 --frames 0 --window 300,100,301,101"
    "Crop v1 softness fractional edge|net.sf.openfx.CropPlugin|filter|*|mean=0,0,0,0||-m 1 -i Source=solid:1,1,1,1 bottomLeft=100,100.99 size=400,300 softness=1 --frames 0 --window 300,100,301,101"
)
