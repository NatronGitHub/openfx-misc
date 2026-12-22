"""The compatibility cases of KeyMix (net.sf.openfx.KeyMix)."""

from cases.common import DOCUMENTED, case, ofx_id, twin

CASES = []

CASES += [
    case("Keymix defaults (constants)", ("Keymix", {}),
         (ofx_id("KeyMix"), {}),
         nuke_inputs=["keymix_B", "keymix_A", "half_mask"],
         clips={"Source": "keymix_B", "A": "keymix_A", "Mask": "half_mask"},
         channels="rgba", tolerance=1e-5),
    case("Keymix defaults (ramps)", ("Keymix", {}), (ofx_id("KeyMix"), {}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"Source": "Ba", "A": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    # the weight mask x Mix is clamped to [0, 1] (#557): B where the mask is
    # 0 or less, A where it is 1 or more
    case("Keymix mask -0.5 to 1.5", ("Keymix", {}), (ofx_id("KeyMix"), {}),
         nuke_inputs=["Ba", "Aa", "mask_beyond"],
         clips={"Source": "Ba", "A": "Aa", "Mask": "mask_beyond"},
         channels="rgba", tolerance=1e-5),
    case("Keymix invert mask, mix 0.7",
         ("Keymix", {"invertMask": True, "mix": .7}),
         (ofx_id("KeyMix"), {"maskInvert": 1, "mix": .7}),
         nuke_inputs=["Ba", "Aa", "mask"],
         clips={"Source": "Ba", "A": "Aa", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    # An Alpha A (#627): its colours are 0, whatever the host's conversion
    # of Alpha to RGBA (hostDemo's copies the alpha into them).
    case("Keymix Alpha A", ("Keymix", {}), (ofx_id("KeyMix"), {}),
         nuke_inputs=["Ba01", "Aa01_alpha", "mask"],
         clips={"Source": "Ba01", "A": "Aa01_alpha", "Mask": "mask"},
         channels="rgba", tolerance=1e-5),
    # An Alpha B, in the general context (in the filter context, B is the
    # Source, whose components the Output has).
    case("Keymix Alpha B", ("Keymix", {}), (ofx_id("KeyMix"), {}),
         nuke_inputs=["Ba01_alpha", "Aa01", "mask"],
         clips={"B": "Ba01_alpha", "A": "Aa01", "Mask": "mask"},
         context="general", channels="rgba", tolerance=1e-5),
]

# An RGB A or B (#745): its alpha is 1 here (an opaque image), 0 in the
# reference (DOCUMENTED, see KNOWN). The colours and the alpha are separate
# cases; an RGB B in the filter context has only its colours compared: B is
# the Source there, whose components (RGB, no alpha) the Output has.
for _ctx, _bclip in (("filter", "Source"), ("general", "B")):
    for _side, _inputs in (("A", ["Ba01", "A_rgb"]), ("B", ["B_rgb", "Aa01"])):
        for _suffix, _channels in (("", "rgb"), (", alpha", "a")):
            if _side == "B" and _ctx == "filter" and _channels == "a":
                continue
            CASES.append(case(
                "Keymix RGB %s, %s%s" % (_side, _ctx, _suffix),
                ("Keymix", {}), (ofx_id("KeyMix"), {}),
                nuke_inputs=_inputs + ["mask"],
                clips={_bclip: _inputs[0], "A": _inputs[1], "Mask": "mask"},
                context=_ctx, channels=_channels, tolerance=1e-5))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
# An RGB input has an alpha of 1 here, as an OFX host makes an RGB image
# opaque (kOfxImageOpaque), where the reference gives it 0 (maintainer's
# decision, 2026-12-18, #745: an RGB input keeps alpha 1). The colours are
# the same.
KNOWN = {
    DOCUMENTED: [
        # an RGB A: the alpha is m + b (1 - m) here (m the mask), b (1 - m)
        # in the reference: 736 of 1024 pixels (where the mask is above 0),
        # by up to 1
        ("Keymix RGB A, filter, alpha", twin(744, 1.1)),
        ("Keymix RGB A, general, alpha", twin(744, 1.1)),
        # an RGB B: the alpha is a m + 1 - m here, a m in the reference: 768
        # of 1024 pixels (where the mask is under 1), by up to 1
        ("Keymix RGB B, general, alpha", twin(776, 1.1))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {"maskInvert": "invertMask"}
