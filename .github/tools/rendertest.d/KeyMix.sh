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

    # A disconnected, inverted mask 0.5: B * 0.5; inverted mask, out of its RoD: the mask is 1, A
    "KeyMix no A inverted|net.sf.openfx.KeyMix|filter|*|notidentity+mean=0.125,0.25,0.375,0.5||-i A=none -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:0.5,0.5,0.5,0.5 maskInvert=1"
    "KeyMix inverted out of mask|net.sf.openfx.KeyMix|filter|*|notidentity+mean=1,1,1,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm maskInvert=1 --frames 0 --window 100,100,200,200"
    "KeyMix out of mask|net.sf.openfx.KeyMix|filter|*|identity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm --frames 0 --window 100,100,200,200"

    # without multi-resolution (--ofx11), ofxsMaskRoDExcludesRenderWindow() skips its test (SupportExt
    # #232): the same output, but not an identity
    "KeyMix out of mask, OFX 1.1 host|net.sf.openfx.KeyMix|filter|float|notidentity+mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=file:autocrop.pfm --frames 0 --window 100,100,200,200 --ofx11"

    # KeyMix Bounding Box (issue #278), with autocrop.pfm (64x48, 1/6 white: 512 pixels, opaque) as inputs
    # and a mask: only the chosen bounding box is rendered. Union: B at (0,0) and A at (100,50) give
    # the box (0,0)-(164,98), 0.5 * 512 + 0.5 * 512 white in 164 * 98 pixels: 0.0319 (B or A alone
    # would give 0.0833). B (RGB): 0.5 * A + 0.5 * B = 0.5 + 0.5/6 in the B box. A, with alpha from
    # B: A in the A box. Where the output is B (no A channel), the RoD is B's whatever the choice:
    # B in its box, 1/6 (the A RoD, the project frame, would give 0.0012)
    "KeyMix bbox union|net.sf.openfx.KeyMix|filter|*|tol=0.002+mean=0.0319,0.0319,0.0319,0.1911||-i A=file:autocrop.pfm@100,50 -i Source=file:autocrop.pfm -i Mask=solid:0.5,0.5,0.5,0.5"
    "KeyMix bbox B|net.sf.openfx.KeyMix|filter|*|mean=0.5833,0.5833,0.5833,1||-i A=solid:1,1,1,1 -i Source=file:autocrop.pfm -i Mask=solid:0.5,0.5,0.5,0.5 bbox=1"
    "KeyMix bbox A|net.sf.openfx.KeyMix|filter|*|mean=0.1667,0.1667,0.1667,1||-i A=file:autocrop.pfm -i Source=solid:0,0,0,1 -i Mask=solid:1,1,1,1 bbox=2 NatronOfxParamProcessA=0"
    "KeyMix bbox A no channel|net.sf.openfx.KeyMix|filter|*|identity+mean=0.1667,0.1667,0.1667,1||-i A=solid:1,1,1,1 -i Source=file:autocrop.pfm -i Mask=solid:1,1,1,1 bbox=2 NatronOfxParamProcessR=0 NatronOfxParamProcessG=0 NatronOfxParamProcessB=0 NatronOfxParamProcessA=0"
    # A Mix below 0 renders as Mix 0 (eMixClamp): the output is all of B, an identity, whatever the bounding box
    "KeyMix bbox A, Mix -0.5|net.sf.openfx.KeyMix|filter|*|identity+mean=0.1667,0.1667,0.1667,1||-i A=file:autocrop.pfm@100,50 -i Source=file:autocrop.pfm -i Mask=solid:1,1,1,1 bbox=2 mix=-0.5"

    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "KeyMix general RGB with mask|net.sf.openfx.KeyMix|general|*|comps=RGB+mean=1,1,1||--components rgba,rgb,alpha -i A=solid:1,1,1,1#rgb -i B=solid:0.25,0.5,0.75,1#rgb -i Mask=solid:1,1,1,1 --frames 0"

    # Issue #697: an input whose components differ from the Output's (a host that doesn't remap the inputs) is
    # read in the Output's components, as in Merge: an Alpha A is (0, 0, 0, a), an RGB A is opaque (the render
    # failed before); the Mask (1) gives A
    "KeyMix general unmapped Alpha A, RGBA B|net.sf.openfx.KeyMix|general|*|notidentity+comps=RGBA+mean=0,0,0,0.5||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,1 --frames 0"
    "KeyMix general unmapped RGB A, RGBA B|net.sf.openfx.KeyMix|general|*|notidentity+comps=RGBA+mean=0.4,0.4,0.4,1||--components rgba,rgb,alpha --keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5#rgb -i B=solid:0.25,0.5,0.75,0.5 -i Mask=solid:1,1,1,1 --frames 0"
    "KeyMix general RGBA A, unmapped Alpha B|net.sf.openfx.KeyMix|general|*|notidentity+comps=RGBA+mean=0.2,0.2,0.2,0.55||--keep-components=inputs -i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=solid:0.5,0.5,0.5,0.5 --frames 0"

    # Issue #627: from KeyMix 2, A (and B in the general context) keep their own components, so an Alpha A is
    # (0, 0, 0, a) whatever the host's conversion of Alpha to RGBA (hostDemo's is (a, a, a, a)); an Alpha B is
    # rendered, not passed through, without a mask too. KeyMix 1 keeps asking the host to map them (Natron 2.5
    # projects rely on its conversion)
    "KeyMix general Alpha A, RGBA B|net.sf.openfx.KeyMix|general|*|notidentity+comps=RGBA+mean=0,0,0,0.5||-i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,1 --frames 0"
    "KeyMix filter Alpha A, RGBA Source|net.sf.openfx.KeyMix|filter|*|notidentity+comps=RGBA+mean=0,0,0,0.5||-i A=solid:0.4,0.4,0.4,0.5#alpha -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,1 --frames 0"
    "KeyMix general Alpha B, no mask|net.sf.openfx.KeyMix|general|*|notidentity+comps=RGBA+mean=0,0,0,0.6||-i A=solid:0.4,0.4,0.4,0.5 -i B=solid:0.3,0.3,0.3,0.6#alpha -i Mask=none --frames 0"
    "KeyMix 1 general Alpha A, RGBA B (host's conversion)|net.sf.openfx.KeyMix|general|*|notidentity+comps=RGBA+mean=0.5,0.5,0.5,0.5||-m 1 -i A=solid:0.4,0.4,0.4,0.5#alpha -i B=solid:0.25,0.5,0.75,1 -i Mask=solid:1,1,1,1 --frames 0"

    # The time domain in the general context (Natron#3010): the union of the connected inputs' frame ranges (hostDemo
    # gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "KeyMix range, A only|net.sf.openfx.KeyMix|general|float|timedomain=0,25||-i A=ramp -i B=none -i Mask=none --frames 0"
    "KeyMix range, no input|net.sf.openfx.KeyMix|general|float|timedomain=default||-i A=none -i B=none -i Mask=none --frames 0"
    "KeyMix 1 range, B only|net.sf.openfx.KeyMix|general|float|timedomain=0,25||-m 1 -i A=none -i B=ramp -i Mask=none --frames 0"
    # #557: the weight mask x Mix is clamped to [0, 1] in the current version: a mask of 1.5 applies the effect
    # fully, a mask of -0.5 leaves the source; the obsolete version extrapolates (source + 1.5 (effect - source))
    "KeyMix mask 1.5|net.sf.openfx.KeyMix|filter|float|mean=1,1,1,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1.5,1.5,1.5,1.5"
    "KeyMix mask -0.5|net.sf.openfx.KeyMix|filter|float|mean=0.25,0.5,0.75,1||-i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5"
    "KeyMix 1 mask 1.5|net.sf.openfx.KeyMix|filter|float|mean=1.375,1.25,1.125,1||-m 1 -i A=solid:1,1,1,1 -i Source=solid:0.25,0.5,0.75,1 -i Mask=solid:1.5,1.5,1.5,1.5"
)
