# shellcheck shell=bash
# The renders of MinColor, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Find Pixel Delta: Delta = Target - min(R, G, B) = 0.5 - 0.2, added to every channel (Modify: all, Direction Up)
    "MinColor find pixel delta|net.sf.openfx.MinColor|filter|float|value:pixelDelta=0.3+mean=0.5,0.6,0.7,1.3+tol=1e-6||-i Source=solid:0.2,0.3,0.4,1 target=0.5 -s findPixelDelta --frames 0"
    # Find Pixel Delta (Sequence): the same Delta, keyed at each frame of the input's range (or of the timeline)
    "MinColor find pixel delta, sequence|net.sf.openfx.MinColor|filter|float|value:pixelDelta=0.3+mean=0.5,0.6,0.7,1.3+tol=1e-6||-i Source=solid:0.2,0.3,0.4,1 target=0.5 -s findPixelDeltaSequence --frames 0"
    # Direction Up ignores a negative Delta: the input is unchanged
    "MinColor up, negative delta|net.sf.openfx.MinColor|filter|*|mean=0.2,0.3,0.4,1||-i Source=solid:0.2,0.3,0.4,1 pixelDelta=-0.1"
    # Direction Both with Modify R, G, B: Delta -0.1 on the colours, alpha unchanged
    "MinColor both, rgb|net.sf.openfx.MinColor|filter|*|mean=0.1,0.2,0.3,1||-i Source=solid:0.2,0.3,0.4,1 pixelDelta=-0.1 direction=2 NatronOfxParamProcessA=0"
)
