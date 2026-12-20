# shellcheck shell=bash
# The renders of SpriteSheet, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # SpriteSheet (#434): the output is the sprite (64x64 pixels, RoD 0,0-64,64), black outside it, where a
    # host without multi-resolution (--ofx11) renders the project too (it showed the neighbouring sprites)
    "SpriteSheet sprite|net.sf.openfx.SpriteSheet|filter|*|bounds=0,0,64,64+mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0"
    "SpriteSheet sprite, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0 --window 10,10,20,20 --ofx11"

    # sprite 12 (11 columns of 64 pixels in 720) is in the second row and column, at 64,448 in the source:
    # above it (x inside, y outside), the source has the sprite of the row above
    "SpriteSheet above the sprite, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=0,0,0,0||-i Source=solid:1,1,1,1 spriteRange=12,12 --frames 0 --window 10,100,20,110 --ofx11"
    "SpriteSheet right of the sprite, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=0,0,0,0||-i Source=solid:1,1,1,1 --frames 0 --window 100,10,110,20 --ofx11"

    # the window 60-70 straddles the right edge (x = 64): 4 columns of 10 inside
    "SpriteSheet sprite edge, OFX 1.1 host|net.sf.openfx.SpriteSheet|filter|byte float|mean=0.4,0.4,0.4,0.4||-i Source=solid:1,1,1,1 --frames 0 --window 60,10,70,20 --ofx11"

    # at render scale 0.5, a sprite of 63 pixels covers 32 pixels (the RoD, enclosing): the last one is inside
    "SpriteSheet odd sprite at scale 0.5|net.sf.openfx.SpriteSheet|filter|*|bounds=0,0,32,32+mean=1,1,1,1||-i Source=solid:1,1,1,1 spriteSize=63,63 --scale 0.5 --frames 0"
)
