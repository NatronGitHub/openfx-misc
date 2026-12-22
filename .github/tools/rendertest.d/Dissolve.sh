# shellcheck shell=bash
# The renders of Dissolve, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Regression (SupportExt #255, fixed in #267): Dissolve's unmasked 8-bit blend is rounded as the
    # masked one: black to white at 0.5 is 127.5, so 128 (0.502; before: 127, 0.498)
    # https://github.com/NatronGitHub/openfx-supportext/pull/267
    "Dissolve byte rounding|net.sf.openfx.DissolvePlugin|general|byte|tol=0.001+mean=0.502,0.502,0.502,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,1 -i Mask=none which=0.5 --frames 0"

    # Issue #554: in the general context, an RGB Source with a connected mask gives an RGB Output, with the
    # expected values. These plug-ins set the Output to the components of their inputs, so that a host
    # whose default differs from Support's (counting the mask or not) no longer makes them fail to render.
    # hostDemo's default and Support's agree (both leave the masks out), so these cases check the result,
    # not the plug-ins' own Output request: they pass with or without it.
    "Dissolve general RGB with mask|net.sf.openfx.DissolvePlugin|general|*|comps=RGB+mean=0.5,0.5,0.5||--components rgba,rgb,alpha -i 0=solid:0,0,0,1#rgb -i 1=solid:1,1,1,1#rgb -i Mask=solid:1,1,1,1 which=0.5 --frames 0"

    # Fringe through the shared blenders and transforms: Dissolve (the whole dissolve at mask 0.5, 0.25 without
    # Fringe) and TransformMasked (the whole transform: 0.74 of the project is covered, see "mix 0.5" above)
    "Dissolve fringe mask 0.5|net.sf.openfx.DissolvePlugin|general|*|mean=0.5,0.5,0.5,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 which=0.5 maskFringe=1 --frames 0"

    # #271: the channel selectors of TransformMasked, GodRays and Dissolve leave the other channels as in the
    # source (input 0 for Dissolve): alpha stays 1 (TransformMasked: 0.74 of the project is covered), 0.5 (GodRays,
    # 0.365 with A), and 1 (Dissolve 0.5 and 1 of an opaque input 0 and a transparent input 1). The channel
    # selectors of ColorLookup and HueCorrect, which need parametric parameters (hostDemo --parametric), are
    # checked in tests/nuke only
    "Dissolve 0.5 channels RGB|net.sf.openfx.DissolvePlugin|general|*|mean=0.5,0.5,0.5,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,0 -i Mask=none which=0.5 NatronOfxParamProcessA=0 --frames 0"
    "Dissolve 1 channels RGB|net.sf.openfx.DissolvePlugin|general|*|mean=1,1,1,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,0 -i Mask=none which=1 NatronOfxParamProcessA=0 --frames 0"

    # The time domain in the general context (Natron#3010): the union of the connected inputs' frame ranges (hostDemo
    # gives every connected input the frames 0-25), else the host's default; the Mask never counts
    "Dissolve range, 1 only|net.sf.openfx.DissolvePlugin|general|float|timedomain=0,25||-i 0=none -i 1=ramp -i Mask=none --frames 0"
    "Dissolve range, Mask only|net.sf.openfx.DissolvePlugin|general|float|timedomain=default||-i 0=none -i 1=none -i Mask=ramp --frames 0"
    "Dissolve range, no input|net.sf.openfx.DissolvePlugin|general|float|timedomain=default||-i 0=none -i 1=none -i Mask=none --frames 0"
    "Dissolve 1 range, 0 only|net.sf.openfx.DissolvePlugin|general|float|timedomain=0,25||-m 1 -i 0=ramp -i 1=none -i Mask=none --frames 0"
    # #557: the current version clamps the mask to [0, 1] before it multiplies the dissolve (0.9): a mask of 1.5
    # gives 0.9, a mask of -0.5 input 0; the obsolete version extrapolates (1.5 x 0.9)
    "Dissolve mask 1.5|net.sf.openfx.DissolvePlugin|general|float|mean=0.9,0.9,0.9,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,1 -i Mask=solid:1.5,1.5,1.5,1.5 which=0.9 --frames 0"
    "Dissolve mask -0.5|net.sf.openfx.DissolvePlugin|general|float|mean=0,0,0,1||-i 0=solid:0,0,0,1 -i 1=solid:1,1,1,1 -i Mask=solid:-0.5,-0.5,-0.5,-0.5 which=0.9 --frames 0"
    "Dissolve 1 mask 1.5|net.sf.openfx.DissolvePlugin|general|float|mean=1.35,1.35,1.35,1||-m 1 -i 0=solid:0,0,0,1 -i 1=solid:1,1,1,1 -i Mask=solid:1.5,1.5,1.5,1.5 which=0.9 --frames 0"
)
