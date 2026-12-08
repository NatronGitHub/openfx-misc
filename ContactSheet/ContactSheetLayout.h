/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2021 The Natron Developers
 * (C) 2013-2018 INRIA
 *
 * openfx-misc is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-misc is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-misc.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * Cell layout and drawing shared by ContactSheet and LayerContactSheet.
 */

#ifndef openfx_misc_ContactSheetLayout_h
#define openfx_misc_ContactSheetLayout_h

#include <cassert>
#include <cstddef>
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsCoords.h"
#include "ofxsFilter.h"

namespace OFX {
namespace ContactSheet {

// The order in which the cells of the grid are populated.
enum class ColumnOrder
{
    eLeftRight, // every row from left to right
    eRightLeft, // every row from right to left
    eSnake,     // alternate directions, starting from left to right
};

// The grid of cells that covers the output RoD, and the order of its cells. Cell number n is in
// the populated row n / columns (row 0 is populated first: the bottom row, or the top row if
// topBottom), at column n % columns of that row in the order given by columnOrder.
struct Grid
{
    int rows = 1;
    int columns = 1;
    bool topBottom = false; // rows are populated from the top downward (else from the bottom upward)
    ColumnOrder columnOrder = ColumnOrder::eLeftRight;
    // vertical shift of all the cells, in rows (up if positive): non-zero to center the populated
    // rows vertically (see rowShiftToCenter())
    double rowShift = 0.;
    // Cells of a whole number of output pixels (ContactSheet 2, see setWholePixelCells()): the
    // width and height of a cell in pixels at render scale 1, or 0 for cells that divide the
    // RoD evenly (ContactSheet 1, LayerContactSheet)
    int cellWidth = 0;
    int cellHeight = 0;
    int gap = 0; // the gap, in pixels at render scale 1, with whole-pixel cells
    double par = 1.; // the pixel aspect ratio of the output, with whole-pixel cells
};

// The size of a cell of n cells over size pixels, with a gap on their left (or bottom) side and on
// the right (or top) side of the sheet: (size - gap) / n, rounded to a whole number of pixels.
// The cells start at the bottom left of the sheet. Rounding up can make the last column (or row)
// end up to n/2 pixels past the output, where it is clipped.
inline int
wholePixelCellSize(int size,
                   int gap,
                   int n)
{
    return (n <= 0) ? 0 : static_cast<int>( std::floor( static_cast<double>(size - gap) / n + 0.5 ) );
}

// Make the cells of grid a whole number of pixels, for an output of width x height pixels at
// render scale 1, with the given gap (in pixels) and pixel aspect ratio.
inline void
setWholePixelCells(Grid* grid,
                   int width,
                   int height,
                   int gap,
                   double par)
{
    grid->cellWidth = wholePixelCellSize(width, gap, grid->columns);
    grid->cellHeight = wholePixelCellSize(height, gap, grid->rows);
    grid->gap = gap;
    grid->par = par;
}

// Whether the grid has whole-pixel cells (ContactSheet 2) in both directions, with a valid pixel
// aspect ratio (else cellRoD() and cellAt() give no cell when cellWidth > 0).
inline bool
hasWholePixelCells(const Grid& grid)
{
    return (grid.cellWidth > 0) && (grid.cellHeight > 0) && (grid.columns > 0) && (grid.rows > 0) && (grid.par > 0.);
}

// The shift that centers the rows that hold the first filledCells cells vertically in the grid:
// half the number of empty rows, towards the empty rows.
inline double
rowShiftToCenter(const Grid& grid,
                 long long filledCells)
{
    if ( (grid.rows <= 0) || (grid.columns <= 0) || (filledCells <= 0) ) {
        return 0.;
    }
    const long long filledRows = (std::min)( static_cast<long long>(grid.rows), (filledCells + grid.columns - 1) / grid.columns );
    const double shift = (grid.rows - filledRows) / 2.;

    // the rows populated first are at the top with topBottom: move them down
    return grid.topBottom ? -shift : shift;
}

// The column of the cell at index c (in population order) in populated row r, from the left.
inline int
displayColumn(const Grid& grid,
              int r,
              int c)
{
    const bool rightLeft = (grid.columnOrder == ColumnOrder::eRightLeft) ||
                           ( (grid.columnOrder == ColumnOrder::eSnake) && (r % 2 == 1) );

    return rightLeft ? (grid.columns - 1 - c) : c;
}

// The row of populated row r, from the bottom (without the row shift).
inline int
displayRow(const Grid& grid,
           int r)
{
    return grid.topBottom ? (grid.rows - 1 - r) : r;
}

// Compute the RoD of cell number "cell" in the grid that covers rod.
// Return false if the cell is beyond the last row.
template<class Index>
inline bool
cellRoD(Index cell,
        const Grid& grid,
        const OfxRectD& rod,
        OfxRectD* cellRect)
{
    const int r = static_cast<int>(cell / grid.columns);
    const int c = static_cast<int>(cell % grid.columns);
    if (r >= grid.rows) {
        return false;
    }
    const double y = displayRow(grid, r) + grid.rowShift;
    const int x = displayColumn(grid, r, c);
    if (grid.cellWidth > 0) {
        if ( !(grid.par > 0.) ) {
            return false; // no cells without a valid pixel aspect ratio: nothing is drawn (see placeInCell())
        }
        // whole-pixel cells, from the bottom left corner of rod
        cellRect->x1 = rod.x1 + x * grid.cellWidth * grid.par;
        cellRect->y1 = rod.y1 + y * grid.cellHeight;
        cellRect->x2 = cellRect->x1 + grid.cellWidth * grid.par;
        cellRect->y2 = cellRect->y1 + grid.cellHeight;

        return true;
    }
    // now compute the four corners of the cell in the rod
    cellRect->x1 = rod.x1 + x * (rod.x2 - rod.x1) / grid.columns;
    cellRect->y1 = rod.y1 + y * (rod.y2 - rod.y1) / grid.rows;
    cellRect->x2 = rod.x1 + (x + 1) * (rod.x2 - rod.x1) / grid.columns;
    cellRect->y2 = rod.y1 + (y + 1) * (rod.y2 - rod.y1) / grid.rows;

    return true;
}

// The same, for a grid with no row shift and with the rows populated from left to right
// (leftright) or from right to left.
template<class Index>
inline bool
cellRoD(Index cell,
        int rows,
        int columns,
        bool topbottom,
        bool leftright,
        const OfxRectD& rod,
        OfxRectD* cellRect)
{
    Grid grid;
    grid.rows = rows;
    grid.columns = columns;
    grid.topBottom = topbottom;
    grid.columnOrder = leftright ? ColumnOrder::eLeftRight : ColumnOrder::eRightLeft;

    return cellRoD(cell, grid, rod, cellRect);
}

// Integer divisions rounded down and up, for b > 0.
constexpr long long
floorDiv(long long a,
         long long b)
{
    return (a >= 0) ? (a / b) : -( (-a + b - 1) / b );
}

constexpr long long
ceilDiv(long long a,
        long long b)
{
    return -floorDiv(-a, b);
}

// Pixels p1 to p2 - 1.
struct PixelSpan
{
    long long p1;
    long long p2;
};

// size pixels split into n equal spans, which are not whole numbers of pixels: span a (a whole
// number, or a half one with a row shift, given as a2 = 2 * a) is the pixels
// [ceil(a * size / n), ceil((a + 1) * size / n)).
constexpr PixelSpan
sheetSpan(long long a2,
          long long size,
          long long n)
{
    return PixelSpan{ ceilDiv(a2 * size, 2 * n), ceilDiv( (a2 + 2) * size, 2 * n ) };
}

// The inverse of sheetSpan(): the whole number k such that pixel p is in span 2 * k + s2 (in halves).
constexpr long long
sheetSpanAt(long long p,
            long long size,
            long long n,
            long long s2)
{
    return floorDiv(2 * p * n - s2 * size, 2 * size);
}

// Whether every pixel around size pixels split into n spans shifted by s2 halves is in the span
// that sheetSpanAt() gives (a compile-time check of the two functions).
constexpr bool
sheetSpansAreInverse(long long size,
                     long long n,
                     long long s2)
{
    for (long long p = -size; p < 2 * size; ++p) {
        const long long k = sheetSpanAt(p, size, n, s2);
        const PixelSpan span = sheetSpan(2 * k + s2, size, n);
        if ( (p < span.p1) || (span.p2 <= p) ) {
            return false;
        }
    }

    return true;
}

// (one evaluation per set, each of 3 * size steps, within the default limits of the compilers)
static_assert(sheetSpansAreInverse(130, 4, 0), "sheetSpanAt() must be the inverse of sheetSpan()");
static_assert(sheetSpansAreInverse(129, 4, 0), "sheetSpanAt() must be the inverse of sheetSpan()");
static_assert(sheetSpansAreInverse(133, 4, 0), "sheetSpanAt() must be the inverse of sheetSpan()");
static_assert(sheetSpansAreInverse(64, 3, 0), "sheetSpanAt() must be the inverse of sheetSpan()");
static_assert(sheetSpansAreInverse(130, 16, 0), "sheetSpanAt() must be the inverse of sheetSpan()");
static_assert(sheetSpansAreInverse(40, 2, 1), "sheetSpanAt() must be the inverse of sheetSpan()");
static_assert(sheetSpansAreInverse(61, 3, -1), "sheetSpanAt() must be the inverse of sheetSpan()");
static_assert(sheetSpansAreInverse(7, 5, 3), "sheetSpanAt() must be the inverse of sheetSpan()");

// The output of a grid with whole-pixel cells, in pixels at render scale 1: its bottom left
// corner, its width, and its height minus the gap at its top (where nothing is drawn).
struct SheetPixels
{
    long long x = 0;
    long long y = 0;
    long long width = 0;
    long long height = 0;
};

inline SheetPixels
sheetPixels(const Grid& grid,
            const OfxRectD& rod)
{
    SheetPixels s;
    s.x = static_cast<long long>( std::floor(rod.x1 / grid.par + 0.5) );
    s.y = static_cast<long long>( std::floor(rod.y1 + 0.5) );
    s.width = static_cast<long long>( std::floor( (rod.x2 - rod.x1) / grid.par + 0.5 ) );
    s.height = static_cast<long long>( std::floor(rod.y2 - rod.y1 + 0.5) ) - grid.gap;

    return s;
}

// The row shift, in halves of a row (it is a whole number of half rows).
inline long long
rowShiftHalves(const Grid& grid)
{
    return std::llround(2. * grid.rowShift);
}

// With whole-pixel cells, the output is split into columns of width / columns pixels and rows of
// (height - gap) / rows pixels (see shownPieces()). The pixels (at render scale 1) of the column and row of the cell at index c of
// populated row r.
inline OfxRectD
shownArea(const Grid& grid,
          const OfxRectD& rod,
          int r,
          int c)
{
    assert( hasWholePixelCells(grid) );
    const SheetPixels s = sheetPixels(grid, rod);
    const int x = displayColumn(grid, r, c);
    OfxRectD shown;
    if (displayColumn(grid, r, 0) == 0) {
        const PixelSpan span = sheetSpan(2LL * x, s.width, grid.columns);
        shown.x1 = static_cast<double>(s.x + span.p1);
        shown.x2 = static_cast<double>(s.x + span.p2);
    } else {
        // from the right
        const PixelSpan span = sheetSpan(2LL * (grid.columns - 1 - x), s.width, grid.columns);
        shown.x1 = static_cast<double>(s.x + s.width - span.p2);
        shown.x2 = static_cast<double>(s.x + s.width - span.p1);
    }
    const PixelSpan span = sheetSpan(2LL * displayRow(grid, r) + rowShiftHalves(grid), s.height, grid.rows);
    shown.y1 = static_cast<double>(s.y + span.p1);
    shown.y2 = static_cast<double>(s.y + span.p2);

    return shown;
}

// The inverse of shownArea(): the number of the cell whose content the output shows at pixel
// (px, py) (at render scale 1). Return false outside the cells and in the gap at the top.
inline bool
shownCellAt(const Grid& grid,
            const OfxRectD& rod,
            long long px,
            long long py,
            long long* cell)
{
    assert( hasWholePixelCells(grid) );
    const SheetPixels s = sheetPixels(grid, rod);
    px -= s.x;
    py -= s.y;
    if ( (px < 0) || (s.width <= px) || (py < 0) || (s.height <= py) ) {
        return false;
    }
    const long long y = sheetSpanAt(py, s.height, grid.rows, rowShiftHalves(grid));
    if ( (y < 0) || (grid.rows <= y) ) {
        return false;
    }
    const int r = displayRow( grid, static_cast<int>(y) ); // displayRow() is its own inverse
    const long long x = (displayColumn(grid, r, 0) == 0) ?
                        sheetSpanAt(px, s.width, grid.columns, 0) :
                        grid.columns - 1 - sheetSpanAt(s.width - 1 - px, s.width, grid.columns, 0);
    if ( (x < 0) || (grid.columns <= x) ) {
        return false;
    }
    const int c = displayColumn( grid, r, static_cast<int>(x) ); // so is displayColumn(), for a given row
    *cell = static_cast<long long>(r) * grid.columns + c;
#ifndef NDEBUG
    const OfxRectD shown = shownArea(grid, rod, r, c);
    assert(shown.x1 <= px + s.x && px + s.x < shown.x2 && shown.y1 <= py + s.y && py + s.y < shown.y2);
#endif

    return true;
}

// The number of the cell at point p of the grid that covers rod (the inverse of cellRoD()): with
// whole-pixel cells, the cell whose content the output shows at p (see shownPieces()).
// Return false if p is outside rod or outside the cells.
inline bool
cellAt(const Grid& grid,
       const OfxRectD& rod,
       const OfxPointD& p,
       long long* cell)
{
    if ( (p.x < rod.x1) || (p.x >= rod.x2) || (p.y < rod.y1) || (p.y >= rod.y2) ) {
        return false;
    }
    if ( (grid.cellWidth > 0) && !hasWholePixelCells(grid) ) {
        // nothing is drawn: no cells without a valid pixel aspect ratio (see cellRoD()), and the
        // cells of no height (more rows than half the pixels) are empty (see placeInCell())
        return false;
    }
    if ( hasWholePixelCells(grid) ) {
        return shownCellAt(grid, rod, static_cast<long long>( std::floor(p.x / grid.par) ),
                           static_cast<long long>( std::floor(p.y) ), cell);
    }
    // cells that divide the RoD evenly
    const double cellw = (rod.x2 - rod.x1) / grid.columns;
    const double cellh = (rod.y2 - rod.y1) / grid.rows;
    if ( (cellw <= 0.) || (cellh <= 0.) ) {
        return false;
    }
    const int x = static_cast<int>( std::floor( (p.x - rod.x1) / cellw ) );
    const int y = static_cast<int>( std::floor( (p.y - rod.y1) / cellh - grid.rowShift ) );
    if ( (x < 0) || (grid.columns <= x) || (y < 0) || (grid.rows <= y) ) {
        return false;
    }
    const int r = displayRow(grid, y); // displayRow() is its own inverse
    const int c = displayColumn(grid, r, x); // so is displayColumn(), for a given row
    *cell = static_cast<long long>(r) * grid.columns + c;

    return true;
}

// Fit the source format in the cell, minus the gap.
// Return the scale factor in *f and the image area in *imageRoD.
inline void
fitRod(const OfxRectD& srcFormatCanonical,
       const OfxRectD& cellRoD,
       int gap,
       bool center,
       double* f,
       OfxRectD* imageRoD)
{
    double sw = srcFormatCanonical.x2 - srcFormatCanonical.x1;
    double sh = srcFormatCanonical.y2 - srcFormatCanonical.y1;
    OfxRectD cRoD = { cellRoD.x1 + gap / 2, cellRoD.y1 + gap/2, cellRoD.x2 - (gap + 1) / 2, cellRoD.y2 - (gap + 1) / 2};
    double cw = (std::max)(1., cRoD.x2 - cRoD.x1);
    double ch = (std::max)(1., cRoD.y2 - cRoD.y1);
    if ( (sw <= 0.) || (sh <= 0.) ) {
        // empty source format (e.g. a disconnected input): an empty image area, instead of
        // *f = ch / 0 and f * sw = inf * 0 = NaN
        *f = 1.;
        imageRoD->x1 = imageRoD->x2 = cRoD.x1;
        imageRoD->y1 = imageRoD->y2 = cRoD.y1;

        return;
    }
    bool fitwidth = sw * ch > sh * cw;
    *f = fitwidth ? (cw/sw) : (ch / sh);
    if (center) {
        imageRoD->x1 = cRoD.x1 + (cw - *f * sw) / 2;
        imageRoD->x2 = cRoD.x2 - (cw - *f * sw) / 2;
        imageRoD->y1 = cRoD.y1 + (ch - *f * sh) / 2;
        imageRoD->y2 = cRoD.y2 - (ch - *f * sh) / 2;
    } else {
        imageRoD->x1 = cRoD.x1;
        imageRoD->x2 = cRoD.x1 + *f * sw;
        imageRoD->y1 = cRoD.y1;
        imageRoD->y2 = cRoD.y1 + *f * sh;
    }
}

#define kContactSheetBitDepthUnsupportedMessage \
    "This plug-in only supports 32-bit floating-point images, but the host gave it images of another bit depth. " \
    "Please set the pixel format (bit depth) of the host project to 32-bit floating point."
#define kContactSheetRowBytesUnsupportedMessage \
    "The host gave this plug-in an image whose row bytes are not a multiple of 4 bytes (one float). " \
    "Please report this to the host developers."

// The plugins only declare eBitDepthFloat, and the pixels are accessed as float: check it in
// release builds too, since a host that ignores kOfxImageEffectPropSupportedPixelDepths
// (e.g. giving 8-bit images) would otherwise make drawImage() write past the end of the buffers.
// If img is not float, post an error message that explains it and throw kOfxStatFailed (the
// render action doc: "kOfxStatFailed, something wrong, but no error code appropriate, plugin to
// post message"). render() clears the message once the output image is float.
// drawImage() uses the row bytes as a stride in floats: they must be a whole number of floats
// (kOfxImagePropRowBytes: "at least sizeof(PIXEL) * (bounds.x2-bounds.x1)", and may be negative).
inline void
checkImageFormat(ImageEffect& effect,
                 const Image& img)
{
    if (img.getPixelDepth() != eBitDepthFloat) {
        effect.setPersistentMessage(Message::eMessageError, "", kContactSheetBitDepthUnsupportedMessage);
        throwSuiteStatusException(kOfxStatFailed);
    }
    if (img.getRowBytes() % static_cast<int>( sizeof(float) ) != 0) {
        effect.setPersistentMessage(Message::eMessageError, "", kContactSheetRowBytesUnsupportedMessage);
        throwSuiteStatusException(kOfxStatFailed);
    }
}

// Resize the whole (float) src image into the imageRoD area of the (float) dst image.
// The caller must check both images with checkImageFormat().
inline void
drawImage(const Image* src,
          Image* dst,
          const OfxRectD& imageRoD,
          const OfxPointD& renderScale,
          double dstPar)
{
    assert(dst->getPixelDepth() == eBitDepthFloat && src->getPixelDepth() == eBitDepthFloat);
    assert(dst->getRowBytes() % static_cast<int>( sizeof(float) ) == 0 &&
           src->getRowBytes() % static_cast<int>( sizeof(float) ) == 0);
    const OfxRectI& dstBounds = dst->getBounds();
    float* b = (float*)dst->getPixelData();
    const size_t bwidth = dstBounds.x2 - dstBounds.x1;
    const size_t bheight = dstBounds.y2 - dstBounds.y1;
    const size_t bxstride = dst->getPixelComponentCount();
    // Rows may be padded, and row bytes may be negative (kOfxImagePropRowBytes): use them, not
    // width * components. getPixelData() is row bounds.y1, the lower left corner
    // (kOfxImagePropData); with negative row bytes, it is not the lowest address.
    const std::ptrdiff_t bystride = dst->getRowBytes() / static_cast<std::ptrdiff_t>( sizeof(float) );

    const OfxRectI& srcBounds = src->getBounds();
    const float* a = (const float*)src->getPixelData();
    const size_t awidth = srcBounds.x2 - srcBounds.x1;
    const size_t aheight = srcBounds.y2 - srcBounds.y1;
    const size_t axstride = src->getPixelComponentCount();
    const std::ptrdiff_t aystride = src->getRowBytes() / static_cast<std::ptrdiff_t>( sizeof(float) );
    const size_t depth = (std::min)(axstride, bxstride);
    const OfxRectD from = {0., 0., (double)awidth, (double)aheight};
    OfxRectI to;
    Coords::toPixelEnclosing(imageRoD, renderScale, dstPar, &to);
    to.x1 -= dstBounds.x1;
    to.y1 -= dstBounds.y1;
    to.x2 -= dstBounds.x1;
    to.y2 -= dstBounds.y1;

    ofxsFilterResize2d(a, awidth, aheight, axstride, aystride, depth,
                       from, /*zeroOutside=*/false,
                       b, bwidth, bheight, bxstride, bystride,
                       to);
}

// ContactSheet 2: where the image of an input goes in a whole-pixel cell (see setWholePixelCells()).
// The positions are in output pixels at render scale 1.
struct Placement
{
    OfxRectD cell = {0., 0., 0., 0.}; // the cell, which clips the image and its filtered edges
    double x0 = 0.; // the bottom left corner of the image (not a whole pixel with Center)
    double y0 = 0.;
    double scaleX = 1.; // output pixels per input pixel
    double scaleY = 1.;
};

// The placement of an input whose format is srcFormat (in its pixels, of aspect ratio srcPar) in
// the cell cellCanonical of a grid with whole-pixel cells, for an output of aspect ratio dstPar:
// the image is scaled to fit the cell minus the gap on its left and bottom sides, keeping its
// aspect ratio, and it is at the bottom left of that area, or centred in it.
// Nothing (std::nullopt) if nothing is drawn: an empty format, or a gap that fills the cell.
inline std::optional<Placement>
placeInCell(const OfxRectI& srcFormat,
            double srcPar,
            const OfxRectD& cellCanonical,
            int gap,
            bool center,
            double dstPar)
{
    if ( !(srcPar > 0.) || !(dstPar > 0.) ) {
        return std::nullopt;
    }
    const double sw = srcFormat.x2 - srcFormat.x1; // in input pixels
    const double sh = srcFormat.y2 - srcFormat.y1;
    Placement p;
    // the cell is a whole number of pixels: remove the rounding errors of the canonical coordinates
    p.cell.x1 = std::floor(cellCanonical.x1 / dstPar + 0.5);
    p.cell.x2 = std::floor(cellCanonical.x2 / dstPar + 0.5);
    p.cell.y1 = std::floor(cellCanonical.y1 + 0.5);
    p.cell.y2 = std::floor(cellCanonical.y2 + 0.5);
    const double aw = p.cell.x2 - p.cell.x1 - gap; // the area of the image, in output pixels
    const double ah = p.cell.y2 - p.cell.y1 - gap;
    if ( (sw <= 0.) || (sh <= 0.) || (aw <= 0.) || (ah <= 0.) ) {
        return std::nullopt;
    }
    // the scale of the canonical coordinates
    const double f = (std::min)( (aw * dstPar) / (sw * srcPar), ah / sh );
    const double w = sw * srcPar * f / dstPar; // the size of the image, in output pixels
    const double h = sh * f;
    p.x0 = p.cell.x1 + gap + (center ? (aw - w) / 2 : 0.);
    p.y0 = p.cell.y1 + gap + (center ? (ah - h) / 2 : 0.);
    p.scaleX = w / sw;
    p.scaleY = h / sh;

    return p;
}

// With whole-pixel cells, the output is still split into columns of equal widths (width / columns),
// and the output minus the gap at its top into rows of equal heights ((height - gap) / rows): these
// are not whole numbers of pixels when the cells don't divide them, and the cells and the columns
// then drift apart by up to the gap plus (columns - 1) / 2 pixels (the rows by up to
// (rows - 1) / 2 pixels). Each column (and row) shows the content
// of its cell (its gap, its image and the rest of the cell), repeated with the period of the cell
// size: where the column starts before its cell, it shows the end of the cell, and where it ends
// after its cell, the start of the cell (the gap, then the left edge of the image). In a row filled
// from right to left, the columns are counted from the right side of the output; the rows are
// always counted from the bottom, and nothing is drawn in the gap at the top of the output.
// The pieces of p (the placement of the image of cell number "cell" of grid, in the output rod)
// that the output shows: p shifted by whole cells and clipped to the column and the row of the
// cell. Only p (unchanged) for a grid without whole-pixel cells.
template<class Index>
inline std::vector<Placement>
shownPieces(Index cell,
            const Grid& grid,
            const OfxRectD& rod,
            const Placement& p)
{
    std::vector<Placement> pieces;
    if ( !hasWholePixelCells(grid) ) {
        pieces.push_back(p);

        return pieces;
    }
    const OfxRectD shown = shownArea(grid, rod, static_cast<int>(cell / grid.columns), static_cast<int>(cell % grid.columns));
    const double cw = grid.cellWidth;
    const double ch = grid.cellHeight;
    // the shifts (in cells) for which the shifted cell may meet shown
    const int kx1 = static_cast<int>( std::floor( (shown.x1 - p.cell.x2) / cw ) );
    const int kx2 = static_cast<int>( std::ceil( (shown.x2 - p.cell.x1) / cw ) );
    const int ky1 = static_cast<int>( std::floor( (shown.y1 - p.cell.y2) / ch ) );
    const int ky2 = static_cast<int>( std::ceil( (shown.y2 - p.cell.y1) / ch ) );
    for (int ky = ky1; ky <= ky2; ++ky) {
        for (int kx = kx1; kx <= kx2; ++kx) {
            Placement q = p;
            q.cell.x1 += kx * cw;
            q.cell.x2 += kx * cw;
            q.cell.y1 += ky * ch;
            q.cell.y2 += ky * ch;
            q.x0 += kx * cw;
            q.y0 += ky * ch;
            if ( Coords::rectIntersection(q.cell, shown, &q.cell) && !Coords::rectIsEmpty(q.cell) ) {
                pieces.push_back(q);
            }
        }
    }

    return pieces;
} // shownPieces

// The output pixels at renderScale of a cell (or piece) given in output pixels at render scale 1:
// adjacent cells give adjacent windows.
inline OfxRectI
cellWindow(const OfxRectD& cell,
           const OfxPointD& renderScale)
{
    OfxRectI win;
    win.x1 = static_cast<int>( std::floor(cell.x1 * renderScale.x + 0.5) );
    win.y1 = static_cast<int>( std::floor(cell.y1 * renderScale.y + 0.5) );
    win.x2 = static_cast<int>( std::floor(cell.x2 * renderScale.x + 0.5) );
    win.y2 = static_cast<int>( std::floor(cell.y2 * renderScale.y + 0.5) );

    return win;
}

// Whether one of the pieces meets the render window (in output pixels at renderScale), in the
// window that drawPlacedImage() draws.
inline bool
piecesMeetWindow(const std::vector<Placement>& pieces,
                 const OfxRectI& renderWindow,
                 const OfxPointD& renderScale)
{
    for (const Placement& q : pieces) {
        OfxRectI meet;
        if ( Coords::rectIntersection(cellWindow(q.cell, renderScale), renderWindow, &meet) && !Coords::rectIsEmpty(meet) ) {
            return true;
        }
    }

    return false;
}

// The resampling filter of ContactSheet 2 is the cubic BC-spline with B = 0 and C = 0
// (2|x|^3 - 3|x|^2 + 1 on [-1, 1], ofxsFilterBCKernel(0, 0, x)), widened by the minification:
// its support, in input pixels on each side, for scale output pixels per input pixel.
inline double
filterRadius(double scale)
{
    return (std::max)(1., 1. / scale);
}

// When magnifying, the filter phase (the position of a sample between two input pixel centres) is
// rounded to 1/kFilterPhases of an input pixel, which matches the tests/nuke reference (a
// magnification by 2.4 differed by about 1% of the contrast without it). Minifications use the
// exact positions.
constexpr double kFilterPhases = 64.;

// The position u (in input pixel coordinates: input pixel j covers [j, j + 1)) at which a sample
// is filtered, for scale output pixels per input pixel.
inline double
filterPosition(double u,
               double scale)
{
    if ( !(scale > 1.) ) {
        return u;
    }
    const double c = u - 0.5; // from the centre of input pixel 0
    const double j = std::floor(c);

    return j + std::floor( (c - j) * kFilterPhases + 0.5 ) / kFilterPhases + 0.5;
}

// The filter taps of n output samples along one axis: sample i reads the input pixels
// index[offset[i]] to index[offset[i + 1] - 1], with the weights weight[...]. Only the input
// pixels in [lo, hi) and with a non-zero weight are taps (so that a NaN at a zero weight does not
// spread); the weights are divided by the sum of the weights of all the pixels in the support,
// also those outside [lo, hi): the input is black outside.
struct FilterTaps
{
    std::vector<std::size_t> offset; // n + 1 entries
    std::vector<int> index;
    std::vector<float> weight;
};

// The taps of the output samples whose centres are at u0 + i / scale (i in [0, n); see filterPosition()), in input pixel
// coordinates (input pixel j covers [j, j + 1)), for scale output pixels per input pixel.
inline FilterTaps
filterTaps(double u0,
           double scale,
           int n,
           int lo,
           int hi)
{
    FilterTaps taps;
    taps.offset.reserve(n + 1);
    taps.offset.push_back(0);
    const double r = filterRadius(scale);
    for (int i = 0; i < n; ++i) {
        const double u = filterPosition(u0 + i / scale, scale);
        if (std::fabs(u) < 1e9) { // else too far (or NaN): no tap
            const int j1 = static_cast<int>( std::floor(u - r - 0.5) );
            const int j2 = static_cast<int>( std::ceil(u + r - 0.5) );
            double total = 0.;
            for (int j = j1; j <= j2; ++j) {
                total += ofxsFilterBCKernel( 0., 0., (u - (j + 0.5)) / r );
            }
            if (total > 0.) {
                for (int j = (std::max)(j1, lo); j <= j2 && j < hi; ++j) {
                    const double w = ofxsFilterBCKernel( 0., 0., (u - (j + 0.5)) / r );
                    if (w != 0.) {
                        taps.index.push_back(j);
                        taps.weight.push_back( static_cast<float>(w / total) );
                    }
                }
            }
        }
        taps.offset.push_back( taps.index.size() );
    }

    return taps;
}

// The region of the input that drawPlacedImage() reads for the output area outputCanonical (both
// in canonical coordinates), at renderScale, for an input of format srcFormat (in its pixels at
// render scale 1, of aspect ratio srcPar) placed by p in an output of aspect ratio dstPar.
// Nothing (std::nullopt) if it reads nothing.
inline std::optional<OfxRectD>
placedImageRoI(const OfxRectD& outputCanonical,
               const Placement& p,
               const OfxRectI& srcFormat,
               double srcPar,
               double dstPar,
               const OfxPointD& renderScale)
{
    // the output pixels of the cell in the output area
    OfxRectD area = { outputCanonical.x1 / dstPar, outputCanonical.y1, outputCanonical.x2 / dstPar, outputCanonical.y2 };
    if ( !Coords::rectIntersection(area, p.cell, &area) ) {
        return std::nullopt;
    }
    // in input pixels at render scale 1, with the filter support: drawPlacedImage() reads
    // filterRadius() + 0.5 input pixels at renderScale around each sample, plus a margin
    const double rx = (filterRadius(p.scaleX) + 1.) / renderScale.x;
    const double ry = (filterRadius(p.scaleY) + 1.) / renderScale.y;
    OfxRectD roi;
    roi.x1 = ( srcFormat.x1 + (area.x1 - p.x0) / p.scaleX - rx ) * srcPar;
    roi.x2 = ( srcFormat.x1 + (area.x2 - p.x0) / p.scaleX + rx ) * srcPar;
    roi.y1 = srcFormat.y1 + (area.y1 - p.y0) / p.scaleY - ry;
    roi.y2 = srcFormat.y1 + (area.y2 - p.y0) / p.scaleY + ry;

    return roi;
}

// The first pass of drawPlacedImage(): the input rows rowMin to rowMax of the (float) src image,
// resampled horizontally with xTaps; depth components per sample.
inline std::vector<float>
resampleRows(const Image& src,
             const FilterTaps& xTaps,
             int rowMin,
             int rowMax,
             int depth)
{
    const int width = static_cast<int>(xTaps.offset.size()) - 1;
    const std::size_t rowSize = static_cast<std::size_t>(width) * depth;
    std::vector<float> rows(static_cast<std::size_t>(rowMax - rowMin + 1) * rowSize, 0.f);
    const OfxRectI& sb = src.getBounds();
    const int srcComponents = src.getPixelComponentCount();
    for (int j = rowMin; j <= rowMax; ++j) {
        const float* srcRow = static_cast<const float*>( src.getPixelAddress(sb.x1, j) );
        if (!srcRow) {
            continue;
        }
        float* out = &rows[static_cast<std::size_t>(j - rowMin) * rowSize];
        for (int i = 0; i < width; ++i, out += depth) {
            for (std::size_t t = xTaps.offset[i]; t < xTaps.offset[i + 1]; ++t) {
                const float* pix = srcRow + static_cast<std::ptrdiff_t>(xTaps.index[t] - sb.x1) * srcComponents;
                for (int c = 0; c < depth; ++c) {
                    out[c] += xTaps.weight[t] * pix[c];
                }
            }
        }
    }

    return rows;
}

// The second pass of drawPlacedImage(): the rows of resampleRows() (input rows from rowMin),
// resampled vertically with yTaps, into the window win of the (float) dst image.
inline void
resampleColumns(const std::vector<float>& rows,
                int rowMin,
                const FilterTaps& yTaps,
                const OfxRectI& win,
                int depth,
                Image* dst)
{
    const int width = win.x2 - win.x1;
    const std::size_t rowSize = static_cast<std::size_t>(width) * depth;
    const int dstComponents = dst->getPixelComponentCount();
    for (int k = 0; k < win.y2 - win.y1; ++k) {
        float* dpix = static_cast<float*>( dst->getPixelAddress(win.x1, win.y1 + k) );
        if (!dpix) {
            continue;
        }
        for (int i = 0; i < width; ++i, dpix += dstComponents) {
            for (int c = 0; c < depth; ++c) {
                dpix[c] = 0.f;
            }
            for (std::size_t t = yTaps.offset[k]; t < yTaps.offset[k + 1]; ++t) {
                const float* in = &rows[static_cast<std::size_t>(yTaps.index[t] - rowMin) * rowSize + static_cast<std::size_t>(i) * depth];
                for (int c = 0; c < depth; ++c) {
                    dpix[c] += yTaps.weight[t] * in[c];
                }
            }
        }
    }
}

// Draw the (float) src image, placed by p, in the (float) dst image, inside the cell of p and the
// renderWindow (in dst pixels). srcFormat is the format of the input, in its pixels at render
// scale 1. Both images are at renderScale; src is black outside its bounds.
// The caller must check both images with checkImageFormat().
inline void
drawPlacedImage(const Image* src,
                Image* dst,
                const Placement& p,
                const OfxRectI& srcFormat,
                const OfxRectI& renderWindow,
                const OfxPointD& renderScale)
{
    assert(dst->getPixelDepth() == eBitDepthFloat && src->getPixelDepth() == eBitDepthFloat);
    // the cell, in dst pixels at renderScale
    OfxRectI win = cellWindow(p.cell, renderScale);
    if ( !Coords::rectIntersection(win, renderWindow, &win) ||
         !Coords::rectIntersection(win, dst->getBounds(), &win) ) {
        return;
    }
    const OfxRectI& sb = src->getBounds();
    if ( (sb.x2 <= sb.x1) || (sb.y2 <= sb.y1) ) {
        return;
    }
    const int depth = (std::min)( src->getPixelComponentCount(), dst->getPixelComponentCount() );
    // the input pixel coordinates of the output pixel centres: the bottom left corner of the image
    // is at the bottom left corner of the input format
    const FilterTaps xTaps = filterTaps(srcFormat.x1 * renderScale.x + (win.x1 + 0.5 - p.x0 * renderScale.x) / p.scaleX,
                                        p.scaleX, win.x2 - win.x1, sb.x1, sb.x2);
    const FilterTaps yTaps = filterTaps(srcFormat.y1 * renderScale.y + (win.y1 + 0.5 - p.y0 * renderScale.y) / p.scaleY,
                                        p.scaleY, win.y2 - win.y1, sb.y1, sb.y2);
    if ( yTaps.index.empty() ) {
        return;
    }
    const auto rowRange = std::minmax_element( yTaps.index.begin(), yTaps.index.end() );
    const int rowMin = *rowRange.first;
    const std::vector<float> rows = resampleRows(*src, xTaps, rowMin, *rowRange.second, depth);
    resampleColumns(rows, rowMin, yTaps, win, depth, dst);
} // drawPlacedImage

// Draw the pieces (see shownPieces()) of the (float) src image, whose format is srcFormat, in the
// (float) dst image, after checking src with checkImageFormat().
inline void
drawPieces(ImageEffect& effect,
           const Image& src,
           Image* dst,
           const std::vector<Placement>& pieces,
           const OfxRectI& srcFormat,
           const OfxRectI& renderWindow,
           const OfxPointD& renderScale)
{
    checkImageFormat(effect, src);
    for (const Placement& piece : pieces) {
        drawPlacedImage(&src, dst, piece, srcFormat, renderWindow, renderScale);
    }
}

} // namespace ContactSheet
} // namespace OFX

#endif // openfx_misc_ContactSheetLayout_h
