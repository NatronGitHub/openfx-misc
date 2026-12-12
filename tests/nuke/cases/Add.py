"""The compatibility cases of Add (net.sf.openfx.AddPlugin)."""

from cases.common import (DOCUMENTED, HEIGHT, MASKED, WIDTH, case, ofx_id,
    rgba, value_twin)

CASES = []

CASES += [
    case("Add defaults", ("Add", {}), (ofx_id("AddPlugin"), {}),
         input="Aa", channels="rgba"),
    case("Add 0.5", ("Add", {"value": 0.5}),
         (ofx_id("AddPlugin"), {"value": rgba(.5)}), input="ramp"),
    case("Add 0.1, alpha (all channels)", ("Add", {"value": .1}),
         (ofx_id("AddPlugin"), {"value": rgba(.1)}), input="Aa",
         channels="a"),
    case("Add 0.1 alpha processed", ("Add", {"value": .1}),
         (ofx_id("AddPlugin"), {"value": rgba(.1),
                                "NatronOfxParamProcessA": 1}),
         input="Aa", channels="rgba"),
    case("Add 0.2 premultiplied input, (Un)premult off",
         ("Add", {"value": .2}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 0}),
         input="premult"),
    case("Add 0.2 unpremult by alpha", ("Add", {"value": .2,
                                                "unpremult": "rgba.alpha"}),
         (ofx_id("AddPlugin"), {"value": rgba(.2), "premult": 1}),
         input="premult", region=(0, 1, WIDTH, HEIGHT)),
    case("Add 0.3 masked, mix 0.5",
         ("Add", dict(MASKED, value=.3, mix=.5)),
         (ofx_id("AddPlugin"), {"value": rgba(.3), "mix": .5}),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"}),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Add and Gamma: a different default by design (maintainer's
        # decision, 2026-12-11). The reference host's rule: both process R,
        # G, B and A by default, so Add 0.1 adds 0.1 to alpha and Gamma 0.5
        # applies to alpha. Ours leave alpha unchanged by default: on a
        # premultiplied image, scaling all four channels together (Multiply)
        # is a fade, but adding to alpha or bending it with a gamma changes
        # the coverage, which is rarely what compositing wants. Process A
        # does it ("Add 0.1 alpha processed", "Gamma 0.5, alpha processed"
        # pass). Add: all 1024 compared pixels differ, by 0.1 on alphas from
        # -0.5 to 1.54, so its twin bounds the value only.
        # Gamma: 704 of the 1024 differ, every one whose alpha the gamma
        # changes; the other 320 have an alpha of 1 or of 0 or less, which
        # both leave unchanged.
        ("Add 0.1, alpha (all channels)", value_twin(0.11))],
}
