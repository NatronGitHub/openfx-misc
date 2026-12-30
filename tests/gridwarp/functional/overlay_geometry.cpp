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

// functional_gridwarp_overlay_geometry: the geometry of GridWarp's viewer overlay (Distortion/GridWarpOverlay.h), with
// no host: what the pen hits at several zooms and pixel aspect ratios, the points and tangents that both grids share,
// the marquee, the drags under a grid transform, and the polylines of the grid lines.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "SxCheck.h"

#include "Distortion/GridWarpOverlay.h"

namespace {
using namespace GridWarpOverlay;
using GridWarpMesh::Grid;
using GridWarpMesh::GridPoint;
using GridWarpMesh::Point;
using OFX::Matrix3x3;
using SxCheck::check;

constexpr double kTolerance = 6.;
const Matrix3x3 kIdentity(1., 0., 0., 0., 1., 0., 0., 0., 1.);

bool
isNear(double a,
       double b,
       double tolerance = 1e-9)
{
    return std::fabs(a - b) <= tolerance;
}

Layer
layerOf(const Grid& grid,
        const Matrix3x3& m)
{
    Layer layer;

    layer.visible = true;
    layer.editable = m.inverse(&layer.fromDisplay);
    layer.toDisplay = m;
    layer.grid = grid;
    layer.display = GridWarpMesh::transformed(grid, m);

    return layer;
}

Selection
none(const Grid& g)
{
    return Selection(g.pts.size(), false);
}

bool
isHit(const Hit& hit,
      int grid,
      int point,
      HandleEnum handle)
{
    return hit.grid == grid && hit.point == point && hit.handle == handle;
}

// 4 x 3 points over (0, 0, 300, 200): the points are 100 apart, and the tangents a third of that
const Grid kGrid = GridWarpMesh::defaultGrid({0., 0., 300., 200.}, 4, 3);
constexpr int kInner = 5; // the point (1, 1), at (100, 100)

void
testHitTest()
{
    Layer layers[2] = {Layer(), layerOf(kGrid, kIdentity)};
    Selection selected[2] = {Selection(), none(kGrid)};
    const OfxPointD unit = {1., 1.};

    check(isHit(hitTest(layers, selected, {100., 100.}, unit, kTolerance), 1, kInner, eHandlePoint), "a point under the pen");
    check(isHit(hitTest(layers, selected, {105.5, 94.5}, unit, kTolerance), 1, kInner, eHandlePoint), "a point within 6 pixels");
    check(!hitTest(layers, selected, {106.5, 100.}, unit, kTolerance).valid(), "no point at 6.5 pixels");
    // zoomed in 4 times, and out 4 times; a pixel aspect ratio of 2 (a pixel is 2 wide in canonical coordinates)
    check(!hitTest(layers, selected, {102., 100.}, {0.25, 0.25}, kTolerance).valid(), "zoomed in, 2 is 8 pixels");
    check(isHit(hitTest(layers, selected, {120., 100.}, {4., 4.}, kTolerance), 1, kInner, eHandlePoint), "zoomed out, 20 is 5 pixels");
    check(isHit(hitTest(layers, selected, {110., 100.}, {2., 1.}, kTolerance), 1, kInner, eHandlePoint), "PAR 2, 10 along x is 5 pixels");
    check(!hitTest(layers, selected, {100., 110.}, {2., 1.}, kTolerance).valid(), "PAR 2, 10 along y is 10 pixels");
    check(isHit(hitTest(layers, selected, {155., 100.}, {10., 10.}, kTolerance), 1, kInner + 1, eHandlePoint), "the nearest of two points");

    // the tangents: of the selected points only
    const OfxPointD east = {100. + 100. / 3., 100.};
    check(!hitTest(layers, selected, east, unit, kTolerance).valid(), "no tangent on a point that is not selected");
    selected[1][kInner] = true;
    check(isHit(hitTest(layers, selected, east, unit, kTolerance), 1, kInner, eHandleEast), "the east tangent");
    check(isHit(hitTest(layers, selected, {200. - east.x, 100.}, unit, kTolerance), 1, kInner, eHandleWest), "the west tangent");
    check(isHit(hitTest(layers, selected, {100., east.x}, unit, kTolerance), 1, kInner, eHandleNorth), "the north tangent");
    check(isHit(hitTest(layers, selected, {100., 200. - east.x}, unit, kTolerance), 1, kInner, eHandleSouth), "the south tangent");
    // a tangent of length 0 is under its point, which is hit
    layers[1].display.pts[kInner].e = {0., 0.};
    check(isHit(hitTest(layers, selected, {100., 100.}, unit, kTolerance), 1, kInner, eHandlePoint), "a point before its tangent");
    // the tangents out of the grid
    selected[1].assign(kGrid.pts.size(), true);
    check(!hitTest(layers, selected, {-100. / 3., 0.}, unit, kTolerance).valid(), "no west tangent on the first column");
    check(!hitTest(layers, selected, {0., -100. / 3.}, unit, kTolerance).valid(), "no south tangent on the first row");
    check(!hitTest(layers, selected, {300. + 100. / 3., 200.}, unit, kTolerance).valid(), "no east tangent on the last column");
    check(!hitTest(layers, selected, {300., 200. + 100. / 3.}, unit, kTolerance).valid(), "no north tangent on the last row");

    layers[1].editable = false;
    check(!hitTest(layers, selected, {100., 100.}, unit, kTolerance).valid(), "nothing in a locked grid");
}

void
testCoincident()
{
    Grid moved = kGrid;
    moved.pts[kInner].p.x += 0.4;
    moved.pts[kInner + 1].p.x += 0.6;
    moved.pts[kInner].e.x += 5.;
    Layer layers[2] = {layerOf(kGrid, kIdentity), layerOf(moved, kIdentity)};
    const OfxPointD unit = {1., 1.};
    Hit hit;

    check(!coincidentHit(layers, hit, unit).valid(), "nothing is taken with nothing");
    hit.grid = 0;
    hit.point = kInner;
    check(isHit(coincidentHit(layers, hit, unit), 1, kInner, eHandlePoint), "a point at the same place, from the source");
    check(!coincidentHit(layers, hit, {0.5, 0.5}).valid(), "the same, zoomed in: at another place");
    hit.handle = eHandleEast;
    check(!coincidentHit(layers, hit, unit).valid(), "its east tangent is elsewhere");
    hit.handle = eHandleWest;
    hit.grid = 1;
    check(isHit(coincidentHit(layers, hit, unit), 0, kInner, eHandleWest), "its west tangent, from the destination");
    hit.handle = eHandlePoint;
    hit.point = kInner + 1;
    check(!coincidentHit(layers, hit, unit).valid(), "a point 0.6 pixels away");
    check(!coincidentHit(layers, hit, {10., 10.}).valid(), "zoomed out too, where it looks at the same place");
    Selection selected[2] = {none(kGrid), none(kGrid)};
    selected[0][kInner] = selected[0][kInner + 1] = selected[1][0] = true;
    selectCoincident(layers, unit, selected);
    check(selected[1][kInner] && !selected[1][kInner + 1] && selected[0][0], "the points at the same place as the selected ones");
    check(std::count(selected[0].begin(), selected[0].end(), true) == 3 && std::count(selected[1].begin(), selected[1].end(), true) == 2, "and no other");
    hit.point = 0;
    layers[0].editable = false;
    check(!coincidentHit(layers, hit, unit).valid(), "a locked grid is not taken");
}

void
testMarquee()
{
    const Layer layer = layerOf(kGrid, kIdentity);
    Selection base = none(kGrid);

    base[0] = true;
    const Selection s = marqueeSelection(layer, base, {210., 90.}, {90., 210.}); // from the bottom right to the top left
    for (int k = 0; k < static_cast<int>( s.size() ); ++k) {
        const bool inside = (k == 5) || (k == 6) || (k == 9) || (k == 10);
        check(s[k] == (inside || k == 0), "marquee, point " + std::to_string(k));
    }
    Layer locked = layer;
    locked.editable = false;
    check(marqueeSelection(locked, base, {-10., -10.}, {400., 400.}) == base, "a marquee takes nothing in a locked grid");
    // on the screen, not in the params
    const Layer moved = layerOf( kGrid, Matrix3x3(1., 0., 1000., 0., 1., 0., 0., 0., 1.) );
    check(marqueeSelection(moved, none(kGrid), {-10., -10.}, {400., 400.}) == none(kGrid), "a marquee where the grid was before its transform");
    check(marqueeSelection(moved, none(kGrid), {990., -10.}, {1010., 10.})[0], "a marquee on the transformed grid");
}

// a drag moves on the screen by the pen's motion, and nothing else changes in the params
void
testDrag(const std::string& name,
         const Matrix3x3& m)
{
    const Layer layer = layerOf(kGrid, m);

    check(layer.editable, name + ": the transform has an inverse");
    const OfxPointD delta = {7., -3.};
    Selection points = none(kGrid);
    points[2] = points[kInner] = true;
    const Grid dragged = dragPoints(layer, points, delta);
    const Grid display = GridWarpMesh::transformed(dragged, m);
    for (size_t k = 0; k < kGrid.pts.size(); ++k) {
        const GridPoint& a = kGrid.pts[k];
        const GridPoint& b = dragged.pts[k];
        const std::string what = name + ": drag, point " + std::to_string(k);
        check(isNear(display.pts[k].p.x, layer.display.pts[k].p.x + (points[k] ? delta.x : 0.)) &&
              isNear(display.pts[k].p.y, layer.display.pts[k].p.y + (points[k] ? delta.y : 0.)), what);
        check( points[k] || (a.p.x == b.p.x && a.p.y == b.p.y), what + " is unchanged" );
        for (int h = eHandleNorth; h <= eHandleWest; ++h) {
            const Point& s = tangent(a, static_cast<HandleEnum>(h));
            const Point& t = tangent(b, static_cast<HandleEnum>(h));
            check(s.x == t.x && s.y == t.y, what + ", tangent " + std::to_string(h) + " is unchanged");
        }
    }
    for (int h = eHandleNorth; h <= eHandleWest; ++h) {
        const HandleEnum handle = static_cast<HandleEnum>(h);
        const Grid bent = dragTangent(layer, kInner, handle, delta);
        const Point p = handlePosition(layer.display.pts[kInner], handle);
        const Point q = handlePosition(GridWarpMesh::transformed(bent, m).pts[kInner], handle);
        check(isNear(q.x, p.x + delta.x) && isNear(q.y, p.y + delta.y), name + ": drag of the tangent " + std::to_string(h));
        for (int o = eHandlePoint; o <= eHandleWest; ++o) {
            const Point a = handlePosition(kGrid.pts[kInner], static_cast<HandleEnum>(o));
            const Point b = handlePosition(bent.pts[kInner], static_cast<HandleEnum>(o));
            check(o == h || (a.x == b.x && a.y == b.y), name + ": the tangent " + std::to_string(o) + " is unchanged by the tangent " + std::to_string(h));
        }
    }
}

// the distance from p to the polyline
double
distance(const Point& p,
         const std::vector<OfxPointD>& line)
{
    double d = INFINITY;

    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const double x = line[i + 1].x - line[i].x, y = line[i + 1].y - line[i].y;
        const double l2 = x * x + y * y;
        const double t = (l2 > 0.) ? (std::min)( 1., (std::max)( 0., ( (p.x - line[i].x) * x + (p.y - line[i].y) * y ) / l2 ) ) : 0.;
        d = (std::min)( d, std::hypot(line[i].x + t * x - p.x, line[i].y + t * y - p.y) );
    }

    return d;
}

void
testGridLines()
{
    std::vector<OfxPointD> line;

    gridLine(kGrid, /*alongRow=*/ true, 1, {1., 1.}, &line);
    check(line.size() == 4, "a straight row has one segment per cell");
    gridLine(kGrid, /*alongRow=*/ false, 3, {1., 1.}, &line);
    check(line.size() == 3 && line[0].x == 300. && line[2].y == 200., "a straight column goes from the bottom to the top");

    Grid bent = kGrid;
    bent.pts[kInner].e = {20., 80.};
    bent.pts[kInner].n = {-60., 10.};
    size_t sizes[2];
    const double pixels[2] = {1., 0.1};
    for (int z = 0; z < 2; ++z) {
        const OfxPointD scale = {pixels[z], pixels[z]};
        for (const bool alongRow : {true, false}) {
            gridLine(bent, alongRow, 1, scale, &line);
            sizes[z] = line.size();
            double largest = 0.;
            Point net[4][4];
            GridWarpMesh::bezierPatchNet(bent, 1, 1, net);
            for (int s = 0; s <= 1000; ++s) {
                const Point p = alongRow ? GridWarpMesh::bezierPatchPoint(net, s / 1000., 0.) : GridWarpMesh::bezierPatchPoint(net, 0., s / 1000.);
                largest = (std::max)( largest, distance(p, line) );
            }
            check(largest <= 0.25 * pixels[z], "the polyline is within a quarter of a pixel of the edge of the patch: " + std::to_string(largest));
        }
    }
    check(sizes[1] > sizes[0] && sizes[1] < 70, "a line is cut more when zoomed in");
    bent.pts[kInner].e = {NAN, INFINITY};
    gridLine(bent, /*alongRow=*/ true, 1, {1., 1.}, &line);
    check(line.size() < 70, "a tangent that is not finite");
}
} // namespace

int
main()
{
    testHitTest();
    testCoincident();
    testMarquee();
    testDrag("identity", kIdentity);
    testDrag( "scale, skew and translation", Matrix3x3(2., 0.5, 30., -0.25, 0.5, -20., 0., 0., 1.) );
    testDrag( "perspective", Matrix3x3(1., 0.1, 5., 0., 1.2, 3., 1e-3, 5e-4, 1.) );
    testGridLines();

    return SxCheck::summary("functional_gridwarp_overlay_geometry");
}
