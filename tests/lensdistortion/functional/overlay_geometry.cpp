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

// functional_lensdistortion_overlay_geometry: the geometry of the viewer overlay of LensDistortion's analysis
// (Distortion/LensLinesOverlay.h), with no host: what the pen hits, the selection rectangle, and the edits of the lines,
// on the original image and on the corrected one, where the points move through the maps of the lens.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <cmath>
#include <memory>
#include <vector>

#include "SxCheck.h"

#include "Distortion/DistortionModel.h"
#include "Distortion/LensLinesOverlay.h"

namespace {
using namespace LensLinesOverlay;
using SxCheck::check;

constexpr double kTolerance = 6.; // screen pixels
constexpr OfxPointD kOnePixel = {1., 1.};

bool
isNear(const OfxPointD& p,
       double x,
       double y,
       double tolerance = 1e-6)
{
    return std::fabs(p.x - x) <= tolerance && std::fabs(p.y - y) <= tolerance;
}

bool
isHit(const Hit& h,
      int line,
      int point,
      int segment)
{
    return h.line == line && h.point == point && h.segment == segment;
}

Line
lineAt(double time,
       const std::vector<OfxPointD>& points)
{
    Line line;
    line.time = time;
    line.points = points;

    return line;
}

// A horizontal line of three points and a vertical one of two, on the frame 1, between which is a line of the frame 2
Lines
someLines()
{
    return { lineAt( 1., { {100., 100.}, {200., 100.}, {300., 100.} } ),
             lineAt( 2., { {100., 100.}, {100., 300.} } ),
             lineAt( 1., { {200., 200.}, {200., 400.} } ) };
}

// The view of the corrected image of a lens with a strong barrel distortion, on 1000 x 1000 pixels
View
correctedView()
{
    OFX::DistortionModelNukeParams params;
    params.k1 = 0.3;
    const auto model = std::make_shared<OFX::DistortionModelNuke>(OfxRectD{0., 0., 1000., 1000.}, 1., params);
    View view;
    view.toScreen = [model](const OfxPointD& d, OfxPointD* u) { return model->undistortConverged(d.x, d.y, &u->x, &u->y); };
    view.fromScreen = [model](const OfxPointD& u, OfxPointD* d) { return model->distortConverged(u.x, u.y, &d->x, &d->y); };

    return view;
}

// The pen takes the nearest point or segment of the current frame, within 6 screen pixels at any zoom
void
testHits()
{
    const Lines lines = someLines();
    const std::vector<ShownLine> shown = showLines(lines, 1., identityView(), kOnePixel);
    const Selection none = emptySelection(lines);

    check(shown.size() == 2 && shown[0].line == 0 && shown[1].line == 2, "the lines of the other frames are not shown");
    check(isHit(hitPoint(shown, none, {203., 104.}, kOnePixel, kTolerance), 0, 1, -1), "a point near the pen");
    check(!hitPoint(shown, none, {207., 100.}, kOnePixel, kTolerance).valid(), "not one 7 pixels away");
    check(!hitPoint(shown, none, {100., 300.}, kOnePixel, kTolerance).valid(), "nor one of another frame");
    check(isHit(hitSegment(shown, {250., 104.}, kOnePixel, kTolerance), 0, -1, 1), "a segment near the pen");
    check(isHit(hitSegment(shown, {196., 300.}, kOnePixel, kTolerance), 2, -1, 0), "of the second line, with its index in all the lines");
    check(!hitSegment(shown, {250., 107.}, kOnePixel, kTolerance).valid(), "not one 7 pixels away");
    check(!hitSegment(shown, {307., 100.}, kOnePixel, kTolerance).valid(), "nor beyond the end of a line");

    // zoomed out 4 times along x and 2 times along y
    const OfxPointD scale = {4., 2.};
    const std::vector<ShownLine> small = showLines(lines, 1., identityView(), scale);
    check(isHit(hitPoint(small, none, {220., 110.}, scale, kTolerance), 0, 1, -1), "the tolerance is in screen pixels");
    check(!hitPoint(small, none, {220., 114.}, scale, kTolerance).valid(), "along each axis");
    check(isHit(hitSegment(small, {250., 110.}, scale, kTolerance), 0, -1, 1), "for a segment too");
    check(!hitSegment(small, {250., 114.}, scale, kTolerance).valid(), "along each axis");

    // two points close to each other
    const std::vector<ShownLine> close = showLines({lineAt( 1., { {0., 0.}, {5., 0.} } )}, 1., identityView(), kOnePixel);
    check(isHit(hitPoint(close, {{false, false}}, {4., 0.}, kOnePixel, kTolerance), 0, 1, -1), "the nearest of two points");

    // a line that starts on the end of another one
    const Lines joined = { lineAt( 1., { {0., 0.}, {100., 0.} } ), lineAt( 1., { {100., 0.}, {100., 80.} } ) };
    const std::vector<ShownLine> both = showLines(joined, 1., identityView(), kOnePixel);
    const auto hitWith = [&](const Selection& selection) { return hitPoint(both, selection, {103., 1.}, kOnePixel, kTolerance); };
    check(isHit(hitWith({ {false, false}, {false, false} }), 0, 1, -1), "of two points at the same place, that of the first line");
    check(isHit(hitWith({ {false, false}, {false, true} }), 1, 0, -1), "or of the line with a selected point");
    check(isHit(hitWith({ {true, false}, {true, false} }), 1, 0, -1), "or the selected one");
    check(isHit(hitWith({ {false, true}, {true, true} }), 0, 1, -1), "or the first one if both are");
    Lines three = joined;
    three.push_back( lineAt( 1., { {100., 0.} } ) );
    const std::vector<ShownLine> alone = showLines(three, 1., identityView(), kOnePixel);
    check(isHit(hitPoint(alone, { {false, true}, {true, true}, {false} }, {103., 1.}, kOnePixel, kTolerance), 2, 0, -1), "or before all, the one that is alone in its line");
    check(isHit(hitPoint(both, { {true, true}, {false, false} }, {100., 77.}, kOnePixel, kTolerance), 1, 1, -1), "a nearer point goes before a selected one");
}

// The text form of the lines rounds their times to 3 decimals
void
testFrames()
{
    check(isOnFrame(1.333, 4. / 3.), "a line drawn at a fractional time is on its frame");
    check(!isOnFrame(1., 1.5), "not on the next half frame (fields)");
}

// The selection of points and of whole lines, and the selection rectangle, whose corners come in any order
void
testSelection()
{
    const Lines lines = someLines();
    const std::vector<ShownLine> shown = showLines(lines, 1., identityView(), kOnePixel);
    Selection selection = emptySelection(lines);

    check(fits(selection, lines) && isEmpty(selection), "no selection");
    const Hit point = hitPoint(shown, selection, {200., 100.}, kOnePixel, kTolerance);
    const Hit segment = hitSegment(shown, {250., 100.}, kOnePixel, kTolerance);
    select(&selection, point, true);
    check(isSelected(selection, point) && !isSelected(selection, segment), "a point is selected, not its line");
    select(&selection, segment, true);
    check(selection[0] == std::vector<bool>(3, true) && isSelected(selection, segment), "a segment selects its whole line");
    select(&selection, segment, false);
    check(isEmpty(selection), "and takes it out");

    selection[2][1] = true;
    const Selection marquee = marqueeSelection(shown, selection, {310., 90.}, {190., 210.});
    check(marquee[0] == std::vector<bool>({false, true, true}), "the points in the rectangle");
    check(marquee[1] == std::vector<bool>({false, false}), "not those of another frame, even inside it");
    check(marquee[2] == std::vector<bool>({true, true}), "are added to the selection");

    Lines fewer = lines;
    fewer.pop_back();
    check(!fits(selection, fewer), "a selection doesn't fit other lines");
}

// The edits, on the original image
void
testEdits()
{
    const View view = identityView();
    Lines lines = someLines();
    Selection selection = emptySelection(lines);

    selection[0][0] = selection[2][1] = true;
    check(movePoints(selection, view, {10., -5.}, &lines), "a move");
    check(isNear(lines[0].points[0], 110., 95.) && isNear(lines[2].points[1], 210., 395.), "moves the selected points of all the lines");
    check(isNear(lines[0].points[1], 200., 100.) && isNear(lines[2].points[0], 200., 200.), "and no other");

    Hit segment;
    segment.line = 0;
    segment.segment = 1;
    check(insertPoint(segment, view, {250., 102.}, &lines) && lines[0].points.size() == 4 && isNear(lines[0].points[2], 250., 102.),
          "a point inserted between the two ends of its segment");
    check(addPoint(0, view, {350., 100.}, &lines) && isNear(lines[0].points.back(), 350., 100.), "a point after the last one");

    // the neighbours of a deleted point are joined, and a line left with one point goes away
    lines = someLines();
    selection = emptySelection(lines);
    selection[0][1] = selection[2][0] = true;
    removePoints(selection, &lines);
    check(lines.size() == 2 && lines[1].time == 2., "a line left with one point is deleted");
    check(lines[0].points.size() == 2 && isNear(lines[0].points[1], 300., 100.), "the neighbours of a deleted point are joined");
    // the line that the user has just begun has one point: another edit leaves it alone
    lines.push_back( lineAt( 1., { {500., 500.} } ) );
    selection = emptySelection(lines);
    selection[1][0] = true;
    removePoints(selection, &lines);
    check(lines.size() == 2 && lines[1].points.size() == 1, "a line being drawn, with one point, stays");
}

// On the corrected image, the points are drawn and moved through the maps, and stored on the original one. A segment is
// straight on the original image, so it is drawn bent there: its cuts are at most 20 screen pixels long, more or less
// (the map isn't uniform).
void
testCorrectedImage()
{
    const View view = correctedView();
    const Lines lines = { lineAt( 1., { {200., 100.}, {800., 100.} } ) };
    const std::vector<ShownLine> shown = showLines(lines, 1., view, kOnePixel);
    OfxPointD end, middle;
    check(view.toScreen(lines[0].points[0], &end) && view.toScreen({500., 100.}, &middle), "the model has these points");
    check(isNear(shown[0].points[0], end.x, end.y), "a point is drawn where the correction moves it");
    check(std::fabs(end.y - middle.y) > 10., "a segment is bent there");
    double bend = 0., longest = 0.;
    const std::vector<OfxPointD>& polyline = shown[0].segments[0];
    for (std::size_t i = 0; i < polyline.size(); ++i) {
        bend = (std::max)(bend, std::fabs(polyline[i].y - end.y));
        longest = (i > 0) ? (std::max)( longest, std::hypot(polyline[i].x - polyline[i - 1].x, polyline[i].y - polyline[i - 1].y) ) : 0.;
    }
    check(std::fabs( bend - std::fabs(end.y - middle.y) ) < 1. && longest < 25., "its polyline shows the bend");
    const std::size_t zoomedOut = showLines(lines, 1., view, {4., 4.})[0].segments[0].size();
    check(zoomedOut > 2 && zoomedOut < polyline.size() / 3, "with fewer cuts when the viewer is zoomed out");
    check(isHit(hitSegment(shown, {middle.x, middle.y}, kOnePixel, kTolerance), 0, -1, 0), "and the pen takes it where it is drawn");

    Lines moved = lines;
    Selection selection = emptySelection(lines);
    selection[0][0] = true;
    check(movePoints(selection, view, {30., 40.}, &moved), "a move");
    OfxPointD after;
    view.toScreen(moved[0].points[0], &after);
    check(isNear(after, end.x + 30., end.y + 40., 1e-3), "follows the pen on the corrected image");
    check(addPoint(0, view, {600., 650.}, &moved), "a new point");
    view.toScreen(moved[0].points.back(), &after);
    check(isNear(after, 600., 650., 1e-3) && !isNear(moved[0].points.back(), 600., 650., 1.), "is under the pen, and stored on the original image");
}

// Where a map has no position, nothing is drawn or hit, and an edit changes nothing at all
void
testUnmapped()
{
    View view = identityView();
    view.toScreen = [](const OfxPointD& d, OfxPointD* u) { *u = d; return d.x < 250.; };
    view.fromScreen = [](const OfxPointD& u, OfxPointD* d) { *d = u; return u.x < 250.; };
    Lines lines = { lineAt( 1., { {100., 100.}, {200., 100.}, {300., 100.} } ) };
    const std::vector<ShownLine> shown = showLines(lines, 1., view, kOnePixel);

    check(std::isnan(shown[0].points[2].x) && shown[0].segments[1].empty() && !shown[0].segments[0].empty(), "a point without a position and its segment aren't drawn");
    check(!hitPoint(shown, emptySelection(lines), {300., 100.}, kOnePixel, kTolerance).valid() && !hitSegment(shown, {270., 100.}, kOnePixel, kTolerance).valid(), "nor hit");
    Selection selection = emptySelection(lines);
    selection[0][0] = selection[0][1] = true;
    check(!movePoints(selection, view, {100., 0.}, &lines) && isNear(lines[0].points[0], 100., 100.), "a move that a point can't follow moves none");
    check(!addPoint(0, view, {400., 100.}, &lines) && lines[0].points.size() == 3, "no point is added there");
}
} // namespace

int
main()
{
    testHits();
    testFrames();
    testSelection();
    testEdits();
    testCorrectedImage();
    testUnmapped();

    return SxCheck::summary("functional_lensdistortion_overlay_geometry");
}
