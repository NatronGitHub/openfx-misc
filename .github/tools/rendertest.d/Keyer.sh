# shellcheck shell=bash
# The renders of Keyer, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Keyer (version 2), luminance key with the defaults (A, B, C, D = 0, 1, 1, 1): alpha is the
    # foreground key 0.625 (Intermediate output: the color is the source; no byte depth). Invert
    # (issue #280) inverts the key, before the Inside Mask (alpha >= 0.5 here) is applied, and is
    # ignored in None mode (no keying: alpha 0)
    "Keyer|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.625||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none"
    "Keyer invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.375||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none invert=1"
    "Keyer invert inside mask|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.5||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=solid:0.5,0.5,0.5,0.5 -i OutM=none invert=1"
    "Keyer invert None mode|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0||-i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none mode=3 invert=1"

    # Saturation (max - min) / max = 0.75, Min 0.2 and Max 0.8 of (0.2, 0.4, 0.8), version 2 only
    "Keyer saturation|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.4,0.8,0.75||-i Source=solid:0.2,0.4,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=4"
    "Keyer min|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.4,0.8,0.2||-i Source=solid:0.2,0.4,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=5"

    # Color mode, key color pure red (foreground key l = 1), set without resetting A, B, C, D: the key
    # color is transparent (alpha 0) and the alpha ramps down from 1 at 0 to 0 at l (0.5 at 0.5 gray)
    "Keyer key color red|net.sf.openfx.KeyerPlugin|general|short float|mean=1,0,0,0||-i Source=solid:1,0,0,1 -i Bg=none -i InM=none -i OutM=none mode=1 keyColor=1,0,0"
    "Keyer key color red gray|net.sf.openfx.KeyerPlugin|general|short float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Bg=none -i InM=none -i OutM=none mode=1 keyColor=1,0,0"
    "Keyer max|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.4,0.8,0.8||-i Source=solid:0.2,0.4,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=6"

    # Green Screen: 1 - (G - max(R, B)) = 0.3 for (0.1, 0.8, 0.1), version 2 only
    "Keyer green screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.8,0.1,0.3||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=8"

    # Red Screen and Blue Screen: 1 - (0.8 - 0.2) = 0.4 (a swapped channel would give 1)
    "Keyer red screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.8,0.1,0.2,0.4||-i Source=solid:0.8,0.1,0.2,1 -i Bg=none -i InM=none -i OutM=none mode=7"
    "Keyer blue screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.1,0.8,0.4||-i Source=solid:0.2,0.1,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=9"

    # Picking the key color (-s: a user edit). Green Screen, key (0.1, 0.8, 0.1): A = 0.3, B = C = D = 1,
    # so a grey (key 1) is opaque. Luminance, key grey 0.5: A = -1, B = C = 0, D = 0.5, so black is opaque
    "Keyer green screen key color, grey|net.sf.openfx.KeyerPlugin|general|short float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Bg=none -i InM=none -i OutM=none mode=8 -s keyColor=0.1,0.8,0.1"
    "Keyer key color grey, black|net.sf.openfx.KeyerPlugin|general|short float|mean=0,0,0,1||-i Source=solid:0,0,0,1 -i Bg=none -i InM=none -i OutM=none -s keyColor=0.5,0.5,0.5"

    # A = B = C = 0, D = 0.5: at or below A, the key is 0, also if B <= 0 (black is transparent)
    "Keyer at A|net.sf.openfx.KeyerPlugin|general|short float|mean=0,0,0,0||-i Source=solid:0,0,0,1 -i Bg=none -i InM=none -i OutM=none softnessLower=0 center=0 softnessUpper=0.5"

    # Combine with the Source alpha 0.5: Intersect 0.625 * 0.5, Union 0.625 + 0.5 - 0.625 * 0.5;
    # in version 1, Intersect gives 0.75 * 0.5
    "Keyer combine intersect|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.3125||-i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=1"
    "Keyer combine union|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.8125||-i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=2"
    "Keyer 1 combine intersect|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.375||-m 1 -i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=1"

    # version 1 (deprecated) keeps its polarity and defaults (A = 0.5, B = C = 1): the background
    # key 0.25, alpha 0.75; inverted, 0.25
    "Keyer 1|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.75||-m 1 -i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none"
    "Keyer 1 invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.25||-m 1 -i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none invert=1"

    # Screen mode, despill 1, Unpremultiplied output: Invert inverts alpha but not the despill
    # amount, which uses the key without Invert (the colour is the same)
    "Keyer screen despill|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.141,0.1,0.341||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=2 keyColor=0,1,0 despill=1 show=2"
    "Keyer screen despill invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.141,0.1,0.659||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=2 keyColor=0,1,0 despill=1 show=2 invert=1"
)
