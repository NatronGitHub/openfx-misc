# shellcheck shell=bash
# The renders of NoOp, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Output Field Order offers only the values of kOfxImageClipPropFieldOrder, None, Lower and Upper
    # (issue #693): option 1 is Lower and option 2 is Upper (they were Both and Lower). The parameter
    # exists only where the host lets a plug-in set the output fielding (--setable-fielding).
    "NoOp output field order Lower|net.sf.openfx.NoOpPlugin|filter|float|fielding=Lower+mean=0.25,0.5,0.75,1||--setable-fielding -i Source=solid:0.25,0.5,0.75,1 setFieldOrder=1 outputFieldOrder=1"
    "NoOp output field order Upper|net.sf.openfx.NoOpPlugin|filter|float|fielding=Upper+mean=0.25,0.5,0.75,1||--setable-fielding -i Source=solid:0.25,0.5,0.75,1 setFieldOrder=1 outputFieldOrder=2"
    "NoOp output field order None|net.sf.openfx.NoOpPlugin|filter|float|fielding=None+mean=0.25,0.5,0.75,1||--setable-fielding -i Source=solid:0.25,0.5,0.75,1 setFieldOrder=1 outputFieldOrder=0"
)
