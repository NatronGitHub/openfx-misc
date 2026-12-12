"""The compatibility cases of MixViews (net.sf.openfx.mixViewsPlugin)."""

from cases.common import Script, VIEWS, VIEWS3, case, ofx_id, sized

CASES = []

CASES += [
    case("MixViews 0.3", ("MixViews", {"mix": .3}),
         (ofx_id("mixViewsPlugin"), {"mix": .3}), **VIEWS),
    case("MixViews views right left 0.3",
         ("MixViews", {"views": Script("right left"), "mix": .3}),
         (ofx_id("mixViewsPlugin"), {"views": [1, 0], "mix": .3}),
         **VIEWS),
    case("MixViews views left left 0.7",
         ("MixViews", {"views": Script("left left"), "mix": .7}),
         (ofx_id("mixViewsPlugin"), {"views": [0, 0], "mix": .7}),
         **VIEWS),
]

CASES += [
    case("MixViews 3 views, center left 0.3",
         ("MixViews", {"views": Script("center left"), "mix": .3}),
         (ofx_id("mixViewsPlugin"), {"views": [2, 0], "mix": .3}),
         **VIEWS3),
]

CASES +=       sized("MixViews sizes, center left 0.7",
             ("MixViews", {"views": Script("center left"), "mix": .7}),
             (ofx_id("mixViewsPlugin"), {"views": [2, 0], "mix": .7}),
             (0, 0, 15, 16)) +       sized("MixViews sizes, left center 0.3",
             ("MixViews", {"views": Script("left center"), "mix": .3}),
             (ofx_id("mixViewsPlugin"), {"views": [0, 2], "mix": .3}),
             (0, 0, 15, 16))
