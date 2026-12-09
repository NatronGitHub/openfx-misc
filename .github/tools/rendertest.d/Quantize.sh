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
)
