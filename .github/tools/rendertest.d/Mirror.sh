# shellcheck shell=bash
# The renders of Mirror, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Mirror (#301): Source is a 768x100 strip (canonical; its pixels are 0) at y 100 to 200 of the 720x576 PAL
    # format: flipped around the format, it goes to y 576-200 to 576-100; around its RoD (the default), it stays.
    "Mirror flip around format|net.sf.openfx.Mirror|filter|float|bounds=0,376,720,476||-i Source=rod:0,100,768,200 flip=1 mirrorAround=0 --frames 0"
    "Mirror flip around RoD|net.sf.openfx.Mirror|filter|float|bounds=0,100,720,200||-i Source=rod:0,100,768,200 flip=1 --frames 0"

    # autocrop.pfm (64x48, its format in hostDemo) flopped: its white rectangle (x 10 to 42, y 8 to 24) goes to
    # x 22 to 54 (64 - 42 to 64 - 10)
    "Mirror flop around format|net.sf.openfx.Mirror|filter|*|mean=1,1,1,1||-i Source=file:autocrop.pfm flop=1 mirrorAround=0 --frames 0 --window 50,10,52,12"
    "Mirror flop around format outside|net.sf.openfx.Mirror|filter|*|mean=0,0,0,1||-i Source=file:autocrop.pfm flop=1 mirrorAround=0 --frames 0 --window 12,10,14,12"

    # a 96x576 strip (canonical) at x 96 to 192 of the 768x576 PAL format, flopped: x 768-192 to 768-96, i.e. pixels
    # 540 to 630 (x 720/768); around its RoD: pixels 90 to 180
    "Mirror flop strip around format|net.sf.openfx.Mirror|filter|float|bounds=540,0,630,576||-i Source=rod:96,0,192,576 flop=1 mirrorAround=0 --frames 0"
    "Mirror flop strip around RoD|net.sf.openfx.Mirror|filter|float|bounds=90,0,180,576||-i Source=rod:96,0,192,576 flop=1 --frames 0"

    # render scale 0.5, mirror65.pfm (65x8 pixels at that scale, white at x 0 to 9): flopped, pixel x goes to 64 - x,
    # so the white columns are 55 to 64. This checks the axis at a render scale with an odd image width; the format
    # (130 pixels at scale 1) still falls on whole pixels there, so the processor's black fill beyond the source is
    # not reached
    "Mirror flop around format, scale 0.5|net.sf.openfx.Mirror|filter|*|mean=1,1,1,1||-i Source=file:mirror65.pfm flop=1 mirrorAround=0 --scale 0.5 --frames 0 --window 60,2,62,4"
    "Mirror flop around format, scale 0.5, outside|net.sf.openfx.Mirror|filter|*|mean=0,0,0,1||-i Source=file:mirror65.pfm flop=1 mirrorAround=0 --scale 0.5 --frames 0 --window 52,2,54,4"
)
