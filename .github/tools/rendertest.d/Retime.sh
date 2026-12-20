# shellcheck shell=bash
# The renders of Retime, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Retime (#309), general context, float, on hostDemo's default input (frames 0 to 25, red = t in
    # view 0, with the time drawn in black: tol=0.05). hostDemo has parametric parameters only with
    # --parametric, which these cases don't pass, so the time domain is set by Duration (the speed is
    # used on hosts with a Warp curve, e.g. Natron).
    "Retime speed 1|net.sf.openfx.Retime|general|float|identity+timedomain=0,25+tol=0.05+mean=10,0,0,1||--frames 10"

    # (version 2's default filter is Box, which blends frames at speed 2: Linear here)
    "Retime speed 2|net.sf.openfx.Retime|general|float|identity+timedomain=0,25+tol=0.05+mean=20,0,0,1||filter=2 speed=2 --frames 10"

    # Duration counts the input as whole frames in version 2 (26 frames at Duration 2: 0 to 51; at 0.5,
    # 13 frames: 0 to 12), and its length (25) in version 1 (0 to 50)
    "Retime duration 2|net.sf.openfx.Retime|general|float|identity+timedomain=0,51+tol=0.05+mean=5,0,0,1||filter=2 speed=0.5 duration=2 --frames 10"
    "Retime duration 0.5|net.sf.openfx.Retime|general|float|timedomain=0,12||speed=2 duration=0.5 --frames 0"
    "Retime v1 duration 2|net.sf.openfx.Retime|general|float|timedomain=0,50||-m 1 speed=0.5 duration=2 --frames 0"

    # Box filter (filter=3): the source frames from the output time to Shutter (default 1) frames after
    # it, source frame n covering n to n+1. At speed 1, the input frame; at speed 10, t=2 covers the
    # source frames 20 to 29, a tenth each, and 26 to 29 are transparent black (After = Black): the
    # mean is 0.1 x 0.998 x (20+...+25) = 13.47 (the time drawn in black: 0.998), alpha 0.6; at speed
    # 0.5, t=21 covers the source times 10.5 to 11: frame 10 only; with Shutter 2 at speed 2, t=5
    # covers the frames 10 to 13 (mean 11.5 x 0.998).
    "Retime Box speed 1|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=3 --frames 10"
    "Retime Box speed 10|net.sf.openfx.Retime|general|float|tol=0.05+mean=13.47,0,0,0.6||filter=3 speed=10 after=2 --frames 2"
    # a huge source interval: after the last frame, Hold (the default) and Black read one frame, one
    # sample however long (here 1e8 frames: no 2.4 GB of samples; Black at frame 0: the 26 input
    # frames weigh 26e-8, the rest is black); Loop and Bounce are folded onto one loop (26 frames) or
    # bounce (50 frames: 0 to 25 and back), each frame weighted by the number of times it is read
    # (Speed 1e8, and Shutter 1e8 and -1e8 at speed 1, after and before the input, fail on master: the
    # mean of the 26 frames, 12.475992, or with 0 and 25 counted once, 12.476016; Speed 500000, which
    # master renders unfolded: the same within 1e-4); with Original, every frame is a sample, up to
    # 1000000; beyond, the render fails with a message, instead of allocating and requesting every frame.
    # The input frame n has a mean of about n x 0.998 (its digits are drawn in black), and the folded
    # cases with a fractional far end check each weight. Their expected means are the weighted sums of
    # the measured means of the input frames, and master, which doesn't fold, renders the same values:
    # Speed 40.5 at t=1 covers [40.5, 81): half of frame 40 (Loop: input frame 14), then 41 to 80 (15 to
    # 25, 0 to 25, 0 to 2): 13.677349;
    # Speed 60.5 with Bounce covers [60.5, 121): half of frame 60 (input frame 10), then 61 to 120 (11 to
    # 25, 24 to 1, 0 to 20): 12.950428 (read as a Loop: 12.438947); Shutter -200.5 at t=100 covers
    # [-100.5, 100): Before Loop (101 frames, half of -101) and After Bounce (74 frames) around the 26
    # input frames: 12.671380
    "Retime Box speed 1e8 Hold|net.sf.openfx.Retime|general|float|maxsec=20+tol=0.05+mean=24.949,0,0,1||filter=3 speed=1e8 --frames 1"
    "Retime Box speed 1e8 Black|net.sf.openfx.Retime|general|float|maxsec=20+tol=1e-5+mean=0,0,0,0||filter=3 speed=1e8 after=2 --frames 0"
    "Retime Box speed 500000 Loop|net.sf.openfx.Retime|general|float|maxsec=20+tol=1e-4+mean=12.475944,0,0,1||filter=3 speed=500000 after=3 --frames 1"
    "Retime Box shutter 1e8 Loop|net.sf.openfx.Retime|general|float|maxsec=20+tol=1e-4+mean=12.475992,0,0,1||filter=3 shutter=1e8 after=3 --frames 1"
    "Retime Box shutter -1e8 Loop|net.sf.openfx.Retime|general|float|maxsec=20+tol=1e-4+mean=12.475992,0,0,1||filter=3 shutter=-1e8 before=3 --frames 1"
    "Retime Box speed 40.5 Loop|net.sf.openfx.Retime|general|float|tol=1e-4+mean=13.677349,0,0,1||filter=3 speed=40.5 after=3 --frames 1"
    "Retime Box speed 1e8 Loop|net.sf.openfx.Retime|general|float|maxsec=20+tol=1e-4+mean=12.475992,0,0,1||filter=3 speed=1e8 after=3 --frames 1"
    "Retime Box speed 1e8 Bounce|net.sf.openfx.Retime|general|float|maxsec=20+tol=1e-4+mean=12.476016,0,0,1||filter=3 speed=1e8 after=4 --frames 1"
    "Retime Box shutter -1e8 Bounce|net.sf.openfx.Retime|general|float|maxsec=20+tol=1e-4+mean=12.476016,0,0,1||filter=3 shutter=-1e8 before=4 --frames 1"
    "Retime Box speed 60.5 Bounce|net.sf.openfx.Retime|general|float|tol=1e-4+mean=12.950428,0,0,1||filter=3 speed=60.5 after=4 --frames 1"
    "Retime Box shutter -200.5 Loop and Bounce|net.sf.openfx.Retime|general|float|tol=1e-4+mean=12.671380,0,0,1||filter=3 shutter=-200.5 before=3 after=4 --frames 100"
    "Retime Box speed 1e7 Original|net.sf.openfx.Retime|general|float||error:an Original of 1e7 frames~more than 1000000 input frames|filter=3 speed=1e7 after=0 --frames 1"
    "Retime Box speed 0.5|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1||filter=3 speed=0.5 --frames 21"

    # Reverse input (version 2): the input reversed as whole frames, so Box at speed 1 and t = 0 covers source
    # times 25 to 26 (frame 25, mean 24.949); at speed 2, frames 24 and 25 (mean 24.5 x 0.998). Version 1
    # (Box not released) reverses around frame 25: t = 0 covers 24 to 25 (frame 24)
    "Retime reverse Box|net.sf.openfx.Retime|general|float|identity+tol=0.005+mean=24.949,0,0,1||filter=3 reverseInput=1 --frames 0"
    "Retime reverse Box speed 2|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=24.45,0,0,1||filter=3 speed=2 reverseInput=1 --frames 0"
    "Retime v1 reverse Box|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=23.95,0,0,1||-m 1 filter=3 reverseInput=1 --frames 0"
    "Retime Box shutter 2|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=11.48,0,0,1||filter=3 speed=2 shutter=2 --frames 5"

    # Timing: Input frame (timing=1), keys 0 at t=0 and 10 at t=20 on the Input frame (lookup): t=11 shows
    # input frame 5.5, and Box covers 5.5 to 6.5 (Shutter input frames from it: half frame 5, half frame 6,
    # mean 5.5 x 0.998; the Speed rule, to the input frame at t=12, would give frame 5 only); Linear blends
    # frames 7 and 8 at 7.25. Before and After are not used: -3 and 30, outside the input (0 to 25), are read
    # as they are, not Black or Loop. The time domain is the host's default (the input's), whatever Duration
    # (hostDemo has parametric parameters only with --parametric, which rendertest does not pass yet, #569).
    # Input frame is set before Timing here: setting Timing keys an Input frame that was never set (below).
    "Retime input frame keys Box|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=5.49,0,0,1||-s lookup@0=0 -s lookup@20=10 timing=1 --frames 11"
    "Retime input frame Linear|net.sf.openfx.Retime|general|float|notidentity+tol=0.05+mean=7.24,0,0,1||lookup=7.25 timing=1 filter=2 shutter=2 --frames 3"
    "Retime input frame before Black ignored|net.sf.openfx.Retime|general|float|tol=0.05+mean=-2.99,0,0,1||lookup=-3 timing=1 before=2 --frames 0"
    "Retime input frame after Loop ignored|net.sf.openfx.Retime|general|float|tol=0.05+mean=29.94,0,0,1||lookup=30 timing=1 after=3 --frames 0"

    # Setting Timing to Input frame (#598) keys an Input frame that was never set (no keys, value 0) to the
    # identity over the input frame range (hostDemo's: 0 to 25), as the reference's menu node: t=10 shows input
    # frame 10. An Input frame already set is kept (7 at t=3: input frame 7, an identity). hostDemo cannot
    # disconnect Source (Natron-Tests' plugins/openfx-misc covers the project range of a disconnected or
    # one-frame input).
    "Retime input frame default keys|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1+keys:lookup=2+keyrange:lookup=0,25||timing=1 --frames 10"
    "Retime input frame set is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=6.99,0,0,1+keys:lookup=0+value:lookup=7||lookup=7 timing=1 --frames 3"

    # Only the first switch keys Input frame (#618), through the hidden lookupInitialised: a value set by the user
    # is kept even at 0 without keys (input frame 0 at t=10); the first switch keys Input frame and marks it
    # initialised, and a second switch keeps the keys; an Input frame found set with the flag unset (7, as a
    # project saved before the flag loads) is kept and marked; with the flag set (a project saved after it), a
    # switch keeps an Input frame at 0 without keys.
    "Retime input frame set to 0 is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=0,0,0,1+keys:lookup=0+value:lookup=0+value:lookupInitialised=1||lookup=0 timing=1 --frames 10"
    "Retime input frame keyed once|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=10,0,0,1+keys:lookup=2+keyrange:lookup=0,25+value:lookupInitialised=1||timing=1 timing=0 timing=1 --frames 10"
    "Retime input frame found set is marked|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=6.99,0,0,1+keys:lookup=0+value:lookup=7+value:lookupInitialised=1||lookup=7 lookupInitialised=0 timing=1 --frames 3"
    "Retime input frame initialised is kept|net.sf.openfx.Retime|general|float|identity+tol=0.05+mean=0,0,0,1+keys:lookup=0+value:lookup=0+value:lookupInitialised=1||lookupInitialised=1 timing=1 --frames 10"
    "Retime filter timing triggers clip preferences|net.sf.openfx.Retime|filter|float|clipprefs=timing||--frames 0"

    # Shutter has no range, as the reference's shutter and length (negative: back from the output time), and a
    # 0 to 1 slider
    "Retime shutter range|net.sf.openfx.Retime|filter|float|min=shutter:-1.7976931348623157e308+display=shutter:0,1||--frames 0"
    "Retime input frame time domain|net.sf.openfx.Retime|general|float|timedomain=default+clipprefs=timing||timing=1 duration=2 --frames 0"

    # Retime Nearest (#309), speed 0.5 at t = 21: source time 10.5; version 2 takes the frame at the middle of
    # the Box interval (10.5 to 11: frame 10), version 1 the nearest frame, half frames rounded up (frame 11);
    # at speed 2, t = 10: the interval 20 to 22, frame 21 (mean 21 x 0.998; version 1: frame 20)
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
