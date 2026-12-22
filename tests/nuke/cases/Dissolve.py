"""The compatibility cases of Dissolve (net.sf.openfx.DissolvePlugin)."""

from cases.common import MASKED, case, ofx_id, twin

CASES = []

CASES += [
    case("Dissolve 0.3", ("Dissolve", {"which": .3}),
         (ofx_id("DissolvePlugin"), {"which": .3}),
         nuke_inputs=["Ba", "Aa"], clips={"0": "Ba", "1": "Aa"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 0.6 with a mask", ("Dissolve", dict(MASKED, which=.6)),
         (ofx_id("DissolvePlugin"), {"which": .6}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"0": "Ba", "1": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    # a mask outside [0, 1] (#557): see KNOWN
    case("Dissolve 0.6, mask -0.5 to 1.5",
         ("Dissolve", dict(MASKED, which=.6)),
         (ofx_id("DissolvePlugin"), {"which": .6}),
         nuke_inputs=["Ba", "Aa", "mask_beyond"],
         clips={"0": "Ba", "1": "Aa", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 0.6, inverted mask -0.5 to 1.5",
         ("Dissolve", dict(MASKED, which=.6, invert_mask=True)),
         (ofx_id("DissolvePlugin"), {"which": .6, "maskInvert": 1}),
         nuke_inputs=["Ba", "Aa", "mask_beyond"],
         clips={"0": "Ba", "1": "Aa", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 0.6 fringe on a mask",
         ("Dissolve", dict(MASKED, which=.6, fringe=True)),
         (ofx_id("DissolvePlugin"), {"which": .6, "maskFringe": 1}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"0": "Ba", "1": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    # the channels that are not dissolved are input 0's (#271)
    case("Dissolve 0.6, channels rgb",
         ("Dissolve", {"which": .6, "channels": "rgb"}),
         (ofx_id("DissolvePlugin"), {"which": .6,
                                     "NatronOfxParamProcessA": 0}),
         nuke_inputs=["Ba", "Aa"], clips={"0": "Ba", "1": "Aa"},
         channels="rgba", tolerance=1e-5),
    case("Dissolve 1, channels rgb",
         ("Dissolve", {"which": 1., "channels": "rgb"}),
         (ofx_id("DissolvePlugin"), {"which": 1.,
                                     "NatronOfxParamProcessA": 0}),
         nuke_inputs=["Ba", "Aa"], clips={"0": "Ba", "1": "Aa"},
         channels="rgba", tolerance=1e-5),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    557: [
        # A mask outside [0, 1]: the reference clamps the mask (after
        # Invert Mask) to [0, 1], then dissolves by Which (a weight of 0.6
        # where the mask is 1.5: 1.3875 at x=31, y=0, red); ours clamps the
        # mask times Which (0.9 there: 2.55). The 256 of the 1024 pixels
        # where the mask is past 1 differ, by up to 1.16; below 0 both give
        # input 0.
        ("Dissolve 0.6, mask -0.5 to 1.5", twin(259, 1.2)),
        # The same with Invert Mask (the reference clamps the inverted
        # mask): the 256 pixels where the inverted mask is past 1 (x < 8)
        # differ, by up to 1.16 (x=0, y=31, red: the reference 0.6125,
        # ours -0.55).
        ("Dissolve 0.6, inverted mask -0.5 to 1.5", twin(259, 1.2))],
}
