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
 * A sub-pixel edge detector, for the analysis of LensDistortion: the method of Canny and Devernay, written from an
 * independent specification (EdgeDetector.md). No host call and no OFX type (tests/lensdistortion/functional).
 */

#ifndef openfx_misc_Distortion_EdgeDetector_h
#define openfx_misc_Distortion_EdgeDetector_h

#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "ImageView.h"

namespace EdgeDetector {
// A position in the image, where the center of pixel (i, j) is at (i + 0.5, j + 0.5)
struct Point
{
    double x;
    double y;
};

// The strength of an edge is the length of (right - left, top - bottom), the differences between the two neighbors of
// a pixel in the smoothed image. A sharp step of height h has a strength of h without smoothing, and 0.64 h for a
// sigma of 1.
struct Options
{
    double sigma = 1.; // standard deviation of the Gaussian that smooths the image first, in pixels; 0 or less: none
    double lowThreshold = 0.; // a curve is cut where its strength is below this (at most highThreshold)
    double highThreshold = 0.; // a curve is kept if its strength reaches this somewhere
    bool linkCorners = false; // also link points whose gradients are 90 degrees apart or more, across a sharp corner
};

struct Curve
{
    // Two or more, about a pixel apart, with the brighter side on the left if y points up
    std::vector<Point> points;
    bool closed = false; // the last point is linked to the first, which isn't repeated
};

// The curves are in no particular order. A NaN or infinite pixel has no edge near it, up to 4 sigma + 3 pixels away.
// aborted is called every few rows: when it returns true, as it must from then on, detect() gives nothing, soon after
std::vector<Curve> detect(const ImageView& image, const Options& options, const std::function<bool()>& aborted = {});

// The places nearest to a point where the curves cross the normal through it, at most maxDistance away: where to move a
// point of a line to snap it to an edge. The normal is that of the line, of any length. The first place is on an edge
// whose bright side is the one that the normal points to, and the second on one whose bright side is the other: the two
// sides of something thin. Curves that cross the normal at less than 45 degrees are ignored, since they don't follow the
// line
std::array<std::optional<Point>, 2> nearestOnNormal(const std::vector<Curve>& curves, const Point& point, const Point& normal, double maxDistance);
} // namespace EdgeDetector

#endif // openfx_misc_Distortion_EdgeDetector_h
