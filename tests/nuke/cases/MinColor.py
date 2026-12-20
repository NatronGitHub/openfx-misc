"""The compatibility cases of MinColor (net.sf.openfx.MinColor).

Measured black-box: the output is the input plus delta (pixeldelta) on the
modify channels (all by default, alpha included), where direction allows it:
Up only for a positive delta, Down only for a negative one, Both always
(delta 0.1 on (x, 0.3, x / 63, 1) adds 0.1 to every channel; -0.1 with Up
changes nothing). Executing the node (its Find Pixel Delta button runs the
same over a frame range, with a dialog) sets a key of delta at the frame:
target minus the smallest value of the search channels (rgb by default) over
the image: 0.095 - 0.2 = -0.105 for R from 0.2, G from 0.3, B 0.5 and an
alpha of 0.1 that is not searched. Ours is a push button, Find Pixel Delta,
that does it at the current frame (and Find Pixel Delta (Sequence) at every
frame of the input).
"""

from cases.common import case, ofx_id

CASES = []

MINCOLOR = ofx_id("MinColor")

# Find Pixel Delta at frame 0 in the reference (the node is executable)
_FIND = "nuke.execute(n, 0, 0)"

CASES += [
    case("MinColor defaults", ("MinColor", {}), (MINCOLOR, {}), input="Aa",
         channels="rgba"),
    case("MinColor delta 0.1", ("MinColor", {"pixeldelta": .1}),
         (MINCOLOR, {"pixelDelta": .1}), input="ramp", channels="rgba"),
    case("MinColor delta -0.1, up", ("MinColor", {"pixeldelta": -.1}),
         (MINCOLOR, {"pixelDelta": -.1}), input="ramp", channels="rgba"),
    case("MinColor delta -0.1, down, modify rgb",
         ("MinColor", {"pixeldelta": -.1, "adjdir": 1, "modify": "rgb"}),
         (MINCOLOR, {"pixelDelta": -.1, "direction": 1,
                     "NatronOfxParamProcessA": 0}),
         input="ramp", channels="rgba"),
    case("MinColor delta -0.1, both", ("MinColor", {"pixeldelta": -.1,
                                                    "adjdir": 2}),
         (MINCOLOR, {"pixelDelta": -.1, "direction": 2}), input="Aa",
         channels="rgba"),
    case("MinColor find pixel delta", ("MinColor", {}),
         (MINCOLOR, {"findPixelDelta": None}), input="ramp", channels="rgba",
         nuke_post=_FIND),
    case("MinColor find pixel delta, target 0.5, search alpha",
         ("MinColor", {"target": .5, "channels": "alpha", "adjdir": 2}),
         (MINCOLOR, {"target": .5, "direction": 2, "searchR": 0,
                     "searchG": 0, "searchB": 0, "searchA": 1,
                     "findPixelDelta": None}),
         input="Aa", channels="rgba", nuke_post=_FIND),
]

# Parameter order (test_param_order.py): the reference's channels are the
# searched channels, modify the modified ones (our channel selector).
PARAM_NAMES = dict(
    {"search" + _c: "channels" for _c in "RGBA"},
    **{"NatronOfxParamProcess" + _c: "modify" for _c in "RGBA"},
    direction="adjdir")
