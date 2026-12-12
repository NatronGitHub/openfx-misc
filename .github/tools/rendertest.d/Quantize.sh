# shellcheck shell=bash
# The renders of Quantize, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # A user edit of Premult (or of a channel) sets the secret premultChanged (processChanged) flag, so a
    # later Source connection keeps the value (#460). hostDemo connects the clips before setting the
    # params and sends no clip instanceChanged, so the connection itself is not exercised here (#462).
    "Quantize premult not edited|net.sf.openfx.Quantize|filter|float|value:premultChanged=0||-i Source=checker:32 --frames 0"
    "Quantize premult edited|net.sf.openfx.Quantize|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
)
