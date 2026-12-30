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
 * GridWarp's mesh: the grids of Bézier patches, their tessellation into triangles, and the rasterisation of the
 * destination triangles into a per-pixel map that gives each covered output pixel its source position.
 */

#ifndef openfx_misc_Distortion_GridWarpMesh_h
#define openfx_misc_Distortion_GridWarpMesh_h

#include <cstdint>
#include <string>
#include <vector>

#include "ofxCore.h" // OfxRectI, OfxRectD
#include "ofxsMatrix2D.h"

namespace GridWarpMesh {

struct Point
{
    double x = 0., y = 0.;
};

// A point of a grid: its position and its four tangent offsets (north, south, east, west), which are relative to the
// position: the control point of the curve towards the east neighbour is p + e.
struct GridPoint
{
    Point p, n, s, e, w;
};

// A grid of cols x rows points (at least 2 x 2), in row-major order from the bottom-left, x fastest: the point (i, j)
// is pts[j * cols + i]. Each cell (i, j), 0 <= i < cols - 1, 0 <= j < rows - 1, is a bicubic tensor-product Bézier
// patch (bezierPatchNet).
struct Grid
{
    int cols = 0, rows = 0;
    std::vector<GridPoint> pts;

    const GridPoint& at(int i, int j) const { return pts[static_cast<size_t>(j) * cols + i]; }
    bool valid() const { return cols >= 2 && rows >= 2 && pts.size() == static_cast<size_t>(cols) * rows; }
};

// The default grid: cols x rows points evenly spaced over rect, from its bottom-left corner to its top-right one, with
// tangents of a third of the spacing (north (0, h/3), south (0, -h/3), east (w/3, 0), west (-w/3, 0)).
Grid defaultGrid(const OfxRectD& rect, int cols, int rows);

// (1 - t) a + t b, point by point and tangent by tangent (a and b have the same size).
Grid lerp(const Grid& a, const Grid& b, double t);

// m applied to the point p (with the homogeneous division by z, as Transform3x3 maps its points).
Point mapPoint(const OFX::Matrix3x3& m, const Point& p);

// The grid moved by the transform m: each position, and each tangent's control point (position + tangent), mapped by
// m, the tangents being the differences of the mapped points. For an affine m, the patches are exactly mapped by m.
Grid transformed(const Grid& g, const OFX::Matrix3x3& m);

// The 4 x 4 control net of the cell (i, j), B[a][b], a along x (u, east), b along y (v, north): the corners, the
// corner plus its tangent towards the neighbour on each edge (east and west tangents along u, north and south along v),
// and the four interior points by the zero-twist (parallelogram) rule, B11 = B10 + B01 - B00 at each corner.
void bezierPatchNet(const Grid& g, int i, int j, Point B[4][4]);

// The patch of B at (u, v) in [0, 1]^2: the sum of B_a(u) B_b(v) B[a][b] with the cubic Bernstein polynomials.
Point bezierPatchPoint(const Point B[4][4], double u, double v);

// The spacing of the lines u, in the coordinate of the lines they were taken from, after the line i (or before it): the
// factor of the east tangents (or west ones) of a line that stays, as its curves are cut there. The tangents that point
// out of the grid, at the first and last lines, follow the inner ones.
double lineSpacing(const std::vector<double>& u, int i, bool after);

// The grid cut at other lines: its points are those of the surface of g at (u[i], v[j]), where u and v increase from 0
// to g.cols - 1 and g.rows - 1 (at an integer, the point of g), and its tangents are a third of the derivatives there
// times the spacing. Where a cell of g is only cut in several ones, this is de Casteljau's subdivision: each line of g
// keeps its exact shape. The surface inside the cells may move, as each cell has zero twists of its own. Where a new
// cell covers more than one cell of g, its edges approximate those of g.
Grid resampled(const Grid& g, const std::vector<double>& u, const std::vector<double>& v);

// The factors of the tangents of a and b that face the point p between them, on a row or a column, when p is removed. If p
// was added by resampled(), and neither it nor its tangents were edited since, they give the curve that it was added to:
// p divides that curve as the lengths of its own tangents. Else they share the curve by the distances of p to a and b,
// and don't make a tangent longer than the distance from a to b.
void joinScales(const GridPoint& a, const GridPoint& p, const GridPoint& b, bool row, double scale[2]);

// Which slot (the number in the param names) each point of a grid has: slots[j * cols + i] for the point (i, j). As a
// string: empty if the points are in order (slot k for the point k), else "cols rows slot slot ...".
struct Layout
{
    int cols = 0, rows = 0;
    std::vector<int> slots;

    bool inOrder() const;
    bool operator==(const Layout& o) const { return cols == o.cols && rows == o.rows && slots == o.slots; }
};

std::string layoutToString(const Layout& layout);
// The layout of s for cols x rows points in slotCount slots; the points in order if s is not one (it is for another
// number of points, or a slot is out of range or used twice)
Layout layoutFromString(const std::string& s, int cols, int rows, int slotCount);

// The tessellation of a grid: the patches sampled at u, v = k / resolution, as one lattice of
// ((cols - 1) resolution + 1) x ((rows - 1) resolution + 1) vertices, row-major from the bottom-left. A vertex on an
// edge shared by two cells is computed once, so that neighbouring triangles share it exactly.
struct Lattice
{
    int nx = 0, ny = 0; // vertices along x and y
    int resolution = 1; // sub-quads per cell along each axis
    std::vector<Point> v;

    const Point& at(int I, int J) const { return v[static_cast<size_t>(J) * nx + I]; }
};

Lattice tessellate(const Grid& g, int resolution);

// The bounding box of the lattice's finite vertices (empty, x1 > x2, if there is none).
OfxRectD latticeBounds(const Lattice& l);

// The affine map of a triangle: (x, y) -> (a x + b y + c, d x + e y + f). Its linear part (a, b, d, e) is the
// Jacobian of the map.
struct Affine
{
    double a = 1., b = 0., c = 0., d = 0., e = 1., f = 0.;
};

// The affine map that takes the triangle (d0, d1, d2) to (s0, s1, s2), in *m; false if the first one is degenerate
// (zero or NaN area, or an area within the rounding of its computation), as rasterise tests it.
bool triangleAffine(const Point& d0, const Point& d1, const Point& d2, const Point& s0, const Point& s1, const Point& s2,
                    Affine* m);

// The per-pixel map of a render window: for each pixel, the index of the destination triangle that covers its center
// (-1 if none), and, for each source lattice, the affine map of each triangle from the destination to the source.
struct PixelMap
{
    OfxRectI window = {0, 0, 0, 0};
    std::vector<int32_t> triangle; // (window.y2 - window.y1) x (window.x2 - window.x1), row-major from the bottom
    std::vector<Affine> toSource[2]; // per triangle, to source lattice 0 and 1 (empty if that lattice is not given)

    int32_t triangleAt(int x, int y) const
    {
        if ( (x < window.x1) || (x >= window.x2) || (y < window.y1) || (y >= window.y2) ) {
            return -1;
        }

        return triangle[static_cast<size_t>(y - window.y1) * (window.x2 - window.x1) + (x - window.x1)];
    }
};

// Rasterises the triangles of dst (two per sub-quad, (00, 10, 11) and (00, 11, 01), in cell order, row-major from the
// bottom-left, then in sub-quad order within each cell) over window: a pixel is covered by a triangle whose closure
// contains its center (x + 0.5, y + 0.5), so the outer edge of the grid is point-sampled. Where triangles overlap (a
// folded grid), the later one wins. For each of src0 and src1 that is not null (a lattice of the same size as dst),
// map->toSource gets the affine map of each triangle from dst to that source lattice. Degenerate destination
// triangles (zero area, within its rounding, or NaN) cover nothing. All coordinates are in pixels at the render scale.
void rasterise(const Lattice& dst, const Lattice* src0, const Lattice* src1, const OfxRectI& window, PixelMap* map);
} // namespace GridWarpMesh

#endif // openfx_misc_Distortion_GridWarpMesh_h
