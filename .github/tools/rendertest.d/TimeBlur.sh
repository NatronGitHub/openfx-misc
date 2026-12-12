# shellcheck shell=bash
# The renders of TimeBlur, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # TimeBlur (#273), Divisions 1, Shutter 1, Centered at t = 10: version 2 shows the input at the current
    # time (frame 10), version 1 at the start of the shutter range (t = 9.5)
    "TimeBlur divisions 1|net.sf.openfx.TimeBlur|filter|float|identity+tol=0.05+mean=10,0,0,1||division=1 shutter=1 shutterOffset=0 --frames 10"
    "TimeBlur 1 divisions 1|net.sf.openfx.TimeBlur|filter|float|identity+tol=0.05+mean=9.48,0,0,1||-m 1 division=1 shutter=1 shutterOffset=0 --frames 10"
)
