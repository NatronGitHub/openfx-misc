"""The compatibility cases of Anaglyph (net.sf.openfx.anaglyphPlugin)."""

from cases.common import Script, VIEWS, VIEWS3, case, ofx_id, sized

CASES = []

# Anaglyph uses the reference's Rec. 709 luminance weights (0.2125, 0.7154,
# 0.0721); with BT.709's (0.2126, 0.7152, 0.0722), the outputs differ by up
# to 4e-4, which this tolerance catches.
ANAGLYPH_TOLERANCE = 1e-4

CASES += [
    case("Anaglyph defaults", ("Anaglyph", {}),
         (ofx_id("anaglyphPlugin"), {}),
         **dict(VIEWS, views=["left"], tolerance=ANAGLYPH_TOLERANCE)),
    case("Anaglyph amount of colour 0.5", ("Anaglyph", {"amtcolour": .5}),
         (ofx_id("anaglyphPlugin"), {"amtcolor": .5}),
         **dict(VIEWS, views=["left"], tolerance=ANAGLYPH_TOLERANCE)),
    case("Anaglyph swap", ("Anaglyph", {"swap": True}),
         (ofx_id("anaglyphPlugin"), {"swap": 1}),
         **dict(VIEWS, views=["left"], tolerance=ANAGLYPH_TOLERANCE)),
    case("Anaglyph horizontal offset 6", ("Anaglyph", {"offset": 6}),
         (ofx_id("anaglyphPlugin"), {"offset": 6}),
         **dict(VIEWS, views=["left"], tolerance=ANAGLYPH_TOLERANCE)),
    # The views (#311), set by view index on our side (0 is left, 1 right):
    # the right view for the left eye, the left view for the right eye, or
    # the same view twice.
    case("Anaglyph views right left",
         ("Anaglyph", {"views": Script("right left")}),
         (ofx_id("anaglyphPlugin"), {"views": [1, 0]}),
         **dict(VIEWS, views=["left"], tolerance=ANAGLYPH_TOLERANCE)),
    case("Anaglyph views right right",
         ("Anaglyph", {"views": Script("right right")}),
         (ofx_id("anaglyphPlugin"), {"views": [1, 1]}),
         **dict(VIEWS, views=["left"], tolerance=ANAGLYPH_TOLERANCE)),
]

CASES += [
    case("Anaglyph 3 views, defaults", ("Anaglyph", {}),
         (ofx_id("anaglyphPlugin"), {}),
         **dict(VIEWS3, views=["left"], tolerance=1e-3)),
    case("Anaglyph 3 views, center right",
         ("Anaglyph", {"views": Script("center right")}),
         (ofx_id("anaglyphPlugin"), {"views": [2, 1]}),
         **dict(VIEWS3, views=["left"], tolerance=1e-3)),
]

CASES +=     sized("Anaglyph sizes, center right",
           ("Anaglyph", {"views": Script("center right")}),
           (ofx_id("anaglyphPlugin"), {"views": [2, 1]}), (0, 0, 15, 16),
           views=["left"], tolerance=1e-3) +       sized("Anaglyph sizes, left right",
             ("Anaglyph", {"views": Script("left right")}),
             (ofx_id("anaglyphPlugin"), {"views": [0, 1]}), (0, 0, 30, 24),
             views=["left"], tolerance=1e-3)

# Parameter order (test_param_order.py).
PARAM_NAMES = {"amtcolor": "amtcolour"}
