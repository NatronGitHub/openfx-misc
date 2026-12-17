# shellcheck shell=bash
# The renders of KeyMix, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # isIdentity is false where the render does not copy the input (a host would pass the input
    # through instead of rendering). KeyMix: out of A, but in the mask, the output is
    # B * (1 - mask * mix), here 0, not B (issue #321).
    "KeyMix out of A|net.sf.openfx.KeyMix|filter|*|notidentity+mean=0,0,0,0||-i A=file:autocrop.pfm -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,1 --frames 0 --window 100,100,200,200"

    # no mask (Mask disconnected): the mask is 0, the output is B
    "KeyMix no mask|net.sf.openfx.KeyMix|filter|*|identity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=none"
    "KeyMix no A inverted|net.sf.openfx.KeyMix|filter|*|notidentity+mean=0.125,0.25,0.375,0.5||-i A=none -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:0.5,0.5,0.5,0.5 maskInvert=1"
    "KeyMix inverted out of mask|net.sf.openfx.KeyMix|filter|*|notidentity+mean=1,1,1,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm maskInvert=1 --frames 0 --window 100,100,200,200"
    "KeyMix out of mask|net.sf.openfx.KeyMix|filter|*|identity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm --frames 0 --window 100,100,200,200"
    "KeyMix out of mask, OFX 1.1 host|net.sf.openfx.KeyMix|filter|float|notidentity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm --frames 0 --window 100,100,200,200 --ofx11"
    "KeyMix bbox union|net.sf.openfx.KeyMix|filter|*|tol=0.002+mean=0.0319,0.0319,0.0319,0.1911||-i A=file:autocrop.pfm@100,50 -i Source=file:autocrop.pfm -i Mask=solid:0.5,0.5,0.5,0.5"
    "KeyMix bbox B|net.sf.openfx.KeyMix|filter|*|mean=0.5833,0.5833,0.5833,1||-i A=solid:1,1,1,1 -i Source=file:autocrop.pfm -i Mask=solid:0.5,0.5,0.5,0.5 bbox=1"
    "KeyMix bbox A|net.sf.openfx.KeyMix|filter|*|mean=0.1667,0.1667,0.1667,1||-i A=file:autocrop.pfm -i Source=solid:0,0,0,1 -i Mask=solid:1,1,1,1 bbox=2 NatronOfxParamProcessA=0"
    "KeyMix bbox A no channel|net.sf.openfx.KeyMix|filter|*|identity+mean=0.1667,0.1667,0.1667,1||-i A=solid:1,1,1,1 -i Source=file:autocrop.pfm -i Mask=solid:1,1,1,1 bbox=2 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=0"

    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "KeyMix general RGB with mask|net.sf.openfx.KeyMix|general|*|comps=RGB+mean=1,1,1||--components rgba,rgb,alpha -i A=solid:1,1,1,1#rgb -i B=solid:0.25,0.5,0.75,1#rgb -i Mask=solid:1,1,1,1 --frames 0"

    # The time domain in the general context (Natron#3010): the union of the connected inputs' frame ranges (hostDemo
    # gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "KeyMix range, A only|net.sf.openfx.KeyMix|general|float|timedomain=0,25||-i A=ramp -i B=none -i Mask=none --frames 0"
    "KeyMix range, no input|net.sf.openfx.KeyMix|general|float|timedomain=default||-i A=none -i B=none -i Mask=none --frames 0"
    "KeyMix 1 range, B only|net.sf.openfx.KeyMix|general|float|timedomain=0,25||-m 1 -i A=none -i B=ramp -i Mask=none --frames 0"
)
