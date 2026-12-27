# shellcheck shell=bash
# The renders of MinColor, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Find Pixel Delta: Delta = Target - min(R, G, B) = 0.5 - 0.2, added to every channel (Modify: all, Direction Up)
    "MinColor find pixel delta|net.sf.openfx.MinColor|filter|float|value:pixelDelta=0.3+mean=0.5,0.6,0.7,1.3+tol=1e-6||-i Source=solid:0.2,0.3,0.4,1 target=0.5 -s findPixelDelta --frames 0"
    # Find Pixel Delta (Sequence): the same Delta, keyed at each frame of the input's range (or of the timeline)
    "MinColor find pixel delta, sequence|net.sf.openfx.MinColor|filter|float|value:pixelDelta=0.3+mean=0.5,0.6,0.7,1.3+tol=1e-6||-i Source=solid:0.2,0.3,0.4,1 target=0.5 -s findPixelDeltaSequence --frames 0"
    # with every Search channel unchecked there is no pixel to search: both buttons say so (an expected error)
    "MinColor find pixel delta, no search channel|net.sf.openfx.MinColor|filter|float|value:pixelDelta=0|error:no Search channel~Find Pixel Delta: no input pixel in the Search channels|-i Source=solid:0.2,0.3,0.4,1 target=0.5 searchR=0 searchG=0 searchB=0 searchA=0 -s findPixelDelta --frames 0"
    "MinColor find pixel delta, sequence, no search channel|net.sf.openfx.MinColor|filter|float|value:pixelDelta=0|error:no Search channel~Find Pixel Delta \\(Sequence\\): no input pixel in the Search channels|-i Source=solid:0.2,0.3,0.4,1 target=0.5 searchR=0 searchG=0 searchB=0 searchA=0 -s findPixelDeltaSequence --frames 0"
    # an input frame range without a whole frame (10.25 to 10.75): the Sequence button says so (an expected error)
    "MinColor find pixel delta, sequence, empty range|net.sf.openfx.MinColor|filter|float||error:empty frame range~Find Pixel Delta \\(Sequence\\): the input's frame range has no whole frame|-i Source=solid:0.2,0.3,0.4,1~10.25,10.75 target=0.5 -s findPixelDeltaSequence --frames 0"
    # Direction Up ignores a negative Delta: the input is unchanged
    "MinColor up, negative delta|net.sf.openfx.MinColor|filter|*|mean=0.2,0.3,0.4,1||-i Source=solid:0.2,0.3,0.4,1 pixelDelta=-0.1"
    # Direction Both with Modify R, G, B: Delta -0.1 on the colours, alpha unchanged
    "MinColor both, rgb|net.sf.openfx.MinColor|filter|*|mean=0.1,0.2,0.3,1||-i Source=solid:0.2,0.3,0.4,1 pixelDelta=-0.1 direction=2 NatronOfxParamProcessA=0"
)
