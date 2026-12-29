# shellcheck shell=bash
# The renders of ColorTransfer, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # without A, B passes through
    "ColorTransfer no A|net.sf.openfx.ColorTransfer|general|*|identity||-i B=ramp -i A=none"
    # a uniform A: every channel of B gets A's mean (its standard deviation is 0)
    "ColorTransfer uniform A|net.sf.openfx.ColorTransfer|general|*|mean=0.5,0.25,0.75,1+tol=2e-3||-i B=ramp -i A=solid:0.5,0.25,0.75,1 --frames 0"
    # a uniform B is shifted by mean(A) - mean(B): the colours of A, and the alpha stays 1
    "ColorTransfer uniform B|net.sf.openfx.ColorTransfer|general|*|mean=0.5,0.25,0.75,1+tol=2e-3||-i B=solid:0.2,0.3,0.4,1 -i A=solid:0.5,0.25,0.75,1 --frames 0"
    # B matched to a checkerboard A, in the default region of interest (the middle half of the project)
    "ColorTransfer checker A|net.sf.openfx.ColorTransfer|general|*|nonconst+notidentity+changed:B||-i B=ramp -i A=checker:32 --frames 0"
    # the components: the Output and B keep B's, and A keeps its own, so that a channel that A lacks is
    # unchanged (B RGB with A RGBA, B RGBA with A RGB, B RGBA with A Alpha), also on a host that doesn't
    # remap the inputs (--keep-components=inputs)
    "ColorTransfer B RGB, A RGBA|net.sf.openfx.ColorTransfer|general|*|comps=RGB+mean=0.5,0.25,0.75+tol=2e-3||--components rgba,rgb,alpha -i B=ramp#rgb -i A=solid:0.5,0.25,0.75,1 --frames 0"
    "ColorTransfer B RGBA, A RGB|net.sf.openfx.ColorTransfer|general|*|comps=RGBA+mean=0.5,0.25,0.75,0.6+tol=2e-3||--components rgba,rgb,alpha -i B=solid:0.2,0.3,0.4,0.6 -i A=solid:0.5,0.25,0.75,0.2#rgb --frames 0"
    "ColorTransfer B RGBA, A Alpha|net.sf.openfx.ColorTransfer|general|*|comps=RGBA+mean=0.2,0.3,0.4,0.3+tol=2e-3||--components rgba,rgb,alpha -i B=solid:0.2,0.3,0.4,0.6 -i A=solid:0.5,0.25,0.75,0.3#alpha --frames 0"
    "ColorTransfer unmapped B RGB, A RGBA|net.sf.openfx.ColorTransfer|general|*|comps=RGB+mean=0.5,0.25,0.75+tol=2e-3||--keep-components=inputs --components rgba,rgb,alpha -i B=ramp#rgb -i A=solid:0.5,0.25,0.75,1 --frames 0"
    "ColorTransfer unmapped B RGBA, A RGB|net.sf.openfx.ColorTransfer|general|*|comps=RGBA+mean=0.5,0.25,0.75,0.6+tol=2e-3||--keep-components=inputs --components rgba,rgb,alpha -i B=solid:0.2,0.3,0.4,0.6 -i A=solid:0.5,0.25,0.75,0.2#rgb --frames 0"
    # a uniform A on a B whose red varies, with an infinite pixel (infgrad.pfm): that pixel gets A's mean too,
    # not a NaN (inf * 0)
    "ColorTransfer uniform A, infinite pixel|net.sf.openfx.ColorTransfer|general|float|nonan+mean=0.5,0.25,0.75,1+tol=1e-6||--nonfinite-inputs -i B=file:infgrad.pfm -i A=solid:0.5,0.25,0.75,1 --frames 0"
    # a region of interest outside A: B is unchanged
    "ColorTransfer ROI outside A|net.sf.openfx.ColorTransfer|general|float|mean=0.2,0.3,0.4,1+tol=1e-6||-i B=solid:0.2,0.3,0.4,1 -i A=solid:0.5,0.25,0.75,1 bottomLeft=-1000,-1000 size=10,10 --frames 0"
)
