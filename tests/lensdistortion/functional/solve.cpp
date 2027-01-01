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

// functional_lensdistortion_solve: the solver of LensDistortion's analysis (Distortion/LensSolve.h), with no host, on
// lines distorted by a known lens, exact or with noise.
//
// The coefficients found are judged by the map error (synthetic.h): K1 and K2 compensate each other, so their own
// errors say little. The bounds on noisy lines are a little above the values measured with Apple clang on
// arm64 and GCC on x86-64, which --print shows.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "ofxsMacros.h"

#include "SxCheck.h"

#include "Distortion/LensSolve.h"

#include "synthetic.h"

namespace {
using namespace LensSolve;
using namespace Synthetic;

const OfxRectD kFormat = {0., 0., 1920., 1080.};

// The default model: K1, K2, and the center, or with 6 values, K1, K2, Asymmetric and the center
std::unique_ptr<DistortionModel>
newModel(const Values& v)
{
    OFX::DistortionModelNukeParams p;

    p.k1 = v[0];
    p.k2 = v[1];
    if (v.size() == 6) {
        p.ax = v[2];
        p.ay = v[3];
    }
    p.cx = v[v.size() - 2];
    p.cy = v[v.size() - 1];

    return std::unique_ptr<DistortionModel>( new OFX::DistortionModelNuke(kFormat, 1., p) );
}

// The problem that LensDistortion solves with this model, from these values
Problem
problemFrom(const Values& start)
{
    Problem problem;

    problem.format = kFormat;
    problem.model = newModel;
    for (std::size_t p = 0; p < start.size(); ++p) {
        const bool center = (p + 2 >= start.size());
        Coefficient c;
        c.start = start[p];
        c.scale = center ? 0.2 : (p < 2) ? 1. : 0.1; // the asymmetric terms are small on real lenses
        c.stage = center ? 2 : (std::min)(static_cast<int>(p), 1);
        problem.coefficients.push_back(c);
    }

    return problem;
}

const Values kZero = {0., 0., 0., 0.};
const Values kTruth = {-0.12, 0.02, 0.06, -0.04};

Solution
solveFrom(const Values& start,
          const std::vector<Polyline>& lines)
{
    return solve(problemFrom(start), lines);
}

std::vector<Polyline>
linesOf(const std::vector<Segment>& segments,
        const Values& truth,
        int points = 7)
{
    return Synthetic::linesOf(segments, *newModel(truth), kFormat, points);
}

double
mapError(const Values& found,
         const Values& truth)
{
    return Synthetic::mapError(*newModel(found), *newModel(truth), kFormat);
}

// Solves from the defaults, checks the map error, and returns the solution
Solution
checkMap(const std::vector<Polyline>& lines,
         const Values& truth,
         double bound,
         const std::string& name)
{
    const Solution s = solveFrom(Values(truth.size(), 0.), lines);

    check(s.status == Status::eSolved, name + ": solved");
    if (s.status == Status::eSolved) {
        const double error = mapError(s.values, truth);
        print( (name + ": map error").c_str(), error );
        check(error < bound, name + ": map error");
    }

    return s;
}

// Exact lines give the lens back, whatever their number, their directions and the strength of the distortion
void
testExact()
{
    const std::vector<Polyline> lines8 = linesOf(firstLines(8), kTruth);
    const Solution s = checkMap(lines8, kTruth, 0.01, "8 lines");
    print( "8 lines: largest error of a coefficient", largestDifference(s.values, kTruth) );
    check(largestDifference(s.values, kTruth) < 1e-4, "8 lines: the coefficients");
    check(s.error < 1e-3 && s.linesUsed == 8, "8 lines: no error, all used");
    check(s.determined == std::vector<bool>(4, true), "8 lines: all is determined");
    check(!s.straight && !s.throughCenter, "8 lines: they show the distortion");

    checkMap(linesOf(firstLines(4), kTruth), kTruth, 0.01, "4 lines");
    checkMap(linesOf({horizontal(0.5), horizontal(-0.5), horizontal(0.25), horizontal(-0.25),
                      horizontal(0.38), horizontal(-0.38), horizontal(0.12), horizontal(-0.12)}, kTruth),
             kTruth, 0.01, "8 horizontal lines");
    checkMap(linesOf(firstLines(8), kTruth, 3), kTruth, 0.01, "3 points per line");
    checkMap(linesOf(firstLines(8), {-0.35, 0.05, 0., 0.}, 9), {-0.35, 0.05, 0., 0.}, 0.05, "strong barrel");
    checkMap(linesOf(firstLines(8), {0.1, 0.03, 0., 0.}), {0.1, 0.03, 0., 0.}, 0.01, "pincushion");
}

// The accuracy with points clicked to half a pixel, over 20 draws; error is that of solve() on average
void
testNoise(const std::vector<Segment>& segments,
          const Values& truth,
          double meanBound,
          double worstBound,
          double error,
          const std::string& name)
{
    const std::vector<Polyline> exact = linesOf(segments, truth);
    double mean = 0., worst = 0., meanError = 0.;

    for (std::uint32_t seed = 0; seed < 20; ++seed) {
        std::vector<Polyline> lines = exact;
        addNoise(0.5, seed, &lines);
        const Solution s = solveFrom(Values(truth.size(), 0.), lines);
        check(s.status == Status::eSolved && !s.straight, name + ": solved, with a visible distortion");
        if (s.status != Status::eSolved) {
            return;
        }
        const double e = mapError(s.values, truth);
        mean += e / 20.;
        worst = (std::max)(worst, e);
        meanError += s.error / 20.;
    }
    print( (name + ": mean map error").c_str(), mean );
    print( (name + ": worst map error").c_str(), worst );
    print( (name + ": mean error").c_str(), meanError );
    check(mean < meanBound, name + ": mean map error");
    check(worst < worstBound, name + ": worst map error");
    check(std::fabs(meanError - error) < 0.06, name + ": mean error");
}

// The anamorphic lens: the asymmetric terms are solved too. Horizontal and vertical lines alone hardly tell them from
// K1: a horizontal line at y bends by y (K1 + Ay) x^2 to the first order, a vertical one at x by x (K1 + Ax) y^2, and
// oblique lines are needed
void
testAnamorphic()
{
    const Values truth = {-0.12, 0.02, 0.03, -0.02, 0.06, -0.04};
    std::vector<Segment> segments = firstLines(8);
    Solution s = checkMap(linesOf(segments, truth), truth, 0.1, "anamorphic, 8 lines");
    print( "anamorphic, 8 lines: largest error of a coefficient", largestDifference(s.values, truth) );
    check(largestDifference(s.values, truth) < 1e-3, "anamorphic, 8 lines: the coefficients");
    check(!s.determined[2] && !s.determined[3], "anamorphic, no oblique line: the asymmetric terms are not determined");

    segments.push_back({-0.9, -0.5, 0.6, 0.5});
    segments.push_back({-0.6, 0.5, 0.9, -0.5});
    s = checkMap(linesOf(segments, truth), truth, 0.01, "anamorphic, and 2 oblique lines");
    check(s.determined == std::vector<bool>(6, true), "anamorphic, and 2 oblique lines: all is determined");
    // beyond the pole of one coordinate, the derivatives of the model are positive again
    s = solveFrom({-0.6, -0.2, -0.5, 0.5, 0., 0.}, linesOf(segments, truth));
    check(s.status == Status::eSolved && mapError(s.values, truth) < 0.01, "anamorphic, from a pole: the lens");
    testNoise(segments, truth, 1., 2.5, 0.39, "anamorphic, and 2 oblique lines, noise");
}

// A line of 2 points brings nothing, so it must change nothing; the order of the lines doesn't matter, so neither does
// the frame that they are on
void
testLinesUsed()
{
    std::vector<Polyline> lines = linesOf(firstLines(8), kTruth);
    for (std::size_t l = 0; l < 4; ++l) {
        lines[l] = {lines[l].front(), lines[l].back()};
    }
    const Solution with = checkMap(lines, kTruth, 0.01, "4 lines of 2 points, and 4 others");
    const Solution without = solveFrom(kZero, std::vector<Polyline>(lines.begin() + 4, lines.end()));
    check(with.values == without.values, "lines of 2 points change nothing");
    check(with.linesUsed == 4 && with.lineErrors.size() == 8, "4 lines used of 8");
    check(with.lineErrors[0] == -1. && with.lineErrors[4] >= 0., "no error for a line that isn't used");

    lines = linesOf(firstLines(8), kTruth);
    addNoise(0.5, 1, &lines);
    const Solution oneFrame = solveFrom(kZero, lines);
    std::rotate(lines.begin(), lines.begin() + 4, lines.end());
    const double difference = largestDifference(oneFrame.values, solveFrom(kZero, lines).values);
    print("two frames, one before the other: largest difference", difference);
    check(difference < 1e-6, "the order of the frames changes nothing");
}

// How many points are missing before solve() runs, and that it doesn't run before
void
testMissingPoints()
{
    const auto lines = [](std::initializer_list<std::size_t> sizes) {
        std::vector<Polyline> l;
        for (std::size_t n : sizes) {
            l.push_back( Polyline(n, OfxPointD{0., 0.}) );
        }

        return l;
    };
    check(missingPoints(4, lines({})) == 8, "no line: 2 lines of 4 points");
    check(missingPoints(4, lines({6})) == 3, "one line has enough points, but a second one is needed");
    check(missingPoints(4, lines({6, 2})) == 1, "a line of 2 points lacks one");
    check(missingPoints(4, lines({3, 3})) == 2, "2 measurements of 4");
    check(missingPoints(4, lines({4, 4})) == 0, "enough");
    check(missingPoints(6, lines({4, 4, 2})) == 2, "a line of 2 points doesn't count");
    check(solveFrom(kZero, linesOf({horizontal(0.5)}, kTruth, 9)).status == Status::eNotEnough,
          "one line isn't enough");
    check(solveFrom(kZero, linesOf(firstLines(2), kTruth, 3)).status == Status::eNotEnough,
          "2 lines of 3 points aren't enough");
}

// Lines that show no distortion must give none, and say so
void
testNoDistortion()
{
    Solution s = solveFrom(kZero, linesOf(firstLines(8), kZero));
    print( "no distortion: largest value", largestDifference(s.values, kZero) );
    check(largestDifference(s.values, kZero) < 1e-5, "no distortion: the defaults");
    check(s.straight && !s.throughCenter, "no distortion: already straight");
    check(s.determined[0] && !s.determined[2] && !s.determined[3], "no distortion: the center means nothing");

    std::vector<Polyline> lines = linesOf(firstLines(8), kZero);
    addNoise(0.5, 1, &lines);
    s = solveFrom(kZero, lines);
    check(s.straight && !s.throughCenter, "no distortion, noise: already straight");

    // noise alone passes for a distortion in 1 % of the draws, also with the 2 coefficients left without the center
    Problem withoutCenter;
    withoutCenter.format = kFormat;
    withoutCenter.coefficients = problemFrom(kZero).coefficients;
    withoutCenter.coefficients.resize(2);
    withoutCenter.model = [](const Values& v) { return newModel({v[0], v[1], 0., 0.}); };
    constexpr std::uint32_t draws = 500;
    const std::vector<Polyline> straight = linesOf(firstLines(8), kZero);
    int visible = 0;
    for (std::uint32_t seed = 0; seed < draws; ++seed) {
        lines = straight;
        addNoise(0.5, seed, &lines);
        visible += solve(withoutCenter, lines).straight ? 0 : 1;
    }
    print("no distortion, noise: draws with a visible distortion", visible);
    check(visible <= 10, "no distortion, noise: no visible distortion");

    std::vector<Segment> radial;
    for (int i = 0; i < 8; ++i) {
        const double x = 0.9 * std::cos(i * OFXS_PI / 8.);
        const double y = 0.5 * std::sin(i * OFXS_PI / 8.);
        radial.push_back({-x, -y, x, y});
    }
    for (double sigma : {0., 0.5}) {
        lines = linesOf(radial, {-0.12, 0.02, 0., 0.});
        addNoise(sigma, 1, &lines);
        s = solveFrom(kZero, lines);
        print( "lines through the center: largest value", largestDifference(s.values, kZero) );
        check(largestDifference(s.values, kZero) < 0.05, "through the center: about no distortion");
        check(s.throughCenter && !s.straight, "through the center: said so");
        check(s.determined == std::vector<bool>(4, false), "through the center: nothing is determined");
    }
}

// A line over something curved, and a misplaced point: what they do to the solution, which lines their errors show,
// and that the solution is good again without the line
void
testOutliers()
{
    std::vector<Polyline> good = linesOf(kLines12, kTruth);
    addNoise(0.2, 1, &good);
    std::vector<Polyline> lines = good;
    Polyline arc;
    for (int i = 0; i < 9; ++i) {
        arc.push_back({500. + 900. * i / 8., 700. + 80. * std::sin(OFXS_PI * i / 8.)});
    }
    lines.push_back(arc);
    Solution s = checkMap(lines, kTruth, 20., "an arc");
    check(mapError(s.values, kTruth) > 5., "the arc spoils the solution");
    for (std::size_t l = 0; l < s.lineErrors.size(); ++l) {
        print( ("an arc: error of line " + std::to_string(l)).c_str(), s.lineErrors[l] );
    }
    // Reject deletes the lines above Threshold, 10 pixels by default
    check(s.lineErrors.back() > 10. && *std::max_element(s.lineErrors.begin(), s.lineErrors.end() - 1) < 10.,
          "only the arc is above 10 pixels");
    checkMap(good, kTruth, 0.4, "without the arc");

    lines = good;
    lines[3][3].x += 30.;
    s = checkMap(lines, kTruth, 10., "a point off by 30 pixels");
    check(mapError(s.values, kTruth) > 2., "the point spoils the solution");
    check(std::max_element( s.lineErrors.begin(), s.lineErrors.end() ) == s.lineErrors.begin() + 3,
          "its line has the largest error");
    lines.erase(lines.begin() + 3);
    checkMap(lines, kTruth, 0.3, "without the line of that point");

    // a weaker distortion, that the error of the misplaced point exceeds: the lines aren't straight for all that
    const Values weak = {-0.04, 0., 0., 0.};
    lines = linesOf(firstLines(6), weak);
    addNoise(0.3, 1, &lines);
    lines[2][3].y += 70.;
    s = solveFrom(kZero, lines);
    check(s.status == Status::eSolved && !s.straight && !s.throughCenter,
          "a weak distortion and a wrong point: visible");
    check(std::max_element( s.lineErrors.begin(), s.lineErrors.end() ) == s.lineErrors.begin() + 2,
          "a weak distortion and a wrong point: its line has the largest error");
}

// The start is a first guess: the solution doesn't depend on it, and solving again changes nothing
void
testStart()
{
    std::vector<Polyline> lines = linesOf(firstLines(8), kTruth);
    addNoise(0.5, 1, &lines);
    const Values expected = solveFrom(kZero, lines).values;
    const struct
    {
        const char* name;
        Values start;
    } cases[] = {
        {"solved twice", expected},
        {"from the truth", kTruth},
        {"from another center", {0., 0., 0.3, -0.2}},
        {"from the opposite distortion", {0.15, 0.05, -0.1, 0.1}},
        {"from a fold (r / (1 + r^2) has its maximum at r = 1)", {1., 0., 0., 0.}},
        {"from a pole (1 - 2 r^2)", {-2., 0., 0., 0.}},
        {"from NaN", {std::numeric_limits<double>::quiet_NaN(), 0., 0., 0.}},
    };
    for (const auto& c : cases) {
        const Solution s = solveFrom(c.start, lines);
        check(s.status == Status::eSolved, std::string(c.name) + ": solved");
        if (s.status == Status::eSolved) {
            const double difference = largestDifference(s.values, expected);
            print(c.name, difference);
            check(difference < 1e-5, std::string(c.name) + ": the same values");
        }
    }
}

// Lines that only a fold would straighten have no solution: the values must not be a point where the search got stuck
void
testNoSolution()
{
    std::vector<Polyline> lines;
    for (double side : {-1., 1.}) {
        Polyline line;
        for (int i = 0; i < 9; ++i) {
            const double t = i / 4. - 1.;
            line.push_back({960. + 900. * t, 540. + side * (100. + 420. * t * t)});
        }
        lines.push_back(line);
    }
    const Values start = {-0.05, 0., 0., 0.};
    const Solution s = solveFrom(start, lines);
    check(s.status == Status::eNoSolution && s.values.empty(), "bent beyond any lens: no solution");
    check(s.lineErrors == lineErrors(*newModel(start), lines), "no solution: the errors of the lines at the start");

    Problem noModel = problemFrom(start);
    noModel.model = [](const Values&) { return std::unique_ptr<OFX::DistortionModel>(); };
    const Solution none = solve(noModel, lines);
    check(none.status == Status::eNoSolution && none.lineErrors.size() == 2 && std::isinf(none.lineErrors[0]), "a function that gives no model: no solution");
}

// The default model, with a narrow fold at a place where the searches don't look, between the lines
class NarrowFold : public OFX::DistortionModel
{
public:
    explicit NarrowFold(double k1) : _model( newModel({k1, 0., 0., 0.}) ), _strength(k1 / kTruth[0]) {}

    void distort(double xu, double yu, double* xd, double* yd) const override { _model->distort(xu, yu, xd, yd); }

    void undistort(double xd, double yd, double* xu, double* yu) const override
    {
        constexpr double radius = 25.; // in pixels: the positions of the searches are 132 by 119 pixels apart
        const double x = (xd - 1026.) / radius;
        const double y = (yd - 599.) / radius;

        _model->undistort(xd, yd, xu, yu);
        *xu -= 3. * _strength * radius * x * std::exp(-x * x - y * y); // at the middle, d xu / d xd = 1 - 3 strength
    }

private:
    std::unique_ptr<DistortionModel> _model;
    double _strength; // 1 with the coefficient that makes the lines straight
};

// It stops as soon as it is asked to
void
testAborted()
{
    const std::vector<Polyline> lines = linesOf(firstLines(8), kTruth);
    int count = 0;
    const Solution whole = solve(problemFrom(kZero), lines, Search::eBest, [&count] { ++count; return false; });
    check(whole.status == Status::eSolved && count > 50, "never aborted: solved");
    for (int stop : {1, 2, 20, count}) {
        int calls = 0;
        const Solution s = solve(problemFrom(kZero), lines, Search::eBest, [&] { return ++calls == stop; });
        check(s.status == Status::eAborted && calls == stop && s.values.empty(), "aborted at the value " + std::to_string(stop));
    }
}

// A solution must not fold the image, even between the positions where the searches look for folds
void
testNarrowFold()
{
    const Values truth = {kTruth[0], 0., 0., 0.};
    const std::vector<Polyline> lines = linesOf(firstLines(8), truth);
    Problem problem;
    problem.format = kFormat;
    problem.coefficients.resize(1);
    problem.model = [](const Values& v) { return newModel({v[0], 0., 0., 0.}); };
    check(solve(problem, lines).status == Status::eSolved, "the model without the narrow fold: solved");
    problem.model = [](const Values& v) { return std::unique_ptr<DistortionModel>( new NarrowFold(v[0]) ); };
    check(solve(problem, lines).status == Status::eNoSolution, "a narrow fold: no solution");
}

// When two solutions fit the lines about equally well, the one closer to the defaults is kept, even if the other one
// has slightly smaller residuals and the search starts there
void
testTwoSolutions()
{
    const auto model = [](const Values& v) {
        const double p = v[0];

        // K1 is right at p = 1 and p = 5, and K2 only at 5
        return newModel({kTruth[0] * p * (6. - p) / 5., 2e-5 * p, 0., 0.});
    };
    const std::vector<Polyline> lines = Synthetic::linesOf(firstLines(8), *model({5.}), kFormat, 7);
    Problem problem;
    problem.format = kFormat;
    problem.coefficients.resize(1);
    problem.model = model;
    for (double start : {0., 1., 5.}) {
        problem.coefficients[0].start = start;
        const Solution s = solve(problem, lines);
        const std::string name = "two solutions, from " + std::to_string(start);
        check(s.status == Status::eSolved, name + ": solved");
        if (s.status == Status::eSolved) {
            print(name.c_str(), s.values[0]);
            check(std::fabs(s.values[0] - 1.) < 0.01, name + ": the one closer to the default");
        }
    }
    const std::vector<double> atFar = lineErrors(*model({5.}), lines);
    const std::vector<double> atNear = lineErrors(*model({1.}), lines);
    print("two solutions: largest error of a line with the closer one", *std::max_element( atNear.begin(), atNear.end() ));
    check(*std::max_element( atFar.begin(), atFar.end() ) < *std::max_element( atNear.begin(), atNear.end() ),
          "two solutions: the other one has smaller residuals");
}

// lineErrors() is what solve() gives, and says when the model folds the image under a line
void
testLineErrors()
{
    std::vector<Polyline> lines = linesOf(firstLines(8), kTruth);
    addNoise(0.5, 1, &lines);
    lines.push_back({lines[0][0], lines[0][1]});
    const Solution s = solveFrom(kZero, lines);
    check(lineErrors(*newModel(s.values), lines) == s.lineErrors, "lineErrors: those of solve");
    check(std::isinf( lineErrors(*newModel({2., 0., 0., 0.}), lines)[0] ), "lineErrors: infinite beyond a fold");
}
} // namespace

int
main(int argc,
     char** argv)
{
    gPrint = (argc > 1) && (std::strcmp(argv[1], "--print") == 0);
    testExact();
    testNoise(firstLines(8), kTruth, 0.75, 1.5, 0.39, "noise");
    testAnamorphic();
    testLinesUsed();
    testMissingPoints();
    testNoDistortion();
    testOutliers();
    testStart();
    testNoSolution();
    testAborted();
    testNarrowFold();
    testTwoSolutions();
    testLineErrors();

    return SxCheck::summary("functional_lensdistortion_solve");
}
