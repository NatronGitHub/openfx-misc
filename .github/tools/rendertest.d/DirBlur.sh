# shellcheck shell=bash
# The renders of DirBlur, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Hosts without normalised defaults (OFX 1.1 hosts such as VEGAS, and DaVinci Resolve; hostDemo
    # --no-normalised-defaults): the default center (0.5, 0.5) is moved to the middle of the 768x576
    # (canonical) project, not left at the bottom left corner, and Center Changed stays off (issue #66,
    # SupportExt ofxsTransformDenormaliseDefaults). hostDemo sends no instanceChanged from
    # createInstance, so the Center Changed restore is not exercised here. A host with normalised
    # defaults gives the same center. A center set by the user stays (hostDemo sets it after
    # createInstance, as a user edit, so Center Changed is on).
    "DirBlur center, no normalised defaults|net.sf.openfx.DirBlur|general|float|value:center=384,288+value:transformCenterChanged=0||-i Source=checker:32 -i Mask=none --frames 0 --no-normalised-defaults"

    # Downscale Filtering is Exact (1) by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling (0) in DirBlur and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493); Transform 1 at Scale 0.4 aliases as "Transform no prefilter scale 0.4
    # checker"
    "DirBlur default no prefilter|net.sf.openfx.DirBlur|general|float|value:downscaleFiltering=0||-i Source=checker:1 -i Mask=none --frames 0 --window 300,250,340,290"

    # Regression (SupportExt #257, fixed in #261): a transform that can't be computed renders black:
    # CornerPin with collinear "to" points (before: every pixel sampled the source at the origin, at
    # its black edge, which gave mean=0.0625,0.125,0.188,0.25 here)
    # https://github.com/NatronGitHub/openfx-supportext/pull/261
    "DirBlur prefilter tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=20 downscaleFiltering=Exact --frames 0 --window 280,220,420,330"
    "DirBlur feline tile|net.sf.openfx.DirBlur|filter|float|nonconst+tile||-i Source=checker:3 scale=0.3,0.3 rotate=20 motionBlur=0.25 downscaleFiltering=Feline --frames 0 --window 280,220,420,330"

    # SupportExt#184: DirBlur with Motion Blur 0 rendered 0.999 of the transform (a 337.16 pixel
    # translation instead of 337.5 here). The mean of the shifted ramp on the window is 162.5/720
    # (it was 0.226291)
    "DirBlur motion blur 0|net.sf.openfx.DirBlur|general|float|mean=0.225694,0.225694,0.225694,0.225694+tol=0.0001||-i Source=ramp -i Mask=none translate=360,0 motionBlur=0 --window 400,100,600,200"
)
