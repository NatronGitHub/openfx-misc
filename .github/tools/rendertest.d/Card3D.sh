# shellcheck shell=bash
# The renders of Card3D, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # a Lens-In Focal of 0 renders black (no transform), as the reference
    "Card3D lens-in focal 0 black|net.sf.openfx.Card3D|filter|*|max=0,0,0,0||-i Source=solid:0.25,0.5,0.75,1 lensInFocal=0 --frames 0 --window 300,250,400,300"
    # a constant image stays constant (the weights sum to 1), also through CornerPin, Card3D and Reformat
    "Card3D Lanczos4 solid|net.sf.openfx.Card3D|filter|float|multipar=true+mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 filter=Lanczos4 cardRotate=0,0,10 --frames 0 --window 300,250,400,300"

    # Downscale Filtering is Exact by default in the current versions of Transform, TransformMasked,
    # CornerPin, CornerPinMasked, Card3D and Reformat, and Supersampling in DirBlur 1 and in the obsolete
    # Transform, TransformMasked, CornerPin, CornerPinMasked and Card3D 1 and Reformat 2 and 1, which render
    # as Natron 2.5.0 did (#270, #493)
    "Card3D default prefilter scale 0.4 checker|net.sf.openfx.Card3D|filter|float|range=0.499,0.501+value:downscaleFiltering=Exact||-i Source=checker:1 cardUniformScale=0.4 --frames 0 --window 300,250,340,290"
    "Card3D 1 default no prefilter|net.sf.openfx.Card3D|filter|float|value:downscaleFiltering=Supersampling||-m 1 -i Source=checker:1 --frames 0 --window 300,250,340,290"

    # tiled renders are the same as the full render with the prefilter (the RoI covers the widened
    # kernel): anisotropic scale and rotation with the PAR of the PAL input, a perspective CornerPin,
    # DirBlur 1 (always the blurred path), motion blur, Lanczos6 near the image edge, render scale 0.5
    # (the RoI divides by it), Reformat and Card3D (projective: the RoI takes the 16x cap)
    "Card3D prefilter tile|net.sf.openfx.Card3D|filter|float|nonconst+tile||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 downscaleFiltering=Exact --frames 0 --window 300,220,420,330"
    "Card3D feline tile|net.sf.openfx.Card3D|filter|float|nonconst+tile||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 downscaleFiltering=Feline --frames 0 --window 300,220,420,330"

    # Rows (https://github.com/NatronGitHub/openfx-supportext/pull/349), in each plug-in of the family: its
    # kernels sum to 1, so a rotated solid stays solid inside the image, and tiles (rendered from their RoI)
    # match the full render
    "Card3D rows tile|net.sf.openfx.Card3D|filter|float|nonconst+tile||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 downscaleFiltering=Rows --frames 0 --window 300,220,420,330"

    # Box, a quarter turn of checker:1: at the PAR of 16/15 it scales one axis down by 15/16, so with Black
    # Outside the RoD grows by Box's reach there and the edges fade
    # (https://github.com/NatronGitHub/openfx-supportext/pull/387): the mean over the RoD is 0.4945055 (it was
    # 0.4972376)
    "Card3D rotate 90 PAR tie impulse column 8|net.sf.openfx.Card3D|filter|float|tol=1e-6+mean=0.765625,0.765625,0.765625,1||-i Source=file:vramp32.pfm format=Size size=34.13333333333333,32 cardRotate=0,0,90 filter=Impulse --frames 0 --window 8,4,9,28"
    "Card3D rotate 90 PAR tie impulse column 23|net.sf.openfx.Card3D|filter|float|tol=1e-6+mean=0.265625,0.265625,0.265625,1||-i Source=file:vramp32.pfm format=Size size=34.13333333333333,32 cardRotate=0,0,90 filter=Impulse --frames 0 --window 23,4,24,28"
    "Card3D rotate 180 scale 0.25 impulse checker|net.sf.openfx.Card3D|filter|float|range=0,0+bounds=269,215,451,361||-i Source=checker:1 cardRotate=0,0,180 cardUniformScale=0.25 filter=Impulse --frames 0"
    "Card3D rotate 90 impulse checker|net.sf.openfx.Card3D|filter|float|bounds=89,0,631,576+tol=1e-6+mean=0.4981550,0.4981550,0.4981550,0.4981550||-i Source=checker:1 cardRotate=0,0,90 filter=Impulse --frames 0"
)
# The GPU render (see Transform.sh): the card rotated over the shutter for motion blur, and without blur with each
# path but Rows (which renders on the CPU)
tests+=(
    "Card3D GPU motion blur 1|net.sf.openfx.Card3D|filter|float|nonconst+framesdiffer+gpuframes=0,1+gputies=1||-i Source=checker:3 cardUniformScale=0.4 -s cardRotate@0=0,25,10 -s cardRotate@2=10,35,18 motionBlur=1 --frames 1,0 --window 300,220,420,330"
    "Card3D GPU motion blur 10|net.sf.openfx.Card3D|filter|float|nonconst+framesdiffer+gpuframes=0,1||-i Source=checker:3 cardUniformScale=0.4 -s cardRotate@0=0,25,10 -s cardRotate@2=10,35,18 motionBlur=10 --frames 1,0 --window 340,250,380,280"
)
for _d in None Supersampling Exact Feline; do
    tests+=("Card3D GPU $_d|net.sf.openfx.Card3D|filter|float|nonconst||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 filter=Cubic downscaleFiltering=$_d --frames 0 --window 300,220,420,330")
done
# The GPU render with the camera parameters on: a camera translated, rotated and with a longer focal length
tests+=("Card3D GPU camera|net.sf.openfx.Card3D|filter|float|nonconst||-i Source=checker:3 cardUniformScale=0.4 cardRotate=0,25,10 camEnable=1 camTranslate=0.1,0.05,0.2 camRotate=5,-8,3 camfocal=60 filter=Cubic --frames 0 --window -150,-20,-30,90")
unset _d

# Keyed parameters, GPU against CPU at three frames, all rendered on the GPU, each with another image (see Transform.sh)
tests+=(
    "Card3D GPU keyed|net.sf.openfx.Card3D|filter|float|nonconst+framesdiffer+gpuframes=0,1,3||-i Source=checker:3 cardUniformScale=0.4 -s cardRotate@0=0,25,10 -s cardRotate@4=20,45,26 --window 300,220,420,330 --frames 3,0,1"
)
