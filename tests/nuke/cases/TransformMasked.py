"""The compatibility cases of TransformMasked (net.sf.openfx.TransformMaskedPlugin)."""

from cases.common import CENTRE, INNER, MASKED, ROWS, case, cx, ofx_id

CASES = []

CASES += [
    # the centre is the image's, as in "Transform defaults"
    case("TransformMasked translate 3,-2 with a mask",
         ("TransformMasked", dict(MASKED, translate=[3, -2],
                                  filter="impulse", center=CENTRE["nuke"])),
         (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                            "filter": "Impulse",
                                            "center": CENTRE["ofx"]}),
         nuke_inputs=["checker", "mask"],
         clips={"Source": "checker", "Mask": "mask"}, channels="rgba"),
    # the range probes (test_param_ranges.py) render this case: the ramp is
    # not symmetric, so that a half turn changes it, and Mix and the mask
    # matter
    case("TransformMasked rotate 30 with a mask, ramp",
         ("TransformMasked", dict(MASKED, rotate=30, center=CENTRE["nuke"])),
         (ofx_id("TransformMaskedPlugin"), dict(ROWS, rotate=30,
                                                center=CENTRE["ofx"])),
         nuke_inputs=["ramp", "mask"],
         clips={"Source": "ramp", "Mask": "mask"}, region=INNER,
         channels="rgba", tolerance=1e-3),
    case("TransformMasked translate 3,-2 fringe on a mask",
         ("TransformMasked", dict(MASKED, translate=[3, -2],
                                  filter="impulse", fringe=True)),
         (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                            "filter": "Impulse",
                                            "maskFringe": 1}),
         nuke_inputs=["checker", "mask"],
         clips={"Source": "checker", "Mask": "mask"}, channels="rgba"),
    # version 2 scales down with Exact by default, as Transform 2
    case("TransformMasked scale 0.5 with a mask (minification)",
         ("TransformMasked", dict(MASKED, scale=.5, center=CENTRE["nuke"])),
         (ofx_id("TransformMaskedPlugin"), {"scale": [.5, .5],
                                            "center": CENTRE["ofx"]}),
         nuke_inputs=["checker", "mask"],
         clips={"Source": "checker", "Mask": "mask"}, region=(9, 9, 23, 23),
         channels="rgba", tolerance=1e-3),
]

# Version 2 weights the transformed image by mask x Mix clamped to [0, 1], at
# every Mix (#573): a mask from -1 to 3 transforms nothing where mask x Mix
# is 0 or less, and fully where it is 1 or more.
for _mix in (1, .5, 1.5):
    CASES.append(case(
        "TransformMasked translate 3,-2 on a mask -1 to 3, mix %g" % _mix,
        ("TransformMasked", dict(MASKED, translate=[3, -2], filter="impulse",
                                 mix=_mix)),
        (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                           "filter": "Impulse",
                                           "mix": _mix}),
        nuke_inputs=["checker", "mask_wide"],
        clips={"Source": "checker", "Mask": "mask_wide"}, channels="rgba"))

CASES += [
    # the channels that are not transformed are the source's (#271)
    case("TransformMasked translate 3,-2, channels rgb",
         ("TransformMasked", {"translate": [3, -2], "filter": "impulse",
                              "channels": "rgb"}),
         (ofx_id("TransformMaskedPlugin"), {"translate": [cx(3), -2],
                                            "filter": "Impulse",
                                            "NatronOfxParamProcessA": 0}),
         input="ramp", clips={"Source": "ramp", "Mask": "white"},
         channels="rgba"),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"invert": "invert_matrix"}
