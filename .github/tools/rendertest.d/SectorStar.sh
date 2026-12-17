# shellcheck shell=bash
# The renders of SectorStar, sourced by rendertest.sh (see the format of its test
# list there).
# hostDemo's project is 768x576 in canonical coordinates (720x576 pixels, PAR 768/720): by default the star is
# centered at (384, 288), with Radius 0.4 * 576 = 230.4 and a center disc of 0.05 * 230.4. The expected
# pixel values are those of SupportExt's tools/sectorstar.py, the Python twin of ofxsSectorStar.h, with
# the same footprints: a pixel is the parallelogram of its canonical box mapped through the inverse of the
# Transform, and its color Color 1 * w1 + Color 0 * (win - w1) + Background * (1 - win), with w1 the mean of
# (1 + s) / 2 inside the star (1/2 in the center disc) and win the fraction of the pixel inside Radius. A
# window mean is the exact mean over its canonical box (mean_over_polygon), whatever the render scale or
# PAR: the box filter is consistent across them.
tests+=(
    # Extent Default: the project (or a connected Source's RoD), in both contexts
    "SectorStar|net.sf.openfx.SectorStar|general|*|nonconst+bounds=0,0,720,576||-i Source=none"
    "SectorStar generator|net.sf.openfx.SectorStar|generator|*|nonconst+bounds=0,0,720,576||"
    # From Source is checked by default (a new plug-in): 1-1 without a Source
    "SectorStar time domain, no Source|net.sf.openfx.SectorStar|general|float|timedomain=1,1||-i Source=none --frames 1"
    "SectorStar tile|net.sf.openfx.SectorStar|general|float|nonconst+tile||-i Source=none --frames 0 --window 300,200,420,380"

    # the whole star over a Background of the mean color: the sinusoid integrates to 0 over the disc
    "SectorStar whole star mean|net.sf.openfx.SectorStar|general|float|mean=0.5,0.5,0.5,1+tol=1e-6||-i Source=none background=0.5,0.5,0.5,1 --frames 0 --window 140,50,580,526"
    # a pixel inside the center disc is the mean of the colors, one outside Radius the Background
    "SectorStar center disc|net.sf.openfx.SectorStar|general|float|mean=0.5,0.5,0.5,1+tol=1e-6||-i Source=none --frames 0 --window 359,287,360,288"
    "SectorStar background|net.sf.openfx.SectorStar|general|float|mean=0.18,0.18,0.18,1+tol=1e-6||-i Source=none --frames 0 --window 5,5,6,6"
    # the byte and short outputs are the linear values, quantized (no transfer function)
    "SectorStar background linear|net.sf.openfx.SectorStar|general|*|mean=0.18,0.18,0.18,1||-i Source=none --frames 0 --window 5,5,6,6"

    # single pixels, against the Python twin: far from the center, across Radius, and at the center without
    # the center disc (its corner on the center)
    "SectorStar far pixel|net.sf.openfx.SectorStar|general|float|mean=0.523704492,0.523704492,0.523704492,1+tol=1e-6||-i Source=none --frames 0 --window 500,400,501,401"
    "SectorStar pixel across Radius|net.sf.openfx.SectorStar|general|float|mean=0.492864961,0.492864961,0.492864961,1+tol=1e-6||-i Source=none --frames 0 --window 359,518,360,519"
    "SectorStar center pixel|net.sf.openfx.SectorStar|general|float|mean=0.499993604,0.499993604,0.499993604,1+tol=1e-6||-i Source=none centerRadius=0 --frames 0 --window 359,287,360,288"
    "SectorStar 7 cycles|net.sf.openfx.SectorStar|general|float|mean=0.848002647,0.848002647,0.848002647,1+tol=1e-6||-i Source=none cycles=7 centerRadius=0 --frames 0 --window 380,290,381,291"
    # a host without normalised defaults (OFX 1.1, Resolve: --no-normalised-defaults) and an OFX 1.4 host:
    # the default Radius (0.4 * the project height) and Center (the project's center) are set in canonical
    # coordinates at the instance creation, so the far pixel is the same
    "SectorStar defaults, no normalised defaults|net.sf.openfx.SectorStar|general|float|value:radius=230.4+value:transformCenter=384,288+mean=0.523704492,0.523704492,0.523704492,1+tol=1e-6||-i Source=none --no-normalised-defaults --frames 0 --window 500,400,501,401"
    "SectorStar far pixel, OFX 1.4 host|net.sf.openfx.SectorStar|general|float|mean=0.523704492,0.523704492,0.523704492,1+tol=1e-6||-i Source=none --ofx14 --frames 0 --window 500,400,501,401"
    # an OFX 1.1 host (no tiles, no multi-resolution, no overlays; byte and float only): the whole project
    "SectorStar OFX 1.1 host|net.sf.openfx.SectorStar|general|byte float|nonconst+bounds=0,0,720,576||-i Source=none --ofx11 --frames 0"
    # the colors, per channel, across Radius
    "SectorStar colors|net.sf.openfx.SectorStar|general|float|mean=0.387608840,0.198142462,0.008676084,0.396284924+tol=1e-6||-i Source=none color0=0.2,0.4,0.6,0.8 color1=1,0.5,0,1 background=0,0,0,0 --frames 0 --window 359,518,360,519"

    # Square: a pixel across sector edges, and one inside the light sector centered on the x axis
    "SectorStar square pixel|net.sf.openfx.SectorStar|general|float|mean=0.579145391,0.579145391,0.579145391,1+tol=1e-6||-i Source=none waveform=1 --frames 0 --window 500,400,501,401"
    "SectorStar square light sector|net.sf.openfx.SectorStar|general|*|mean=1,1,1,1+tol=1e-6||-i Source=none waveform=1 --frames 0 --window 515,287,516,288"

    # the Transform: rotating by half a period (1.25 degrees for 144 cycles) swaps the colors, by a period
    # gives the same image; a non-uniform scale and a translation, against the twin
    "SectorStar rotate half period|net.sf.openfx.SectorStar|general|float|mean=0.476295508,0.476295508,0.476295508,1+tol=1e-6||-i Source=none transformRotate=1.25 --frames 0 --window 500,400,501,401"
    "SectorStar rotate one period|net.sf.openfx.SectorStar|general|float|mean=0.523704492,0.523704492,0.523704492,1+tol=1e-6||-i Source=none transformRotate=2.5 --frames 0 --window 500,400,501,401"
    "SectorStar scale 2,1|net.sf.openfx.SectorStar|general|float|mean=0.022487910,0.022487910,0.022487910,1+tol=1e-6||-i Source=none transformScale=2,1 --frames 0 --window 500,400,501,401"
    "SectorStar scale 2 across Radius|net.sf.openfx.SectorStar|general|float|mean=0.963808216,0.963808216,0.963808216,1+tol=1e-6||-i Source=none transformScale=2,2 --frames 0 --window 359,518,360,519"
    "SectorStar translate|net.sf.openfx.SectorStar|general|float|mean=0.019682650,0.019682650,0.019682650,1+tol=1e-6||-i Source=none transformTranslate=10,0 --frames 0 --window 500,400,501,401"

    # the canonical box 384-480 x 300-340: the same mean at render scale 1 and 0.5 (the PAR is the project's,
    # 768/720, in every case: hostDemo keeps it for a Format of another PAR)
    "SectorStar box|net.sf.openfx.SectorStar|general|float|mean=0.499664170,0.499664170,0.499664170,1+tol=1e-6||-i Source=none --frames 0 --window 360,300,450,340"
    "SectorStar box scale 0.5|net.sf.openfx.SectorStar|general|float|mean=0.499664170,0.499664170,0.499664170,1+tol=1e-6||-i Source=none --scale 0.5 --frames 0 --window 180,150,225,170"
)
