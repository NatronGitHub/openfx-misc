# shellcheck shell=bash
# The renders of FrameBlend, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # FrameBlend, one frame (relative range -1..-1, at t=1: frame 0 of the default pattern, which
    # changes with time, so that the render reads the right frame; view 0 is red): not a copy of that frame with Mix, a mask, an unprocessed channel (from
    # the current frame; with Mix 1 and no mask, it was 0), Product with Decay (the frame times
    # 1 - decay), or Average on float images (-0 and infinite values); Min, and Average on byte
    # images, copy it (issue #325). Version 2, Frame Interval 2: the one-frame range blends that
    # frame (frame 1 at t=2), as version 2.0 passed it through (it rendered black).
    "FrameBlend one frame mix|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.5,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 mix=0.5 --frames 1"
    "FrameBlend one frame mask|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.5,0,0,1||-i Source=default -i FgM=none -i Mask=solid:0.5,0.5,0.5,0.5 frameRange=-1,-1 --frames 1"
    "FrameBlend one frame no A|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0.5 -i FgM=none -i Mask=none frameRange=-1,-1 NatronOfxParamProcessA=0"
    "FrameBlend one frame product|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.125,0.25,0.375,0.5||-i Source=solid:0.25,0.5,0.75,1 -i FgM=none -i Mask=none frameRange=-1,-1 operation=Product decay=0.5"

    # Product of one frame with Decay 0: a copy on byte and short images (maxValue * A / maxValue,
    # issue #335), not on float images (where the render is kept, though 1 * A is exact)
    "FrameBlend one frame product no decay|net.sf.openfx.FrameBlend|filter|byte short|identity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i FgM=none -i Mask=none frameRange=-1,-1 operation=Product"
    "FrameBlend one frame product no decay float|net.sf.openfx.FrameBlend|filter|float|notidentity+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i FgM=none -i Mask=none frameRange=-1,-1 operation=Product"
    "FrameBlend one frame min|net.sf.openfx.FrameBlend|filter|*|identity+mean=0.002,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 operation=Min --frames 1"
    "FrameBlend one frame average byte|net.sf.openfx.FrameBlend|filter|byte|identity+mean=0.002,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 --frames 1"
    "FrameBlend one frame average float|net.sf.openfx.FrameBlend|filter|float|notidentity+mean=0.002,0,0,1||-i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 --frames 1"

    # Product of 2 frames of 0.5: 0.25 at all depths (it was almost 0 on byte and short images, issue #335)
    "FrameBlend Product|net.sf.openfx.FrameBlend|filter|*|notidentity+mean=0.25,0.25,0.25,0.25||-i Source=solid:0.5,0.5,0.5,0.5 -i FgM=none -i Mask=none operation=Product frameRange=-1,0"
    "FrameBlend 2 one frame interval 2|net.sf.openfx.FrameBlend|filter|*|mean=0.998,0,0,1||-m 2 -i Source=default -i FgM=none -i Mask=none frameRange=-1,-1 frameInterval=2 --frames 2"

    # FrameBlend Min/Max where no frame is used (FgM > 0 everywhere): 0 (it was +-infinity)
    "FrameBlend Min no frame|net.sf.openfx.FrameBlend|filter|*|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i FgM=solid:1,1,1,1 -i Mask=none operation=Min"

    # Product where no frame is used: the initial value, white (it was almost black on byte and short images, issue #335)
    "FrameBlend Product no frame|net.sf.openfx.FrameBlend|filter|*|mean=1,1,1,1||-i Source=solid:0.5,0.5,0.5,1 -i FgM=solid:1,1,1,1 -i Mask=none operation=Product"
    "FrameBlend Max no frame|net.sf.openfx.FrameBlend|filter|*|mean=0,0,0,0||-i Source=solid:0.5,0.5,0.5,1 -i FgM=solid:1,1,1,1 -i Mask=none operation=Max"
    "FrameBlend Min|net.sf.openfx.FrameBlend|filter|*|mean=0.5,0.25,0.75,1||-i Source=solid:0.5,0.25,0.75,1 -i FgM=none -i Mask=none operation=Min frameRange=-2,0"

    # A merge beyond the float range is +inf, not FLT_MAX (openfx-supportext#395): Merge Plus (versions 3 and 2),
    # Roto's over, FrameBlend's Sum
    "FrameBlend sum overflow|net.sf.openfx.FrameBlend|filter|float|max=inf,0,0,2||-i Source=solid:3e38,0,0,1 -i FgM=none -i Mask=none frameRange=-1,0 operation=Sum --frames 1 --window 0,0,1,1"
)
