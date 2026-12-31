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
 * GridWarp's mesh (GridWarpMesh.h).
 */

#include "GridWarpMesh.h"

#include <algorithm>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <locale>
#include <sstream>

namespace GridWarpMesh {

Grid
defaultGrid(const OfxRectD& rect,
            int cols,
            int rows)
{
    Grid g;
    g.cols = cols;
    g.rows = rows;
    if ( (cols < 2) || (rows < 2) ) {
        return g;
    }
    g.pts.resize(static_cast<size_t>(cols) * rows);
    const double w = (rect.x2 - rect.x1) / (cols - 1); // the spacing
    const double h = (rect.y2 - rect.y1) / (rows - 1);
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < cols; ++i) {
            GridPoint& gp = g.pts[static_cast<size_t>(j) * cols + i];
            // the last point exactly on the far edge (no rounding of x1 + (cols - 1) w)
            gp.p.x = (i == cols - 1) ? rect.x2 : rect.x1 + i * w;
            gp.p.y = (j == rows - 1) ? rect.y2 : rect.y1 + j * h;
            gp.n = {0., h / 3.};
            gp.s = {0., -h / 3.};
            gp.e = {w / 3., 0.};
            gp.w = {-w / 3., 0.};
        }
    }

    return g;
}

static Point
lerpPoint(const Point& a,
          const Point& b,
          double t)
{
    return { a.x + t * (b.x - a.x), a.y + t * (b.y - a.y) };
}

Grid
lerp(const Grid& a,
     const Grid& b,
     double t)
{
    assert(a.cols == b.cols && a.rows == b.rows && a.pts.size() == b.pts.size());
    Grid g = a;
    for (size_t k = 0; k < g.pts.size(); ++k) {
        const GridPoint& pa = a.pts[k];
        const GridPoint& pb = b.pts[k];
        GridPoint& p = g.pts[k];
        p.p = lerpPoint(pa.p, pb.p, t);
        p.n = lerpPoint(pa.n, pb.n, t);
        p.s = lerpPoint(pa.s, pb.s, t);
        p.e = lerpPoint(pa.e, pb.e, t);
        p.w = lerpPoint(pa.w, pb.w, t);
    }

    return g;
}

Point
mapPoint(const OFX::Matrix3x3& m,
         const Point& p)
{
    const double x = m(0, 0) * p.x + m(0, 1) * p.y + m(0, 2);
    const double y = m(1, 0) * p.x + m(1, 1) * p.y + m(1, 2);
    const double z = m(2, 0) * p.x + m(2, 1) * p.y + m(2, 2);
    if (z == 0.) {
        return {x, y}; // a point at infinity: the transform is degenerate here (no meaningful position)
    }

    return {x / z, y / z};
}

Grid
transformed(const Grid& g,
            const OFX::Matrix3x3& m)
{
    Grid r = g;
    for (size_t k = 0; k < g.pts.size(); ++k) {
        const GridPoint& s = g.pts[k];
        GridPoint& d = r.pts[k];
        d.p = mapPoint(m, s.p);
        auto tangent = [&](const Point& t) {
            const Point q = mapPoint( m, {s.p.x + t.x, s.p.y + t.y} );

            return Point{q.x - d.p.x, q.y - d.p.y};
        };
        d.n = tangent(s.n);
        d.s = tangent(s.s);
        d.e = tangent(s.e);
        d.w = tangent(s.w);
    }

    return r;
}

static Point
add(const Point& a,
    const Point& b)
{
    return {a.x + b.x, a.y + b.y};
}

void
bezierPatchNet(const Grid& g,
               int i,
               int j,
               Point B[4][4])
{
    const GridPoint& p00 = g.at(i, j); // bottom-left
    const GridPoint& p30 = g.at(i + 1, j); // bottom-right
    const GridPoint& p03 = g.at(i, j + 1); // top-left
    const GridPoint& p33 = g.at(i + 1, j + 1); // top-right

    // the corners
    B[0][0] = p00.p;
    B[3][0] = p30.p;
    B[0][3] = p03.p;
    B[3][3] = p33.p;
    // the bottom and top edges, along u (east and west tangents)
    B[1][0] = add(p00.p, p00.e);
    B[2][0] = add(p30.p, p30.w);
    B[1][3] = add(p03.p, p03.e);
    B[2][3] = add(p33.p, p33.w);
    // the left and right edges, along v (north and south tangents)
    B[0][1] = add(p00.p, p00.n);
    B[0][2] = add(p03.p, p03.s);
    B[3][1] = add(p30.p, p30.n);
    B[3][2] = add(p33.p, p33.s);
    // the interior, zero twist at each corner: B11 = B10 + B01 - B00, and the same at the other corners
    auto twist = [](const Point& a, const Point& b, const Point& c) {
        return Point{a.x + b.x - c.x, a.y + b.y - c.y};
    };
    B[1][1] = twist(B[1][0], B[0][1], B[0][0]);
    B[2][1] = twist(B[2][0], B[3][1], B[3][0]);
    B[1][2] = twist(B[1][3], B[0][2], B[0][3]);
    B[2][2] = twist(B[2][3], B[3][2], B[3][3]);
}

// the cubic Bernstein polynomials at t
static void
bernstein(double t,
          double b[4])
{
    const double s = 1. - t;
    b[0] = s * s * s;
    b[1] = 3. * s * s * t;
    b[2] = 3. * s * t * t;
    b[3] = t * t * t;
}

// a cubic Bezier curve at the Bernstein weights b, from its first point: a coordinate that is the same at every
// control point (an axis-aligned edge) stays exact, since the weights, which don't sum to exactly 1, only multiply
// zeros; and its last point (b[3] == 1, t = 1) is returned exactly
static Point
curvePoint(const Point P[4],
           const double b[4])
{
    if (b[3] == 1.) {
        return P[3];
    }

    return Point{ P[0].x + ( b[1] * (P[1].x - P[0].x) + b[2] * (P[2].x - P[0].x) + b[3] * (P[3].x - P[0].x) ),
                  P[0].y + ( b[1] * (P[1].y - P[0].y) + b[2] * (P[2].y - P[0].y) + b[3] * (P[3].y - P[0].y) ) };
}

// the patch at the weights bu (along u, the first index) and bv: the curves of the columns at v, then the curve
// through them at u, so that all four edges of the patch keep a constant coordinate exact (curvePoint)
static Point
patchPoint(const Point B[4][4],
           const double bu[4],
           const double bv[4])
{
    const Point c[4] = { curvePoint(B[0], bv), curvePoint(B[1], bv), curvePoint(B[2], bv), curvePoint(B[3], bv) };

    return curvePoint(c, bu);
}

Point
bezierPatchPoint(const Point B[4][4],
                 double u,
                 double v)
{
    double bu[4], bv[4];
    bernstein(u, bu);
    bernstein(v, bv);

    return patchPoint(B, bu, bv);
}

// the derivative of the patch along u (alongU) or v: the patch of the differences of its control points, whose degree is
// one less along that direction
static Point
bezierPatchDerivative(const Point B[4][4],
                      double u,
                      double v,
                      bool alongU)
{
    const double t = alongU ? u : v, o = alongU ? v : u;
    const double s = 1. - t;
    const double quadratic[3] = {s * s, 2. * s * t, t * t};
    double cubic[4];
    bernstein(o, cubic);
    Point d;
    for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 4; ++b) {
            const Point& p = alongU ? B[a][b] : B[b][a];
            const Point& q = alongU ? B[a + 1][b] : B[b][a + 1];
            const double w = 3. * quadratic[a] * cubic[b];
            d.x += w * (q.x - p.x);
            d.y += w * (q.y - p.y);
        }
    }

    return d;
}

double
lineSpacing(const std::vector<double>& u,
            int i,
            bool after)
{
    const int last = static_cast<int>( u.size() ) - 1;
    assert(last >= 1 && 0 <= i && i <= last);
    const int k = after ? (std::min)(i, last - 1) : (std::max)(i - 1, 0);

    return u[k + 1] - u[k];
}

// where the coordinate u of the lines 0 to count - 1 is, for the cell after it or before it
static void
cellAt(double u,
       int count,
       bool after,
       int* cell,
       double* t)
{
    const double c = after ? std::floor(u) : std::ceil(u) - 1.;
    *cell = static_cast<int>( (std::max)( 0., (std::min)(c, count - 2.) ) );
    *t = u - *cell;
}

Grid
resampled(const Grid& g,
          const std::vector<double>& u,
          const std::vector<double>& v)
{
    assert( g.valid() && (u.size() >= 2) && (v.size() >= 2) );
    Grid r;
    r.cols = static_cast<int>( u.size() );
    r.rows = static_cast<int>( v.size() );
    r.pts.resize( u.size() * v.size() );
    const auto scaled = [](const Point& p, double k) { return Point{p.x * k, p.y * k}; };
    for (int j = 0; j < r.rows; ++j) {
        for (int i = 0; i < r.cols; ++i) {
            GridPoint& d = r.pts[static_cast<size_t>(j) * r.cols + i];
            const double east = lineSpacing(u, i, true), west = lineSpacing(u, i, false);
            const double north = lineSpacing(v, j, true), south = lineSpacing(v, j, false);
            if ( (u[i] == std::floor(u[i])) && (v[j] == std::floor(v[j])) ) {
                const GridPoint& s = g.at( static_cast<int>(u[i]), static_cast<int>(v[j]) );
                d = {s.p, scaled(s.n, north), scaled(s.s, south), scaled(s.e, east), scaled(s.w, west)};
                continue;
            }
            // the cells after and before the point along each direction: the same one, but on a line of g
            Point B[4][4];
            int ci, cj;
            double s, t;
            for (const bool after : {true, false}) {
                cellAt(u[i], g.cols, after, &ci, &s);
                cellAt(v[j], g.rows, after, &cj, &t);
                bezierPatchNet(g, ci, cj, B);
                const Point du = bezierPatchDerivative(B, s, t, /*alongU=*/ true);
                const Point dv = bezierPatchDerivative(B, s, t, /*alongU=*/ false);
                if (after) {
                    d.p = bezierPatchPoint(B, s, t);
                    d.e = scaled(du, east / 3.);
                    d.n = scaled(dv, north / 3.);
                } else {
                    d.w = scaled(du, -west / 3.);
                    d.s = scaled(dv, -south / 3.);
                }
            }
        }
    }

    return r;
}

void
joinScales(const GridPoint& a,
           const GridPoint& p,
           const GridPoint& b,
           bool row,
           double scale[2])
{
    const auto distance = [](const Point& c, const Point& d) { return std::hypot(c.x - d.x, c.y - d.y); };
    const Point& ta = row ? a.e : a.n;
    const Point& tb = row ? b.w : b.s;
    const double before = std::hypot( (row ? p.w : p.s).x, (row ? p.w : p.s).y );
    const double after = std::hypot( (row ? p.e : p.n).x, (row ? p.e : p.n).y );
    const double da = distance(a.p, p.p), db = distance(p.p, b.p);
    double t = before / (before + after);
    if ( (t > 0.) && (t < 1.) ) {
        // the curve without p, cut at t (de Casteljau): does it give p and its two tangents? p alone isn't enough: where t is
        // tiny, the curve passes close to the end of three times ta, which is where p is on a regular grid
        const double s = 1. - t;
        const auto mix = [s, t](const Point& c, const Point& d) { return Point{s * c.x + t * d.x, s * c.y + t * d.y}; };
        const auto end = [](const GridPoint& c, const Point& tangent) { return Point{c.p.x + tangent.x, c.p.y + tangent.y}; };
        const Point h = mix( {a.p.x + ta.x / t, a.p.y + ta.y / t}, {b.p.x + tb.x / s, b.p.y + tb.y / s} );
        const Point first = mix(end(a, ta), h), second = mix( h, end(b, tb) );
        const double tolerance = 1e-3 * (da + db);
        if ( (distance( first, end(p, row ? p.w : p.s) ) <= tolerance) && (distance( second, end(p, row ? p.e : p.n) ) <= tolerance) &&
             (distance( mix(first, second), p.p ) <= tolerance) ) {
            scale[0] = 1. / t;
            scale[1] = 1. / s;

            return;
        }
    }
    t = da / (da + db);
    if (t != t) {
        t = 0.5; // the three points are at the same place
    }
    const auto bounded = [&](const Point& tangent, double factor) {
        const double length = std::hypot(tangent.x, tangent.y);

        return (length > 0.) ? (std::min)( factor, (std::max)(1., distance(a.p, b.p) / length) ) : 1.;
    };
    scale[0] = bounded(ta, 1. / t);
    scale[1] = bounded(tb, 1. / (1. - t));
}

bool
Layout::inOrder() const
{
    for (size_t k = 0; k < slots.size(); ++k) {
        if (slots[k] != static_cast<int>(k)) {
            return false;
        }
    }

    return true;
}

std::string
layoutToString(const Layout& layout)
{
    std::string s;

    if ( layout.inOrder() ) {
        return s;
    }
    s = std::to_string(layout.cols) + ' ' + std::to_string(layout.rows);
    for (int slot : layout.slots) {
        s += ' ' + std::to_string(slot);
    }

    return s;
}

Layout
layoutFromString(const std::string& s,
                 int cols,
                 int rows,
                 int slotCount)
{
    Layout layout;
    layout.cols = cols;
    layout.rows = rows;
    const size_t count = static_cast<size_t>(cols) * rows;
    if ( !s.empty() ) {
        std::istringstream in(s);
        in.imbue( std::locale::classic() );
        std::vector<bool> used(slotCount, false);
        int c = 0, r = 0, slot = 0;
        in >> c >> r;
        if ( in && (c == cols) && (r == rows) ) {
            while ( (in >> slot) && (0 <= slot) && (slot < slotCount) && !used[slot] ) {
                used[slot] = true;
                layout.slots.push_back(slot);
            }
        }
        if ( in.eof() && (layout.slots.size() == count) ) {
            return layout;
        }
    }
    layout.slots.resize(count);
    for (size_t k = 0; k < count; ++k) {
        layout.slots[k] = static_cast<int>(k);
    }

    return layout;
}

Lattice
tessellate(const Grid& g,
           int resolution)
{
    Lattice l;
    if ( !g.valid() ) {
        return l;
    }
    const int r = (std::max)(1, resolution);
    l.resolution = r;
    l.nx = (g.cols - 1) * r + 1;
    l.ny = (g.rows - 1) * r + 1;
    l.v.resize(static_cast<size_t>(l.nx) * l.ny);
    // the Bernstein polynomials at k / r, k = 0 ... r (exactly 0 and 1 at the ends)
    std::vector<double> basis(4 * static_cast<size_t>(r + 1));
    for (int k = 0; k <= r; ++k) {
        bernstein( (k == r) ? 1. : static_cast<double>(k) / r, &basis[4 * static_cast<size_t>(k)] );
    }
    Point B[4][4];
    for (int cj = 0; cj < g.rows - 1; ++cj) {
        for (int ci = 0; ci < g.cols - 1; ++ci) {
            bezierPatchNet(g, ci, cj, B);
            // the vertices that this cell owns: those of its left and bottom edges, and its right (top) edge
            // only for the last column (row), so that every vertex is computed once
            const int kx1 = (ci == g.cols - 2) ? r : r - 1;
            const int ky1 = (cj == g.rows - 2) ? r : r - 1;
            for (int ky = 0; ky <= ky1; ++ky) {
                for (int kx = 0; kx <= kx1; ++kx) {
                    l.v[static_cast<size_t>(cj * r + ky) * l.nx + (ci * r + kx)] =
                        patchPoint(B, &basis[4 * static_cast<size_t>(kx)], &basis[4 * static_cast<size_t>(ky)]);
                }
            }
        }
    }

    return l;
}

OfxRectD
latticeBounds(const Lattice& l)
{
    OfxRectD r = {1., 1., 0., 0.};
    bool first = true;
    for (const Point& p : l.v) {
        if ( !std::isfinite(p.x) || !std::isfinite(p.y) ) {
            continue; // a vertex at infinity or NaN: its triangles cover nothing (rasterise)
        }
        if (first) {
            r = {p.x, p.y, p.x, p.y};
            first = false;
        } else {
            r.x1 = (std::min)(r.x1, p.x);
            r.y1 = (std::min)(r.y1, p.y);
            r.x2 = (std::max)(r.x2, p.x);
            r.y2 = (std::max)(r.y2, p.y);
        }
    }

    return r;
}

// The doubled signed area of the triangle (d0, d1, d2), in *det, and false if the triangle is degenerate: a zero or
// NaN area, or one within the rounding of its two products (a triangle collapsed onto a line gives a residue of a few
// ulp of the products, whose sign depends on how the compiler fuses the multiply-adds)
static bool
triangleDet(const Point& d0,
            const Point& d1,
            const Point& d2,
            double* det)
{
    const double dx1 = d1.x - d0.x, dy1 = d1.y - d0.y;
    const double dx2 = d2.x - d0.x, dy2 = d2.y - d0.y;
    const double p1 = dx1 * dy2, p2 = dx2 * dy1;
    *det = p1 - p2;

    return std::abs(*det) > 8. * DBL_EPSILON * ( std::abs(p1) + std::abs(p2) ); // false for NaN
}

// The affine map that takes the triangle (d0, d1, d2), of doubled signed area det (triangleDet), to (s0, s1, s2)
static Affine
triangleAffineOfDet(const Point& d0,
                    const Point& d1,
                    const Point& d2,
                    double det,
                    const Point& s0,
                    const Point& s1,
                    const Point& s2)
{
    const double dx1 = d1.x - d0.x, dy1 = d1.y - d0.y;
    const double dx2 = d2.x - d0.x, dy2 = d2.y - d0.y;
    const double sx1 = s1.x - s0.x, sy1 = s1.y - s0.y;
    const double sx2 = s2.x - s0.x, sy2 = s2.y - s0.y;
    Affine m;
    // L = S D^-1, with D^-1 = [dy2 -dx2; -dy1 dx1] / det
    m.a = (sx1 * dy2 - sx2 * dy1) / det;
    m.b = (sx2 * dx1 - sx1 * dx2) / det;
    m.d = (sy1 * dy2 - sy2 * dy1) / det;
    m.e = (sy2 * dx1 - sy1 * dx2) / det;
    m.c = s0.x - (m.a * d0.x + m.b * d0.y);
    m.f = s0.y - (m.d * d0.x + m.e * d0.y);

    return m;
}

bool
triangleAffine(const Point& d0,
               const Point& d1,
               const Point& d2,
               const Point& s0,
               const Point& s1,
               const Point& s2,
               Affine* m)
{
    double det;
    if ( !triangleDet(d0, d1, d2, &det) ) {
        return false;
    }
    *m = triangleAffineOfDet(d0, d1, d2, det, s0, s1, s2);

    return true;
}

// The edge function of the edge from the vertex of index ia to the one of index ib at p: the cross product of
// (b - a) and (p - a), always computed from the vertex of the lower index, and negated for the other direction, so
// that two triangles that share an edge get exactly opposite values on it, and a pixel center on a shared edge is
// covered by at least one of them.
static double
edgeFunction(const Lattice& l,
             int ia,
             int ib,
             double px,
             double py)
{
    const bool forward = ia < ib;
    const Point& a = l.v[forward ? ia : ib];
    const Point& b = l.v[forward ? ib : ia];
    const double e = (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x);

    return forward ? e : -e;
}

void
rasterise(const Lattice& dst,
          const Lattice* src0,
          const Lattice* src1,
          const OfxRectI& window,
          PixelMap* map)
{
    const Lattice* srcs[2] = {src0, src1};
    map->window = window;
    const int w = (std::max)(0, window.x2 - window.x1);
    const int h = (std::max)(0, window.y2 - window.y1);
    map->triangle.assign(static_cast<size_t>(w) * h, -1);
    for (int s = 0; s < 2; ++s) {
        map->toSource[s].clear();
        assert( !srcs[s] || (srcs[s]->nx == dst.nx && srcs[s]->ny == dst.ny) );
    }
    if ( (w == 0) || (h == 0) || (dst.nx < 2) || (dst.ny < 2) ) {
        return;
    }
    const int r = dst.resolution;
    const int cellsX = (dst.nx - 1) / r;
    const int cellsY = (dst.ny - 1) / r;
    auto rasteriseTriangle = [&](int i0, int i1, int i2) {
        const Point& a = dst.v[i0];
        const Point& b = dst.v[i1];
        const Point& c = dst.v[i2];
        double area;
        if ( !triangleDet(a, b, c, &area) ) { // degenerate, or NaN
            return;
        }
        const double sign = (area > 0.) ? 1. : -1.;
        // the pixels whose centers x + 0.5 are within the bounding box
        const double bx1 = (std::min)( a.x, (std::min)(b.x, c.x) );
        const double bx2 = (std::max)( a.x, (std::max)(b.x, c.x) );
        const double by1 = (std::min)( a.y, (std::min)(b.y, c.y) );
        const double by2 = (std::max)( a.y, (std::max)(b.y, c.y) );
        if ( !(bx2 >= window.x1) || !(bx1 <= window.x2) || !(by2 >= window.y1) || !(by1 <= window.y2) ) {
            return;
        }
        // clamped to the window in floating point before the conversion, which is undefined outside the int range
        const int x1 = static_cast<int>( std::ceil( (std::max)(bx1 - 0.5, static_cast<double>(window.x1)) ) );
        const int x2 = static_cast<int>( std::floor( (std::min)(bx2 - 0.5, static_cast<double>(window.x2 - 1)) ) );
        const int y1 = static_cast<int>( std::ceil( (std::max)(by1 - 0.5, static_cast<double>(window.y1)) ) );
        const int y2 = static_cast<int>( std::floor( (std::min)(by2 - 0.5, static_cast<double>(window.y2 - 1)) ) );
        int32_t index = -1; // the triangle's index in toSource, once it covers a pixel
        for (int y = y1; y <= y2; ++y) {
            const double py = y + 0.5;
            int32_t* row = &map->triangle[static_cast<size_t>(y - window.y1) * w];
            for (int x = x1; x <= x2; ++x) {
                const double px = x + 0.5;
                if ( (sign * edgeFunction(dst, i0, i1, px, py) >= 0.) &&
                     (sign * edgeFunction(dst, i1, i2, px, py) >= 0.) &&
                     (sign * edgeFunction(dst, i2, i0, px, py) >= 0.) ) {
                    if (index < 0) {
                        index = static_cast<int32_t>( map->toSource[0].size() );
                        for (int s = 0; s < 2; ++s) {
                            Affine m; // the identity for a missing source (never read)
                            if (srcs[s]) {
                                const Lattice& l = *srcs[s];
                                m = triangleAffineOfDet(a, b, c, area, l.v[i0], l.v[i1], l.v[i2]);
                            }
                            map->toSource[s].push_back(m);
                        }
                    }
                    row[x - window.x1] = index;
                }
            }
        }
    };
    for (int cj = 0; cj < cellsY; ++cj) {
        for (int ci = 0; ci < cellsX; ++ci) {
            for (int ky = 0; ky < r; ++ky) {
                for (int kx = 0; kx < r; ++kx) {
                    const int I = ci * r + kx;
                    const int J = cj * r + ky;
                    const int v00 = J * dst.nx + I;
                    const int v10 = v00 + 1;
                    const int v01 = v00 + dst.nx;
                    const int v11 = v01 + 1;
                    rasteriseTriangle(v00, v10, v11);
                    rasteriseTriangle(v00, v11, v01);
                }
            }
        }
    }
    // only one array of affine maps is kept for a missing source
    for (int s = 0; s < 2; ++s) {
        if (!srcs[s]) {
            map->toSource[s].clear();
        }
    }
} // rasterise
} // namespace GridWarpMesh
