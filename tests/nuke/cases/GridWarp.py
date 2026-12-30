"""The compatibility cases of GridWarp (net.sf.openfx.GridWarp).

Both grids are always set explicitly: on the reference side with fromScript
of the grid knob's text, on ours through the point params (positions and
tangents, canonical: x times PAR). The reference's headless node covers the
root format with its grids and puts its transform centres at (0, 0), so the
cases also set the centres they use.

The grids are 5 x 5 points over the 32 x 32 image (a spacing of 8 pixels,
tangents of a third of it), unless a case says otherwise. Point k is the
k-th in row-major order from the bottom left, x fastest (the centre is 12).

The images vary slowly (1/32 per pixel), so that a position error of a
fraction of a pixel stays a small value error. The tolerance, 2e-3, allows
for the reference's rounding of its positions: with one sub-quad per cell
(Submesh Resolution 1), whose vertices are the grid points, the renders
match within it (the 1/64-pixel rounding of the sample positions, as in
IDistort's cases). With more sub-quads, where a cell is curved, the
differences reach 0.13 pixel (4e-3, measured) and alternate in sign from
one pixel to the next, as if the reference rounded the vertices of its
sub-mesh, while the mean difference stays at 0.003 pixel: those cases have
SUBMESH_TOLERANCE.

Not compared: the destination transform. Headless, the reference's
destination transform knobs stay disabled after use_source_transform is
turned off, and its renders ignore them (a script can't set up the case);
the rendertest checks ours.
"""

from cases.common import (DOCUMENTED, IMAGES, Script, case, cx, ofx_id,
                          twin)

CASES = []

GRIDWARP = ofx_id("GridWarp")

_N = 5  # points per row and per column

_STEP = 32. / (_N - 1)


def _gentle(x, y):
    return (x + .5) / 32., (y + .5) / 32., .25 + (x + y) / 128., 1.


def _gentle_a(x, y):
    return _gentle(x, y)[:3] + (.5,)


def _gentle_dst(x, y):
    return 1. - (y + .5) / 32., .25 + (x + .5) / 64., .75, 1.


def _checker1(x, y):
    v = float((x + y) % 2)
    return v, v, v, 1.


def _bg(x, y):
    del x, y  # uniform
    return .2, .4, .6, 1.


IMAGES["gridwarp_src"] = {
    "nuke": ("(x + 0.5) / 32", "(y + 0.5) / 32", "0.25 + (x + y) / 128", "1"),
    "py": _gentle,
}

IMAGES["gridwarp_src_a"] = {
    "nuke": ("(x + 0.5) / 32", "(y + 0.5) / 32", "0.25 + (x + y) / 128",
             "0.5"),
    "py": _gentle_a,
}

IMAGES["gridwarp_dst"] = {
    "nuke": ("1 - (y + 0.5) / 32", "0.25 + (x + 0.5) / 64", "0.75", "1"),
    "py": _gentle_dst,
}

# a one-pixel checkerboard, for the minification cases
IMAGES["gridwarp_checker1"] = {
    "nuke": ("fmod(x + y, 2)",) * 3 + ("1",),
    "py": _checker1,
}

# gridwarp_src defined in (4, 4, 28, 28) only, in the 32 x 32 format
IMAGES["gridwarp_src_box"] = {
    "nuke": IMAGES["gridwarp_src"]["nuke"],
    "py": _gentle,
    "box": (4, 4, 28, 28),
    "format": (0, 0, 32, 32),
}

IMAGES["gridwarp_bg"] = {
    "nuke": ("0.2", "0.4", "0.6", "1"),
    "py": _bg,
}


def regular(nx=_N, ny=_N, x0=0., y0=0., x1=32., y1=32.):
    """A grid of nx x ny points over (x0, y0, x1, y1), in pixels, with
    tangents of a third of the spacing.

    Returns:
      (nx, ny, points): points in row-major order from the bottom left, each
      [(x, y), N, S, E, W] (the tangents are offsets).
    """
    w = (x1 - x0) / (nx - 1)
    h = (y1 - y0) / (ny - 1)
    points = []
    for j in range(ny):
        for i in range(nx):
            points.append([(x0 + i * w, y0 + j * h), (0., h / 3.),
                           (0., -h / 3.), (w / 3., 0.), (-w / 3., 0.)])
    return nx, ny, points


def moved(grid, k, dx, dy):
    """The grid with point k moved by (dx, dy), its tangents unchanged."""
    nx, ny, points = grid
    points = [list(p) for p in points]
    x, y = points[k][0]
    points[k][0] = (x + dx, y + dy)
    return nx, ny, points


def tangent(grid, k, which, value):
    """The grid with tangent `which` (1 N, 2 S, 3 E, 4 W) of point k set."""
    nx, ny, points = grid
    points = [list(p) for p in points]
    points[k][which] = value
    return nx, ny, points


def grid_script(grid):
    """The reference's grid knob text (its toScript() form, without the
    outer braces, which fromScript refuses)."""
    nx, ny, points = grid
    rows = ["{ {2 %r %r} { %s } }"
            % (p[0][0], p[0][1],
               " ".join("{2 %r %r}" % t for t in p[1:])) for p in points]
    return Script("\n 1 %d %d 4 1 0\n {default }\n {\n %s\n }\n"
                  % (nx, ny, "\n ".join(rows)))


def grid_params(name, grid):
    """Our point params of a grid ("source" or "destination"), canonical."""
    _, _, points = grid
    params = {}
    for k, p in enumerate(points):
        for suffix, v in zip("pnsew", p):
            params["%s_%s%d" % (name, suffix, k)] = [cx(v[0]), v[1]]
    return params


IDENTITY = regular()

# the tolerance of the cases whose curved cells are cut into sub-quads (the
# module's docstring)
SUBMESH_TOLERANCE = 5e-3

# the centre point moved by (3, 1.5)
MOVED = moved(IDENTITY, 12, 3., 1.5)


def gridwarp(name, src=IDENTITY, dst=IDENTITY, nuke=None, ofx=None,
             src_image="gridwarp_src", dst_image=None, bg_image=None,
             mask_image=None, **kwargs):
    """A GridWarp case: the grids, then the other knobs and params.

    Args:
      name: the case name, after "GridWarp ".
      src, dst: the source and destination grids (see regular()).
      nuke, ofx: the other knobs of the reference node and params of ours.
      src_image, dst_image, bg_image, mask_image: the images of the inputs.
      kwargs: the other keys of the case (region, tolerance...).
    """
    if src[:2] != dst[:2]:
        raise ValueError("the grids must have the same size")
    knobs = {"source_grid_col": grid_script(src),
             "destination_grid_col": grid_script(dst),
             "source_grid_transform_center": [16, 16],
             "destination_grid_transform_center": [16, 16]}
    knobs.update(nuke or {})
    params = {"gridColumns": src[0], "gridRows": src[1],
              "gridsManuallyMoved": 1,
              "sourceCenter": [cx(16), 16], "destinationCenter": [cx(16), 16]}
    params.update(grid_params("source", src))
    params.update(grid_params("destination", dst))
    params.update(ofx or {})
    images = [src_image, dst_image, bg_image, mask_image]
    while images[-1] is None:
        images.pop()
    clips = {clip: image for clip, image in
             zip(("Source", "Destination", "Background", "Mask"), images)
             if image}
    args = dict(channels="rgba", tolerance=2e-3, context="general")
    args.update(kwargs)
    return case("GridWarp " + name, ("GridWarp3", knobs), (GRIDWARP, params),
                nuke_inputs=images, clips=clips, **args)


CASES += [
    gridwarp("identity", tolerance=1e-5),
    gridwarp("destination point moved", dst=MOVED,
             tolerance=SUBMESH_TOLERANCE),
    gridwarp("source point moved", src=MOVED, tolerance=SUBMESH_TOLERANCE),
    gridwarp("both points moved", src=moved(IDENTITY, 12, -1., 2.),
             dst=MOVED),
    gridwarp("east tangent", dst=tangent(MOVED, 12, 3, (5., 1.5)),
             tolerance=SUBMESH_TOLERANCE),
    gridwarp("north tangent of an edge point",
             dst=tangent(moved(IDENTITY, 7, .5, -1.), 7, 1, (1., 4.))),
]

CASES += [
    gridwarp("submesh resolution %d" % res, dst=MOVED,
             nuke={"render_res": res}, ofx={"submeshResolution": res},
             tolerance=2e-3 if res == 1 else SUBMESH_TOLERANCE)
    for res in (1, 10, 40)
]

# Filters on the slow ramp (which every filter reproduces: these cases
# check the positions).
CASES += [
    gridwarp("filter %s" % nk, dst=MOVED, nuke={"filter": nk},
             ofx={"filter": ours}, tolerance=SUBMESH_TOLERANCE)
    for nk, ours in (("linear", "Bilinear"), ("cubic", "Cubic"))
]

# Each filter, magnifying: the middle (8, 8, 24, 24) of the 4-pixel
# checker magnified twice over the image through one patch, at Submesh
# Resolution 1, where the positions are exact on both sides (on quarter
# pixels). Any two of our filters differ there by 0.05 at least (Keys and
# Lanczos4; measured), much more than the tolerance.
_FILTERS = (("impulse", "Impulse"), ("linear", "Bilinear"),
            ("cubic", "Cubic"), ("Keys", "Keys"), ("Simon", "Simon"),
            ("Rifman", "Rifman"), ("Mitchell", "Mitchell"),
            ("Parzen", "Parzen"), ("notch", "Notch"),
            ("Lanczos4", "Lanczos4"), ("Lanczos6", "Lanczos6"),
            ("sinc4", "Sinc4"))

CASES += [
    gridwarp("magnified checker, %s" % nk, src=regular(2, 2, 8., 8., 24., 24.),
             dst=regular(2, 2), nuke={"filter": nk, "render_res": 1},
             ofx={"filter": ours, "submeshResolution": 1},
             src_image="checker")
    for nk, ours in _FILTERS
]

# The source grid past the Source's edges, by 4 pixels on each side: the
# positions outside the Source read its edge pixels (Black Outside is off
# by default).
CASES += [
    gridwarp("source grid past the edges",
             src=regular(x0=-4., y0=-4., x1=36., y1=36.)),
]

# A Source defined in (4, 4, 28, 28) only, inside the grids, which cover the
# 32 x 32 format: the grid reads the Source's edge pixels outside it, the
# same with equal grids as with a point moved.
CASES += [
    gridwarp("identity, source box", src_image="gridwarp_src_box"),
    gridwarp("destination point moved, source box", dst=MOVED,
             src_image="gridwarp_src_box", tolerance=SUBMESH_TOLERANCE),
]

# Impulse reads the nearest pixel, so that a rounding of the position flips
# it where the position is near a pixel edge: with one sub-quad per cell,
# the positions are exact on both sides.
CASES += [
    gridwarp("filter impulse, submesh resolution 1", dst=MOVED,
             nuke={"filter": "impulse", "render_res": 1},
             ofx={"filter": "Impulse", "submeshResolution": 1}),
]

# A small grid (3 x 3 points over (8, 8, 24, 24)) with its centre moved,
# over each background: the grid's edge is point-sampled at the pixel
# centres (a hard edge).
SMALL = regular(3, 3, 8., 8., 24., 24.)

SMALL_MOVED = moved(SMALL, 4, 2., -1.)

_BACKGROUNDS = (("on black", 0), ("on src", 1), ("on dst", 2), ("on bg", 3))

CASES += [
    gridwarp("small grid, %s" % nk, src=SMALL, dst=SMALL_MOVED,
             nuke={"background": nk}, ofx={"background": ours},
             dst_image="gridwarp_dst", bg_image="gridwarp_bg")
    for nk, ours in _BACKGROUNDS
]

CASES += [
    gridwarp("small grid, on bg, background mix 0.5", src=SMALL,
             dst=SMALL_MOVED, nuke={"background": "on bg",
                                    "background_mix": .5},
             ofx={"background": 3, "backgroundMix": .5},
             dst_image="gridwarp_dst", bg_image="gridwarp_bg"),
]

# The outputs (warp and mix act in morph only). Source warped and morph
# draw the curved cells of the moved destination grid, and need
# SUBMESH_TOLERANCE; the other three pass at 2e-3 (measured).
_OUTPUTS = (("source", 0, 2e-3), ("source warped", 1, SUBMESH_TOLERANCE),
            ("destination", 2, 2e-3), ("destination warped", 3, 2e-3),
            ("morph", 4, SUBMESH_TOLERANCE))

CASES += [
    gridwarp("output %s" % nk, dst=MOVED, nuke={"output": nk},
             ofx={"output": ours}, dst_image="gridwarp_dst",
             tolerance=tolerance)
    for nk, ours, tolerance in _OUTPUTS
]

# (Warp 0.5 and Mix 0.5 is the probe case of Warp and Mix in
# test_param_ranges.py, whose Warp 2 extrapolates the curved cells: 2.01e-3,
# measured)
CASES += [
    gridwarp("morph warp %g mix %g" % (warp, mix), dst=MOVED,
             nuke={"output": "morph", "warp": warp, "mix": mix},
             ofx={"output": 4, "warp": warp, "mix": mix},
             dst_image="gridwarp_dst",
             tolerance=SUBMESH_TOLERANCE if mix == .5 else 2e-3)
    for warp, mix in ((.5, 0.), (.5, .5), (1., 1.))
]

# Tangents in morph: the same points, one east tangent different; the
# morph grid interpolates the tangents too.
CASES += [
    gridwarp("morph tangents warp 0.5", src=MOVED,
             dst=tangent(MOVED, 12, 3, (5., 1.5)),
             nuke={"output": "morph", "warp": .5},
             ofx={"output": 4, "warp": .5}, dst_image="gridwarp_dst"),
]

# Minification: a one-pixel checkerboard shrunk by 1/2.3 through a single
# patch (2 x 2 points), on black. The kernels widen to the footprint, so
# that the checks average out. With the sinc filters, whose tables the
# reference corrects (see the magnified checker above), the compared pixels
# are those whose kernels (2.3 times their radius of 2) stay inside the
# shrunk image.
_SHRINK = 32. / 2.3

SHRUNK = regular(2, 2, 8.3, 8.1, 8.3 + _SHRINK, 8.1 + _SHRINK)

CASES += [
    gridwarp("shrunk checker, %s" % nk, src=regular(2, 2), dst=SHRUNK,
             nuke={"filter": nk, "background": "on black"},
             ofx={"filter": ours, "background": 0},
             src_image="gridwarp_checker1",
             region=(11, 11, 20, 20) if ours.startswith(("Lanczos", "Sinc"))
             else None)
    for nk, ours in (("cubic", "Cubic"), ("linear", "Bilinear"),
                     ("Mitchell", "Mitchell"), ("Lanczos4", "Lanczos4"),
                     ("sinc4", "Sinc4"))
]

# The source transform moves both grids (the warp inside is the same), on
# black so that the covered area shows. A translate and the extra matrix
# (row-major, the translation in the last column: x' = x + 0.2 y + 1.5,
# y' = y + 1) are the same in pixels and in canonical coordinates once x is
# scaled by PAR. A rotate is not: it is a separate case.
CASES += [
    # (not by whole or half pixels: a grid edge through pixel centres is a
    # tie, documented below)
    gridwarp("source translate, on black", dst=MOVED,
             nuke={"source_grid_transform_translate": [2.25, -1.25],
                   "background": "on black"},
             ofx={"sourceTranslate": [cx(2.25), -1.25], "background": 0},
             tolerance=SUBMESH_TOLERANCE),
    gridwarp("source extra matrix, on black", dst=MOVED,
             nuke={"source_grid_transform_matrix": Script(
                 "{1 0.2 0 1.5} {0 1 0 1} {0 0 1 0} {0 0 0 1}"),
                 "background": "on black"},
             ofx={"sourceMatrix1": [1, cx(.2), cx(1.5)],
                  "sourceMatrix2": [0, 1, 1], "sourceMatrix3": [0, 0, 1],
                  "background": 0}, tolerance=SUBMESH_TOLERANCE),
    gridwarp("source rotate 10, on black", dst=MOVED,
             nuke={"source_grid_transform_rotate": 10,
                   "background": "on black"},
             ofx={"sourceRotate": 10, "background": 0},
             tolerance=SUBMESH_TOLERANCE),
]

# A grid edge through pixel centres: the top edge at y = 30.5; then the
# four edges of the small grid, moved by half a pixel (8.5 and 24.5).
CASES += [
    gridwarp("source translate 2 -1.5, on black", dst=MOVED,
             nuke={"source_grid_transform_translate": [2, -1.5],
                   "background": "on black"},
             ofx={"sourceTranslate": [cx(2), -1.5], "background": 0},
             tolerance=SUBMESH_TOLERANCE),
    gridwarp("small grid, source translate 0.5 0.5, on black", src=SMALL,
             dst=SMALL, nuke={"source_grid_transform_translate": [.5, .5],
                              "background": "on black"},
             ofx={"sourceTranslate": [cx(.5), .5], "background": 0}),
]

# The mask (input 3) dissolves the warped Source against the unwarped one:
# m, 1 - m with invert, 4 m (1 - m) with fringe, (1 - 4 m (1 - m)) with
# both; maskChannelInput reads the mask from the Source instead.
_MASK = {"maskChannelMask": Script("rgba.alpha")}

CASES += [
    gridwarp("mask", dst=MOVED, nuke=dict(_MASK), mask_image="mask",
             tolerance=SUBMESH_TOLERANCE),
    gridwarp("mask, invert", dst=MOVED,
             nuke=dict(_MASK, invert_mask=True), ofx={"maskInvert": 1},
             mask_image="mask"),
    gridwarp("mask, fringe", dst=MOVED, nuke=dict(_MASK, fringe=True),
             ofx={"maskFringe": 1}, mask_image="mask",
             tolerance=SUBMESH_TOLERANCE),
    gridwarp("mask, invert, fringe", dst=MOVED,
             nuke=dict(_MASK, invert_mask=True, fringe=True),
             ofx={"maskInvert": 1, "maskFringe": 1}, mask_image="mask"),
    gridwarp("mask from the source alpha", dst=MOVED,
             nuke={"maskChannelInput": Script("rgba.alpha")},
             ofx={"maskChannelInput": 4}, src_image="gridwarp_src_a"),
]

# A fold: the centre point moved past its right neighbour, so that the
# triangles overlap (the later cell is on top).
CASES += [
    gridwarp("fold", dst=moved(IDENTITY, 12, 10., 0.)),
]

# Known differences (see common.py and README.md): issue -> [(case, twin)].
KNOWN = {
    DOCUMENTED: [
        # The sinc filters: their truncated kernels don't sum to 1 over taps
        # one pixel apart, and both make them sum to 1, differently. The
        # reference puts the whole correction on the tap nearest the sample
        # (SupportExt's doc/filtering.md, measured on Transform; Downscale
        # Filtering Rows reproduces it there); ours (the sampler of IDistort,
        # STMap and LensDistortion, ofxsFilterSincWeights) divides the
        # weights by their sum, which spreads it over all taps. On the
        # magnified checker, Lanczos4 differs on 512 of the 1024 pixels, by
        # up to 0.0043, and Sinc4 on 960, by up to 0.106 (the checks are
        # -0.25 and 1.5 in red); Lanczos6 matches. On the shrunk checker,
        # Sinc4 differs on 19 of 81 pixels, by up to 0.0074 (measured).
        ("GridWarp magnified checker, Lanczos4", twin(520, 4.5e-3)),
        ("GridWarp magnified checker, sinc4", twin(970, .11)),
        ("GridWarp shrunk checker, sinc4", twin(20, 8e-3)),
        # A fold: where cells overlap, the reference and ours show different
        # cells. The centre point, moved past its right neighbour (from 16
        # to 26 along x), makes the cells left of x = 24 cover the pixels
        # from 24 to 26 too: ours shows the last cell drawn there (the
        # unwarped cell right of x = 24, in the order of the points), the
        # reference the folded cell between x = 16 and 24 of the source,
        # neither the first nor the last of the three. 8 of 1024 pixels
        # differ, by up to 0.22 (measured). Which cell shows in a fold is a
        # convention, not documented by the reference.
        ("GridWarp fold", twin(9, .23)),
        # Pixel centres exactly on the grid's outer edge. The reference
        # covers those on its left and bottom edges and not those on its
        # right and top edges (the usual fill rule; measured on the small
        # grid moved by half a pixel, and on the top edge at y = 30.5). Ours
        # covers a pixel centre on an edge (a pixel centre on a shared edge
        # is covered by at least one of its triangles, and an outer edge is
        # treated the same), along the whole edge where its position is
        # exact: the top row y = 30, whose 30 pixels differ (alpha 1
        # against 0), and the small grid's bottom and top edges. In x, the
        # conversion from canonical coordinates by the pixel aspect ratio
        # rounds the edges at 8.5 and 24.5 up by an ulp: ours covers the
        # columns 9 to 24, the reference 8 to 23, and with the top row 48
        # pixels of the small grid's outline differ (measured). Following
        # the reference's rule would take effect only where the positions
        # are exact. The twins bound the number of pixels.
        ("GridWarp source translate 2 -1.5, on black", twin(31, 1.)),
        ("GridWarp small grid, source translate 0.5 0.5, on black",
         twin(49, 1.))],
}

# Parameter order (test_param_order.py). The grid pools and the hidden
# params are secret, so they are not compared.
PARAM_NAMES = {
    "sourceVisible": "source_grid_visible",
    "sourceLocked": "source_grid_locked",
    "sourceResizeToImage": "source_image_size",
    "destinationVisible": "destination_grid_visible",
    "destinationLocked": "destination_grid_locked",
    "destinationResizeToImage": "destination_image_size",
    "submeshResolution": "render_res",
}
for _grid in ("source", "destination"):
    for _ours, _nk in (("Translate", "translate"), ("Rotate", "rotate"),
                       ("Scale", "scale"), ("SkewX", "skewX"),
                       ("SkewY", "skewY"), ("SkewOrder", "skew_order"),
                       ("Center", "center"),
                       ("Matrix1", "matrix"), ("Matrix2", "matrix"),
                       ("Matrix3", "matrix")):
        PARAM_NAMES[_grid + _ours] = "%s_grid_transform_%s" % (_grid, _nk)
