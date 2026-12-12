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
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"maskInvert": "invertMask"}
