# shellcheck shell=bash
# The renders of Retime, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Retime (#309), general context, float, on hostDemo's default input (frames 0 to 25, red = t in
    # view 0, with the time drawn in black: tol=0.05). hostDemo has parametric parameters only with
    # --parametric, which rendertest does not pass yet (#569), so the time domain is set by Duration
    # (the speed is used on hosts with a Warp curve, e.g. Natron).
    "Retime speed 1|net.sf.openfx.Retime|general|float|identity+timedomain=0,25+tol=0.05+mean=10,0,0,1||--frames 10"

    # (version 2's default filter is Box, which blends frames at speed 2: Linear here)
    "Retime speed 2|net.sf.openfx.Retime|general|float|identity+timedomain=0,25+tol=0.05+mean=20,0,0,1||filter=2 speed=2 --frames 10"
    "Retime duration 2|net.sf.openfx.Retime|general|float|identity+timedomain=0,51+tol=0.05+mean=5,0,0,1||filter=2 speed=0.5 duration=2 --frames 10"
    "Retime duration 0.5|net.sf.openfx.Retime|general|float|timedomain=0,12||speed=2 duration=0.5 --frames 0"
    "Retime v1 duration 2|net.sf.openfx.Retime|general|float|timedomain=0,50||-m 1 speed=0.5 duration=2 --frames 0"
    "Retime Box speed 1|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=3 --frames 10"
    "Retime Box speed 10|net.sf.openfx.Retime|general|float|tol=0.05+mean=13.47,0,0,0.6||filter=3 speed=10 after=2 --frames 2"
    "Retime Box speed 0.5|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=3 speed=0.5 --frames 21"
    "Retime reverse Box|net.sf.openfx.Retime|general|float|identity+tol=0.005+mean=24.949,0,0,1||filter=3 reverseInput=1 --frames 0"
    "Retime reverse Box speed 2|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=24.45,0,0,1||filter=3 speed=2 reverseInput=1 --frames 0"
    "Retime v1 reverse Box|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=23.95,0,0,1||-m 1 filter=3 reverseInput=1 --frames 0"
    "Retime Box shutter 2|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=11.48,0,0,1||filter=3 speed=2 shutter=2 --frames 5"
    "Retime input frame keys Box|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=5.49,0,0,1||-s lookup@0=0 -s lookup@20=10 timing=1 --frames 11"
    "Retime input frame Linear|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=7.24,0,0,1||lookup=7.25 timing=1 filter=2 shutter=2 --frames 3"
    "Retime input frame before Black ignored|net.sf.openfx.Retime|general|float|tol=0.05+mean=-2.99,0,0,1||lookup=-3 timing=1 before=2 --frames 0"
    "Retime input frame after Loop ignored|net.sf.openfx.Retime|general|float|tol=0.05+mean=29.94,0,0,1||lookup=30 timing=1 after=3 --frames 0"
    "Retime input frame default keys|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1+keys:lookup=2+keyrange:lookup=0,25||timing=1 --frames 10"
    "Retime input frame set is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=6.99,0,0,1+keys:lookup=0+value:lookup=7||lookup=7 timing=1 --frames 3"
    "Retime input frame set to 0 is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=0,0,0,1+keys:lookup=0+value:lookup=0+value:lookupInitialised=1||lookup=0 timing=1 --frames 10"
    "Retime input frame keyed once|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1+keys:lookup=2+keyrange:lookup=0,25+value:lookupInitialised=1||timing=1 timing=0 timing=1 --frames 10"
    "Retime input frame found set is marked|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=6.99,0,0,1+keys:lookup=0+value:lookup=7+value:lookupInitialised=1||lookup=7 lookupInitialised=0 timing=1 --frames 3"
    "Retime input frame initialised is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=0,0,0,1+keys:lookup=0+value:lookup=0+value:lookupInitialised=1||lookupInitialised=1 timing=1 --frames 10"
    "Retime filter timing triggers clip preferences|net.sf.openfx.Retime|filter|float|clipprefs=timing||--frames 0"
    "Retime shutter range|net.sf.openfx.Retime|filter|float|min=shutter:-1.7976931348623157e308+display=shutter:0,1||--frames 0"
    "Retime input frame time domain|net.sf.openfx.Retime|general|float|timedomain=default+clipprefs=timing||timing=1 duration=2 --frames 0"
    "Retime Nearest|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=1 speed=0.5 --frames 21"
    "Retime v1 Nearest|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=11,0,0,1||-m 1 filter=1 speed=0.5 --frames 21"
    "Retime Nearest speed 2|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=20.96,0,0,1||filter=1 speed=2 --frames 10"
    "Retime v1 Nearest speed 2|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=20,0,0,1||-m 1 filter=1 speed=2 --frames 10"

    # the defaults: version 2, Box (frames 20 and 21 at speed 2, t = 10: not an identity) and After = Hold
    # (frame 25 at t = 30, whose time drawn in black makes the mean 24.949); version 1, Linear (frame 20 at
    # speed 2) and After = Original (frame 30)
    "Retime default Box|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=20.46,0,0,1||speed=2 --frames 10"
    "Retime v1 default Linear|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=20,0,0,1||-m 1 speed=2 --frames 10"
    "Retime default After Hold|net.sf.openfx.Retime|general|float|identity+tol=0.005+mean=24.949,0,0,1||--frames 30"
    "Retime v1 default After Original|net.sf.openfx.Retime|general|float|identity+tol=0.1+mean=30,0,0,1||-m 1 --frames 30"
)
