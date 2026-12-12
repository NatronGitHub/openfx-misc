"""The compatibility cases of Transform (net.sf.openfx.TransformPlugin)."""

from cases.common import (CENTRE, DOCUMENTED, INNER, MINIFY, ROWS, case, cx,
    ofx_id, twin)

CASES = []

TRANSFORM = ofx_id("TransformPlugin")

CASES += [
    case("Transform defaults", ("Transform", {"center": CENTRE["nuke"]}),
         (TRANSFORM, {"center": CENTRE["ofx"]}), input="checker",
         channels="rgba"),
    case("Transform translate 3,-2 impulse",
         ("Transform", {"translate": [3, -2], "filter": "impulse"}),
         (TRANSFORM, {"translate": [cx(3), -2], "filter": "Impulse"}),
         input="checker", channels="rgba"),
    case("Transform translate 0.5,0.25 cubic, edges",
         ("Transform", {"translate": [.5, .25]}),
         (TRANSFORM, {"translate": [cx(.5), .25]}), input="ramp",
         channels="rgba", tolerance=1e-3),
]

for _name, _nuke, _ofx in (
        ("translate 0.5,0.25", {"translate": [.5, .25]},
         {"translate": [cx(.5), .25]}),
        ("rotate 30", {"rotate": 30}, dict(ROWS, rotate=30)),
        ("scale 1.5,0.8", {"scale": [1.5, .8]}, {"scale": [1.5, .8]}),
        ("skewX 0.3", {"skewX": .3}, {"skewX": .3}),
        ("skewY 0.3", {"skewY": .3}, {"skewY": .3}),
        ("translate, scale, skew, rotate (order)",
         {"translate": [3, -2], "scale": [1.5, .8], "skewX": .3,
          "rotate": 30},
         dict(ROWS, translate=[cx(3), -2], scale=[1.5, .8], skewX=.3,
              rotate=30))):
    CASES.append(case(
        "Transform %s" % _name,
        ("Transform", dict(_nuke, center=CENTRE["nuke"])),
        (TRANSFORM, dict(_ofx, center=CENTRE["ofx"])), input="ramp",
        region=INNER, channels="rgba", tolerance=1e-3))

# Quarter turns about the centre with Impulse (#473): the rotations are
# exact (https://github.com/NatronGitHub/openfx-supportext/issues/296). By
# 180 degrees, each output pixel is exactly a source pixel, as in the
# reference; by 90, the non-square pixels put some samples exactly on a
# source pixel edge, which is taken as on the edge: this matches the
# tests/nuke reference renders (#492).
for _angle in (90, 180):
    CASES.append(case(
        "Transform rotate %d impulse (exact quarter turn)" % _angle,
        ("Transform", {"rotate": _angle, "center": CENTRE["nuke"],
                       "filter": "impulse"}),
        (TRANSFORM, {"rotate": _angle, "center": CENTRE["ofx"],
                     "filter": "Impulse"}),
        input="ramp", channels="rgba", tolerance=0.))

# Filters: a translation by a fraction of a pixel of the checker (no
# minification), away from the edges: 0.3,0.6 and 0.3125,0.59375 (20/64 and
# 38/64: sample phases that are multiples of 1/64 pixel). The reference
# reads its kernels at phases rounded to 1/64 pixel: the impulse responses of
# Transform cubic, translated by k/80 pixel and scaled by 0.4 or 0.7 about
# several centres, match that model to 4e-8. Exact samples the kernel at the
# exact phase and widens it by the exact scale, as a brute-force filter does
# (maintainer's decision, 2026-12-05), so off that grid it differs by design
# (0.005-0.016 on these translations). On the grid it matches, except for
# Mitchell (the reference's table is the cubic of B = C = 0.33, which Rows no
# longer copies: it uses 1/3, a documented difference) and the sinc filters
# (their tables are corrected so that entries one pixel apart sum to 1),
# which Rows reproduces (SupportExt/doc/filtering.md). Rows is used off the
# grid, and on it for those four filters.
for _nuke_filter, _ofx_filter in (("linear", "Bilinear"), ("cubic", "Cubic"),
                                  ("Keys", "Keys"), ("Simon", "Simon"),
                                  ("Rifman", "Rifman"),
                                  ("Mitchell", "Mitchell"),
                                  ("Parzen", "Parzen"), ("notch", "Notch"),
                                  ("Lanczos4", "Lanczos4"),
                                  ("Lanczos6", "Lanczos6"),
                                  ("Sinc4", "Sinc4")):
    for _t in ((.3, .6), (.3125, .59375)):
        CASES.append(case(
            "Transform filter %s, translate %g,%g" % ((_ofx_filter,) + _t),
            ("Transform", {"translate": list(_t), "filter": _nuke_filter}),
            (TRANSFORM, dict(
                ROWS if _t == (.3, .6) or _ofx_filter in (
                    "Mitchell", "Lanczos4", "Lanczos6", "Sinc4") else {},
                translate=[cx(_t[0]), _t[1]], filter=_ofx_filter)),
            input="checker", region=INNER, channels="rgba", tolerance=1e-3))

# Clamp in version 2 sets the negative values to 0 and keeps the overshoot
# above 1 of a sharp filter (#571): Rifman rings on both sides of the
# checker's edges, whose red and green also go below 0. With Downscale
# Filtering Rows, which also sets to 0 the negative results of its first
# pass, it matches the reference; with the default, Exact, only the negative
# output values are set to 0
# (DOCUMENTED, https://github.com/NatronGitHub/openfx-supportext/issues/402).
for _plugin, _kwargs in (
        ("Transform", {}),
        # its Mask clip is mandatory in hostDemo's general context
        ("TransformMasked", dict(clips={"Source": "checker",
                                        "Mask": "white"}))):
    for _suffix, _downscale in ((", Rows", ROWS), (" (Exact)", {})):
        CASES.append(case(
            "%s filter Rifman, translate 0.3125,0.59375, clamp%s"
            % (_plugin, _suffix),
            (_plugin, {"translate": [.3125, .59375], "filter": "Rifman",
                       "clamp": True}),
            (ofx_id(_plugin + "Plugin"), dict(
                _downscale, translate=[cx(.3125), .59375], filter="Rifman",
                clamp=1)),
            input="checker", region=INNER, channels="rgba", tolerance=1e-3,
            **_kwargs))

CASES.append(case(
    "Transform cubic, scale 0.5 (minification)",
    ("Transform", {"scale": .5, "center": CENTRE["nuke"]}),
    (TRANSFORM, {"scale": [.5, .5], "center": CENTRE["ofx"]}),
    input="checker", region=(9, 9, 23, 23), channels="rgba",
    tolerance=1e-3))

# The scales 0.375,0.6875 and 1.6,0.8125 make the kernel scale and the
# sample phases in output pixels (the source phase times the kernel scale)
# multiples of 1/64, where Exact matches the reference; 0.4,0.7 and 1.5,0.8
# do not (Exact differs by 0.022 and 0.014, see the filters above), and use
# Rows.
# At the scale 0.375 about x = 16, the image covers pixels 10-21: pixel 9 is
# outside our RoD (black, as at the other RoD edges, see INNER), and the
# kernel of pixels 10 and 21 reaches past that edge, so that case compares
# pixels 11-20.
for _name, _nuke, _ofx, _region in (
        ("scale 0.4,0.7", {"scale": [.4, .7]}, dict(ROWS, scale=[.4, .7]),
         None),
        ("scale 1.5,0.8", {"scale": [1.5, .8]}, dict(ROWS, scale=[1.5, .8]),
         None),
        ("scale 0.375,0.6875", {"scale": [.375, .6875]},
         {"scale": [.375, .6875]}, (11, 9, 21, 23)),
        ("scale 1.6,0.8125", {"scale": [1.6, .8125]},
         {"scale": [1.6, .8125]}, None),
        ("Lanczos4 scale 0.5", {"scale": .5, "filter": "Lanczos4"},
         dict(ROWS, scale=[.5, .5], filter="Lanczos4"), None),
        ("Mitchell scale 0.5", {"scale": .5, "filter": "Mitchell"},
         {"scale": [.5, .5], "filter": "Mitchell"}, None)):
    CASES.append(case(
        "Transform %s, checker (minification)" % _name,
        ("Transform", dict(_nuke, center=CENTRE["nuke"])),
        (TRANSFORM, dict(_ofx, center=CENTRE["ofx"])),
        **dict(MINIFY, region=_region or MINIFY["region"])))

# A shear on a hard-edged image (Downscale Filtering widens the kernel,
# see DOCUMENTED).
CASES.append(case(
    "Transform skewX 1, checker",
    ("Transform", {"skewX": 1, "center": CENTRE["nuke"]}),
    (TRANSFORM, {"skewX": 1, "center": CENTRE["ofx"]}), **MINIFY))

# The same shears with the other Downscale Filtering options: Supersampling
# and Rows match the reference; Feline, which filters them
# along the directions they stretch and shrink the image
# (NatronGitHub/openfx-supportext#292), differs by design (DOCUMENTED).
for _name, _knobs, _kwargs in (
        ("skewX 0.3", {"skewX": .3},
         dict(input="ramp", region=INNER, channels="rgba", tolerance=1e-3)),
        ("skewY 0.3", {"skewY": .3},
         dict(input="ramp", region=INNER, channels="rgba", tolerance=1e-3)),
        ("skewX 1, checker", {"skewX": 1}, MINIFY)):
    for _option in ("Supersampling", "Feline", "Rows"):
        CASES.append(case(
            "Transform %s, %s" % (_name, _option),
            ("Transform", dict(_knobs, center=CENTRE["nuke"])),
            (TRANSFORM, dict(_knobs, center=CENTRE["ofx"],
                             downscaleFiltering=_option)), **_kwargs))

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # shears with Exact (the default) widen the filter on purpose; Supersampling and Rows match
        ("Transform skewX 0.3", twin(400, 0.0041)),
        ("Transform skewY 0.3", twin(400, 0.004)),
        ("Transform skewX 1, checker", twin(88, 0.32)),
        # Downscale Filtering Feline, an option the reference doesn't have,
        # filters shears with an elliptical Gaussian along their footprint
        # (NatronGitHub/openfx-supportext#292), so it differs by design: by
        # 0.001 and 0.0012 for the skews of 0.3, and by 0.41 for the skew of
        # 1 on the checker, where the reference rings (-0.035) and Feline
        # is 0.37
        ("Transform skewX 0.3, Feline", twin(46, 0.0021)),
        ("Transform skewY 0.3, Feline", twin(46, 0.0023)),
        ("Transform skewX 1, checker, Feline", twin(160, 0.41)),
        # Edges: outside an input's region of definition, OFX images are
        # black and transparent (ofxRendering.rst), so ours filters the edge
        # pixels against black. The reference host repeats the edge pixels
        # of a node's input outside its bounding box (its AdjustBBox
        # documentation: "the edge pixels of the bounding box area get
        # replicated towards the edges of the image"), so its edge pixels
        # keep their values (#318). Transform: the left column only (32
        # pixels; at 0,31, alpha 1 for the reference, 0.5 for ours). Blur
        # and Convolve2: the pixels within the kernel of the edges (540 and
        # 124 pixels; at 31,0, alpha 1 for the reference, 0.39 and 0.36 for
        # ours); BlurCImg's Boundary Nearest repeats the edges ("Blur size 4
        # on the ramp, BlurCImg boundary Nearest" passes) and the inner
        # region of Convolve2 matches. Roto with No Clip, its Source in the
        # 16x16 bottom-left box: the reference shows the box's edge pixels
        # repeated over the rest of the frame, ours is black there (473
        # pixels).
        # Transform with Black Outside: black beyond the RoD along both axes.
        # The reference renders of this case match, exactly inside the frame,
        # a filter whose taps beyond the source repeat its edge pixels along x
        # and are black along y (and a whole-pixel translation along x is
        # black beyond the source, as along y): an edge rule that depends on
        # the axis, a defect of the reference, not matched (maintainer,
        # 2026-12-10)
        ("Transform translate 0.5,0.25 cubic, edges", twin(34, 0.98)),
        # Transform and TransformMasked 2, Clamp with a sharp filter on an
        # image whose first filtering pass goes below 0 (Rifman on the
        # checker, whose red and green go below 0): the reference sets to 0
        # the negative results of its first filtering pass as well as those
        # of the output, so its values are higher near the edges (0.547
        # where ours gives 0.203). Ours sets only the negative output values
        # to 0, except with Downscale Filtering
        # Rows, which matches the reference (the ", Rows" cases): the
        # maintainer kept SupportExt's Clamp so
        # (https://github.com/NatronGitHub/openfx-supportext/issues/402).
        # 272 of 484 pixels, by up to 0.344
        ("Transform filter Rifman, translate 0.3125,0.59375, clamp (Exact)",
         twin(275, 0.35)),
        ("TransformMasked filter Rifman, translate 0.3125,0.59375, clamp "
         "(Exact)", twin(275, 0.35)),
        # Rows' Mitchell is the cubic of B = C = 1/3, the filter the menu
        # names; the reference's table is that of B = C = 0.33 (0.89 at 0
        # and 0.055 at one pixel, against 8/9 and 1/18), which Rows copied
        # until SupportExt 183a814. A defect of the reference (its Mitchell is
        # not Mitchell's), not matched. Measured, the largest difference:
        # 0.0013 (x = 8, y = 6, red: the reference 0.99999, ours 0.99868) and
        # 0.00126 (11, 5: 1.6205, 1.6217); 176 of 484 pixels beyond 1e-3 in
        # each. Evidence: both passed at 1e-3 with B = C = 0.33.
        ("Transform filter Mitchell, translate 0.3,0.6", twin(178, 0.0023)),
        ("Transform filter Mitchell, translate 0.3125,0.59375",
         twin(178, 0.0023))],
}

# The plug-ins of the cases of a loop of this module over several plug-ins
# (see __init__.py).
OTHER_PLUGINS = ("TransformMasked",)

# Parameter order (test_param_order.py).
PARAM_NAMES = {"invert": "invert_matrix"}
