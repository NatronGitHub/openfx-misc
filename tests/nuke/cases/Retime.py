"""The compatibility cases of Retime (net.sf.openfx.Retime)."""

from cases.common import DOCUMENTED, Script, TIME, case, ofx_id, retime_post

CASES = []


def timewarp_case(name, lookup, filter_="box", length=None, frames=(0, 3),
                  ofx_extra=None):
    """Retime with Timing: Input frame against the reference's TimeWarp.

    Args:
        name: the case name, after "TimeWarp lookup ".
        lookup: the lookup, or (value at frame 0, value at frame 6) for an
            animated one (linear keys on both sides).
        filter_: the TimeWarp filter (none, nearest or box).
        length: the TimeWarp length (Retime's Shutter), None for the default.
        frames: the compared frames.
        ofx_extra: more Retime params.

    Returns:
        The case.
    """
    nuke = {"filter": filter_}
    # Input frame is set before Timing: setting Timing to Input frame keys
    # an Input frame that was never set (see menu_timewarp_post).
    ofx = {}
    if isinstance(lookup, tuple):
        nuke["lookup"] = Script("{curve L x0 %r x6 %r}" % lookup)
        ofx["lookup@0"], ofx["lookup@6"] = lookup
    else:
        nuke["lookup"] = lookup
        ofx["lookup"] = lookup
    ofx.update({"timing": "Input frame", "filter": filter_.capitalize()})
    if length is not None:
        nuke["length"] = length
        ofx["shutter"] = length
    ofx.update(ofx_extra or {})
    return case("TimeWarp lookup " + name, ("TimeWarp", nuke),
                (ofx_id("Retime"), ofx), frames=list(frames), **TIME)


def menu_timewarp_post(knobs=None, post=None):
    """A "nuke_post" that makes n the node of the reference's Time menu.

    The menu's TimeWarp entry runs a helper that creates a TimeWarp after
    the selected node and keys its lookup to the identity over that node's
    frame range (the project's if it has a single frame): here the input,
    "frame", frames 0 to 25. The node of the case (n) is replaced by it.

    Args:
        knobs: the knobs set after the helper, e.g. the filter.
        post: more Python lines, run after that (e.g. retime_post).

    Returns:
        The Python lines, for `nuke -t`.
    """
    lines = [
        "from nukescripts.toolbars import create_time_warp",
        "_src = n.input(0)",
        "nuke.delete(n)",
        # (no nuke.allNodes(): a Non-Commercial session allows only 10
        # node objects)
        "nuke.selectAll()",
        "nuke.invertSelection()",
        "_src.setSelected(True)",
        "create_time_warp()",
        "n = nuke.selectedNode()",
        "assert n.Class() == 'TimeWarp' and n.input(0) is _src",
        "_keys = [(k.x, k.y) for k in n['lookup'].animation(0).keys()]",
        "assert _keys == [(0., 0.), (25., 25.)], _keys",
    ]
    lines += ["n[%r].setValue(%r)" % item for item in (knobs or {}).items()]
    if post:
        lines.append(post)
    return "\n".join(lines)


def menu_timewarp_case(name, filter_=None, frames=(0, 3, 12, 25),
                       **kwargs):
    """Retime, Timing set to Input frame, against the menu's TimeWarp.

    Args:
        name: the case name, after "TimeWarp (menu) ".
        filter_: the filter (none, nearest or box), None for the default.
        frames: the compared frames.
        **kwargs: more case keys (e.g. a "nuke_post" for menu_timewarp_post
            and "ofx_times").

    Returns:
        The case.
    """
    knobs, ofx = {}, {"timing": "Input frame"}
    if filter_ is not None:
        knobs["filter"] = filter_
        ofx["filter"] = filter_.capitalize()
    post = kwargs.pop("post", None)
    return case("TimeWarp (menu) " + name, ("TimeWarp", {}),
                (ofx_id("Retime"), ofx),
                nuke_post=menu_timewarp_post(knobs, post),
                frames=list(frames), **dict(TIME, **kwargs))


CASES += [
    case("Retime speed 0.5, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "filter": "none"}),
         (ofx_id("Retime"), {"speed": .5, "filter": "None"}),
         frames=[0, 1, 3, 7, 10], **TIME),
    case("Retime speed 0.5, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": .5, "filter": "Nearest"}),
         frames=[0, 1, 3, 7, 10], **TIME),
    case("Retime speed 2, default filters (box vs linear)",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2.}),
         (ofx_id("Retime"), {"speed": 2.}),
         frames=[0, 1, 3, 7, 10], **TIME),
    # Box averages the input frames from the output time to Shutter frames
    # after it, mapped to the input (input frame n covers n to n+1);
    # Nearest takes the frame at the middle of that interval.
    case("Retime speed 0.5, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5}),
         (ofx_id("Retime"), {"speed": .5}),
         frames=[0, 1, 2, 3, 7, 10], **TIME),
    case("Retime speed 0.4, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .4}),
         (ofx_id("Retime"), {"speed": .4}),
         frames=[0, 2, 3, 7, 12], **TIME),
    case("Retime speed 1.5, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1.5}),
         (ofx_id("Retime"), {"speed": 1.5}),
         frames=[0, 2, 3, 9, 10], **TIME),
    # frame 8 covers input frames 24 to 26: frame 26 is after the input,
    # and After Hold reads frame 25 instead
    case("Retime speed 3, box, last frames",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 3.}),
         (ofx_id("Retime"), {"speed": 3.}),
         frames=[0, 2, 7, 8], **TIME),
    case("Retime speed 2, shutter 2",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "shutter": 2.}),
         (ofx_id("Retime"), {"speed": 2., "shutter": 2.}),
         frames=[0, 2, 5, 12], **TIME),
    case("Retime speed 2, shutter 0.5",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "shutter": .5}),
         (ofx_id("Retime"), {"speed": 2., "shutter": .5}),
         frames=[0, 2, 5], **TIME),
    case("Retime speed 0.5, shutter 2",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "shutter": 2.}),
         (ofx_id("Retime"), {"speed": .5, "shutter": 2.}),
         frames=[2, 3, 4, 9], **TIME),
    # A negative shutter: the interval goes back from the output time (at
    # frame 0, before the input range: Before, Hold on both sides).
    case("Retime speed 2, shutter -1",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "shutter": -1.}),
         (ofx_id("Retime"), {"speed": 2., "shutter": -1.}),
         frames=[0, 2, 3, 5], **TIME),
    case("Retime speed 1, shutter -1, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": -1., "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 1., "shutter": -1., "filter": "Nearest"}),
         frames=[0, 2, 3, 5], **TIME),
    # Long shutters: every frame of the interval is averaged (past the last
    # input frame, Hold).
    case("Retime speed 1, shutter 100",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": 100.}),
         (ofx_id("Retime"), {"speed": 1., "shutter": 100.}),
         frames=[0, 3, 5, 20], **TIME),
    case("Retime speed 1, shutter 200",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": 200.}),
         (ofx_id("Retime"), {"speed": 1., "shutter": 200.}),
         frames=[0, 3, 5, 20], **TIME),
    case("Retime speed 1, shutter -100",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "shutter": -100.}),
         (ofx_id("Retime"), {"speed": 1., "shutter": -100.}),
         frames=[0, 3, 5, 20], **TIME),
    # Timing: Input frame: the Input frame parameter (lookup) is the input
    # frame shown, as the reference's TimeWarp lookup (see timewarp_case).
    timewarp_case("7", 7.),
    timewarp_case("7.5, box", 7.5),
    timewarp_case("7.25, length 2, box", 7.25, length=2.),
    timewarp_case("7.75, nearest", 7.75, "nearest"),
    timewarp_case("7.75, none", 7.75, "none"),
    # Nearest takes the frame that contains the middle of the interval:
    # lookup 7.25, middle 7.75, frame 7 (a rounding would give 8).
    timewarp_case("7.25, nearest", 7.25, "nearest"),
    # Lengths 0 (an empty interval: the frame at the lookup), 0.5 and 3.5.
    timewarp_case("7.25, length 0, box", 7.25, length=0.),
    timewarp_case("7.25, length 0, nearest", 7.25, "nearest", length=0.),
    # A negative length goes back from the lookup: 6.25 to 7.25 (Box 6.25),
    # middle 6.75 (Nearest 6).
    timewarp_case("7.25, length -1, box", 7.25, length=-1.),
    timewarp_case("7.25, length -1, nearest", 7.25, "nearest", length=-1.),
    # Long lengths: the whole interval is averaged.
    timewarp_case("7.25, length 100, box", 7.25, length=100.),
    timewarp_case("7.25, length 200, box", 7.25, length=200.),
    timewarp_case("7.25, length -100, box", 7.25, length=-100.),
    timewarp_case("7.25, length 0.5, box", 7.25, length=.5),
    timewarp_case("7.25, length 3.5, box", 7.25, length=3.5),
    # The menu's TimeWarp (its lookup keyed to the identity over the input,
    # frames 0 to 25), and Retime with Timing set to Input frame (keyed the
    # same way): the input plays as it is, through the default filter, Box,
    # with a length (Shutter) of 1, and through Nearest and None.
    menu_timewarp_case("defaults, Retime Timing: Input frame"),
    menu_timewarp_case("filter nearest", "nearest"),
    menu_timewarp_case("filter none", "none"),
    # At fractional times (a Retime downstream, filter none, samples the node
    # at frame * speed): 10.25 to 10.75; Box averages 10.25 to 11.25.
    menu_timewarp_case("at fractional times", frames=(41, 42, 43),
                       ofx_times=[10.25, 10.5, 10.75],
                       post=retime_post(.25)),
    menu_timewarp_case("at fractional times, filter nearest", "nearest",
                       frames=(41, 42, 43), ofx_times=[10.25, 10.5, 10.75],
                       post=retime_post(.25)),
    menu_timewarp_case("at fractional times, filter none", "none",
                       frames=(41, 42, 43), ofx_times=[10.25, 10.5, 10.75],
                       post=retime_post(.25)),
    # Before the first and after the last key (DOCUMENTED below).
    menu_timewarp_case("outside the input range", frames=(-3, 30)),
    # An animated lookup (linear keys at frames 0 and 6): the source interval
    # goes from the lookup to Shutter input frames after it, not to the lookup
    # at the output time + Shutter (Speed's rule): the slopes 0.25, 0.5, 2 and
    # 3 tell them apart; decreasing curves too.
    timewarp_case("curve 3 to 9, box", (3., 9.), frames=[0, 2, 5]),
    timewarp_case("curve 3 to 6, box", (3., 6.), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 6, length 2, box", (3., 6.), length=2.,
                  frames=[1, 2, 5]),
    timewarp_case("curve 3 to 15, nearest", (3., 15.), "nearest",
                  frames=[1, 2, 5]),
    timewarp_case("curve 3 to 15, box", (3., 15.), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 21, box", (3., 21.), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 4.5, box", (3., 4.5), frames=[1, 2, 5]),
    timewarp_case("curve 3 to 4.5, nearest", (3., 4.5), "nearest",
                  frames=[1, 2, 5]),
    timewarp_case("curve 9 to 3, box", (9., 3.), frames=[0, 1, 2, 5]),
    timewarp_case("curve 9 to 3, none", (9., 3.), "none",
                  frames=[0, 1, 2, 5]),
    timewarp_case("curve 9.5 to 3.5, box", (9.5, 3.5), frames=[0, 1, 2, 5]),
    # Outside the input frame range (0 to 25), the lookup reaches the input as
    # it is (no Before/After hold); 24.5 is inside it.
    timewarp_case("-2.5, box", -2.5),
    timewarp_case("-0.5, box", -.5),
    timewarp_case("-3, nearest", -3., "nearest"),
    timewarp_case("-3, none", -3., "none"),
    timewarp_case("24.5, box", 24.5),
    timewarp_case("25.5, box", 25.5),
    timewarp_case("40.5, box", 40.5),
    # Speed and Reverse input are not used.
    timewarp_case("7.25, Retime speed 2, reverse", 7.25,
                  ofx_extra={"speed": 2., "reverseInput": 1}),
    case("Retime speed 2, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 2., "filter": "Nearest"}),
         frames=[0, 2, 3, 12], **TIME),
    case("Retime speed 1.5, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1.5, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 1.5, "filter": "Nearest"}),
         frames=[2, 3, 4, 5], **TIME),
    case("Retime speed 0.4, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .4, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": .4, "filter": "Nearest"}),
         frames=[2, 3, 4, 7, 9], **TIME),
    # Reverse input: the input reversed as whole frames (output time 0 is
    # the end of input frame 25); None reads the start of the reversed
    # interval of the output frame, Box and Nearest cover it.
    case("Retime speed 0.5, reverse, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "reverse": True, "filter": "none"}),
         (ofx_id("Retime"), {"speed": .5, "reverseInput": 1,
                             "filter": "None"}),
         frames=[0, 1, 2, 3, 40, 41, 42], **TIME),
    case("Retime speed 1, reverse, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "reverse": True, "filter": "none"}),
         (ofx_id("Retime"), {"speed": 1., "reverseInput": 1,
                             "filter": "None"}),
         frames=[0, 1, 24, 25, 26], **TIME),
    case("Retime speed 2, reverse, filter none",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "reverse": True, "filter": "none"}),
         (ofx_id("Retime"), {"speed": 2., "reverseInput": 1,
                             "filter": "None"}),
         frames=[0, 1, 11, 12, 13], **TIME),
    case("Retime speed 0.5, reverse, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "reverse": True}),
         (ofx_id("Retime"), {"speed": .5, "reverseInput": 1}),
         frames=[0, 1, 2, 3, 41, 42], **TIME),
    case("Retime speed 1, reverse, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 1., "reverse": True}),
         (ofx_id("Retime"), {"speed": 1., "reverseInput": 1}),
         frames=[0, 1, 24, 25, 26], **TIME),
    case("Retime speed 2, reverse, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "reverse": True}),
         (ofx_id("Retime"), {"speed": 2., "reverseInput": 1}),
         frames=[0, 1, 2, 12, 13], **TIME),
    case("Retime speed 0.5, reverse, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": .5, "reverse": True, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": .5, "reverseInput": 1,
                             "filter": "Nearest"}),
         frames=[0, 1, 2, 3, 41, 42], **TIME),
    case("Retime speed 2, reverse, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "reverse": True, "filter": "nearest"}),
         (ofx_id("Retime"), {"speed": 2., "reverseInput": 1,
                             "filter": "Nearest"}),
         frames=[0, 1, 12, 13], **TIME),
    # a negative speed plays backwards from the first frame: Before Hold
    case("Retime speed -1, box",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": -1.}),
         (ofx_id("Retime"), {"speed": -1.}),
         frames=[0, 2, 5], **TIME),
    case("Retime speed 2, shutter 2, filter nearest",
         ("Retime", {"input.first": 0, "input.last": 25, "output.first": 0,
                     "speed": 2., "filter": "nearest", "shutter": 2.}),
         (ofx_id("Retime"), {"speed": 2., "filter": "Nearest",
                             "shutter": 2.}),
         frames=[2, 5, 9], **TIME),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Retime, Timing set to Input frame, against the menu's TimeWarp,
        # before the first and after the last frame of the input (0 to 25):
        # the reference's lookup, keyed (0, 0) and (25, 25) by the menu's
        # helper, extrapolates the identity (lookup(-3) = -3, lookup(30) =
        # 30), and its output shows input frames -3 and 30 (red -3 and 30:
        # the input, a Constant whose colour is the frame, gives them).
        # Retime keys Input frame the same way, but OFX has no API for the
        # extrapolation of a parameter's keys: hostDemo and Natron hold the
        # first and last keys, so Retime shows frames 0 and 25 there. The
        # whole image differs: the source frame differs, so every pixel that
        # changes with time does: all 2048 compared pixels (two frames), by 3
        # at -3 and 5 at 30. The twin compares ours at -3 and 30 with the
        # reference at 0 and 25 (frames 0 and 25, ofx_times -3 and 30), at
        # the standard tolerance: it checks that ours holds the end keys.
        # With an input that holds its first and last frames outside its
        # range (e.g. a Read, Before and After Hold), the two show the same
        # frames.
        ("TimeWarp (menu) outside the input range",
         {"frames": [0, 25], "ofx_times": [-3, 30]})],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"reverseInput": "reverse"}
