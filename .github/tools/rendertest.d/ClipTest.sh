# shellcheck shell=bash
# The renders of ClipTest, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # A user edit of Premult (or of a channel) sets the secret premultChanged (processChanged) flag, so a
    # later Source connection keeps the value (#460). hostDemo connects the clips before setting the
    # params and sends no clip instanceChanged, so the connection itself is not exercised here (#462).
    "ClipTest A edited|net.sf.openfx.ClipTestPlugin|filter|float|value:NatronOfxParamProcessA=1+value:processChanged=1||-i Source=checker:32 NatronOfxParamProcessA=1 --frames 0"
)
