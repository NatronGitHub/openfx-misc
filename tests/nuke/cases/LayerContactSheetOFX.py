"""The compatibility cases of LayerContactSheetOFX (net.sf.openfx.LayerContactSheetOFX)."""

from cases.common import case, ofx_id

CASES = []

# LayerContactSheet 2 lays the layers out in the cells of ContactSheet 2 (#547).
# The one-layer cases cover the defaults, the cells, the gap, Center, the row
# order, Right to Left and Automatic Rows/Columns (the smallest number of
# columns such that a row of cells of the shape of the Source fits in the
# height of the sheet). The cases with "planes" (hostDemo --multiplane) have
# five layers, so that they also cover Snake: the colour one, then the motion
# vectors and the disparities, which both sides put in that order, whatever
# the order of the input (hostDemo lists them backward first; Nuke, in the
# order of the Expression). Their two channels are drawn in red and green.
LAYER_PLANES = [("StereoDisparityRight", "disparityR", .2),
                ("BackMotionVector", "backward", .3),
                ("ForwardMotionVector", "forward", .4),
                ("StereoDisparityLeft", "disparityL", .5)]


def _layer_contact_sheet(name, width, height, rows=1, columns=1, auto=False,
                         gap=0, center=False, row_order="TopBottom",
                         col_order="LeftRight", image="checker", **kwargs):
    """A LayerContactSheet case (one layer, unless kwargs has planes)."""
    return case(
        "LayerContactSheet " + name,
        ("LayerContactSheet", {
            "width": width, "height": height, "rows": rows,
            "columns": columns, "autodims": auto, "gap": gap,
            "center": center, "roworder": row_order, "colorder": col_order}),
        (ofx_id("LayerContactSheetOFX"), {
            "resolution": [width, height], "rowsColumns": [rows, columns],
            "autoDims": int(auto), "gap": gap, "center": int(center),
            "rowOrder": row_order, "colOrder": col_order}),
        input=image, channels="rgba", tolerance=1e-4, nuke_par=1.,
        **dict({"region": (0, 0, width, height)}, **kwargs))


CASES += [
    # the defaults: a 3072x2048 sheet, Automatic (2 columns of 1536x2048
    # cells, the layer scaled to 1536x1536), one pixel in 16x16
    case("LayerContactSheet defaults", ("LayerContactSheet", {}),
         (ofx_id("LayerContactSheetOFX"), {}), input="checker",
         channels="rgba", tolerance=1e-4, nuke_par=1.,
         region=(0, 0, 3072, 2048, 16)),
    _layer_contact_sheet("1x1 cell of 32x32", 32, 32),
    _layer_contact_sheet("1x1 cell, scale 2", 64, 64, image="ramp"),
    _layer_contact_sheet("2x2 cells of 32x32, from the top", 64, 64, 2, 2),
    _layer_contact_sheet("2x2 cells of 32x32, from the bottom", 64, 64, 2, 2,
                         row_order="BottomTop"),
    # cells of 32x32 with a gap of 4 on their left and bottom sides: the
    # layer, scaled by 0.875, is in the top right one. The columns are 33
    # pixels wide (132 / 4): the last one also shows the start of the cell
    # again, the gap and the left edge of the filtered layer (#562).
    _layer_contact_sheet("3x4 cells, gap 4, right to left", 132, 100, 3, 4,
                         gap=4, col_order="RightLeft"),
    # cells of 33 pixels (130 / 4 rounded) in columns of 32.5, counted from
    # the right: the column of the layer starts 2 pixels before its cell
    # and shows the right edge of the layer there (#562)
    _layer_contact_sheet("1x4 cells, right to left, 130 wide", 130, 32, 1, 4,
                         col_order="RightLeft"),
    # 32.25-pixel columns of 32-pixel cells: the first column ends with the
    # first pixel of its cell again
    _layer_contact_sheet("1x4 cells, 129 wide", 129, 32, 1, 4),
    # the layer in the top right cell of 33x33, in a column of 32.5 pixels
    # counted from the right and a row of (134 - 4) / 4 from the bottom
    _layer_contact_sheet("4x4 cells, gap 4, center, right to left, 134x134",
                         134, 134, 4, 4, gap=4, center=True,
                         col_order="RightLeft", image="ramp"),
    # 3 columns of 11 pixels: a scale of 11/32, about 1/3
    _layer_contact_sheet("1x3 cells, scale 11/32", 33, 11, 1, 3),
    _layer_contact_sheet("1x1 cell, scale 11/32", 11, 11, image="ramp"),
    # one-pixel lines at scales other than 1/2 (#562), with Center for
    # positions between pixels
    _layer_contact_sheet("1x1 cell, lines, scale 11/32", 11, 11,
                         image="lines"),
    _layer_contact_sheet("1x1 cell, lines, scale 21/32", 21, 21,
                         image="lines"),
    _layer_contact_sheet("1x3 cells, lines, gap 3, center, 70x30", 70, 30,
                         1, 3, gap=3, center=True, image="lines"),
    _layer_contact_sheet("1x1 cell, lines, scale 1.59", 51, 51,
                         image="lines"),
    _layer_contact_sheet("1x1 cell, lines, scale 2.4, center", 77, 80,
                         center=True, image="lines"),
    # cells of 20x20 with a gap of 4: the layer is scaled by 0.5
    _layer_contact_sheet("2x3 cells, gap 4, scale 0.5", 64, 44, 2, 3, gap=4),
    # cells of 23x20 (69 / 3 rounded): with Center, the layer is in the
    # middle of the area after the gap
    _layer_contact_sheet("2x3 cells of 23x20, gap 4, center", 73, 44, 2, 3,
                         gap=4, center=True),
    # Automatic: one column is enough in a sheet of the shape of the layer;
    # a sheet four times as wide needs four columns for one row to fit
    _layer_contact_sheet("automatic, 64x64", 64, 64, 3, 4, auto=True),
    _layer_contact_sheet("automatic, 128x32", 128, 32, 3, 4, auto=True),
    _layer_contact_sheet("automatic, 96x40, gap 2", 96, 40, 3, 4, auto=True,
                         gap=2),
    # a sheet lower than a cell of one column: one row of 16 columns, the
    # first column such that a cell fits in the height
    _layer_contact_sheet("automatic, 128x8", 128, 8, 3, 4, auto=True),
    # five layers
    _layer_contact_sheet("5 layers, 2x3 cells", 96, 64, 2, 3,
                         planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, snake from the bottom", 96, 64,
                         2, 3, row_order="BottomTop", col_order="Snake",
                         planes=LAYER_PLANES),
    # Automatic: 3 columns of 32x32 cells (2 columns have room for one row)
    _layer_contact_sheet("5 layers, automatic, 96x64", 96, 64, 3, 4,
                         auto=True, planes=LAYER_PLANES),
    # the other row and column orders, with columns and rows that the cells
    # don't divide (#562)
    _layer_contact_sheet("5 layers, 2x3 cells, right to left, 98x67", 98, 67,
                         2, 3, col_order="RightLeft", planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, right to left from the bottom,"
                         " gap 3, 98x67", 98, 67, 2, 3, gap=3,
                         row_order="BottomTop", col_order="RightLeft",
                         planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, snake, gap 3, 97x69", 97, 69,
                         2, 3, gap=3, col_order="Snake",
                         planes=LAYER_PLANES),
    _layer_contact_sheet("5 layers, 2x3 cells, from the bottom, center, "
                         "gap 2, 100x61", 100, 61, 2, 3, gap=2, center=True,
                         row_order="BottomTop", planes=LAYER_PLANES),
    # Automatic with 2, 3 and 4 layers (1 and 5 above)
    _layer_contact_sheet("2 layers, automatic, 64x32", 64, 32, 3, 4,
                         auto=True, planes=LAYER_PLANES[:1]),
    _layer_contact_sheet("3 layers, automatic, 64x64", 64, 64, 3, 4,
                         auto=True, planes=LAYER_PLANES[1:3]),
    _layer_contact_sheet("4 layers, automatic, 64x64, gap 2", 64, 64, 3, 4,
                         auto=True, gap=2, planes=LAYER_PLANES[1:]),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "resolution": "width", "rowsColumns": "rows",
    "autoDims": "autodims", "rowOrder": "roworder",
    "colOrder": "colorder"}
