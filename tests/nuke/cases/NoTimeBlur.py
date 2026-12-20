"""The compatibility cases of NoTimeBlur (net.sf.openfx.NoTimeBlurPlugin)."""

from cases.common import TIME, case, ofx_id, retime_post

CASES = []

NOTIMEBLUR = ofx_id("NoTimeBlurPlugin")

# NoTimeBlur renders its input at the time rounded as Rounding says (rint
# rounds a half to the even frame: 9.5 and 10.5 both give 10). The cases
# sample it at fractional times through a Retime of speed 0.25 (the
# reference's frame f is our time f / 4).
#
# The reference's node also has "use single frame" (`single`, on by
# default), which ours doesn't: when a node downstream asks it for several
# times in one render (a TimeBlur), every time gives the frame of that
# render, whatever the rounding (measured: a TimeBlur of 4 divisions with a
# shutter of 1 from frame 10 gives frame 10, where each time rounded gives
# 10.25 on average with rint). An OFX effect is asked for one time per
# action, with no link to the render that asked for it, so ours rounds each
# time. hostDemo renders one plug-in, so no case here has a TimeBlur after
# NoTimeBlur; one time asked per render, as here, gives the same frame with
# and without "use single frame".
QUARTERS = dict(TIME, nuke_post=retime_post(0.25),
                frames=[37, 38, 39, 41, 42, 43],
                ofx_times=[9.25, 9.5, 9.75, 10.25, 10.5, 10.75])

CASES += [
    case("NoTimeBlur defaults", ("NoTimeBlur", {}), (NOTIMEBLUR, {}),
         **QUARTERS),
] + [
    case("NoTimeBlur rounding %s" % rounding,
         ("NoTimeBlur", {"rounding": rounding}),
         (NOTIMEBLUR, {"rounding": rounding}), **QUARTERS)
    for rounding in ("floor", "ceil", "none")
]

PARAM_EXCLUDED = ("one param in common (rounding; the reference's \"use "
                  "single frame\" has no OFX equivalent)")
