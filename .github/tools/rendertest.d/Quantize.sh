# shellcheck shell=bash
# The renders of Quantize, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # A user edit of Premult (or of a channel) sets the secret premultChanged (processChanged) flag, so a
    # later Source connection keeps the value (#460). hostDemo connects the clips before setting the
    # params and sends no clip instanceChanged, so the connection itself is not exercised here (#462).
    "Quantize premult not edited|net.sf.openfx.Quantize|filter|float|value:premultChanged=0||-i Source=checker:32 --frames 0"
    "Quantize premult edited|net.sf.openfx.Quantize|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"

    # Quantize without dithering: Colors 1 renders as Colors 2 (it would divide by 0), Colors 0 gives 0 (floor(0) / -1)
    "Quantize colors 2|net.sf.openfx.Quantize|filter|float|tol=1e-6+mean=0,0,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none colors=2"
    "Quantize colors 1 as 2|net.sf.openfx.Quantize|filter|float|tol=1e-6+mean=0,0,1,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none colors=1"
    "Quantize colors 0|net.sf.openfx.Quantize|filter|float|tol=1e-6+mean=0,0,0,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none colors=0"

    # Quantize 2 (SupportExt #414): with (Un)premult, alpha is left out even with A checked, and the colour is
    # multiplied back by the input alpha: (0.5, 0.357, 0.214) on 3 levels is (0.5, 0.5, 0), times 0.7. Quantize 1
    # quantized the alpha too (1), and multiplied by it.
    "Quantize unpremult, A checked|net.sf.openfx.Quantize|filter|float|mean=0.35,0.35,0,0.7+tol=1e-6||-i Source=solid:0.35,0.25,0.15,0.7 -i Mask=none premult=1 NatronOfxParamProcessA=1 colors=3"
    "Quantize 1 unpremult, A checked|net.sf.openfx.Quantize|filter|float|mean=0.5,0.5,0,1+tol=1e-6||-m 1 -i Source=solid:0.35,0.25,0.15,0.7 -i Mask=none premult=1 NatronOfxParamProcessA=1 colors=3"

    # Colors 0 renders every finite value as 0 (0 x the value), and an infinite one too (0 inf was NaN): pixel (0,0)
    # of infsrc.pfm unpremultiplies to (inf, 0.5, 0.25). With Random dithering, the large values give 2 and the
    # others 1 or 2 (times the alpha 0.001), and the infinite one is no longer NaN
    "Quantize colors 0 infinity|net.sf.openfx.Quantize|filter|float|tol=1e-6+max=0,0,0,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 colors=0 --frames 0 --window 0,0,1,1"
    "Quantize colors 0 random infinity|net.sf.openfx.Quantize|filter|float|tol=1e-6+range=0,0.002||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 colors=0 dither=6 --frames 0 --window 0,0,1,1"
)
