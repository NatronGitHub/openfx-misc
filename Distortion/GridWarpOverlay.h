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
 * The geometry of GridWarp's viewer overlay: what the pen hits, the marquee, the drag of points and tangents, and the
 * polylines of the grid lines. It calls no host function and draws nothing (GridWarp.cpp has the interact), so that
 * it is tested without a viewer (tests/gridwarp/functional/overlay_geometry.cpp).
 *
 * Positions are canonical coordinates, as the pen's are; pixelScale is the size of a screen pixel in them
 * (kOfxInteractPropPixelScale), which has the zoom and the pixel aspect ratio.
 */

#ifndef openfx_misc_Distortion_GridWarpOverlay_h
#define openfx_misc_Distortion_GridWarpOverlay_h

#include <string>
#include <vector>

#include "ofxCore.h" // OfxPointD
#include "ofxsMatrix2D.h"

#include "GridWarpMesh.h"

namespace GridWarpOverlay {
using GridWarpMesh::Point;

// What the pen can take of a grid point: the point, or the end of one of its tangents
enum HandleEnum
{
    eHandlePoint = 0,
    eHandleNorth,
    eHandleSouth,
    eHandleEast,
    eHandleWest,
    eHandleCount,
};

// One flag per point of a grid
using Selection = std::vector<bool>;

// One of the two grids, as the overlay shows it
struct Layer
{
    bool visible = false;
    bool editable = false; // visible, not locked, and moved by a transform that has an inverse
    OFX::Matrix3x3 toDisplay; // the grid's transform
    OFX::Matrix3x3 fromDisplay; // its inverse, if editable
    GridWarpMesh::Grid grid; // as the params have it; empty if not visible
    GridWarpMesh::Grid display; // moved by toDisplay: what is drawn and hit
};

struct Hit
{
    int grid = -1; // 0 the source, 1 the destination, -1 nothing
    int point = -1;
    HandleEnum handle = eHandlePoint;

    bool valid() const { return grid >= 0; }
    bool operator==(const Hit& o) const { return grid == o.grid && point == o.point && handle == o.handle; }
    bool operator!=(const Hit& o) const { return !(*this == o); }
};

// The tangent of p that the handle h (not eHandlePoint) moves
const GridWarpMesh::Point& tangent(const GridWarpMesh::GridPoint& p, HandleEnum h);

// The position of the handle h of the point p
GridWarpMesh::Point handlePosition(const GridWarpMesh::GridPoint& p, HandleEnum h);

// Where that handle is drawn and hit in the grid display: at its position, but a tangent of length 0 (less than half a
// screen pixel) would be under its point, so it is 12 screen pixels away, towards the neighbour that it goes to
GridWarpMesh::Point shownHandlePosition(const GridWarpMesh::Grid& display, int point, HandleEnum h, const OfxPointD& pixelScale);

// false for the tangents that point out of the grid, which bend no curve: they are neither drawn nor hit
bool hasHandle(const GridWarpMesh::Grid& g, int point, HandleEnum h);

// What is under the pen: the nearest point of the editable layers, or tangent of their selected points, within
// tolerance screen pixels along x and y. At the same distance, a point comes before a tangent.
Hit hitTest(const Layer layers[2], const Selection selected[2], const OfxPointD& pen, const OfxPointD& pixelScale,
            double tolerance);

// The same point or tangent of the other grid, if that grid is editable and has it at the same place: the pen takes
// both. Else an invalid Hit. The same place is within half a pixel of the screen, and within half a pixel of the image,
// so that zooming out doesn't join the points of a small warp.
Hit coincidentHit(const Layer layers[2], const Hit& hit, const OfxPointD& pixelScale);

// Selects each point at the same place (coincidentHit()) as a selected point of the other grid
void selectCoincident(const Layer layers[2], const OfxPointD& pixelScale, Selection selected[2]);

// The points selected by a marquee between the opposite corners a and b: those of base, and the points of the layer
// inside it, if the layer is editable.
Selection marqueeSelection(const Layer& layer, const Selection& base, const OfxPointD& a, const OfxPointD& b);

// The grid of the layer, as the params have it, when the pen has moved by delta: each of the points moves by delta on
// the screen, with its tangents unchanged
GridWarpMesh::Grid dragPoints(const Layer& layer, const Selection& points, const OfxPointD& delta);

// ... and the same when the pen drags the end of one tangent, to the point end of the screen
GridWarpMesh::Grid dragTangent(const Layer& layer, int point, HandleEnum h, const Point& end);

// The handles of the box around the selected points: its centre moves them, the 8 on its sides and corners scale them, and
// the one above it turns them
enum BoxHandleEnum
{
    eBoxHandleNone = 0,
    eBoxHandleCenter,
    eBoxHandleRotate,
    eBoxHandleEast,
    eBoxHandleNorthEast,
    eBoxHandleNorth,
    eBoxHandleNorthWest,
    eBoxHandleWest,
    eBoxHandleSouthWest,
    eBoxHandleSouth,
    eBoxHandleSouthEast,
    eBoxHandleCount,
};

struct Box
{
    bool valid = false; // points at two places at least are selected
    Point center; // of the points, and of the box: the transforms are about it
    Point half; // half the size of the box, which is a bit larger than the points' bounds
    double rotateY = 0.; // the rotation handle is at center + (0, rotateY)
};

// The box around the selected points of the editable layers, on the screen
Box selectionBox(const Layer layers[2], const Selection selected[2], const OfxPointD& pixelScale);

Point boxHandlePosition(const Box& box, BoxHandleEnum h);

// The nearest handle of the box within tolerance screen pixels along x and y
BoxHandleEnum hitBox(const Box& box, const OfxPointD& pen, const OfxPointD& pixelScale, double tolerance);

// The transform, on the screen, when the pen has moved the handle h by delta. With uniform, the scale is the same along x
// and y.
OFX::Matrix3x3 boxTransform(const Box& box, BoxHandleEnum h, const OfxPointD& delta, bool uniform);

// The grid of the layer, as the params have it, with the given points and their tangents transformed on the screen by m
GridWarpMesh::Grid transformPoints(const Layer& layer, const Selection& points, const OFX::Matrix3x3& m);

// A place on a line of a grid
struct LineHit
{
    int grid = -1; // 0 the source, 1 the destination, -1 nothing
    bool row = false; // on a row, or on a column
    int line = 0; // which one
    double u = 0.; // where along it, in the coordinate of the lines that it crosses: 1.5 is halfway between 1 and 2

    bool valid() const { return grid >= 0; }
    bool operator==(const LineHit& o) const { return grid == o.grid && row == o.row && line == o.line && u == o.u; }
    bool operator!=(const LineHit& o) const { return !(*this == o); }
};

// The nearest line of the editable layers within tolerance screen pixels of the pen. None where a point of such a layer
// is within tolerance along x and y: a row and a column cross there.
LineHit hitLine(const Layer layers[2], const OfxPointD& pen, const OfxPointD& pixelScale, double tolerance);

// The polyline of a grid line, from its first point to its last one: the row j (alongRow) or the column j. A curve
// is cut so that the polyline stays within a quarter of a screen pixel of it, and a straight one is not cut.
void gridLine(const GridWarpMesh::Grid& g, bool alongRow, int j, const OfxPointD& pixelScale, std::vector<OfxPointD>* line);

// The label of the point k of g: "column,row", from 1, from the bottom left
std::string pointLabel(const GridWarpMesh::Grid& g, int k);
} // namespace GridWarpOverlay

#endif // openfx_misc_Distortion_GridWarpOverlay_h
