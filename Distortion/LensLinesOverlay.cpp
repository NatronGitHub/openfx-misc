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
 * The geometry of the overlay of LensDistortion's analysis, see LensLinesOverlay.h.
 */

#include "LensLinesOverlay.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

namespace LensLinesOverlay {
static bool
isFinite(const OfxPointD& p)
{
    return std::isfinite(p.x) && std::isfinite(p.y);
}

static bool
mapped(const View::Map& map,
       const OfxPointD& from,
       OfxPointD* to)
{
    return map(from, to) && isFinite(*to);
}

View
identityView()
{
    const View::Map identity = [](const OfxPointD& from, OfxPointD* to) {
        *to = from;

        return true;
    };

    return {identity, identity};
}

bool
isOnFrame(double lineTime,
          double time)
{
    return std::fabs(lineTime - time) < 1e-3;
}

// The polyline on the screen from the point a to the point b of a line, shown at shownA and shownB. Empty if a part of
// it can't be shown.
static std::vector<OfxPointD>
showSegment(const OfxPointD& a,
            const OfxPointD& b,
            const OfxPointD& shownA,
            const OfxPointD& shownB,
            const View& view,
            const OfxPointD& pixelScale)
{
    constexpr double kCut = 20.; // screen pixels
    constexpr double kMaxPieces = 1000.; // of a segment much longer than the viewer
    const double length = std::hypot( (shownB.x - shownA.x) / pixelScale.x, (shownB.y - shownA.y) / pixelScale.y );
    const int pieces = static_cast<int>( std::ceil( (std::min)( (std::max)(length / kCut, 1.), kMaxPieces ) ) );
    std::vector<OfxPointD> polyline = {shownA};
    for (int i = 1; i < pieces; ++i) {
        const double t = static_cast<double>(i) / pieces;
        OfxPointD p;
        if ( !mapped(view.toScreen, {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)}, &p) ) {
            return {};
        }
        polyline.push_back(p);
    }
    polyline.push_back(shownB);

    return polyline;
}

std::vector<ShownLine>
showLines(const Lines& lines,
          double time,
          const View& view,
          const OfxPointD& pixelScale)
{
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    std::vector<ShownLine> shown;

    for (std::size_t l = 0; l < lines.size(); ++l) {
        if ( !isOnFrame(lines[l].time, time) ) {
            continue;
        }
        const std::vector<OfxPointD>& points = lines[l].points;
        ShownLine s;
        s.line = static_cast<int>(l);
        for (const OfxPointD& p : points) {
            OfxPointD q;
            s.points.push_back( mapped(view.toScreen, p, &q) ? q : OfxPointD{kNaN, kNaN} );
        }
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            const bool ends = isFinite(s.points[i]) && isFinite(s.points[i + 1]);
            s.segments.push_back( ends ? showSegment(points[i], points[i + 1], s.points[i], s.points[i + 1], view, pixelScale) :
                                  std::vector<OfxPointD>() );
        }
        shown.push_back( std::move(s) );
    }

    return shown;
}

Hit
hitPoint(const std::vector<ShownLine>& shown,
         const Selection& selection,
         const OfxPointD& pen,
         const OfxPointD& pixelScale,
         double tolerance)
{
    Hit hit;
    double nearest = std::numeric_limits<double>::infinity();
    int rank = 0; // of the hit, among the points at the same place

    for (const ShownLine& s : shown) {
        const std::vector<bool>& selected = selection.at(s.line);
        const int lineRank = ( (s.points.size() == 1) ? 3 : 0 ) + ( ( std::find(selected.begin(), selected.end(), true) != selected.end() ) ? 1 : 0 );
        for (std::size_t i = 0; i < s.points.size(); ++i) {
            const double dx = std::fabs(s.points[i].x - pen.x) / pixelScale.x;
            const double dy = std::fabs(s.points[i].y - pen.y) / pixelScale.y;
            const double distance = std::hypot(dx, dy);
            const int pointRank = lineRank + (selected.at(i) ? 1 : 0);
            const bool isNearer = (distance < nearest) || ( (distance == nearest) && (pointRank > rank) );
            if ( (dx <= tolerance) && (dy <= tolerance) && isNearer ) {
                nearest = distance;
                rank = pointRank;
                hit.line = s.line;
                hit.point = static_cast<int>(i);
            }
        }
    }

    return hit;
}

// The distance from the origin to the segment ab
static double
distanceToSegment(const OfxPointD& a,
                  const OfxPointD& b)
{
    const OfxPointD d = {b.x - a.x, b.y - a.y};
    const double length2 = d.x * d.x + d.y * d.y;
    const double t = (length2 > 0.) ? (std::min)( (std::max)(-(a.x * d.x + a.y * d.y) / length2, 0.), 1. ) : 0.;

    return std::hypot(a.x + t * d.x, a.y + t * d.y);
}

Hit
hitSegment(const std::vector<ShownLine>& shown,
           const OfxPointD& pen,
           const OfxPointD& pixelScale,
           double tolerance)
{
    Hit hit;
    double nearest = tolerance;
    const auto fromPen = [&](const OfxPointD& p) {
        return OfxPointD{(p.x - pen.x) / pixelScale.x, (p.y - pen.y) / pixelScale.y};
    };

    for (const ShownLine& s : shown) {
        for (std::size_t i = 0; i < s.segments.size(); ++i) {
            const std::vector<OfxPointD>& polyline = s.segments[i];
            for (std::size_t k = 0; k + 1 < polyline.size(); ++k) {
                const double distance = distanceToSegment( fromPen(polyline[k]), fromPen(polyline[k + 1]) );
                if (distance <= nearest) {
                    nearest = distance;
                    hit.line = s.line;
                    hit.segment = static_cast<int>(i);
                }
            }
        }
    }

    return hit;
}

Selection
emptySelection(const Lines& lines)
{
    Selection selection;

    for (const Line& line : lines) {
        selection.emplace_back(line.points.size(), false);
    }

    return selection;
}

bool
fits(const Selection& selection,
     const Lines& lines)
{
    return std::equal( selection.begin(), selection.end(), lines.begin(), lines.end(),
                       [](const std::vector<bool>& s, const Line& line) { return s.size() == line.points.size(); } );
}

bool
isEmpty(const Selection& selection)
{
    return std::none_of(selection.begin(), selection.end(), [](const std::vector<bool>& s) {
        return std::find(s.begin(), s.end(), true) != s.end();
    });
}

bool
isSelected(const Selection& selection,
           const Hit& hit)
{
    const std::vector<bool>& s = selection.at(hit.line);

    return (hit.point >= 0) ? s.at(hit.point) : ( std::find(s.begin(), s.end(), false) == s.end() );
}

void
select(Selection* selection,
       const Hit& hit,
       bool selected)
{
    std::vector<bool>& s = selection->at(hit.line);

    if (hit.point >= 0) {
        s.at(hit.point) = selected;
    } else {
        s.assign(s.size(), selected);
    }
}

Selection
marqueeSelection(const std::vector<ShownLine>& shown,
                 const Selection& base,
                 const OfxPointD& a,
                 const OfxPointD& b)
{
    Selection selection = base;

    for (const ShownLine& s : shown) {
        for (std::size_t i = 0; i < s.points.size(); ++i) {
            const OfxPointD& p = s.points[i];
            if ( (p.x >= (std::min)(a.x, b.x)) && (p.x <= (std::max)(a.x, b.x)) &&
                 (p.y >= (std::min)(a.y, b.y)) && (p.y <= (std::max)(a.y, b.y)) ) {
                selection.at(s.line).at(i) = true;
            }
        }
    }

    return selection;
}

bool
movePoints(const Selection& selection,
           const View& view,
           const OfxPointD& delta,
           Lines* lines)
{
    assert( fits(selection, *lines) );
    Lines moved = *lines;
    for (std::size_t l = 0; l < moved.size(); ++l) {
        for (std::size_t i = 0; i < moved[l].points.size(); ++i) {
            if (!selection[l][i]) {
                continue;
            }
            OfxPointD& p = moved[l].points[i];
            OfxPointD q;
            if ( !mapped(view.toScreen, p, &q) || !mapped(view.fromScreen, {q.x + delta.x, q.y + delta.y}, &p) ) {
                return false;
            }
        }
    }
    *lines = std::move(moved);

    return true;
}

bool
insertPoint(const Hit& hit,
            const View& view,
            const OfxPointD& pen,
            Lines* lines)
{
    OfxPointD p;

    if ( !mapped(view.fromScreen, pen, &p) ) {
        return false;
    }
    std::vector<OfxPointD>& points = lines->at(hit.line).points;
    points.insert(points.begin() + hit.segment + 1, p);

    return true;
}

bool
addPoint(int line,
         const View& view,
         const OfxPointD& pen,
         Lines* lines)
{
    OfxPointD p;

    if ( !mapped(view.fromScreen, pen, &p) ) {
        return false;
    }
    lines->at(line).points.push_back(p);

    return true;
}

void
removePoints(const Selection& selection,
             Lines* lines)
{
    assert( fits(selection, *lines) );
    Lines kept;
    for (std::size_t l = 0; l < lines->size(); ++l) {
        const Line& line = (*lines)[l];
        const std::vector<bool>& s = selection[l];
        if ( std::find(s.begin(), s.end(), true) == s.end() ) {
            kept.push_back(line); // also a line whose first point has just been drawn
            continue;
        }
        Line left = line;
        left.points.clear();
        for (std::size_t i = 0; i < line.points.size(); ++i) {
            if (!s[i]) {
                left.points.push_back(line.points[i]);
            }
        }
        if (left.points.size() >= 2) {
            kept.push_back( std::move(left) );
        }
    }
    *lines = std::move(kept);
}
} // namespace LensLinesOverlay
