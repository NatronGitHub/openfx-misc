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
 * The geometry of GridWarp's viewer overlay, see GridWarpOverlay.h.
 */

#include "GridWarpOverlay.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace GridWarpOverlay {
using GridWarpMesh::Grid;
using GridWarpMesh::GridPoint;
using OFX::Matrix3x3;

const Point&
tangent(const GridPoint& p,
        HandleEnum h)
{
    switch (h) {
    case eHandleNorth:

        return p.n;
    case eHandleSouth:

        return p.s;
    case eHandleEast:

        return p.e;
    case eHandleWest:

        return p.w;
    case eHandlePoint:
    case eHandleCount:
        break;
    }
    assert(false);

    return p.p;
}

Point
handlePosition(const GridPoint& p,
               HandleEnum h)
{
    if (h == eHandlePoint) {
        return p.p;
    }
    const Point& t = tangent(p, h);

    return {p.p.x + t.x, p.p.y + t.y};
}

bool
hasHandle(const Grid& g,
          int point,
          HandleEnum h)
{
    const int i = point % g.cols, j = point / g.cols;

    switch (h) {
    case eHandlePoint:

        return true;
    case eHandleNorth:

        return j + 1 < g.rows;
    case eHandleSouth:

        return j > 0;
    case eHandleEast:

        return i + 1 < g.cols;
    case eHandleWest:

        return i > 0;
    case eHandleCount:
        break;
    }

    return false;
}

// |a - b| in screen pixels, along x and y
static Point
screenDistance(const Point& a,
               const Point& b,
               const OfxPointD& pixelScale)
{
    return {std::fabs(a.x - b.x) / pixelScale.x, std::fabs(a.y - b.y) / pixelScale.y};
}

Point
shownHandlePosition(const Grid& display,
                    int point,
                    HandleEnum h,
                    const OfxPointD& pixelScale)
{
    const GridPoint& p = display.pts[point];
    const Point end = handlePosition(p, h);

    if ( (h == eHandlePoint) || !hasHandle(display, point, h) ) {
        return end;
    }
    const Point length = screenDistance(p.p, end, pixelScale);
    if ( !(std::hypot(length.x, length.y) < 0.5) ) { // also for NaN
        return end;
    }
    constexpr double kLength = 12.; // twice the tolerance of the pen: out of the point's reach
    const int next = (h == eHandleNorth) ? display.cols : (h == eHandleSouth) ? -display.cols : (h == eHandleEast) ? 1 : -1;
    const Point& q = display.pts[point + next].p;
    Point d = {(q.x - p.p.x) / pixelScale.x, (q.y - p.p.y) / pixelScale.y};
    double n = std::hypot(d.x, d.y);
    if ( !(n >= 1.) ) { // the neighbour is at the same place
        d = {(h == eHandleEast) ? 1. : (h == eHandleWest) ? -1. : 0., (h == eHandleNorth) ? 1. : (h == eHandleSouth) ? -1. : 0.};
        n = 1.;
    }

    return {p.p.x + d.x / n * kLength * pixelScale.x, p.p.y + d.y / n * kLength * pixelScale.y};
}

Hit
hitTest(const Layer layers[2],
        const Selection selected[2],
        const OfxPointD& pen,
        const OfxPointD& pixelScale,
        double tolerance)
{
    Hit hit;
    double nearest = 0.;

    // the points first: a tangent has to be nearer than them to be hit
    for (const bool tangents : {false, true}) {
        for (int g = 0; g < 2; ++g) {
            if (!layers[g].editable) {
                continue;
            }
            const Grid& grid = layers[g].display;
            for (int k = 0; k < static_cast<int>( grid.pts.size() ); ++k) {
                if (tangents && !selected[g][k]) {
                    continue;
                }
                const int first = tangents ? eHandleNorth : eHandlePoint;
                const int last = tangents ? eHandleWest : eHandlePoint;
                for (int h = first; h <= last; ++h) {
                    const HandleEnum handle = static_cast<HandleEnum>(h);
                    if ( !hasHandle(grid, k, handle) ) {
                        continue;
                    }
                    const Point d = screenDistance( shownHandlePosition(grid, k, handle, pixelScale), {pen.x, pen.y}, pixelScale );
                    if ( !( (d.x <= tolerance) && (d.y <= tolerance) ) ) { // also for NaN
                        continue;
                    }
                    const double distance = d.x * d.x + d.y * d.y;
                    if ( !hit.valid() || (distance < nearest) ) {
                        nearest = distance;
                        hit.grid = g;
                        hit.point = k;
                        hit.handle = handle;
                    }
                }
            }
        }
    }

    return hit;
}

Hit
coincidentHit(const Layer layers[2],
              const Hit& hit,
              const OfxPointD& pixelScale)
{
    Hit other;

    if ( !hit.valid() || !layers[1 - hit.grid].editable ) {
        return other;
    }
    const Grid& a = layers[hit.grid].display;
    const Grid& b = layers[1 - hit.grid].display;
    if ( (a.cols != b.cols) || (a.rows != b.rows) ) {
        return other;
    }
    const OfxPointD pixel = {(std::min)(pixelScale.x, 1.), (std::min)(pixelScale.y, 1.)};
    const Point d = screenDistance(handlePosition(a.pts[hit.point], hit.handle), handlePosition(b.pts[hit.point], hit.handle), pixel);
    if ( (d.x <= 0.5) && (d.y <= 0.5) ) {
        other = hit;
        other.grid = 1 - hit.grid;
    }

    return other;
}

void
selectCoincident(const Layer layers[2],
                 const OfxPointD& pixelScale,
                 Selection selected[2])
{
    for (int g = 0; g < 2; ++g) {
        for (int k = 0; layers[g].editable && k < static_cast<int>( selected[g].size() ); ++k) {
            if (selected[g][k]) {
                Hit hit;
                hit.grid = g;
                hit.point = k;
                const Hit other = coincidentHit(layers, hit, pixelScale);
                if ( other.valid() ) {
                    selected[other.grid][other.point] = true;
                }
            }
        }
    }
}

Selection
marqueeSelection(const Layer& layer,
                 const Selection& base,
                 const OfxPointD& a,
                 const OfxPointD& b)
{
    Selection selected = base;

    if (!layer.editable) {
        return selected;
    }
    const double x1 = (std::min)(a.x, b.x), x2 = (std::max)(a.x, b.x);
    const double y1 = (std::min)(a.y, b.y), y2 = (std::max)(a.y, b.y);
    selected.resize(layer.display.pts.size(), false);
    for (size_t k = 0; k < selected.size(); ++k) {
        const Point& p = layer.display.pts[k].p;
        if ( (x1 <= p.x) && (p.x <= x2) && (y1 <= p.y) && (p.y <= y2) ) {
            selected[k] = true;
        }
    }

    return selected;
}

Grid
dragPoints(const Layer& layer,
           const Selection& points,
           const OfxPointD& delta)
{
    assert( layer.editable && (points.size() == layer.grid.pts.size()) );
    Grid g = layer.grid;
    for (size_t k = 0; k < g.pts.size(); ++k) {
        if (points[k]) {
            const Point& p = layer.display.pts[k].p;
            g.pts[k].p = GridWarpMesh::mapPoint( layer.fromDisplay, {p.x + delta.x, p.y + delta.y} );
        }
    }

    return g;
}

Grid
dragTangent(const Layer& layer,
            int point,
            HandleEnum h,
            const Point& end)
{
    assert(layer.editable && h != eHandlePoint);
    Grid g = layer.grid;
    GridPoint& p = g.pts[point];
    const Point q = GridWarpMesh::mapPoint(layer.fromDisplay, end);
    const Point t = {q.x - p.p.x, q.y - p.p.y};
    switch (h) {
    case eHandleNorth:
        p.n = t;
        break;
    case eHandleSouth:
        p.s = t;
        break;
    case eHandleEast:
        p.e = t;
        break;
    case eHandleWest:
        p.w = t;
        break;
    case eHandlePoint:
    case eHandleCount:
        break;
    }

    return g;
}

Box
selectionBox(const Layer layers[2],
             const Selection selected[2],
             const OfxPointD& pixelScale)
{
    constexpr double kMargin = 20., kRotate = 25.; // in screen pixels
    Box box;
    double x1 = INFINITY, y1 = INFINITY, x2 = -INFINITY, y2 = -INFINITY;

    for (int g = 0; g < 2; ++g) {
        for (size_t k = 0; layers[g].editable && k < selected[g].size(); ++k) {
            if (selected[g][k]) {
                const Point& p = layers[g].display.pts[k].p;
                x1 = (std::min)(x1, p.x);
                x2 = (std::max)(x2, p.x);
                y1 = (std::min)(y1, p.y);
                y2 = (std::max)(y2, p.y);
            }
        }
    }
    box.center = {(x1 + x2) / 2., (y1 + y2) / 2.};
    box.half = {(x2 - x1) / 2. + kMargin * pixelScale.x, (y2 - y1) / 2. + kMargin * pixelScale.y};
    box.rotateY = box.half.y + kRotate * pixelScale.y;
    // the points of both grids at the same place are one point
    box.valid = (x2 - x1 > pixelScale.x) || (y2 - y1 > pixelScale.y);

    return box;
}

// the side of the box, -1, 0 or 1, that the handle is on along x and y
static Point
boxSide(BoxHandleEnum h)
{
    const bool east = (h == eBoxHandleEast) || (h == eBoxHandleNorthEast) || (h == eBoxHandleSouthEast);
    const bool west = (h == eBoxHandleWest) || (h == eBoxHandleNorthWest) || (h == eBoxHandleSouthWest);
    const bool north = (h == eBoxHandleNorth) || (h == eBoxHandleNorthEast) || (h == eBoxHandleNorthWest);
    const bool south = (h == eBoxHandleSouth) || (h == eBoxHandleSouthEast) || (h == eBoxHandleSouthWest);

    return {east ? 1. : west ? -1. : 0., north ? 1. : south ? -1. : 0.};
}

Point
boxHandlePosition(const Box& box,
                  BoxHandleEnum h)
{
    if (h == eBoxHandleRotate) {
        return {box.center.x, box.center.y + box.rotateY};
    }
    const Point side = boxSide(h);

    return {box.center.x + side.x * box.half.x, box.center.y + side.y * box.half.y};
}

BoxHandleEnum
hitBox(const Box& box,
       const OfxPointD& pen,
       const OfxPointD& pixelScale,
       double tolerance)
{
    BoxHandleEnum hit = eBoxHandleNone;
    double nearest = INFINITY;

    for (int h = eBoxHandleCenter; box.valid && h < eBoxHandleCount; ++h) {
        const Point d = screenDistance( boxHandlePosition( box, static_cast<BoxHandleEnum>(h) ), {pen.x, pen.y}, pixelScale );
        if ( (d.x <= tolerance) && (d.y <= tolerance) && (std::hypot(d.x, d.y) < nearest) ) {
            nearest = std::hypot(d.x, d.y);
            hit = static_cast<BoxHandleEnum>(h);
        }
    }

    return hit;
}

Matrix3x3
boxTransform(const Box& box,
             BoxHandleEnum h,
             const OfxPointD& delta,
             bool uniform)
{
    // from the centre: the handle, and the pen that holds it
    const Point p = boxHandlePosition(box, h);
    const Point from = {p.x - box.center.x, p.y - box.center.y};
    const Point to = {from.x + delta.x, from.y + delta.y};
    double a = 1., b = 0., c = 0., d = 1.;

    if (h == eBoxHandleCenter) {
        return Matrix3x3(1., 0., delta.x, 0., 1., delta.y, 0., 0., 1.);
    }
    if (h == eBoxHandleRotate) {
        const double angle = std::atan2(to.y, to.x) - std::atan2(from.y, from.x);
        a = d = std::cos(angle);
        c = std::sin(angle);
        b = -c;
    } else if (uniform) {
        a = d = (from.x * to.x + from.y * to.y) / (from.x * from.x + from.y * from.y);
    } else {
        a = (from.x != 0.) ? to.x / from.x : 1.;
        d = (from.y != 0.) ? to.y / from.y : 1.;
    }

    return Matrix3x3(a, b, box.center.x - a * box.center.x - b * box.center.y,
                     c, d, box.center.y - c * box.center.x - d * box.center.y,
                     0., 0., 1.);
}

Grid
transformPoints(const Layer& layer,
                const Selection& points,
                const Matrix3x3& m)
{
    assert( layer.editable && (points.size() == layer.grid.pts.size()) );
    const Grid moved = GridWarpMesh::transformed(GridWarpMesh::transformed(layer.display, m), layer.fromDisplay);
    Grid g = layer.grid;
    for (size_t k = 0; k < g.pts.size(); ++k) {
        if (points[k]) {
            g.pts[k] = moved.pts[k];
        }
    }

    return g;
}

// The number of segments that keep the polyline of a cubic Bézier curve within a quarter of a screen pixel of it. Cut
// into n equal steps of its parameter, a curve C is within max|C''| / (8 n^2) of its polyline, and |C''| is at most 6
// times the largest second difference of the control points.
static int
segmentCount(const Point p[4],
             const OfxPointD& pixelScale)
{
    double m = 0.;
    for (int i = 0; i < 2; ++i) {
        m = (std::max)( m, std::hypot( (p[i].x - 2. * p[i + 1].x + p[i + 2].x) / pixelScale.x,
                                       (p[i].y - 2. * p[i + 1].y + p[i + 2].y) / pixelScale.y ) );
    }
    constexpr double kTolerance = 0.25;
    constexpr int kMaxSegments = 64;
    const double n = std::ceil( std::sqrt( 6. * m / (8. * kTolerance) ) );
    if ( !(n > 1.) ) { // also for NaN
        return 1;
    }

    return (n < kMaxSegments) ? static_cast<int>(n) : kMaxSegments;
}

// the control points of the curve of a line of g from its point i to the next one
static void
lineCurve(const Grid& g,
          bool alongRow,
          int j,
          int i,
          Point curve[4])
{
    const GridPoint& a = alongRow ? g.at(i, j) : g.at(j, i);
    const GridPoint& b = alongRow ? g.at(i + 1, j) : g.at(j, i + 1);

    curve[0] = a.p;
    curve[1] = handlePosition(a, alongRow ? eHandleEast : eHandleNorth);
    curve[2] = handlePosition(b, alongRow ? eHandleWest : eHandleSouth);
    curve[3] = b.p;
}

static Point
curveAt(const Point p[4],
        double t)
{
    const double u = 1. - t;
    const double w[4] = {u * u * u, 3. * u * u * t, 3. * u * t * t, t * t * t};

    return {w[0] * p[0].x + w[1] * p[1].x + w[2] * p[2].x + w[3] * p[3].x,
            w[0] * p[0].y + w[1] * p[1].y + w[2] * p[2].y + w[3] * p[3].y};
}

// The parameter of the point of the curve that is nearest to the pen on the screen: the nearest of a few samples, then a
// search around it
static double
nearestOnCurve(const Point p[4],
               const OfxPointD& pen,
               const OfxPointD& pixelScale,
               double* distance)
{
    const auto distanceAt = [&](double t) {
        const Point d = screenDistance(curveAt(p, t), {pen.x, pen.y}, pixelScale);

        return std::hypot(d.x, d.y);
    };
    constexpr int kSamples = 32;
    int nearest = 0;
    *distance = distanceAt(0.);
    for (int s = 1; s <= kSamples; ++s) {
        const double d = distanceAt( s / static_cast<double>(kSamples) );
        if (d < *distance) {
            *distance = d;
            nearest = s;
        }
    }
    double a = (std::max)(nearest - 1, 0) / static_cast<double>(kSamples);
    double b = (std::min)(nearest + 1, kSamples) / static_cast<double>(kSamples);
    for (int i = 0; i < 50; ++i) {
        const double t1 = a + (b - a) / 3., t2 = b - (b - a) / 3.;
        if ( distanceAt(t1) < distanceAt(t2) ) {
            b = t2;
        } else {
            a = t1;
        }
    }
    *distance = distanceAt( (a + b) / 2. );

    return (a + b) / 2.;
}

LineHit
hitLine(const Layer layers[2],
        const OfxPointD& pen,
        const OfxPointD& pixelScale,
        double tolerance)
{
    LineHit hit;
    double nearest = tolerance;

    for (int g = 0; g < 2; ++g) {
        if (!layers[g].editable) {
            continue;
        }
        const Grid& grid = layers[g].display;
        for (const GridPoint& p : grid.pts) {
            const Point d = screenDistance(p.p, {pen.x, pen.y}, pixelScale);
            if ( (d.x <= tolerance) && (d.y <= tolerance) ) {
                return LineHit();
            }
        }
        for (const bool alongRow : {true, false}) {
            for (int j = 0; j < (alongRow ? grid.rows : grid.cols); ++j) {
                for (int i = 0; i + 1 < (alongRow ? grid.cols : grid.rows); ++i) {
                    Point curve[4];
                    lineCurve(grid, alongRow, j, i, curve);
                    // the curve is in the box of its control points
                    const auto x = std::minmax({curve[0].x, curve[1].x, curve[2].x, curve[3].x});
                    const auto y = std::minmax({curve[0].y, curve[1].y, curve[2].y, curve[3].y});
                    if ( !( (x.first - pen.x <= tolerance * pixelScale.x) && (pen.x - x.second <= tolerance * pixelScale.x) &&
                            (y.first - pen.y <= tolerance * pixelScale.y) && (pen.y - y.second <= tolerance * pixelScale.y) ) ) {
                        continue;
                    }
                    double distance;
                    const double t = nearestOnCurve(curve, pen, pixelScale, &distance);
                    if (distance <= nearest) { // false for NaN
                        nearest = distance;
                        hit.grid = g;
                        hit.row = alongRow;
                        hit.line = j;
                        hit.u = i + t;
                    }
                }
            }
        }
    }

    return hit;
}

void
gridLine(const Grid& g,
         bool alongRow,
         int j,
         const OfxPointD& pixelScale,
         std::vector<OfxPointD>* line)
{
    line->clear();
    const int count = alongRow ? g.cols : g.rows;
    for (int i = 0; i < count; ++i) {
        const GridPoint& b = alongRow ? g.at(i, j) : g.at(j, i);
        if (i > 0) {
            Point p[4];
            lineCurve(g, alongRow, j, i - 1, p);
            const int n = segmentCount(p, pixelScale);
            for (int s = 1; s < n; ++s) {
                const Point q = curveAt( p, s / static_cast<double>(n) );
                line->push_back( {q.x, q.y} );
            }
        }
        line->push_back( {b.p.x, b.p.y} );
    }
}

std::string
pointLabel(const Point& p)
{
    const auto tenths = [](double v) { return std::round(10. * v) / 10. + 0.; }; // 0 and not -0
    std::ostringstream s;
    s.imbue( std::locale::classic() );
    s << std::fixed << std::setprecision(1) << tenths(p.x) << ", " << tenths(p.y);

    return s.str();
}
} // namespace GridWarpOverlay
