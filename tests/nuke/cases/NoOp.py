"""The compatibility cases of NoOp (net.sf.openfx.NoOpPlugin)."""

from cases.common import SELF_TEST_IMAGES, case, ofx_id

CASES = []

# Self-tests: Nuke's Expression and the PFM files give the same pixels.
for _name, _image in sorted(SELF_TEST_IMAGES.items()):
    if "py" in _image:
        CASES.append(case(
            "noop " + _name, ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
            input=_name, channels="rgba", tolerance=1e-6))

CASES += [
    case("noop frame", ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
         input="frame", frames=[0, 3, 7], channels="rgba", tolerance=1e-6),
    case("noop views", ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
         input="views", views=["left", "right"], frames=[0, 4],
         channels="rgba", tolerance=1e-6),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's NoOp has no knobs"
