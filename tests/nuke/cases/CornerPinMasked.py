"""The compatibility cases of CornerPinMasked
(net.sf.openfx.CornerPinMaskedPlugin); its Clamp cases are in CornerPin.py."""

from cases.CornerPin import PARAM_NAMES, ofx_pins, pins_translated
from cases.common import MASKED, case, ofx_id

CASES = []

# CornerPinMasked 2 weights the transformed image by mask x Mix clamped to
# [0, 1], at every Mix, as TransformMasked 2 (#573, #671): a mask from -1 to
# 3 transforms nothing where mask x Mix is 0 or less, and fully where it is 1
# or more. The reference's CornerPin2D has no mask or Mix, so the reference
# is its masked Transform translated by 3,-2 (the TransformMasked cases):
# with Impulse, the pins translated by 3,-2 give the same geometry, and the
# cases compare the mask weight alone.
_TO = pins_translated(3, -2)
for _mix in (1, .5, 1.5):
    CASES.append(case(
        "CornerPinMasked pins translated 3,-2 on a mask -1 to 3, mix %g"
        % _mix,
        ("TransformMasked", dict(MASKED, translate=[3, -2], filter="impulse",
                                 mix=_mix)),
        (ofx_id("CornerPinMaskedPlugin"), dict(filter="Impulse", mix=_mix,
                                               **ofx_pins(_TO))),
        nuke_inputs=["checker", "mask_wide"],
        clips={"Source": "checker", "Mask": "mask_wide"}, channels="rgba"))

# Parameter order (test_param_order.py): the same names as CornerPin's.
PARAM_NAMES = dict(PARAM_NAMES)
