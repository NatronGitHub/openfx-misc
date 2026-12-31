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
// the marquee, the drags under a grid transform, and the polylines of the grid lines; and of the grids that its tools
// resample (Distortion/GridWarpMesh.h).
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <clocale>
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
    // a tangent of length 0 is 12 screen pixels long, towards the next point; or along x or y if that one is at the same place
    layers[1].display.pts[kInner].e = layers[1].display.pts[kInner].s = {0., 0.};
    layers[1].display.pts[kInner + 1].p = {130., 140.};
    check(isHit(hitTest(layers, selected, {100., 100.}, unit, kTolerance), 1, kInner, eHandlePoint), "a point before its tangent");
    layers[1].display.pts[kInner - 4].p = {100., 100.};
    check(isHit(hitTest(layers, selected, {100. + 0.6 * 12., 100. + 0.8 * 12.}, unit, kTolerance), 1, kInner, eHandleEast), "an east tangent of length 0");
    check(isHit(hitTest(layers, selected, {100., 76.}, {2., 2.}, 1.), 1, kInner, eHandleSouth), "a south one, to a point at the same place, zoomed out");
    layers[1].display.pts[kInner].e = {0.6, 0.};
    check(shownHandlePosition(layers[1].display, kInner, eHandleEast, unit).x == 100.6, "a tangent of 0.6 pixels is where it is");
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
        const Point p = handlePosition(layer.display.pts[kInner], handle);
        const Grid bent = dragTangent(layer, kInner, handle, {p.x + delta.x, p.y + delta.y});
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

// a bent grid of 4 x 3 points: every point and tangent is off the regular grid
Grid
bentGrid()
{
    Grid g = kGrid;
    for (size_t k = 0; k < g.pts.size(); ++k) {
        GridPoint& p = g.pts[k];
        int i = 0;
        for (Point* q : {&p.p, &p.n, &p.s, &p.e, &p.w}) {
            q->x += 12. * std::sin(1. + 3. * k + 5. * i);
            q->y += 12. * std::cos(2. + 7. * k + 3. * i);
            ++i;
        }
    }

    return g;
}

// the point of the grid at (u, v), in the coordinates of its lines
Point
surface(const Grid& g,
        double u,
        double v)
{
    const int i = (std::min)(static_cast<int>(u), g.cols - 2), j = (std::min)(static_cast<int>(v), g.rows - 2);
    Point net[4][4];
    GridWarpMesh::bezierPatchNet(g, i, j, net);

    return GridWarpMesh::bezierPatchPoint(net, u - i, v - j);
}

double
gap(const Point& a,
    const Point& b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

// where the coordinate x of the lines u is in the lines that they were taken from
double
oldCoordinate(const std::vector<double>& u,
              double x)
{
    const int i = (std::min)( static_cast<int>(x), static_cast<int>( u.size() ) - 2 );

    return u[i] + (x - i) * (u[i + 1] - u[i]);
}

void
testResampled()
{
    const Grid g = bentGrid();
    const std::vector<double> all = {0., 1., 2., 3.}, rows = {0., 1., 2.};
    const std::vector<double> u = {0., 1., 1.3, 2., 2.5, 3.}, v = {0., 0.25, 1., 2.};
    const Grid cut = GridWarpMesh::resampled(g, u, v);

    check(cut.valid() && cut.cols == 6 && cut.rows == 4, "the size of a cut grid");
    double old = 0., added = 0.;
    for (int s = 0; s <= 300; ++s) {
        const double t = s / 300.;
        const double x = t * (cut.cols - 1), y = t * (cut.rows - 1);
        for (int j : {0, 2, 3}) { // the rows of g
            old = (std::max)( old, gap( surface(cut, x, j), surface(g, oldCoordinate(u, x), v[j]) ) );
        }
        for (int i : {0, 1, 3, 5}) { // its columns
            old = (std::max)( old, gap( surface(cut, i, y), surface(g, u[i], oldCoordinate(v, y)) ) );
        }
        for (int i : {2, 4}) {
            added = (std::max)( added, gap( surface(cut, i, y), surface(g, u[i], oldCoordinate(v, y)) ) );
        }
        added = (std::max)( added, gap( surface(cut, x, 1), surface(g, oldCoordinate(u, x), v[1]) ) );
    }
    check(old < 1e-9, "the lines of a cut grid keep their shape: " + std::to_string(old));
    // the new lines too, where only one direction is cut: there are no other new lines to cross
    const Grid columns = GridWarpMesh::resampled(g, u, rows);
    double line = 0.;
    for (int s = 0; s <= 300; ++s) {
        const double y = 2. * s / 300.;
        line = (std::max)( line, gap( surface(columns, 2, y), surface(g, u[2], y) ) );
    }
    check(line < 1e-9, "a new line is on the surface: " + std::to_string(line));
    check(added < 1e-9, "also where rows are cut too: " + std::to_string(added));

    const Grid same = GridWarpMesh::resampled(g, all, rows);
    double different = 0.;
    for (size_t k = 0; k < g.pts.size(); ++k) {
        for (int h = eHandlePoint; h <= eHandleWest; ++h) {
            different = (std::max)( different, gap( handlePosition(g.pts[k], static_cast<HandleEnum>(h)), handlePosition(same.pts[k], static_cast<HandleEnum>(h)) ) );
        }
    }
    check(different == 0., "the same lines give the same grid");

    // a regular grid stays regular at any size
    const Grid regular = GridWarpMesh::resampled(kGrid, {0., 0.75, 1.5, 2.25, 3.}, {0., 2. / 3., 4. / 3., 2.});
    const Grid expected = GridWarpMesh::defaultGrid({0., 0., 300., 200.}, 5, 4);
    different = 0.;
    for (size_t k = 0; k < expected.pts.size(); ++k) {
        for (int h = eHandlePoint; h <= eHandleWest; ++h) {
            different = (std::max)( different, gap( handlePosition(regular.pts[k], static_cast<HandleEnum>(h)), handlePosition(expected.pts[k], static_cast<HandleEnum>(h)) ) );
        }
    }
    check(different < 1e-9, "a regular grid at other lines is regular: " + std::to_string(different));

    // fewer lines: the corners stay, and the lines are close to the old ones
    const Grid coarse = GridWarpMesh::resampled(g, {0., 1.5, 3.}, {0., 2.});
    check(gap(coarse.pts[5].p, g.pts[11].p) == 0. && gap( coarse.pts[1].p, surface(g, 1.5, 0.) ) < 1e-9, "a coarser grid is on the old one");
}

void
testBox()
{
    Layer layers[2] = {Layer(), layerOf(kGrid, kIdentity)};
    Selection selected[2] = {Selection(), none(kGrid)};
    const OfxPointD unit = {1., 1.};
    const auto apply = [](const Matrix3x3& m, double x, double y) { return GridWarpMesh::mapPoint(m, {x, y}); };

    check(!selectionBox(layers, selected, unit).valid, "no box around nothing");
    selected[1][kInner] = true;
    check(!selectionBox(layers, selected, unit).valid, "nor around one point");
    layers[0] = layers[1];
    selected[0] = selected[1];
    check(!selectionBox(layers, selected, unit).valid, "nor around one point of both grids at the same place");
    selected[1][kInner + 5] = true; // (100, 100) and (200, 200)
    const Box box = selectionBox(layers, selected, {2., 1.});
    check(box.valid && box.center.x == 150. && box.center.y == 150. && box.half.x == 90. && box.half.y == 70., "a box around two points, 20 screen pixels away");
    layers[1].editable = false;
    check(!selectionBox(layers, selected, unit).valid, "a locked grid has no box");

    for (int h = eBoxHandleCenter; h < eBoxHandleCount; ++h) {
        const BoxHandleEnum handle = static_cast<BoxHandleEnum>(h);
        const Point p = boxHandlePosition(box, handle);
        check(hitBox(box, {p.x + 5., p.y - 5.}, unit, kTolerance) == handle, "the handle " + std::to_string(h) + " under the pen");
        const Matrix3x3 same = boxTransform(box, handle, {0., 0.}, false);
        const Point q = apply(same, 100., 200.);
        check(isNear(q.x, 100.) && isNear(q.y, 200.), "a handle that didn't move changes nothing");
        if (h > eBoxHandleRotate) { // the scaled handle is under the pen, along the sides that it is on
            const Point s = apply(boxTransform(box, handle, {7., -4.}, false), p.x, p.y);
            check( isNear(s.x, (p.x == 150.) ? 150. : p.x + 7.) && isNear(s.y, (p.y == 150.) ? 150. : p.y - 4.), "a scale" );
            const Matrix3x3 u = boxTransform(box, handle, {7., -4.}, true);
            check(isNear( u(0, 0), u(1, 1) ) && u(0, 0) != 1., "a uniform scale");
        }
        const Point c = apply(boxTransform(box, handle, {7., -4.}, false), 150., 150.);
        check(h == eBoxHandleCenter ? (c.x == 157. && c.y == 146.) : (isNear(c.x, 150.) && isNear(c.y, 150.)), "about the centre");
    }
    check(hitBox(box, {180., 180.}, unit, kTolerance) == eBoxHandleNone, "nothing inside the box");
    // a quarter of a turn to the left
    const Point p = apply(boxTransform(box, eBoxHandleRotate, {-box.rotateY, -box.rotateY}, false), 160., 150.);
    check(isNear(p.x, 150.) && isNear(p.y, 160.), "a rotation");

    // the points and their tangents, through the transform of the grid
    const Matrix3x3 m(2., 0.5, 30., -0.25, 0.5, -20., 0., 0., 1.), turn = boxTransform(box, eBoxHandleRotate, {-50., 10.}, false);
    const Layer moved = layerOf(kGrid, m);
    Selection points = none(kGrid);
    points[2] = true;
    const Grid g = transformPoints(moved, points, turn);
    const Grid display = GridWarpMesh::transformed(g, m), expected = GridWarpMesh::transformed(moved.display, turn);
    for (int h = eHandlePoint; h <= eHandleWest; ++h) {
        const HandleEnum handle = static_cast<HandleEnum>(h);
        const Point a = handlePosition(display.pts[2], handle), b = handlePosition(expected.pts[2], handle);
        check(isNear(a.x, b.x) && isNear(a.y, b.y), "the box turns a point and its tangents");
    }
    check(g.pts[3].p.x == kGrid.pts[3].p.x && g.pts[3].e.x == kGrid.pts[3].e.x, "and no other point");
}

void
testHitLine()
{
    const Matrix3x3 m(2., 0.5, 30., -0.25, 0.5, -20., 0., 0., 1.);
    const Grid g = bentGrid();
    Layer layers[2] = {Layer(), layerOf(g, m)};
    const OfxPointD unit = {1., 1.};
    const auto on = [&](double u, double v) {
        const Point p = GridWarpMesh::mapPoint( m, surface(g, u, v) );

        return OfxPointD{p.x, p.y};
    };

    for (const double u : {0.3, 1.5, 2.8}) {
        const LineHit row = hitLine(layers, on(u, 1.), unit, 2.);
        check(row.grid == 1 && row.row && row.line == 1 && isNear(row.u, u, 1e-6), "a row, at " + std::to_string(u) + ": " + std::to_string(row.u));
    }
    const LineHit column = hitLine(layers, on(3., 0.6), unit, 2.);
    check(column.grid == 1 && !column.row && column.line == 3 && isNear(column.u, 0.6, 1e-6), "a column");
    check(!hitLine(layers, on(1.5, 0.5), unit, kTolerance).valid(), "no line in the middle of a cell");
    check(!hitLine(layers, on(1.01, 1.), unit, kTolerance).valid(), "no line at a point, where two cross");
    layers[1].editable = false;
    check(!hitLine(layers, on(1.5, 1.), unit, kTolerance).valid(), "no line of a locked grid");
}

void
testPointLabel()
{
    using GridWarpOverlay::pointLabel;
    check(pointLabel({960., 540.25}) == "960.0, 540.3", "a label: " + pointLabel({960., 540.25}));
    check(pointLabel({-0.04, -12.36}) == "0.0, -12.4", "no minus zero: " + pointLabel({-0.04, -12.36}));
    // a host may set a locale with a decimal comma (if this system has it)
    const std::string before = std::setlocale(LC_ALL, nullptr);
    if ( std::setlocale(LC_ALL, "de_DE.UTF-8") ) {
        check(pointLabel({1234.5, 0.}) == "1234.5, 0.0", "in another locale: " + pointLabel({1234.5, 0.}));
        std::setlocale( LC_ALL, before.c_str() );
    }
}

void
testLayout()
{
    using GridWarpMesh::Layout;
    using GridWarpMesh::layoutFromString;
    using GridWarpMesh::layoutToString;
    Layout layout = layoutFromString("", 3, 2, 10);

    check(layout.inOrder() && layout.slots.size() == 6 && layoutToString(layout).empty(), "no layout: the points in order");
    layout.slots = {0, 1, 7, 3, 4, 9};
    const std::string s = layoutToString(layout);
    check(s == "3 2 0 1 7 3 4 9" && layoutFromString(s, 3, 2, 10) == layout, "a layout, to a string and back: " + s);
    check(layoutFromString(s + " \n", 3, 2, 10) == layout, "with a space at the end");
    for (const char* bad : {"3 2 0 1 7 3 4", "3 2 0 1 7 3 4 9 5", "3 2 0 1 7 3 4 4", "3 2 0 1 7 3 4 10", "3 2 0 1 7 3 4 -1",
                            "2 3 0 1 7 3 4 9", "3 2 0 1 7 3 4 x", "3 2 0 1 7 3 4 9 x", "x", " "}) {
        check(layoutFromString(bad, 3, 2, 10).inOrder(), std::string("not a layout: ") + bad);
    }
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
    testResampled();
    testBox();
    testHitLine();
    testPointLabel();
    testLayout();

    return SxCheck::summary("functional_gridwarp_overlay_geometry");
}
