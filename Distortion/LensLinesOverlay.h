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
 * The geometry of the overlay of LensDistortion's analysis: where the lines are shown, what the pen hits, and the edits
 * of the lines. It calls no host function and draws nothing (LensAnalysis.cpp has the interact), so that it is tested
 * without a viewer (tests/lensdistortion/functional/overlay_geometry.cpp).
 *
 * Positions are canonical coordinates at full resolution, as the pen's are; pixelScale is the size of a screen pixel in
 * them (kOfxInteractPropPixelScale).
 */

#ifndef openfx_misc_Distortion_LensLinesOverlay_h
#define openfx_misc_Distortion_LensLinesOverlay_h

#include <cstddef>
#include <functional>
#include <vector>

#include "ofxCore.h" // OfxPointD

#include "LensLines.h"

namespace LensLinesOverlay {
using LensLines::Line;
using LensLines::Lines;

// The two maps between the original image, where the points are stored, and the image that the viewer shows. Each gives
// false where there is no such position.
struct View
{
    using Map = std::function<bool(const OfxPointD& from, OfxPointD* to)>;

    Map toScreen;
    Map fromScreen;
};

// The view of an image that is not corrected: both maps are the identity
View identityView();

// The place of a point, or of a segment: segment i is between the points i and i + 1
struct Hit
{
    int line = -1;
    int point = -1; // or -1
    int segment = -1; // or -1

    bool valid() const { return line >= 0; }
    bool operator==(const Hit& o) const { return line == o.line && point == o.point && segment == o.segment; }
    bool operator!=(const Hit& o) const { return !(*this == o); }
};

// One flag per point of each line
using Selection = std::vector<std::vector<bool>>;

// A line of the current frame, as the viewer shows it
struct ShownLine
{
    int line = -1; // its index in the lines
    std::vector<OfxPointD> points; // NaN for a point that can't be shown, which nothing hits
    std::vector<std::vector<OfxPointD>> segments; // the polyline of each segment; empty next to such a point
};

// Whether a line drawn at time is on the frame of the viewer: the text form of the lines rounds the times
bool isOnFrame(double lineTime, double time);

// The lines of the frame, with their segments cut every 20 screen pixels, so that each shows its real bend
std::vector<ShownLine> showLines(const Lines& lines, double time, const View& view, const OfxPointD& pixelScale);

// The nearest point within tolerance screen pixels along x and y, or the nearest segment within tolerance. Of the points
// at the same place, one that is alone in its line goes first, since it can't be taken by a segment, then a selected one,
// then one of a line with a selected point, then that of the first line
Hit hitPoint(const std::vector<ShownLine>& shown, const Selection& selection, const OfxPointD& pen, const OfxPointD& pixelScale, double tolerance);
Hit hitSegment(const std::vector<ShownLine>& shown, const OfxPointD& pen, const OfxPointD& pixelScale, double tolerance);

// A selection of nothing, with the shape of lines
Selection emptySelection(const Lines& lines);
bool fits(const Selection& selection, const Lines& lines);
bool isEmpty(const Selection& selection);

// Whether the point of hit, or all the points of its line if it is a segment, are selected; and selects them, or not
bool isSelected(const Selection& selection, const Hit& hit);
void select(Selection* selection, const Hit& hit, bool selected);

// base, and the points between the opposite corners a and b of the screen
Selection marqueeSelection(const std::vector<ShownLine>& shown, const Selection& base, const OfxPointD& a, const OfxPointD& b);

// The edits. Those that take a position on the screen give false, and change nothing, where it has no position in the
// original image.

// Moves the selected points by delta on the screen. All or none: false if one of them can't be moved
bool movePoints(const Selection& selection, const View& view, const OfxPointD& delta, Lines* lines);

// Inserts a point in the segment hit
bool insertPoint(const Hit& hit, const View& view, const OfxPointD& pen, Lines* lines);

// Adds a point at the end of a line
bool addPoint(int line, const View& view, const OfxPointD& pen, Lines* lines);

// Deletes the selected points, which joins their neighbours, and the lines left with fewer than two points
void removePoints(const Selection& selection, Lines* lines);
} // namespace LensLinesOverlay

#endif // openfx_misc_Distortion_LensLinesOverlay_h
