"""The compatibility cases of Dissolve (net.sf.openfx.DissolvePlugin)."""

from cases.common import MASKED, case, ofx_id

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
    # a mask outside [0, 1] (#557): the mask (after Invert Mask) is clamped
    # to [0, 1] before it multiplies Which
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
