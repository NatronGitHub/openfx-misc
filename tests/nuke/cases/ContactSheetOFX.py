"""The compatibility cases of ContactSheetOFX (net.sf.openfx.ContactSheetOFX)."""

from cases.common import DOCUMENTED, case, ofx_id, twin

CASES = []


# ContactSheet 2 makes square output pixels where the host supports multiple
# clip PARs; hostDemo does not, and gives the output the PAR of the inputs:
# the Nuke side uses square pixels (nuke_par), so that both sides fit the
# same pixels in the same cells. The cells are a whole number of pixels,
# (size - gap) / count rounded, with the gap on their left and bottom sides.
def _contact_sheet(name, width, height, rows, columns, inputs, gap=0,
                   center=False, row_order="BottomTop",
                   column_order="LeftRight", **kwargs):
    """A ContactSheet case: inputs is the image of each input (or None)."""
    clips = {("Source" if i == 0 else str(i)): image
             for i, image in enumerate(inputs) if image}
    return case(
        "ContactSheet " + name,
        ("ContactSheet", {"width": width, "height": height, "rows": rows,
                          "columns": columns, "gap": gap, "center": center,
                          "roworder": row_order, "colorder": column_order}),
        (ofx_id("ContactSheetOFX"), {
            "resolution": [width, height], "rowsColumns": [rows, columns],
            "gap": gap, "center": int(center), "rowOrder": row_order,
            "colOrder": column_order}),
        nuke_inputs=list(inputs), clips=clips,
        channels="rgba", tolerance=1e-4, nuke_par=1.,
        **dict({"region": (0, 0, width, height)}, **kwargs))


for _center in (False, True):
    CASES.append(_contact_sheet(
        "2 inputs, 2x2 cells of 32x32, center %s" % ("on" if _center else "off"),
        64, 64, 2, 2, ["ramp", "checker"], center=_center,
        row_order="TopBottom"))

CASES += [
    # cells of 20x20 with a gap of 4: the 32x32 images are scaled by 0.5,
    # and the right margin (x 60 to 64) and the top one stay black (a known
    # difference, below)
    _contact_sheet("2x3 cells, gap 4, scale 0.5", 64, 44, 2, 3,
                   ["ramp", None, "checker", "checker", "ramp"], gap=4),
    _contact_sheet("2x3 cells, gap 4, Snake, top to bottom", 64, 44, 2, 3,
                   ["ramp", "checker", None, "ramp", "checker"], gap=4,
                   row_order="TopBottom", column_order="Snake"),
    # cells of 23x20 (69 / 3 rounded): with Center, the images are 4.5
    # pixels from the left of the area after the gap
    _contact_sheet("2x3 cells of 23x20, gap 4, center", 73, 44, 2, 3,
                   ["ramp", "checker", "ramp"], gap=4, center=True),
    # magnification: the 32x32 images fill cells of 64x64, scaled by 2
    _contact_sheet("1x2 cells, scale 2", 128, 64, 1, 2,
                   ["checker", "ramp"]),
    # cells of 64x70: centred vertically, 3 pixels from the bottom
    _contact_sheet("1x2 cells, scale 2, center", 128, 70, 1, 2,
                   ["ramp", "checker"], center=True),
    _contact_sheet("1x1 cell, scale 29/32", 29, 29, 1, 1, ["checker"]),
    # magnifications other than by 2
    _contact_sheet("1x1 cell, scale 2.4", 77, 77, 1, 1, ["checker"]),
    _contact_sheet("1x1 cell, scale 1.25", 40, 40, 1, 1, ["checker"]),
    _contact_sheet("1x2 cells, scale 1.59, center", 102, 60, 1, 2,
                   ["ramp", "checker"], center=True),
    # columns that don't divide the width: the cells are 33 (130 / 4
    # rounded; the edge of the sheet cuts the last one) or 32 (129 / 4)
    # pixels wide, from the left of the sheet (known differences, below)
    _contact_sheet("1x4 cells, right to left, 130 wide", 130, 32, 1, 4,
                   ["ramp", "checker", "ramp", "checker"],
                   column_order="RightLeft"),
    _contact_sheet("1x4 cells, 129 wide", 129, 32, 1, 4,
                   ["ramp", "checker", "ramp", "checker"]),
    _contact_sheet("2x4 cells, gap 2, Snake, 133x65", 133, 65, 2, 4,
                   ["ramp", "checker", "ramp", "checker", "checker",
                    "ramp"], gap=2, row_order="TopBottom",
                   column_order="Snake"),
    # a gap of 4, in a width and a height that the cells don't divide
    _contact_sheet("1x4 cells, gap 4, 133 wide", 133, 36, 1, 4,
                   ["ramp", "checker", "ramp", "checker"], gap=4),
    _contact_sheet("4x1 cells, gap 4, 134 high, from the top", 36, 134, 4, 1,
                   ["ramp", "checker", "ramp", "checker"], gap=4,
                   row_order="TopBottom"),
    # the other row and column orders, in sheets that the cells don't divide
    _contact_sheet("2x4 cells, gap 2, right to left, from the top, 131x67",
                   131, 67, 2, 4, ["ramp", "checker", "ramp", "checker",
                                   "checker", "ramp"], gap=2,
                   row_order="TopBottom", column_order="RightLeft"),
    _contact_sheet("2x4 cells, gap 3, Snake, from the bottom, 130x70",
                   130, 70, 2, 4, ["ramp", "checker", "ramp", "checker",
                                   "checker", "ramp"], gap=3,
                   column_order="Snake"),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
# Sheets that the cells don't divide (the 8 cases of the first group): the
# reference shows each cell's gap and image edge twice. Its output is split
# into columns of width / Columns pixels and rows of (height - Gap) / Rows
# pixels, which are not whole numbers (the columns counted from the right with
# Right to Left and in the reversed rows of Snake, the rows from the bottom),
# and each column and row shows its whole-pixel cell repeated with a period of
# one cell: a column wider than its cell shows the start of the cell again (the
# gap and the left edge of the image), and a column counted from the right
# starts before its cell and shows the right edge of the image there. Its last
# Gap rows (and, counted from the right, its last columns) stay black. Ours
# draws each cell once, at whole-pixel positions from the bottom left corner of
# the sheet, clipped to the sheet, and the pixels that no cell covers are
# black. No cell setting asks for a cell's gap and edge to be shown twice: a
# defect, not copied. Measured: 17 to 303 pixels per case past the tolerance.
# The largest deviations are where our rounded-up cells draw the top or right
# edge of an image in the reference's black margin (4x1, gap 4, 134 high: at
# y 130, the reference 0, ours 2.87; 2x4, gap 2, Snake, 133x65: at y 63, the
# reference 0, ours 2.92), and where a column counted from the right shows the
# other edge of the image (1x4, right to left, 130 wide: at x 97, the
# reference 2.94, ours -0.25). The twins bound the pixels of those slivers.
# Magnifications other than by 2 (the second group): the reference's values
# match the cubic filter with the phase of each sample (its position between
# two input pixel centres) rounded to 1/64 of an input pixel (found for #305,
# where ContactSheet 2.0 matched them to 1e-4 that way). Ours filters at the
# exact positions: no setting asks for that rounding, which only lowers the
# accuracy. Measured: at most 0.016 (scale 2.4), on test images of about -1
# to 3. The twins bound every pixel past the tolerance at just above that.
KNOWN = {
    DOCUMENTED: [
        ("ContactSheet 2x3 cells, gap 4, scale 0.5", twin(19, 0.11)),
        ("ContactSheet 2x3 cells, gap 4, Snake, top to bottom",
         twin(19, 0.14)),
        ("ContactSheet 1x4 cells, right to left, 130 wide", twin(34, 3.2)),
        ("ContactSheet 1x4 cells, 129 wide", twin(130, 2.5)),
        ("ContactSheet 2x4 cells, gap 2, Snake, 133x65", twin(130, 3.)),
        ("ContactSheet 1x4 cells, gap 4, 133 wide", twin(89, 1.5)),
        ("ContactSheet 4x1 cells, gap 4, 134 high, from the top",
         twin(237, 2.9)),
        ("ContactSheet 2x4 cells, gap 2, right to left, from the top, "
         "131x67", twin(307, 2.)),
        # magnifications
        ("ContactSheet 1x1 cell, scale 2.4", twin(2441, 0.017)),
        ("ContactSheet 1x1 cell, scale 1.25", twin(1035, 0.011)),
        ("ContactSheet 1x2 cells, scale 1.59, center", twin(3594, 0.0034)),
    ],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "resolution": "width", "rowsColumns": "rows",
    "frameRange": "startframe"}
