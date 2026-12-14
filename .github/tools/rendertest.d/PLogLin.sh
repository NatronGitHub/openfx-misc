# shellcheck shell=bash
# The renders of PLogLin, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # PLogLin Log to Lin with nGamma 0: the formula's limit, 0 below Log Reference (445 / 1023) and +inf above
    "PLogLin nGamma 0|net.sf.openfx.PLogLin|filter|float|mean=0,inf,inf,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none nGamma=0,0,0"

    # PLogLin Lin to Log: the undefined conversions pass the channels through (were 1/0 and log of inf)
    "PLogLin linRef 0|net.sf.openfx.PLogLin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none operation=1 linRef=0,0,0"
    "PLogLin density 0|net.sf.openfx.PLogLin|filter|*|mean=0.25,0.5,0.75,1||-i Source=solid:0.25,0.5,0.75,1 -i Mask=none operation=1 density=0,0,0"

    # PLogLin: a tiny nGamma overflows pow (+inf), premultiplied by alpha 0
    "PLogLin nGamma tiny alpha 0|net.sf.openfx.PLogLin|filter|*|mean=0,0,0,0||-i Source=solid:0.25,0.5,0.75,0 -i Mask=none nGamma=1e-6,1e-6,1e-6 premult=1"

    # A result beyond the float range is +inf, and an infinite input gives the limit (issue #661): Log to Lin
    # with a tiny nGamma (was FLT_MAX); Lin to Log of an infinite red (pixel (0,0) of infsrc unpremultiplies to
    # (inf, 0.5, 0.25)), +inf (was 90.8, the log of DBL_MAX), and with nGamma 0, logRef / 1023 (0 inf); Log to
    # Lin of it with density 0, linRef (0 inf was NaN); Lin to Log with a tiny linRef, where x / linRef
    # overflows: log10(1e10) + 300 (was 90.8)
    "PLogLin nGamma tiny|net.sf.openfx.PLogLin|filter|float|mean=inf,inf,inf,1||-i Source=solid:0.75,0.75,0.75,1 -i Mask=none nGamma=1e-6,1e-6,1e-6"
    "PLogLin lin2log infinity|net.sf.openfx.PLogLin|filter|float|tol=1e-6+max=inf,0.000565112,0.000476833,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 operation=1 --frames 0 --window 0,0,1,1"
    "PLogLin lin2log nGamma 0 infinity|net.sf.openfx.PLogLin|filter|float|tol=1e-6+max=0.000434995,0.000434995,0.000434995,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 operation=1 nGamma=0,0,0 --frames 0 --window 0,0,1,1"
    "PLogLin log2lin density 0 infinity|net.sf.openfx.PLogLin|filter|float|tol=1e-6+max=0.00018,0.00018,0.00018,0.001||-i Source=file:infsrc.pfm+infsrc.alpha.pfm -i Mask=none premult=1 density=0,0,0 --frames 0 --window 0,0,1,1"
    "PLogLin lin2log tiny linRef|net.sf.openfx.PLogLin|filter|float|tol=1e-4+mean=91.344086,91.344086,91.344086,1||-i Source=solid:1e10,1e10,1e10,1 -i Mask=none operation=1 linRef=1e-300,1e-300,1e-300"

    # A user edit of Premult (or of a channel) sets the secret premultChanged (processChanged) flag, so a
    # later Source connection keeps the value (#460). hostDemo connects the clips before setting the
    # params and sends no clip instanceChanged, so the connection itself is not exercised here (#462).
    "PLogLin premult edited|net.sf.openfx.PLogLin|filter|float|value:premult=1+value:premultChanged=1||-i Source=checker:32 premult=1 --frames 0"
)
