# shellcheck shell=bash
# The renders of Roto, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Roto: by default the shape (the Roto input) is drawn over the Source alpha only (Process A, the
    # R, G and B of the Source are kept); Premultiply multiplies the Source RGB by the shape alpha; Replace
    # draws on black in the drawn channels
    "Roto default alpha|net.sf.openfx.RotoPlugin|general|*|mean=0.25,0.5,0.75,0.5||-i Source=solid:0.25,0.5,0.75,0 -i Roto=solid:1,1,1,0.5"
    "Roto premultiply|net.sf.openfx.RotoPlugin|general|*|mean=0.25,0.25,0.25,1||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:1,1,1,0.5 premultiply=1"
    "Roto replace|net.sf.openfx.RotoPlugin|general|*|mean=0.5,0.5,0.5,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:0.2,0.2,0.2,0.5 replace=1"

    # Premultiply with Replace and A: the output alpha is the shape alpha, the output is premultiplied
    "Roto premultiply replace|net.sf.openfx.RotoPlugin|general|*|premult=PreMultiplied+mean=0.25,0.25,0.25,0.5||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:1,1,1,0.5 premultiply=1 replace=1"

    # outside the Roto RoD (no Roto image: transparent black), Replace clears the alpha and
    # Premultiply the RGB: not a pass-through
    "Roto replace outside RoD|net.sf.openfx.RotoPlugin|general|*|notidentity+mean=0.5,0.5,0.5,0||-i Source=solid:0.5,0.5,0.5,1 -i Roto=rod:100,100,200,200 replace=1 --frames 0 --window 0,0,4,4"
    "Roto premultiply outside RoD|net.sf.openfx.RotoPlugin|general|*|notidentity+mean=0,0,0,1||-i Source=solid:0.5,0.5,0.5,1 -i Roto=rod:100,100,200,200 premultiply=1 --frames 0 --window 0,0,4,4"

    # Clip To (default No Clip, as Roto 1.0) on a Source in the left half of the project (pixels 0 to 360,
    # transparent black) and a shape on the whole project (alpha 0.5), rendered across the Source edge:
    # the output bounds are the whole window with No Clip, Format and Union BBox+Format (3), and stop at the
    # Source edge with BBox and Intersect BBox+Format (4; the option names with a space are given by index)
    "Roto default no clip|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,370,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 --frames 0 --window 350,0,370,4"
    "Roto clip to format|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,370,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=Format --frames 0 --window 350,0,370,4"
    "Roto clip to union|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,370,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=3 --frames 0 --window 350,0,370,4"
    "Roto clip to bbox|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,360,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=BBox --frames 0 --window 350,0,370,4"
    "Roto clip to intersect|net.sf.openfx.RotoPlugin|general|*|bounds=350,0,360,4+mean=0,0,0,0.5||-i Source=rod:0,0,384,576 -i Roto=solid:1,1,1,0.5 clipType=4 --frames 0 --window 350,0,370,4"

    # Regression (SupportExt #254, fixed in #267): 8-bit merge results are rounded to nearest, not
    # truncated. Roto merges its 8-bit pixels with the integer merge functions (Merge itself merges
    # in float): black at alpha 0.5 (128) over opaque grey 0.5 (128) is 128 * 127/255 = 63.75, so 64
    # (0.251; before: 63, 0.247)
    # https://github.com/NatronGitHub/openfx-supportext/pull/267
    "Roto byte rounding|net.sf.openfx.RotoPlugin|general|byte|tol=0.001+mean=0.251,0.251,0.251,1||-i Source=solid:0.5,0.5,0.5,1 -i Roto=solid:0,0,0,0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0"

    # Regression (SupportExt #254, fixed in #262): an 8-bit merge result above 255 is clamped:
    # unpremultiplied white at alpha 0.5 over white is 255 + 127 = 382, so 255 (before: it wrapped
    # to 126, 0.494)
    # https://github.com/NatronGitHub/openfx-supportext/pull/262
    "Roto byte clamp|net.sf.openfx.RotoPlugin|general|byte|tol=0.001+mean=1,1,1,1||-i Source=solid:1,1,1,1 -i Roto=solid:1,1,1,0.5 NatronOfxParamProcessR=1 NatronOfxParamProcessG=1 NatronOfxParamProcessB=1 --frames 0"

    # A merge beyond the float range is +inf, not FLT_MAX (openfx-supportext#395): Merge Plus (versions 3 and 2),
    # Roto's over, FrameBlend's Sum
    "Roto over overflow|net.sf.openfx.RotoPlugin|general|float|max=inf,0,0,0.75||-i Source=solid:3e38,0,0,0.5 -i Roto=solid:3e38,0,0,0.5 NatronOfxParamProcessR=1 --frames 0 --window 0,0,1,1"
)
