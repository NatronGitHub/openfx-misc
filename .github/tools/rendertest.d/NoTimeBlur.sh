# shellcheck shell=bash
# The renders of NoTimeBlur, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # NoTimeBlur shows the input at the time rounded as Rounding says. rint (the default) rounds a half to the
    # even frame (#598): 10.5 and 9.5 both give frame 10 (rounding a half up gave 11 at 10.5); 10.25 gives 10.
    "NoTimeBlur rint 10.5|net.sf.openfx.NoTimeBlurPlugin|filter|float|identity+tol=0.05+mean=10,0,0,1||--frames 10.5"
    "NoTimeBlur rint 9.5|net.sf.openfx.NoTimeBlurPlugin|filter|float|identity+tol=0.05+mean=10,0,0,1||--frames 9.5"
    "NoTimeBlur rint 10.25|net.sf.openfx.NoTimeBlurPlugin|filter|float|identity+tol=0.05+mean=10,0,0,1||--frames 10.25"
    "NoTimeBlur floor|net.sf.openfx.NoTimeBlurPlugin|filter|float|identity+tol=0.05+mean=10,0,0,1||rounding=1 --frames 10.75"
    "NoTimeBlur ceil|net.sf.openfx.NoTimeBlurPlugin|filter|float|identity+tol=0.05+mean=11,0,0,1||rounding=2 --frames 10.25"
    "NoTimeBlur none|net.sf.openfx.NoTimeBlurPlugin|filter|float|identity+tol=0.05+mean=10.25,0,0,1||rounding=3 --frames 10.25"
)
