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
 * Finds the lines of an ordinary shot for LensDistortion's analysis, from its edges: alternates between cutting the
 * undistorted edges into straight segments, and solving the lens on them (LensAnalysis.md, "Finding the lines"). Moves the
 * points of a line drawn by hand to these edges (LensAnalysis.md, "Snapping points to edges"). No host call
 * (tests/lensdistortion/functional).
 */

#ifndef openfx_misc_Distortion_LensFindLines_h
#define openfx_misc_Distortion_LensFindLines_h

#include <cstddef>
#include <functional>
#include <vector>

#include "EdgeDetector.h"
#include "LensSolve.h"

namespace LensFindLines {
enum class Status
{
    eFound,
    eNotEnough, // too few straight edges
    eNoSolution, // no correction without a fold
    eAborted,
};

// A straight edge of the scene
struct Line
{
    std::size_t image; // its index in the edges
    LensSolve::Polyline points; // at most 20, evenly spaced along the edge, which they average
};

// What a round did, for the tests
struct Round
{
    int stage; // the coefficients solved are those whose stage is at most this
    double tolerance; // that the edges were cut with, in pixels
    std::size_t segments; // the longest ones, at most 200
    double error; // RMS over all the points of the segments after solving, in pixels
    std::vector<double> values; // of all the coefficients, after solving
};

struct Result
{
    Status status = Status::eNotEnough;
    std::vector<Line> lines; // the longest ones first, at most 100
    std::vector<double> values; // of the coefficients, in the order of the problem. Solving the lines refines them
    double tolerance = 0.; // that the lines were cut with, in pixels
    std::vector<Round> rounds;
};

// The edges of an image, the luminance or for a linear image its square root. Higher sensitivities, from 0 to 1, find
// weaker ones. The straight sides of black or plain bars around the picture, or on some of its sides, are left out: they
// are straight in the distorted image, and aren't in the scene. aborted is called every few rows: when it returns true, as
// it must from then on, there is no edge
std::vector<EdgeDetector::Curve> findEdges(const ImageView& image, double sensitivity, const std::function<bool()>& aborted = {});

// Keeps the edges that find() can use, those that are long enough for the format, and of these the longest ones, up to
// about maxPoints points
void keepLongEdges(const OfxRectD& format, std::size_t maxPoints, std::vector<EdgeDetector::Curve>* edges);

// What snapLine() did
struct Snap
{
    int moved; // the number of points that are now on an edge
    bool isLeft; // whether the points were put back, since the line would have been less smooth
};

// Moves the points of a line to an edge along it, across the line and at most 5 pixels away, all to the same side of what
// has two, and leaves those without one. The points and the edges are in pixels (LensAnalysis.md, "Snapping points to
// edges")
Snap snapLine(const std::vector<EdgeDetector::Curve>& edges, LensSolve::Polyline* points);

// edges: those of each image, in the pixels of problem.format. Starts from the coefficients of problem, then from the
// defaults if that finds nothing, and gives the same result for the same input. aborted is called for each edge and each
// step of the solver, with the part of the rounds that is done, from 0 to 1 (they often end much earlier), and stops
// everything when it gives true
Result find(const LensSolve::Problem& problem,
            const std::vector<std::vector<EdgeDetector::Curve>>& edges,
            const std::function<bool(double done)>& aborted);
} // namespace LensFindLines

#endif // openfx_misc_Distortion_LensFindLines_h
