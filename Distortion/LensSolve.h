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
 * The solver of LensDistortion's analysis: the coefficients of a distortion model that make lines straight
 * (Distortion.md). No host call (tests/lensdistortion/functional). Positions are pixels at a render scale of 1, as
 * DistortionModel's are.
 */

#ifndef openfx_misc_Distortion_LensSolve_h
#define openfx_misc_Distortion_LensSolve_h

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

#include "ofxCore.h" // OfxPointD, OfxRectD

#include "DistortionModel.h"

namespace LensSolve {
using Polyline = std::vector<OfxPointD>;

// A coefficient to solve
struct Coefficient
{
    double start = 0.; // its current value
    double defaultValue = 0.; // no distortion, or the center of the format
    double scale = 1.; // s_p: the range of real lenses, for the weak pull to the default
    int stage = 0; // from the defaults: 0 is solved first, then 0 and 1, and so on (the center last)
};

struct Problem
{
    OfxRectD format; // in pixels
    std::vector<Coefficient> coefficients;
    // the model with these values, in the order of coefficients; the other parameters are the user's
    std::function<std::unique_ptr<OFX::DistortionModel>(const std::vector<double>&)> model;
};

enum class Status
{
    eSolved,
    eNotEnough, // too few lines of 3 points or more, or too few points for the coefficients
    eNoSolution, // no correction without a fold
    eAborted,
};

struct Solution
{
    Status status = Status::eNotEnough;
    std::vector<double> values; // in the order of Problem::coefficients
    std::vector<bool> determined; // false: the lines don't tell it. It is pulled to its default, weakly
    double error = 0.; // RMS over the points used, in pixels of the original image
    // One per input line, as lineErrors() below: with values, or with the start values if there is no solution
    std::vector<double> lineErrors;
    int linesUsed = 0;
    // The lines are straight without a correction, up to their noise: the values are the defaults,
    bool throughCenter = false; // because every line goes through the center of the image, and so shows no distortion
    bool straight = false; // because there is no visible distortion
};

// The number of points to add before solve() can run, 0 if it can. Lines are missing if fewer than 2 have 3 points
int missingPoints(std::size_t coefficients, const std::vector<Polyline>& lines);

enum class Search
{
    eBest, // from the start values and from the defaults, and the best solution is kept
    eStart, // from the start values, and from the defaults only if that fails: faster, near a solution
};

// aborted, if given, is called for each value of the coefficients that is tried, and stops everything when it gives true
Solution solve(const Problem& problem,
               const std::vector<Polyline>& lines,
               Search search = Search::eBest,
               const std::function<bool()>& aborted = {});

// The RMS distance of each line to its straight line with a given model, in pixels of the original image; -1 if it
// isn't used (fewer than 3 points), and infinity if the model folds the image at one of its points
std::vector<double> lineErrors(const OFX::DistortionModel& model, const std::vector<Polyline>& lines);

// Whether u is the undistorted position of d, with both on the branch of the model that continues the center of the
// image. The numerical inverse of a model may also find a position beyond a fold
bool isOnImageBranch(const OFX::DistortionModel& model, const OfxPointD& d, const OfxPointD& u);

// What the solver measures the distances with, for LensFindLines

// The undistorted position of a point, and the derivatives of undistort there
struct Undistorted
{
    OfxPointD u;
    double xx, xy, yx, yy; // d u.x / d x, d u.x / d y, d u.y / d x, d u.y / d y
};

enum class Branch
{
    eImage, // the one that continues the center of the image
    eFolded, // beyond a fold or a pole, or the model has no value there
    eFlat, // u is constant along a direction: beyond the largest angle of a fisheye projection, which clamps it
};

Branch undistortPoint(const OFX::DistortionModel& model, const OfxPointD& d, Undistorted* out);

// The length of the gradient of n . u(d) over d: a move of 1 pixel of d moves u by up to this along the unit vector n
double gradientLength(const Undistorted& p, const OfxPointD& n);

// The signed distance of each point to the straight line of its polyline, in pixels of the original image; empty if a
// point isn't on the branch of the image
std::vector<double> distances(const OFX::DistortionModel& model, const Polyline& line);
} // namespace LensSolve

#endif // openfx_misc_Distortion_LensSolve_h
