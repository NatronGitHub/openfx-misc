# shellcheck shell=bash
# The renders of CornerPinMasked, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Downscale Filtering is Exact by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling in DirBlur 1 and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493)
    "CornerPinMasked default prefilter|net.sf.openfx.CornerPinMaskedPlugin|general|float|value:downscaleFiltering=Exact||-i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "CornerPinMasked 1 default no prefilter|net.sf.openfx.CornerPinMaskedPlugin|general|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"
    "CornerPinMasked extend edges|net.sf.openfx.CornerPinMaskedPlugin|general|float|bounds=0,0,720,576+tol=1e-6+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none to1=200,150 to2=560,150 to3=560,430 to4=200,430 black_outside=0 extendEdges=1 --frames 0"

    # #671: CornerPinMasked 2 weights the transformed image by mask x Mix clamped to [0, 1], at every Mix, as
    # TransformMasked 2 (#573); version 1 by mask x Mix, Mix clamped to [0, 1]. The pins translated by 200, as in
    # "CornerPinMasked mix 0.5" below: a weight w gives a mean of 1 - 0.260 w (mask 2: w = 1 in version 2, 2 in
    # version 1; mask -1: 0 and -1; mask 0.5 at Mix 1.5: 0.75 and 0.5), as "TransformMasked mask 2"
    "CornerPinMasked mask 2|net.sf.openfx.CornerPinMaskedPlugin|general|float|mean=0.740,0.740,0.740,0.740+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:2,2,2,2 to1=200,0 to2=920,0 to3=920,576 to4=200,576 --frames 0"
    "CornerPinMasked 1 mask 2|net.sf.openfx.CornerPinMaskedPlugin|general|float|mean=0.479,0.479,0.479,0.479+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:2,2,2,2 to1=200,0 to2=920,0 to3=920,576 to4=200,576 --frames 0"
    "CornerPinMasked mask -1|net.sf.openfx.CornerPinMaskedPlugin|general|float|mean=1,1,1,1+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:-1,-1,-1,-1 to1=200,0 to2=920,0 to3=920,576 to4=200,576 --frames 0"
    "CornerPinMasked 1 mask -1|net.sf.openfx.CornerPinMaskedPlugin|general|float|mean=1.260,1.260,1.260,1.260+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:-1,-1,-1,-1 to1=200,0 to2=920,0 to3=920,576 to4=200,576 --frames 0"
    "CornerPinMasked mask 0.5 mix 1.5|net.sf.openfx.CornerPinMaskedPlugin|general|float|mean=0.805,0.805,0.805,0.805+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 to1=200,0 to2=920,0 to3=920,576 to4=200,576 mix=1.5 --frames 0"
    "CornerPinMasked 1 mask 0.5 mix 1.5|net.sf.openfx.CornerPinMaskedPlugin|general|float|mean=0.870,0.870,0.870,0.870+tol=0.005||-m 1 -i Source=solid:1,1,1,1 -i Mask=solid:0.5,0.5,0.5,0.5 to1=200,0 to2=920,0 to3=920,576 to4=200,576 mix=1.5 --frames 0"

    # SupportExt#185: with Mix < 1 and no mask, the RoD of TransformMasked and CornerPinMasked was the
    # transformed one, without the source, which the output blends with, and the RoI did not fetch
    # the source under the output. Translated by 200 (187.5 pixels at the PAR 768/720), the output is
    # now the whole project: 0.5 (half the source) on the left 187.5 pixels, 1 elsewhere, a mean of
    # 0.870 (it was 0.824 and 0.857: no left part, and only half the source on part of the right)
    "CornerPinMasked mix 0.5|net.sf.openfx.CornerPinMaskedPlugin|general|*|mean=0.870,0.870,0.870,0.870+tol=0.005||-i Source=solid:1,1,1,1 -i Mask=none to1=200,0 to2=920,0 to3=920,576 to4=200,576 mix=0.5"
)
# The tile renders of CornerPinMasked (see _tile_renders in rendertest.sh).
_tile_renders "CornerPin perspective" CornerPinMaskedPlugin "from3=720,288 from4=0,288 to1=0,0 to2=720,0 to3=460,300 to4=260,300" \
    "right_edge=645,150,705,210 top_left_corner=0,330,60,380" masked
# The GPU render (see Transform.sh): the mask and Mix on the GPU, with a perspective and motion blur
tests+=(
    "CornerPinMasked GPU motion blur mask mix 0.5|net.sf.openfx.CornerPinMaskedPlugin|general|float|nonconst+framesdiffer+gpuframes=0,1||-i Source=checker:3 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@330,220 from1=0,0 from2=768,0 from3=768,576 from4=0,576 -s to1@0=300,200 -s to1@2=320,180 to2=420,180 to3=460,330 to4=330,300 motionBlur=1 mix=0.5 --frames 1,0 --window 320,210,440,300"
    "CornerPinMasked GPU perspective mask|net.sf.openfx.CornerPinMaskedPlugin|general|float|nonconst||-i Source=checker:3 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@330,220 to1=300,200 to2=420,180 to3=460,330 to4=330,300 filter=Lanczos4 --frames 0 --window 320,210,440,300"
)

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "CornerPinMasked GPU keyed Mix|net.sf.openfx.CornerPinMaskedPlugin|general|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:3 -i Mask=file:cmmask.pfm+cmmask.alpha.pfm@330,220 to1=300,200 to2=420,180 to3=460,330 to4=330,300 downscaleFiltering=None -s mix@0=1 -s mix@4=0.2 --window 320,210,410,300 --frames 3,0,1"
)
