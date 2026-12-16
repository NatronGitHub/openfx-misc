# shellcheck shell=bash
# The renders of Switch, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Multiple clip PARs (#435): STMap sets the output PAR to that of UV (only on hosts that support
    # multiple clip PARs, not hostDemo), and reads Source in its own pixels; IDistort and LensDistortion
    # need a single PAR, so they don't set it
    "Switch multiple clip PARs|net.sf.openfx.switchPlugin|general|*|multipar=true+mean=0.5,0.5,0.5,1||-i 0=solid:0.5,0.5,0.5,1 -i 1=solid:1,1,1,1 --frames 0"

    # The time domain in the general context (Natron#3010): the union of the connected inputs' frame ranges (hostDemo
    # gives every connected input the frames 0-25), whichever input is selected, else the host's default
    "Switch range, 1 only|net.sf.openfx.switchPlugin|general|float|timedomain=0,25||-i 0=none -i 1=ramp --frames 0"
    "Switch range, no input|net.sf.openfx.switchPlugin|general|float|timedomain=default||-i 0=none -i 1=none --frames 0"
)
