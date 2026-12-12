"""The compatibility cases of ContactSheetOFX (net.sf.openfx.ContactSheetOFX)."""

from cases.common import case, ofx_id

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
    # cells of 20x20 with a gap of 4: the 32x32 images are scaled by 0.5.
    # The columns are 21.33 pixels wide (64 / 3): the last one shows the
    # start of its cell again in the right margin (x 60 to 64), the gap and
    # the left edge of the filtered image; the rows are 20 pixels high
    # ((44 - 4) / 2), and the top margin stays black (#562).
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
    # magnifications other than by 2: the filter phase is rounded to 1/64
    # of an input pixel (#305)
    _contact_sheet("1x1 cell, scale 2.4", 77, 77, 1, 1, ["checker"]),
    _contact_sheet("1x1 cell, scale 1.25", 40, 40, 1, 1, ["checker"]),
    _contact_sheet("1x2 cells, scale 1.59, center", 102, 60, 1, 2,
                   ["ramp", "checker"], center=True),
    # columns that don't divide the width (#562): the cells are 33 (130 / 4
    # rounded) or 32 (129 / 4) pixels wide, but the columns 32.5 or 32.25;
    # each column shows its cell repeated with a period of one cell, the
    # columns counted from the right with Right to Left (in the Snake case,
    # in its second row), and the rows of 32.5 pixels from the bottom
    _contact_sheet("1x4 cells, right to left, 130 wide", 130, 32, 1, 4,
                   ["ramp", "checker", "ramp", "checker"],
                   column_order="RightLeft"),
    _contact_sheet("1x4 cells, 129 wide", 129, 32, 1, 4,
                   ["ramp", "checker", "ramp", "checker"]),
    _contact_sheet("2x4 cells, gap 2, Snake, 133x65", 133, 65, 2, 4,
                   ["ramp", "checker", "ramp", "checker", "checker",
                    "ramp"], gap=2, row_order="TopBottom",
                   column_order="Snake"),
    # a gap of 4: the last column (33.25 pixels) also shows the gap and the
    # left edge of its image again; rows of (134 - 4) / 4 = 32.5 pixels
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

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "resolution": "width", "rowsColumns": "rows",
    "frameRange": "startframe"}
