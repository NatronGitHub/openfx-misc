# shellcheck shell=bash
# The renders of Clamp, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Mask From Input: a channel of the source is the mask, over the Mask input; Inject (custom layers, on a
    # multiplane host) writes the mask into the mask layer, so the render is never an identity (hostDemo
    # renders the color layer only)
    "Clamp|net.sf.openfx.Clamp|filter|*|mean=1,0,0.5,1||-i Source=solid:1.5,-0.5,0.5,1 -i Mask=none"

    # A user edit of Premult (or of a channel) sets the secret premultChanged (processChanged) flag, so a
    # later Source connection keeps the value (#460). hostDemo connects the clips before setting the
    # params and sends no clip instanceChanged, so the connection itself is not exercised here (#462).
    "Clamp channels not edited|net.sf.openfx.Clamp|filter|float|value:processChanged=0||-i Source=checker:32 --frames 0"
    "Clamp A edited|net.sf.openfx.Clamp|filter|float|value:NatronOfxParamProcessA=0+value:processChanged=1||-i Source=checker:32 NatronOfxParamProcessA=0 --frames 0"

    # Clamp 3 (SupportExt #414): with (Un)premult, alpha is left out even with A checked (the default), and the
    # colour is multiplied back by the input alpha: (0.8, 0.6, 0.4) clamped to 0.4, times 0.5. Clamp 2 clamped the
    # alpha to 0.4 too, and multiplied by it.
    "Clamp unpremult keeps alpha|net.sf.openfx.Clamp|filter|float|mean=0.2,0.2,0.2,0.5||-i Source=solid:0.4,0.3,0.2,0.5 -i Mask=none premult=1 maximum=0.4,0.4,0.4,0.4"
    "Clamp 2 unpremult alpha processed|net.sf.openfx.Clamp|filter|float|mean=0.16,0.16,0.16,0.4||-m 2 -i Source=solid:0.4,0.3,0.2,0.5 -i Mask=none premult=1 maximum=0.4,0.4,0.4,0.4"
)
