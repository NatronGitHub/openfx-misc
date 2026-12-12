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
    "Keyer key color red|net.sf.openfx.KeyerPlugin|general|short float|mean=1,0,0,0||-i Source=solid:1,0,0,1 -i Bg=none -i InM=none -i OutM=none mode=1 keyColor=1,0,0"
    "Keyer key color red gray|net.sf.openfx.KeyerPlugin|general|short float|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Bg=none -i InM=none -i OutM=none mode=1 keyColor=1,0,0"
    "Keyer max|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.4,0.8,0.8||-i Source=solid:0.2,0.4,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=6"
    "Keyer green screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.8,0.1,0.3||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=8"
    "Keyer red screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.8,0.1,0.2,0.4||-i Source=solid:0.8,0.1,0.2,1 -i Bg=none -i InM=none -i OutM=none mode=7"
    "Keyer blue screen|net.sf.openfx.KeyerPlugin|general|short float|mean=0.2,0.1,0.8,0.4||-i Source=solid:0.2,0.1,0.8,1 -i Bg=none -i InM=none -i OutM=none mode=9"
    "Keyer green screen key color, grey|net.sf.openfx.KeyerPlugin|general|short float|mean=0.5,0.5,0.5,1||-i Source=solid:0.5,0.5,0.5,1 -i Bg=none -i InM=none -i OutM=none mode=8 -s keyColor=0.1,0.8,0.1"
    "Keyer key color grey, black|net.sf.openfx.KeyerPlugin|general|short float|mean=0,0,0,1||-i Source=solid:0,0,0,1 -i Bg=none -i InM=none -i OutM=none -s keyColor=0.5,0.5,0.5"
    "Keyer at A|net.sf.openfx.KeyerPlugin|general|short float|mean=0,0,0,0||-i Source=solid:0,0,0,1 -i Bg=none -i InM=none -i OutM=none softnessLower=0 center=0 softnessUpper=0.5"
    "Keyer combine intersect|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.3125||-i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=1"
    "Keyer combine union|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.8125||-i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=2"
    "Keyer 1 combine intersect|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.375||-m 1 -i Source=solid:0.625,0.625,0.625,0.5 -i Bg=none -i InM=none -i OutM=none combine=1"
    "Keyer 1|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.75||-m 1 -i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none"
    "Keyer 1 invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.625,0.625,0.625,0.25||-m 1 -i Source=solid:0.625,0.625,0.625,1 -i Bg=none -i InM=none -i OutM=none invert=1"
    "Keyer screen despill|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.141,0.1,0.341||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=2 keyColor=0,1,0 despill=1 show=2"
    "Keyer screen despill invert|net.sf.openfx.KeyerPlugin|general|short float|mean=0.1,0.141,0.1,0.659||-i Source=solid:0.1,0.8,0.1,1 -i Bg=none -i InM=none -i OutM=none mode=2 keyColor=0,1,0 despill=1 show=2 invert=1"
)
