# shellcheck shell=bash
# The renders of TransformMasked, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Hosts without normalised defaults (OFX 1.1 hosts such as VEGAS, and DaVinci Resolve; hostDemo
    # --no-normalised-defaults): the default center (0.5, 0.5) is moved to the middle of the 768x576
    # (canonical) project, not left at the bottom left corner, and Center Changed stays off (issue #66,
    # SupportExt ofxsTransformDenormaliseDefaults). hostDemo sends no instanceChanged from
    # createInstance, so the Center Changed restore is not exercised here. A host with normalised
    # defaults gives the same center. A center set by the user stays (hostDemo sets it after
    # createInstance, as a user edit, so Center Changed is on).
    "TransformMasked center, no normalised defaults|net.sf.openfx.TransformMaskedPlugin|general|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 -i Mask=none --frames 0 --no-normalised-defaults"

    # Downscale Filtering is Exact by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling in DirBlur 1 and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493)
    "TransformMasked default prefilter|net.sf.openfx.TransformMaskedPlugin|general|float|value:downscaleFiltering=Exact||-i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "TransformMasked 1 default no prefilter|net.sf.openfx.TransformMaskedPlugin|general|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "TransformMasked extend edges scale 0.5|net.sf.openfx.TransformMaskedPlugin|general|float|value:extendEdges=1+bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none scale=0.5,0.5 black_outside=0 extendEdges=1 --frames 0"

    # SupportExt#185: with Mix < 1 and no mask, the RoD of TransformMasked and CornerPinMasked was the
    # transformed one, without the source, which the output blends with, and the RoI did not fetch
    # the source under the output. Translated by 200 (187.5 pixels at the PAR 768/720), the output is
    # now the whole project: 0.5 (half the source) on the left 187.5 pixels, 1 elsewhere, a mean of
    # 0.870 (it was 0.824 and 0.857: no left part, and only half the source on part of the right)
    "TransformMasked mix 0.5|net.sf.openfx.TransformMaskedPlugin|general|*|mean=0.870,0.870,0.870,0.870+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=none translate=200,0 mix=0.5"

    # #573: TransformMasked 2 weights the transformed image by mask x Mix clamped to [0, 1], at every Mix; version 1
    # by mask x Mix, Mix clamped to [0, 1]. Translated by 200, the transformed image covers 0.740 of the project (0
    # elsewhere) over the source 1: a weight w gives a mean of 1 - 0.260 w (mask 2: w = 1 in version 2, 2 in version
    # 1; mask -1: 0 and -1; mask 0.5 at Mix 1.5: 0.75 and 0.5)
    "TransformMasked mask 2|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.740,0.740,0.740,0.740+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:2,2,2,2 translate=200,0 --frames 0"
    "TransformMasked 1 mask 2|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.479,0.479,0.479,0.479+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:2,2,2,2 translate=200,0 --frames 0"
    "TransformMasked mask -1|net.sf.openfx.TransformMaskedPlugin|general|float|mean=1,1,1,1+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:-1,-1,-1,-1 translate=200,0 --frames 0"
    "TransformMasked 1 mask -1|net.sf.openfx.TransformMaskedPlugin|general|float|mean=1.260,1.260,1.260,1.260+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:-1,-1,-1,-1 translate=200,0 --frames 0"
    "TransformMasked mask 0.5 mix 1.5|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.805,0.805,0.805,0.805+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 translate=200,0 mix=1.5 --frames 0"
    "TransformMasked 1 mask 0.5 mix 1.5|net.sf.openfx.TransformMaskedPlugin|general|float|mean=0.870,0.870,0.870,0.870+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 translate=200,0 mix=1.5 --frames 0"

    # SupportExt#205-#207 (part of #273): a huge shutter (hosts may not clamp to the 1000-frame range) gives an
    # infinite RoD; the RoD loop, which samples the shutter every quarter frame, did not end before #207
    "TransformMasked shutter 1e30|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst||-i Source=ramp -i Mask=none motionBlur=1 shutter=1e30"

    # Fringe through the shared blenders and transforms: Dissolve (the whole dissolve at mask 0.5, 0.25 without
    # Fringe) and TransformMasked (the whole transform: 0.74 of the project is covered, see "mix 0.5" above)
    "TransformMasked fringe mask 0.5|net.sf.openfx.TransformMaskedPlugin|general|*|mean=0.740,0.740,0.740,0.740+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 translate=200,0 maskFringe=1 --frames 0"

    # #271: the channel selectors of TransformMasked, GodRays and Dissolve leave the other channels as in the
    # source (input 0 for Dissolve): alpha stays 1 (TransformMasked: 0.74 of the project is covered), 0.5 (GodRays,
    # 0.365 with A), and 1 (Dissolve 0.5 and 1 of an opaque input 0 and a transparent input 1). The channel
    # selectors of ColorLookup and HueCorrect, which need parametric parameters (hostDemo --parametric), are
    # checked in tests/nuke only
    "TransformMasked channels RGB|net.sf.openfx.TransformMaskedPlugin|general|*|mean=0.740,0.740,0.740,1+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=none translate=200,0 NatronOfxParamProcessA=0 --frames 0"
)
# The tile renders of TransformMasked (see _tile_renders in rendertest.sh).
_tile_renders "Transform" TransformMaskedPlugin "scale=0.3,0.3 rotate=15" \
    "left_edge=214,280,239,330 top_left_corner=224,375,254,412" masked
# The GPU render (see Transform.sh): the mask and Mix on the GPU, with motion blur, a mask over part of the image,
# Mask Invert, Mix 0.5 and 0 (the source, the same at each frame: framessame), and a channel selection that leaves
# the alpha out, which renders on the CPU
_a="-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 center=125,116 -s translate@0=0,0 -s translate@2=48,16 -s rotate@0=0 -s rotate@2=24 motionBlur=1"
tests+=(
    "TransformMasked GPU motion blur mask|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst+framesdiffer+gpuframes=0,1||$_a -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@100,100 --frames 1,0"
    "TransformMasked GPU motion blur mask invert mix 0.5|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst+framesdiffer+gpuframes=0,1||$_a -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@100,100 maskInvert=1 mix=0.5 --frames 1,0"
    "TransformMasked GPU mix 0|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst+framessame+gpuframes=0,1||$_a -i Mask=none mix=0 --frames 1,0"
    "TransformMasked GPU Exact mask|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst||-i Source=checker:3 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@300,250 rotate=30 scale=0.6,0.45 filter=Lanczos4 --frames 0 --window 280,220,440,340"
    # The (CPU) cases check only that the output equals the CPU render: rendertest can't tell a declined GPU render
    # from a matching one; SupportExt's GPU decision tests check that these settings turn the GPU off
    "TransformMasked GPU alpha not processed (CPU)|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst+framesdiffer||$_a -i Mask=none NatronOfxParamProcessA=0 --frames 1,0"
)
unset _a

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "TransformMasked GPU keyed Mix|net.sf.openfx.TransformMaskedPlugin|general|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=file:mergea.pfm+mergea.alpha.pfm@100,100 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@80,90 center=125,116 rotate=20 -s mix@0=1 -s mix@4=0.2 --frames 3,0,1"
)
