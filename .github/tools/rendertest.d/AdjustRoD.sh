# shellcheck shell=bash
# The renders of AdjustRoD, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # render windows out of the Source RoD, where the host has no Source image to give
    # (fetchImage returns NULL, issue #192): black, or the edge pixels with Nearest borders.
    # These windows are out of the project, which the full render (tile) is clipped to.
    "AdjustRoD out of Source|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0,0,0,0||-i Source=checker:16 addPixels=100,100 boundary=0 --frames 0 --window 100,590,300,670"
    "AdjustRoD Nearest out|net.sf.openfx.AdjustRoDPlugin|filter|*|nonconst+mean=0.52,0.52,0.52,0.52||-i Source=checker:16 addPixels=100,100 boundary=1 --frames 0 --window 100,590,300,670"
    "AdjustRoD Nearest corner|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=1,1,1,1||-i Source=checker:16 addPixels=100,100 boundary=1 --frames 0 --window 730,590,810,670"

    # AdjustRoD with negative amounts shrinks the RoD (#299): -100 canonical is 93.75 pixels in x, truncated to
    # 93 in version 2 (version 1: the RoD starts at 93.75, pixel 93 enclosing), and the window 0-100 of the ramp ((x + 0.5) / 720) renders the pixels 93
    # to 99, whose mean is 96.5 / 720 = 0.134 (pixels 0 to 99 without shrinking: 0.069)
    "AdjustRoD shrink|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0.134,0.134,0.134,0.134||-i Source=ramp addPixels=-100,-100 boundary=0 --frames 0 --window 0,288,100,289"
    "AdjustRoD shrink Nearest added rows|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0.134,0.134,0.134,0.134||-i Source=ramp addPixels=-100,100 boundary=1 --frames 0 --window 0,-50,100,-49"
    "AdjustRoD shrink Black added rows|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=0,0,0,0||-i Source=ramp addPixels=-100,100 boundary=0 --frames 0 --window 0,-50,100,-49"
    "AdjustRoD shrink whole pixels|net.sf.openfx.AdjustRoDPlugin|filter|float|tol=0.0002+mean=0.024306,0.024306,0.024306,0.024306||-i Source=ramp addPixels=-16,-16 --frames 0 --window 0,288,20,289"
    "AdjustRoD v1 shrink|net.sf.openfx.AdjustRoDPlugin|filter|float|tol=0.0002+mean=0.024306,0.024306,0.024306,0.024306||-m 1 -i Source=ramp addPixels=-16,-16 --frames 0 --window 0,288,20,289"
    "AdjustRoD default|net.sf.openfx.AdjustRoDPlugin|filter|*|mean=1,1,1,1||-i Source=solid:1,1,1,1 --frames 0 --window -30,288,-20,289"
    "AdjustRoD v1 default|net.sf.openfx.AdjustRoDPlugin|filter|*|identity||-m 1 -i Source=solid:1,1,1,1 --frames 0"
)
