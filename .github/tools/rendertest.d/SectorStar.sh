# shellcheck shell=bash
# The renders of SectorStar, sourced by rendertest.sh (see the format of its test
# list there).
# hostDemo's project is 768x576 in canonical coordinates (720x576 pixels, PAR 768/720): every render below runs at
# that PAR, except the --par=2 case. By default the star is centered at (384, 288), with Radius 0.4 (a fraction of
# the project height: 0.4 * 576 = 230.4 canonical units) and a center disc of 0.05 * 230.4. The expected values
# are printed by SectorStar-expected.py (next to this file), from SupportExt's tools/sectorstar.py, the Python
# twin of ofxsSectorStar.h, with the plug-in's footprints: a pixel is the parallelogram of its canonical box
# mapped through the inverse of the Transform, and its color
# Color 1 * w1 + Color 0 * (win - w1) + Background * (1 - win), with w1 the mean of (1 + s) / 2 inside the star
# (1/2 in the center disc) and win the fraction of the pixel inside Radius. Some cases need no twin: the whole
# star over the mean color, the center disc, the background, the half-period and one-period rotations, and
# the degenerate transforms.
tests+=(
    # Extent Default: the project (or a connected Source's RoD), in both contexts
    "SectorStar|net.sf.openfx.SectorStar|general|*|nonconst+bounds=0,0,720,576+value:radius=0.4+value:transformCenter=384,288+min=radius:0+display=radius:0,2||-i Source=none"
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
    # at PAR 2 (384x576 pixels, the same 768x576 canonical project), the default Radius is still 0.4 of the height,
    # 230.4: the pixel across it (a Radius of 0.4 of the width, 307.2, would give 0.879692884)
    "SectorStar PAR 2 default Radius|net.sf.openfx.SectorStar|general|float|value:radius=0.4+mean=0.458006542,0.458006542,0.458006542,1+tol=1e-6||-i Source=none --par=2 --frames 0 --window 191,518,192,519"
    "SectorStar center pixel|net.sf.openfx.SectorStar|general|float|mean=0.499993604,0.499993604,0.499993604,1+tol=1e-6||-i Source=none centerRadius=0 --frames 0 --window 359,287,360,288"
    "SectorStar 7 cycles|net.sf.openfx.SectorStar|general|float|mean=0.848002647,0.848002647,0.848002647,1+tol=1e-6||-i Source=none cycles=7 centerRadius=0 --frames 0 --window 380,290,381,291"
    # a host without normalised defaults (OFX 1.1, Resolve: --no-normalised-defaults) and an OFX 1.4 host: the
    # default Center (the project's center) is set in canonical coordinates at the instance creation, and Radius,
    # a plain fraction of the project height, keeps its default 0.4, so the far pixel is the same
    "SectorStar defaults, no normalised defaults|net.sf.openfx.SectorStar|general|float|value:radius=0.4+value:transformCenter=384,288+mean=0.523704492,0.523704492,0.523704492,1+tol=1e-6||-i Source=none --no-normalised-defaults --frames 0 --window 500,400,501,401"
    "SectorStar far pixel, OFX 1.4 host|net.sf.openfx.SectorStar|general|float|mean=0.523704492,0.523704492,0.523704492,1+tol=1e-6||-i Source=none --ofx14 --frames 0 --window 500,400,501,401"
    # an OFX 1.1 host (no tiles, no multi-resolution, no overlays; byte and float only): the whole project
    "SectorStar OFX 1.1 host|net.sf.openfx.SectorStar|general|byte float|nonconst+bounds=0,0,720,576||-i Source=none --ofx11 --frames 0"
    # the outputs RGB and Alpha (the alpha of the colors case below)
    "SectorStar RGB|net.sf.openfx.SectorStar|general|float|comps=RGB+mean=0.387608840,0.198142462,0.008676084+tol=1e-6||--components rgba,rgb,alpha -i Source=none outputComponents=RGB color0=0.2,0.4,0.6,0.8 color1=1,0.5,0,1 background=0,0,0,0 --frames 0 --window 359,518,360,519"
    "SectorStar Alpha|net.sf.openfx.SectorStar|general|float|comps=Alpha+mean=0.396284924+tol=1e-6||-i Source=none outputComponents=Alpha color0=0.2,0.4,0.6,0.8 color1=1,0.5,0,1 background=0,0,0,0 --frames 0 --window 359,518,360,519"
    # the colors, per channel, across Radius
    "SectorStar colors|net.sf.openfx.SectorStar|general|float|mean=0.387608840,0.198142462,0.008676084,0.396284924+tol=1e-6||-i Source=none color0=0.2,0.4,0.6,0.8 color1=1,0.5,0,1 background=0,0,0,0 --frames 0 --window 359,518,360,519"

    # Square: a pixel across sector edges, and one inside the light sector centered on the x axis
    "SectorStar square pixel|net.sf.openfx.SectorStar|general|float|mean=0.579145391,0.579145391,0.579145391,1+tol=1e-6||-i Source=none waveform=1 --frames 0 --window 500,400,501,401"
    "SectorStar square light sector|net.sf.openfx.SectorStar|general|*|mean=1,1,1,1+tol=1e-6||-i Source=none waveform=1 --frames 0 --window 515,287,516,288"

    # the Transform: rotating by half a period (1.25 degrees for 144 cycles) swaps the colors, by a period
    # gives the same image; the direction of the rotation (0.6 degrees: -0.6 would give 0.820229471; a quarter
    # period), a non-uniform scale, a translation, the skew in both orders, and Center moved without Translate,
    # against the twin
    "SectorStar rotate half period|net.sf.openfx.SectorStar|general|float|mean=0.476295508,0.476295508,0.476295508,1+tol=1e-6||-i Source=none transformRotate=1.25 --frames 0 --window 500,400,501,401"
    "SectorStar rotate one period|net.sf.openfx.SectorStar|general|float|mean=0.523704492,0.523704492,0.523704492,1+tol=1e-6||-i Source=none transformRotate=2.5 --frames 0 --window 500,400,501,401"
    "SectorStar scale 2,1|net.sf.openfx.SectorStar|general|float|mean=0.022487910,0.022487910,0.022487910,1+tol=1e-6||-i Source=none transformScale=2,1 --frames 0 --window 500,400,501,401"
    "SectorStar scale 2 across Radius|net.sf.openfx.SectorStar|general|float|mean=0.963808216,0.963808216,0.963808216,1+tol=1e-6||-i Source=none transformScale=2,2 --frames 0 --window 359,518,360,519"
    "SectorStar rotate 0.6|net.sf.openfx.SectorStar|general|float|mean=0.227401602,0.227401602,0.227401602,1+tol=1e-6||-i Source=none transformRotate=0.6 --frames 0 --window 500,320,501,321"
    "SectorStar rotate quarter period|net.sf.openfx.SectorStar|general|float|mean=0.013358764,0.013358764,0.013358764,1+tol=1e-6||-i Source=none transformRotate=0.625 --frames 0 --window 500,400,501,401"
    "SectorStar skew XY|net.sf.openfx.SectorStar|general|float|mean=0.961882111,0.961882111,0.961882111,1+tol=1e-6||-i Source=none transformSkewX=0.3 transformSkewY=0.2 transformSkewOrder=0 --frames 0 --window 500,400,501,401"
    "SectorStar skew YX|net.sf.openfx.SectorStar|general|float|mean=0.191469050,0.191469050,0.191469050,1+tol=1e-6||-i Source=none transformSkewX=0.3 transformSkewY=0.2 transformSkewOrder=1 --frames 0 --window 500,400,501,401"
    "SectorStar center rotate|net.sf.openfx.SectorStar|general|float|mean=0.019391989,0.019391989,0.019391989,1+tol=1e-6||-i Source=none transformCenter=400,300 transformRotate=0.6 --frames 0 --window 500,400,501,401"
    # no star: Radius 0, or a zero scale, gives exactly Background everywhere (the mean is the maximum)
    "SectorStar radius 0|net.sf.openfx.SectorStar|general|float|mean=0.18,0.18,0.18,1+max=0.18,0.18,0.18,1+tol=1e-7||-i Source=none radius=0 --frames 0"
    "SectorStar scale 0|net.sf.openfx.SectorStar|general|float|mean=0.18,0.18,0.18,1+max=0.18,0.18,0.18,1+tol=1e-7||-i Source=none transformScale=0,0 --frames 0"
    "SectorStar translate|net.sf.openfx.SectorStar|general|float|mean=0.019682650,0.019682650,0.019682650,1+tol=1e-6||-i Source=none transformTranslate=10,0 --frames 0 --window 500,400,501,401"

    # the canonical box 384-480 x 300-340: the same mean at render scale 1 and 0.5 (the PAR is the project's,
    # 768/720: hostDemo keeps it for a Format of another PAR)
    "SectorStar box|net.sf.openfx.SectorStar|general|float|mean=0.499664170,0.499664170,0.499664170,1+tol=1e-6||-i Source=none --frames 0 --window 360,300,450,340"
    # where the contrast is high: a pixel at render scale 0.5 is the mean of the four full-scale pixels it covers
    # (0.20 to 0.79)
    "SectorStar scale 0.5 pixel|net.sf.openfx.SectorStar|general|float|mean=0.487203961,0.487203961,0.487203961,1+tol=1e-6||-i Source=none --scale 0.5 --frames 0 --window 200,150,201,151"
    "SectorStar full-scale window|net.sf.openfx.SectorStar|general|float|mean=0.487203961,0.487203961,0.487203961,1+tol=1e-6||-i Source=none --frames 0 --window 400,300,402,302"
    "SectorStar box scale 0.5|net.sf.openfx.SectorStar|general|float|mean=0.499664170,0.499664170,0.499664170,1+tol=1e-6||-i Source=none --scale 0.5 --frames 0 --window 180,150,225,170"
)
