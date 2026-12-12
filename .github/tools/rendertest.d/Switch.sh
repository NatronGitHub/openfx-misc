# shellcheck shell=bash
# The renders of Switch, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Multiple clip PARs (#435): STMap sets the output PAR to that of UV (only on hosts that support
    # multiple clip PARs, not hostDemo), and reads Source in its own pixels; IDistort and LensDistortion
    # need a single PAR, so they don't set it
    "Switch multiple clip PARs|net.sf.openfx.switchPlugin|general|*|multipar=true+mean=0.5,0.5,0.5,1||-i 0=solid:0.5,0.5,0.5,1 -i 1=solid:1,1,1,1 --frames 0"
)
