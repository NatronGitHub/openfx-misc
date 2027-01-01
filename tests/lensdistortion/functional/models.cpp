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

// functional_lensdistortion_models: every lens model that LensDistortion's analysis solves (Distortion/LensModels.h),
// with no host, on lines distorted by a known lens, exact or with noise: the parameters that are solved, their scales
// and stages, and the function that makes the model. The solver itself is tested by solve.cpp.
//
// The coefficients found are judged by the map error (synthetic.h), since those of a model compensate each other. The
// bounds are a little above the values measured with Apple clang on arm64 and GCC on x86-64, which --print shows.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "SxCheck.h"

#include "Distortion/LensModels.h"
#include "Distortion/LensSolve.h"

#include "synthetic.h"

namespace {
using namespace LensModels;
using namespace Synthetic;
using LensSolve::Problem;
using LensSolve::Solution;
using LensSolve::Status;

const OfxRectD kHD = {0., 0., 1920., 1080.};
const OfxRectD kScope = {0., 0., 1828., 1556.}; // of an anamorphic lens, with a pixel aspect ratio of 2

const std::vector<Segment> kOblique = {
    {-0.9, -0.5, 0.6, 0.5}, {-0.6, 0.5, 0.9, -0.5}, {-0.9, 0.1, -0.1, -0.5},
    {0.1, 0.5, 0.9, -0.1}, {-0.9, -0.1, -0.1, 0.5}, {0.1, -0.5, 0.9, 0.1},
};

struct Lens
{
    std::string name;
    Model model;
    std::vector<std::pair<std::string, double>> values; // by Parameter::label; the others have their defaults
    OfxRectD format;
    double par;
};

// One lens of each model
const std::vector<Lens> kLenses = {
    {"spherical", Model::eSpherical, {{"K1", 0.1}, {"Center x", 0.06}}, kHD, 1.},
    {"anamorphic", Model::eAnamorphic, {{"K1", 0.1}, {"Asymmetric x", 0.02}, {"Squeeze", 2.}, {"Twist", 3.}}, kHD, 1.},
    {"PFBarrel", Model::ePFBarrel, {{"C3", 0.1}, {"Center x", 0.53}}, kHD, 1.},
    {"3DE Classic", Model::e3DEClassic, {{"Distortion", 0.1}, {"lens center offset x", 0.02}}, kHD, 1.},
    {"3DE Anamorphic 6", Model::e3DEAnamorphic6, {{"Cx02", 0.08}, {"Cy02", 0.05}, {"Cx06", 0.003}}, kHD, 1.},
    {"3DE FishEye", Model::e3DEFishEye8, {{"Distortion - Degree 2", -0.03}}, kHD, 1.},
    {"3DE Radial Standard", Model::e3DEStandard, {{"Distortion - Degree 2", 0.1}, {"U - Degree 2", 0.01}}, kHD, 1.},
    {"3DE Anamorphic 4", Model::e3DEAnamorphic4, {{"Cx02", 0.08}, {"Cy02", 0.05}}, kHD, 1.},
    {"PanoTools", Model::ePanoTools, {{"b", -0.02}, {"d", 30.}}, kHD, 1.},
};

// The values of all the parameters; with onlyKnown, those that are solved have their defaults
Values
valuesOf(const Lens& lens,
         bool onlyKnown)
{
    Values values;
    std::size_t used = 0;

    for (const Parameter& p : parameters(lens.model)) {
        double value = p.defaultValue;
        for (const auto& v : lens.values) {
            if (v.first == p.label) {
                ++used;
                value = (onlyKnown && p.scale > 0.) ? p.defaultValue : v.second;
            }
        }
        values.push_back(value);
    }
    check(used == lens.values.size(), lens.name + ": the labels are those of parameters()");

    return values;
}

Problem
problemOf(const Lens& lens)
{
    return problem(lens.model, lens.format, lens.par, valuesOf(lens, true), true);
}

// The first horizontal and vertical lines, and the first oblique ones
std::vector<Polyline>
linesOf(const Lens& lens,
        int count,
        int oblique)
{
    std::vector<Segment> segments = firstLines(count);

    segments.insert(segments.end(), kOblique.begin(), kOblique.begin() + oblique);
    const auto truth = newModel( lens.model, lens.format, lens.par, valuesOf(lens, false) );

    return Synthetic::linesOf(segments, *truth, lens.format, 7);
}

// Exact lines give the lens back, and lines with a noise of 0.5 pixel give it within a mean and a worst map error, over
// 20 draws. The map error is over region
void
checkLens(const Lens& lens,
          const std::vector<Polyline>& lines,
          const OfxRectD& region,
          double exactBound,
          double meanBound,
          double worstBound)
{
    constexpr std::uint32_t draws = 20;
    const Problem problem = problemOf(lens);
    const auto truth = newModel( lens.model, lens.format, lens.par, valuesOf(lens, false) );
    // the map error of the solution
    const auto solveLines = [&](const std::vector<Polyline>& l) {
        const Solution s = LensSolve::solve(problem, l);
        const bool isSolved = (s.status == Status::eSolved);
        check(isSolved, lens.name + ": solved");

        return isSolved ? mapError(*problem.model(s.values), *truth, region) : 0.;
    };

    const double exact = solveLines(lines);
    print( (lens.name + ", exact: map error").c_str(), exact );
    check(exact < exactBound, lens.name + ", exact: map error");

    double sum = 0.;
    double worst = 0.;
    for (std::uint32_t seed = 0; seed < draws; ++seed) {
        std::vector<Polyline> noisy = lines;
        addNoise(0.5, seed, &noisy);
        const double error = solveLines(noisy);
        sum += error;
        worst = (std::max)(worst, error);
    }
    print( (lens.name + ", noise: mean map error").c_str(), sum / draws );
    print( (lens.name + ", noise: worst map error").c_str(), worst );
    check(sum / draws < meanBound, lens.name + ", noise: mean map error");
    check(worst < worstBound, lens.name + ", noise: worst map error");
}

// The values after a Solve
Values
solvedValues(const Lens& lens,
             const Values& values,
             bool solveCenter,
             const std::vector<Polyline>& lines)
{
    const Solution s = LensSolve::solve(problem(lens.model, lens.format, lens.par, values, solveCenter), lines);
    const std::vector<std::size_t> indices = solved(lens.model, solveCenter);
    Values after = values;

    check(s.status == Status::eSolved, lens.name + ", solve again: solved");
    for (std::size_t k = 0; k < s.values.size(); ++k) {
        after[indices[k]] = s.values[k];
    }

    return after;
}

// The largest distance between two corrections over the format, in pixels
double
largestMove(const Lens& lens,
            const Values& a,
            const Values& b)
{
    const auto modelA = newModel(lens.model, lens.format, lens.par, a);
    const auto modelB = newModel(lens.model, lens.format, lens.par, b);
    double move = 0.;

    for (int j = 0; j <= 10; ++j) {
        for (int i = 0; i <= 16; ++i) {
            const OfxPointD d = {lens.format.x1 + (lens.format.x2 - lens.format.x1) * i / 16.,
                                 lens.format.y1 + (lens.format.y2 - lens.format.y1) * j / 10.};
            const OfxPointD p = undistorted(*modelA, d);
            const OfxPointD q = undistorted(*modelB, d);
            move = (std::max)( move, std::hypot(p.x - q.x, p.y - q.y) );
        }
    }

    return move;
}

// Solving again gives the same correction, from the solution and from a center typed by the user, whether the center is
// solved or not. With noise, the weak pull to the defaults decides what the lines hardly tell, so its scales must not
// depend on what Solve changes
void
testSolveAgain()
{
    for (const Lens& lens : kLenses) {
        const bool isAnamorphic = (lens.model == Model::e3DEAnamorphic4) || (lens.model == Model::e3DEAnamorphic6);
        const std::vector<Polyline> lines = isAnamorphic ? linesOf(lens, 12, 6) : linesOf(lens, 8, 2);
        // what the user typed: another center
        Values typed = valuesOf(lens, true);
        const std::vector<std::size_t> withoutCenter = solved(lens.model, false);
        for (std::size_t i : solved(lens.model, true)) {
            if (std::count(withoutCenter.begin(), withoutCenter.end(), i) == 0) {
                typed[i] += (lens.model == Model::ePanoTools) ? 20. : 0.03;
            }
        }
        double again = 0.;
        double fromTyped = 0.;
        double fixedCenter = 0.;
        for (std::uint32_t seed = 0; seed < 5; ++seed) {
            std::vector<Polyline> noisy = lines;
            addNoise(0.5, seed, &noisy);
            const Values first = solvedValues(lens, valuesOf(lens, true), true, noisy);
            again = (std::max)( again, largestMove( lens, first, solvedValues(lens, first, true, noisy) ) );
            fromTyped = (std::max)( fromTyped, largestMove( lens, first, solvedValues(lens, typed, true, noisy) ) );
            const Values fixed = solvedValues(lens, typed, false, noisy);
            fixedCenter = (std::max)( fixedCenter, largestMove( lens, fixed, solvedValues(lens, fixed, false, noisy) ) );
        }
        print( (lens.name + ", solve again: largest move").c_str(), again );
        print( (lens.name + ", solve from another center: largest move").c_str(), fromTyped );
        print( (lens.name + ", solve again, Solve Center off: largest move").c_str(), fixedCenter );
        check(again < 0.01, lens.name + ", solve again: the same correction");
        check(fromTyped < 0.01, lens.name + ", solve from another center: the same correction");
        check(fixedCenter < 0.01, lens.name + ", solve again, Solve Center off: the same correction");
    }
}

void
testSpherical()
{
    const Lens lens = {"spherical, pixel aspect ratio 2", Model::eSpherical,
        {{"K1", -0.06}, {"K2", 0.01}, {"Center x", 0.06}, {"Center y", -0.04}}, kScope, 2.};

    checkLens(lens, linesOf(lens, 8, 2), lens.format, 0.001, 0.4, 0.85);
}

// Squeeze and Twist aren't solved: the other coefficients are, for the values that they have
void
testAnamorphic()
{
    const Lens lens = {"anamorphic, Squeeze 2, Twist 3, pixel aspect ratio 2", Model::eAnamorphic,
        {{"K1", -0.06}, {"K2", 0.01}, {"Asymmetric x", 0.02}, {"Asymmetric y", -0.01}, {"Center x", 0.06},
         {"Center y", -0.04}, {"Squeeze", 2.}, {"Twist", 3.}}, kScope, 2.};

    checkLens(lens, linesOf(lens, 8, 2), lens.format, 0.001, 0.6, 1.25);
}

void
testPFBarrel()
{
    const Lens lens = {"PFBarrel", Model::ePFBarrel,
        {{"C3", 0.1}, {"C5", -0.02}, {"Center x", 0.53}, {"Center y", 0.46}}, kHD, 1.};

    checkLens(lens, linesOf(lens, 8, 2), lens.format, 0.001, 0.32, 0.6);
}

void
testClassic()
{
    const Lens lens = {"3DE Classic", Model::e3DEClassic,
        {{"Distortion", 0.1}, {"Curvature X", 0.02}, {"Curvature Y", -0.015}, {"Quartic Distortion", 0.02},
         {"lens center offset x", 0.02}, {"lens center offset y", -0.015}}, kHD, 1.};

    checkLens(lens, linesOf(lens, 8, 2), lens.format, 0.001, 0.76, 1.25);
}

void
testStandard()
{
    const Lens lens = {"3DE Radial Standard", Model::e3DEStandard,
        {{"Distortion - Degree 2", 0.1}, {"U - Degree 2", 0.01}, {"V - Degree 2", -0.008},
         {"Quartic Distortion - Degree 4", 0.02}, {"U - Degree 4", 0.004}, {"V - Degree 4", 0.003}}, kHD, 1.};

    checkLens(lens, linesOf(lens, 8, 2), lens.format, 0.001, 0.46, 0.95);
}

void
testFishEye()
{
    const Lens lens = {"3DE FishEye", Model::e3DEFishEye8,
        {{"Distortion - Degree 2", -0.03}, {"Quartic Distortion - Degree 4", 0.01}, {"lens center offset x", 0.02},
         {"lens center offset y", -0.015}}, kHD, 1.};
    checkLens(lens, linesOf(lens, 8, 2), lens.format, 0.001, 1.1, 3.);

    // a wider lens. The lines stay far from the corners of the format, where the plain image is much larger, so the map
    // error is over the middle
    const Lens wide = {"3DE FishEye, focal length 0.5", Model::e3DEFishEye8,
        {{"Distortion - Degree 2", 0.01}, {"lens center offset x", -0.03}, {"lens center offset y", 0.03},
         {"focal length", 0.5}}, kHD, 1.};
    checkLens(wide, linesOf(wide, 8, 2), {384., 216., 1536., 864.}, 0.001, 0.15, 0.35);

    // the projection ends inside the format: beyond, the model clamps the radius, which isn't a fold
    const Lens clamped = {"3DE FishEye, focal length 0.38", Model::e3DEFishEye8,
        {{"Distortion - Degree 2", -0.0029}, {"Quartic Distortion - Degree 4", 0.0001}, {"focal length", 0.38}},
        kHD, 1.};
    const Solution s = LensSolve::solve( problemOf(clamped), linesOf(clamped, 8, 2) );
    check(s.status == Status::eSolved, clamped.name + ": solved");
    print( (clamped.name + ": RMS distance to the lines").c_str(), s.error );
    check(s.error < 0.01, clamped.name + ": RMS distance to the lines");
}

void
test3DEAnamorphic()
{
    Lens lens = {"3DE Anamorphic 4", Model::e3DEAnamorphic4,
        {{"Cx02", 0.08}, {"Cy02", 0.05}, {"Cx22", 0.02}, {"Cy22", -0.01}, {"Cx04", 0.01}, {"Cy04", 0.01},
         {"Cx24", 0.005}, {"Cy24", -0.004}, {"Cx44", 0.003}, {"Cy44", 0.002}, {"lens center offset x", 0.02},
         {"lens center offset y", -0.015}}, kHD, 1.};
    checkLens(lens, linesOf(lens, 12, 6), lens.format, 0.001, 0.95, 1.75);

    // horizontal and vertical lines alone don't tell all these terms, and the solution says so
    const Solution s = LensSolve::solve( problemOf(lens), linesOf(lens, 8, 0) );
    check(s.status == Status::eSolved, lens.name + ", no oblique line: solved");
    check(std::count(s.determined.begin(), s.determined.end(), false) > 0,
          lens.name + ", no oblique line: not determined");

    lens.name = "3DE Anamorphic 6";
    lens.model = Model::e3DEAnamorphic6;
    lens.values.push_back({"Cx06", 0.003});
    lens.values.push_back({"Cy66", 0.002});
    checkLens(lens, linesOf(lens, 12, 6), lens.format, 0.001, 1.8, 3.4);

    // the search in stages ends in another minimum, with an error of 0.5 pixel
    const Lens other = {"3DE Anamorphic 6, another minimum", Model::e3DEAnamorphic6,
        {{"lens center offset x", 0.022}, {"lens center offset y", 0.01}, {"Cx02", -0.024}, {"Cy02", -0.107},
         {"Cx22", 0.002}, {"Cy22", 0.018}, {"Cx04", 0.019}, {"Cy04", -0.015}, {"Cx24", 0.008}, {"Cy24", -0.009},
         {"Cy44", -0.003}, {"Cx06", 0.01}, {"Cy06", 0.005}, {"Cx26", -0.001}, {"Cy26", -0.014}, {"Cx46", 0.009},
         {"Cy46", -0.005}, {"Cx66", -0.011}, {"Cy66", -0.018}}, kHD, 1.};
    const Solution best = LensSolve::solve( problemOf(other), linesOf(other, 8, 2) );
    print( (other.name + ": RMS distance to the lines").c_str(), best.error );
    check(best.status == Status::eSolved && best.error < 0.001, other.name + ": RMS distance to the lines");
}

void
testPanoTools()
{
    const Lens lens = {"PanoTools, pixel aspect ratio 2", Model::ePanoTools,
        {{"a", 0.005}, {"b", -0.02}, {"c", 0.005}, {"d", 30.}, {"e", 20.}}, kScope, 2.};

    checkLens(lens, linesOf(lens, 8, 2), lens.format, 0.001, 0.33, 0.6);

    // stronger barrel distortions: from the defaults, the way to the solution goes through models that fold the corners
    // of the image, and noise may put the minimum beyond a fold
    for (const auto& abc : { std::array<double, 3>{0.01, -0.06, 0.}, std::array<double, 3>{0.005, -0.05, 0.005},
                             std::array<double, 3>{0.0189, -0.0927, 0.0182} }) {
        const Lens barrel = {"PanoTools, b " + std::to_string(abc[1]), Model::ePanoTools,
            {{"a", abc[0]}, {"b", abc[1]}, {"c", abc[2]}, {"d", -14.}, {"e", -5.}}, kHD, 1.};
        checkLens(barrel, linesOf(barrel, 8, 2), barrel.format, 0.001, 1.5, 4.3);
    }
}

// The format is an area of the image, and its corner may be anywhere: the distortion moves with it
void
testOrigin()
{
    constexpr double ox = 200.;
    constexpr double oy = -100.;
    const OfxRectD moved = {kHD.x1 + ox, kHD.y1 + oy, kHD.x2 + ox, kHD.y2 + oy};

    for (const Lens& lens : kLenses) {
        const Values values = valuesOf(lens, false);
        const auto at0 = newModel(lens.model, kHD, lens.par, values);
        const auto atO = newModel(lens.model, moved, lens.par, values);
        double shift = 0.;
        double error = 0.;
        for (const OfxPointD& p : { OfxPointD{0., 0.}, OfxPointD{1920., 0.}, OfxPointD{300., 900.}, OfxPointD{960., 540.} }) {
            OfxPointD u, v, d, e;
            check(at0->undistortConverged(p.x, p.y, &u.x, &u.y) && atO->undistortConverged(p.x + ox, p.y + oy, &v.x, &v.y) &&
                  at0->distortConverged(p.x, p.y, &d.x, &d.y) && atO->distortConverged(p.x + ox, p.y + oy, &e.x, &e.y), lens.name + ": the map has a value");
            shift = (std::max)( shift, std::fabs(u.x - p.x) );
            for (const double difference : {v.x - ox - u.x, v.y - oy - u.y, e.x - ox - d.x, e.y - oy - d.y}) {
                error = (std::max)( error, std::fabs(difference) );
            }
        }
        check(shift > 5., lens.name + ": distorts");
        check(error < 0.001, lens.name + ": the same distortion with another corner of the format: " + std::to_string(error));
    }
}

// The number of coefficients of each model, on which the number of lines that it needs depends
void
testCounts()
{
    const struct
    {
        Model model;
        std::size_t count;
        std::size_t withoutCenter;
    } models[] = {
        {Model::eSpherical, 4, 2}, {Model::eAnamorphic, 6, 4}, {Model::ePFBarrel, 4, 2}, {Model::e3DEClassic, 6, 4},
        {Model::e3DEAnamorphic6, 20, 18}, {Model::e3DEFishEye8, 6, 4}, {Model::e3DEStandard, 6, 6},
        {Model::e3DEAnamorphic4, 12, 10}, {Model::ePanoTools, 5, 3},
    };

    for (const auto& m : models) {
        const std::string name = "model " + std::to_string( static_cast<int>(m.model) );
        const Lens lens = {name, m.model, {}, kHD, 1.};
        check(problemOf(lens).coefficients.size() == m.count, name + ": coefficients");
        check(problem(m.model, kHD, 1., valuesOf(lens, true), false).coefficients.size() == m.withoutCenter,
              name + ": coefficients without the center");
    }
}
} // namespace

int
main(int argc,
     char** argv)
{
    gPrint = (argc > 1) && (std::strcmp(argv[1], "--print") == 0);
    testCounts();
    testOrigin();
    testSpherical();
    testAnamorphic();
    testPFBarrel();
    testClassic();
    testStandard();
    testFishEye();
    test3DEAnamorphic();
    testPanoTools();
    testSolveAgain();

    return SxCheck::summary("functional_lensdistortion_models");
}
