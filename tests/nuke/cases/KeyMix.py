"""The compatibility cases of KeyMix (net.sf.openfx.KeyMix)."""

from cases.common import case, ofx_id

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

# Parameter order (test_param_order.py).
PARAM_NAMES = {"maskInvert": "invertMask"}
