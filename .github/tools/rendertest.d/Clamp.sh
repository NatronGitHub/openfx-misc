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
)
