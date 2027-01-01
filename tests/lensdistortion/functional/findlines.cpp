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

// functional_lensdistortion_findlines: Find Lines of LensDistortion's analysis (Distortion/LensFindLines.h), with no
// host: on edges made from straight segments and arcs seen by a known lens, and on images of such a scene, through the
// edge detector.
//
// The lines found are checked against the scene, in undistorted positions, and the correction by its map error
// (synthetic.h). --print shows the measured values; the bounds are a little above them.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ofxsMacros.h"

#include "SxCheck.h"

#include "Distortion/EdgeDetector.h"
#include "Distortion/ImageBars.h"
#include "Distortion/LensFindLines.h"
#include "Distortion/LensModels.h"
#include "Distortion/LensSolve.h"

#include "synthetic.h"

namespace {
using namespace Synthetic;
using EdgeDetector::Curve;
using LensFindLines::Result;
using LensFindLines::Status;
typedef std::vector<std::vector<Curve>> Edges;

const OfxRectD kFormat = {0., 0., 1920., 1080.};
const OfxPointD kCenter = {960., 540.};
const Values kTruth = {-0.12, 0.02, 0.06, -0.04}; // K1, K2 and the center
constexpr double kSmallestSegment = 180.; // in HD

// The default model, with these coefficients
std::unique_ptr<DistortionModel>
newLens(const Values& solved)
{
    Values all;
    for (const LensModels::Parameter& p : LensModels::parameters(LensModels::Model::eSpherical)) {
        all.push_back(p.defaultValue);
    }
    const std::vector<std::size_t> indices = LensModels::solved(LensModels::Model::eSpherical, true);
    for (std::size_t i = 0; i < indices.size(); ++i) {
        all[indices[i]] = solved[i];
    }

    return LensModels::newModel(LensModels::Model::eSpherical, kFormat, 1., all);
}

LensSolve::Problem
problemFrom(const Values& start)
{
    Values all;
    for (const LensModels::Parameter& p : LensModels::parameters(LensModels::Model::eSpherical)) {
        all.push_back(p.defaultValue);
    }
    LensSolve::Problem problem = LensModels::problem(LensModels::Model::eSpherical, kFormat, 1., all, true);
    for (std::size_t i = 0; i < start.size(); ++i) {
        problem.coefficients[i].start = start[i];
    }

    return problem;
}

const Values kZero = {0., 0., 0., 0.};

Result
findFrom(const Edges& edges,
         const Values& start = kZero)
{
    return LensFindLines::find(problemFrom(start), edges, [](double) { return false; });
}

// The map error of the solution of the lines found, as the plug-in solves them
double
solvedMapError(const Result& result)
{
    std::vector<Polyline> lines;
    for (const LensFindLines::Line& l : result.lines) {
        lines.push_back(l.points);
    }
    const LensSolve::Solution s = solve(problemFrom(result.values), lines);
    check(s.status == LensSolve::Status::eSolved, "the lines found are solved");

    return (s.status == LensSolve::Status::eSolved) ? mapError(*newLens(s.values), *newLens(kTruth), kFormat) : 1e9;
}

void
printRounds(const std::string& id,
            const Result& r)
{
    if (!gPrint) {
        return;
    }
    for (const LensFindLines::Round& round : r.rounds) {
        std::printf( "%s: stage %d, tolerance %.3f, %d segments, error %.4f, map error %.3f\n", id.c_str(), round.stage,
                     round.tolerance, static_cast<int>(round.segments), round.error,
                     mapError(*newLens(round.values), *newLens(kTruth), kFormat) );
    }
}

// The edge that the detector would give, a point per pixel, for the undistorted path p(t), t from 0 to 1
template <class Path>
Curve
edgeAlong(Path p,
          double length,
          const DistortionModel& lens,
          double sigma,
          Noise* noise)
{
    Curve curve;
    const int count = static_cast<int>(length);

    for (int i = 0; i <= count; ++i) {
        const OfxPointD d = distorted( lens, kCenter, p(static_cast<double>(i) / count) );
        curve.points.push_back({d.x + (*noise)(sigma), d.y + (*noise)(sigma)});
    }

    return curve;
}

Curve
straightEdge(const Segment& s, // as lineOf
             const DistortionModel& lens,
             double sigma,
             Noise* noise)
{
    const OfxPointD a = {960. + 960. * s.x0, 540. + 960. * s.y0};
    const OfxPointD b = {960. + 960. * s.x1, 540. + 960. * s.y1};

    return edgeAlong([&](double t) { return OfxPointD{a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)}; },
                     std::hypot(b.x - a.x, b.y - a.y), lens, sigma, noise);
}

double
lengthOf(const LensFindLines::Line& l)
{
    return std::hypot(l.points.back().x - l.points.front().x, l.points.back().y - l.points.front().y);
}

// An arc of this radius and length, whose middle is at middle, going down there
Curve
arcEdge(const OfxPointD& middle,
        double radius,
        double length,
        const DistortionModel& lens,
        double sigma,
        Noise* noise)
{
    return edgeAlong([&](double t) {
        const double angle = (t - 0.5) * length / radius;

        return OfxPointD{middle.x + radius * (std::cos(angle) - 1.), middle.y + radius * std::sin(angle)};
    }, length, lens, sigma, noise);
}

// Edges that the distortion bends are cut at first, and whole in the end. Arcs that pass for lines under the first
// tolerance are dropped. The tolerance only decreases
void
testEdges()
{
    const std::unique_ptr<DistortionModel> lens = newLens(kTruth);
    const double noises[] = {0., 0.05, 0.1};
    const double bounds[] = {0.02, 0.03, 0.04};
    for (int n = 0; n < 3; ++n) {
        const std::string id = "edges, noise " + std::to_string(noises[n]);
        Noise noise(1);
        Edges edges(1);
        for (const Segment& s : kLines12) {
            edges[0].push_back( straightEdge(s, *lens, noises[n], &noise) );
        }
        const std::size_t straight = edges[0].size();
        const double radii[] = {900., 4000., 5000.};
        for (int i = 0; i < 3; ++i) {
            edges[0].push_back( arcEdge({400. + 500. * i, 540.}, radii[i], 800., *lens, noises[n], &noise) );
        }
        const Result r = findFrom(edges);
        printRounds(id, r);
        check(r.status == Status::eFound, id + ": found");
        if (r.status != Status::eFound) {
            continue;
        }
        check(r.rounds.front().segments > straight, id + ": the first round breaks the edges, or takes arcs");
        check(r.lines.size() == straight, id + ": one line for each straight edge in the end");
        for (const LensFindLines::Line& l : r.lines) {
            // the shortest edges are 960 pixels long, a little less once distorted
            check(l.points.size() == 20 && lengthOf(l) > 800., id + ": 20 points over the whole edge");
        }
        // K1 alone, then with K2, then with the center
        int stage = 0;
        for (const LensFindLines::Round& round : r.rounds) {
            check(round.stage == stage || round.stage == stage + 1, id + ": one stage after the other");
            stage = round.stage;
            check( (stage >= 1 || round.values[1] == 0.) && ( stage >= 2 || (round.values[2] == 0. && round.values[3] == 0.) ),
                   id + ": the coefficients of a stage" );
        }
        check(stage == 2, id + ": all the stages");
        double tolerance = r.rounds.front().tolerance;
        check(std::fabs(tolerance - 1.2) < 1e-9, id + ": the first tolerance");
        for (const LensFindLines::Round& round : r.rounds) {
            check(round.tolerance <= tolerance, id + ": the tolerance never grows");
            tolerance = round.tolerance;
        }
        check(r.tolerance >= 0.5 && r.tolerance < 1.2 + 1e-9, id + ": the last tolerance");
        const double first = mapError(*newLens(r.rounds.front().values), *lens, kFormat);
        const double last = solvedMapError(r);
        print( (id + ": map error").c_str(), last );
        check(last < first && last < bounds[n], id + ": map error");
        // the same again, bit for bit
        const Result again = findFrom(edges);
        bool same = again.values == r.values && again.lines.size() == r.lines.size();
        for (std::size_t i = 0; same && i < r.lines.size(); ++i) {
            same = std::equal(r.lines[i].points.begin(), r.lines[i].points.end(), again.lines[i].points.begin(),
                              again.lines[i].points.end(), [](const OfxPointD& a, const OfxPointD& b) {
                return a.x == b.x && a.y == b.y;
            });
        }
        check(same, id + ": deterministic");
    }
}

// The start only changes the way there
void
testStart()
{
    const std::unique_ptr<DistortionModel> lens = newLens(kTruth);
    Noise noise(2);
    Edges edges(1);
    for (const Segment& s : kLines12) {
        edges[0].push_back( straightEdge(s, *lens, 0.05, &noise) );
    }
    // from the solution, the edges are whole at once, but the first tolerance also takes the arcs
    const std::size_t straight = edges[0].size();
    edges[0].push_back( arcEdge({600., 540.}, 4500., 800., *lens, 0.05, &noise) );
    edges[0].push_back( arcEdge({1300., 540.}, 5000., 800., *lens, 0.05, &noise) );
    const Result arcs = findFrom(edges, kTruth);
    printRounds("arcs", arcs);
    check(arcs.status == Status::eFound && arcs.rounds.front().segments > straight && arcs.lines.size() == straight,
          "arcs that the first tolerance takes are dropped");
    for (const Values& start : {kTruth, Values{-0.05, 0., 0., 0.}, Values{0.05, 0., -0.05, 0.05}}) {
        const Result r = findFrom(edges, start);
        check(r.status == Status::eFound && r.lines.size() == straight && solvedMapError(r) < 0.05,
              "start from other coefficients");
    }
    // coefficients that break all the edges: the defaults find the lines
    for (const Values& start : {Values{1., -1., 0., 0.}, Values{-1., 1., 0.3, 0.}}) {
        const Result r = findFrom(edges, start);
        printRounds("far start", r);
        check(r.status == Status::eFound && r.lines.size() == straight && solvedMapError(r) < 0.05,
              "start from coefficients that are far off");
    }
}

// The tolerance is in pixels of the original image: wavy edges within it stay whole when the correction scales the image
// by 2 or by 1/2 along x
void
testUnits()
{
    for (const double scale : {0.5, 2.}) {
        Values all;
        for (const LensModels::Parameter& p : LensModels::parameters(LensModels::Model::eAnamorphic)) {
            all.push_back( (std::strcmp(p.name, "anamorphicScale") == 0 && p.dimension == 0) ? scale : p.defaultValue );
        }
        Edges edges(1);
        for (int i = 0; i < 12; ++i) {
            Curve curve;
            for (int k = 0; k <= 900; ++k) {
                const double along = 90. + k;
                const double across = 90. + 75. * i + 0.8 * std::sin(2. * OFXS_PI * k / 225.);
                curve.points.push_back( (i % 2) ? EdgeDetector::Point{across + 500., along} : EdgeDetector::Point{along + 400., across} );
            }
            edges[0].push_back(curve);
        }
        const Result r = LensFindLines::find(LensModels::problem(LensModels::Model::eAnamorphic, kFormat, 1., all, true), edges,
                                             [](double) { return false; });
        check(!r.rounds.empty() && r.rounds.front().segments == 12, "a scale of " + std::to_string(scale) + ": the edges are whole");
    }
}

// The lines of several images are found together, and know their image
void
testImages()
{
    const std::unique_ptr<DistortionModel> lens = newLens(kTruth);
    Noise noise(3);
    Edges edges(3);
    for (std::size_t i = 0; i < kLines12.size(); ++i) {
        edges[2 * (i % 2)].push_back( straightEdge(kLines12[i], *lens, 0.05, &noise) ); // none in the second image
    }
    const Result r = findFrom(edges);
    const auto inImage = [&](std::size_t image) {
            return std::count_if(r.lines.begin(), r.lines.end(), [=](const LensFindLines::Line& l) {
                return l.image == image;
            });
        };
    check(r.status == Status::eFound && inImage(0) == 6 && inImage(1) == 0 && inImage(2) == 6,
          "three images: their lines");
    check(solvedMapError(r) < 0.05, "three images: map error");
}

// A convex polygon or a disk of a brighter or darker shade, in undistorted pixels
struct Shape
{
    std::vector<OfxPointD> corners; // counterclockwise with y up; empty: a disk
    OfxPointD center;
    double radius;
    double shade;
};

Shape
rectangle(double cx,
          double cy,
          double width,
          double height,
          double degrees,
          double shade)
{
    const double c = std::cos(degrees * OFXS_PI / 180.);
    const double s = std::sin(degrees * OFXS_PI / 180.);
    Shape shape = {{}, {cx, cy}, 0., shade};

    for (const auto& corner : {std::make_pair(-0.5, -0.5), std::make_pair(0.5, -0.5), std::make_pair(0.5, 0.5),
                               std::make_pair(-0.5, 0.5)}) {
        const double x = corner.first * width;
        const double y = corner.second * height;
        shape.corners.push_back({cx + c * x - s * y, cy + s * x + c * y});
    }

    return shape;
}

// The signed distance to the side from corner i to the next, positive inside
double
distanceToSide(const Shape& shape,
               std::size_t i,
               const OfxPointD& p)
{
    const OfxPointD& a = shape.corners[i];
    const OfxPointD& b = shape.corners[(i + 1) % shape.corners.size()];

    return ( (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) ) / std::hypot(b.x - a.x, b.y - a.y);
}

// 0 outside, 1 inside, and between over about two pixels
double
coverage(double distance)
{
    return 0.5 * std::erfc( -distance / (0.7 * std::sqrt(2.)) );
}

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr double kSensitivity = 0.5; // the default

// The scene through the lens, over a background
std::vector<float>
drawn(const std::vector<Shape>& shapes,
      const DistortionModel& lens,
      double noise,
      double background = 0.4)
{
    std::vector<float> pixels;
    Noise deviates(1);

    pixels.reserve(static_cast<std::size_t>(kWidth) * kHeight);
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            OfxPointD u;
            lens.undistort(x + 0.5, y + 0.5, &u.x, &u.y);
            double value = background;
            for (const Shape& s : shapes) {
                double distance = s.radius - std::hypot(u.x - s.center.x, u.y - s.center.y);
                for (std::size_t i = 0; i < s.corners.size(); ++i) {
                    const double d = distanceToSide(s, i, u);
                    distance = (i == 0) ? d : (std::min)(distance, d);
                }
                value += (distance > 5.) ? s.shade : (distance < -5.) ? 0. : ( s.shade * coverage(distance) );
            }
            pixels.push_back( static_cast<float>( value + deviates(noise) ) );
        }
    }

    return pixels;
}

// The edges, as the plug-in finds them
std::vector<Curve>
edgesOf(const std::vector<float>& pixels,
        double sensitivity = kSensitivity)
{
    return LensFindLines::findEdges({pixels.data(), kWidth, kHeight, kWidth}, sensitivity);
}

// Small disks, everywhere
std::vector<Shape>
clutter(int count)
{
    std::mt19937 engine(5);
    const auto uniform = [&](double a, double b) { return a + (b - a) * engine() / 4294967296.; };
    std::vector<Shape> shapes;

    for (int i = 0; i < count; ++i) {
        const double x = uniform(0., 1920.);
        const double y = uniform(0., 1080.);
        shapes.push_back({{}, {x, y}, uniform(5., 25.), (i % 2) ? 0.15 : -0.15});
    }

    return shapes;
}

// 20 straight edges, 3 large disks, and then clutter and noise: the lines found are on the straight edges
void
testScene()
{
    const std::unique_ptr<DistortionModel> lens = newLens(kTruth);
    const std::vector<Shape> shapes = {
        rectangle(960., 520., 1700., 950., 1., 0.1), rectangle(420., 760., 620., 360., -3., -0.2),
        rectangle(1480., 800., 500., 340., 4., 0.2), rectangle(520., 280., 700., 300., 2., 0.2),
        rectangle(1400., 290., 600., 330., -2., -0.2),
        {{}, {960., 540.}, 130., 0.2}, {{}, {960., -2850.}, 3000., -0.1}, {{}, {5950., 540.}, 5000., 0.15},
    };
    const struct
    {
        const char* name;
        int clutter;
        double noise;
        double bound; // of the map error
    } cases[] = {{"scene", 0, 0.005, 0.1}, {"scene with clutter and noise", 150, 0.02, 0.5}};
    for (const auto& k : cases) {
        const std::string id = k.name;
        std::vector<Shape> all = shapes;
        const std::vector<Shape> small = clutter(k.clutter);
        all.insert( all.end(), small.begin(), small.end() );
        const Result r = findFrom({edgesOf( drawn(all, *lens, k.noise) )});
        printRounds(id, r);
        check(r.status == Status::eFound, id + ": found");
        if (r.status != Status::eFound) {
            continue;
        }
        int wrong = 0;
        for (const LensFindLines::Line& l : r.lines) {
            bool found = false;
            for (const Shape& s : shapes) {
                for (std::size_t i = 0; i < s.corners.size(); ++i) {
                    found = found || std::all_of(l.points.begin(), l.points.end(), [&](const OfxPointD& p) {
                        return std::fabs( distanceToSide(s, i, undistorted(*lens, p)) ) < 1.;
                    });
                }
            }
            wrong += !found;
            check(lengthOf(l) > 0.9 * kSmallestSegment, id + ": long lines");
        }
        const double first = mapError(*newLens(r.rounds.front().values), *lens, kFormat);
        const double last = solvedMapError(r);
        print( (id + ": lines").c_str(), static_cast<double>( r.lines.size() ) );
        print( (id + ": map error").c_str(), last );
        check(r.lines.size() >= 10, id + ": enough lines");
        check(wrong == 0, id + ": " + std::to_string(wrong) + " lines are not on a straight edge");
        check(last < first && last < k.bound, id + ": map error");
    }

    // without a distortion, the coefficients are the defaults
    const Result none = findFrom({edgesOf( drawn(shapes, *newLens(kZero), 0.005) )});
    check(none.status == Status::eFound && none.values == kZero, "scene without a distortion: the defaults");

    // no straight edge
    check(findFrom({edgesOf( drawn(clutter(300), *lens, 0.01) )}).status == Status::eNotEnough, "clutter: no line");
    check(findFrom({edgesOf( drawn({}, *lens, 0.01) )}).status == Status::eNotEnough, "nothing: no line");
}

// The bars that a letterbox adds: their widths, and what their pixels are
struct Bars
{
    double left, right, bottom, top;
    double value;
};

// With a noise, and a ripple that starts from the picture, as a strong compression leaves one
void
addBars(const Bars& b,
        double noise,
        double ripple,
        std::vector<float>* pixels)
{
    Noise deviates(2);

    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            float& p = (*pixels)[static_cast<std::size_t>(y) * kWidth + x];
            // how much of the pixel is in the picture
            const auto inside = [](double v) { return (std::min)( (std::max)(v, 0.), 1. ); };
            const double picture = inside(x + 1. - b.left) * inside(kWidth - b.right - x) * inside(y + 1. - b.bottom) * inside(kHeight - b.top - y);
            if (picture < 1.) {
                const double away = (std::max)( (std::max)(b.left - x, x + 1. - kWidth + b.right), (std::max)(b.bottom - y, y + 1. - kHeight + b.top) );
                const double wave = (away < 8.) ? ripple * std::cos(away * OFXS_PI / 2.) : 0.;
                p = static_cast<float>( picture * p + (1. - picture) * (b.value + deviates(noise) + wave) );
            }
        }
    }
}

// The side of a bar is the longest straight edge of a distorted image, and says that there is no distortion. An image
// without bars loses nothing
void
testBars()
{
    const std::unique_ptr<DistortionModel> lens = newLens(kTruth);
    const std::vector<Shape> buildings = {
        rectangle(960., 520., 1700., 950., 1., 0.1), rectangle(420., 760., 620., 360., -3., -0.2),
        rectangle(1480., 700., 500., 340., 4., 0.2), rectangle(520., 380., 700., 300., 2., 0.2),
        rectangle(1400., 290., 600., 330., -2., -0.2),
    };
    // lit windows and signs in the dark, some of them cut by a letterbox
    const std::vector<Shape> night = {
        rectangle(300., 940., 420., 300., 2., 0.3), rectangle(1500., 560., 560., 380., -3., 0.25),
        rectangle(960., 300., 520., 260., 1., 0.4), rectangle(520., 480., 480., 220., -2., 0.2),
        rectangle(1560., 120., 420., 330., 3., 0.35),
    };
    const std::vector<float> day = drawn(buildings, *lens, 0.005);
    const std::vector<float> dark = drawn(night, *lens, 0.003, 0.01);
    const struct
    {
        const char* name;
        const std::vector<float>& image;
        Bars bars;
        double noise, ripple;
        double sensitivity = kSensitivity;
        bool hasLogo = false;
        int border = 0; // the outer part of the bars, if they have two
        double borderValue = 0.;
    } cases[] = {
        {"letterbox", day, {0., 0., 132., 132., 0.}, 0., 0.},
        {"pillarbox", day, {240., 240., 0., 0., 0.}, 0., 0.},
        {"black border", day, {4., 4., 4., 4., 0.}, 0., 0.},
        {"compressed letterbox", day, {0., 0., 133., 133., 0.06}, 0.005, 0.03},
        {"grey pillarbox", day, {240., 240., 0., 0., 0.5}, 0.002, 0.},
        {"bar at the top", day, {0., 0., 0., 100., 0.}, 0., 0.},
        {"bars on all sides, resized", day, {150.4, 150.6, 80.5, 80.3, 0.}, 0., 0.},
        {"noisy letterbox at night", dark, {0., 0., 132., 132., 0.01}, 0.005, 0.},
        // whose noise has edges
        {"noisy letterbox, highest sensitivity", day, {0., 0., 132., 132., 0.02}, 0.02, 0., 1.},
        {"letterbox with a logo", day, {0., 0., 132., 132., 0.}, 0., 0., kSensitivity, true},
        {"thin white border around black bars", day, {90., 90., 90., 90., 0.}, 0., 0., kSensitivity, false, 2, 1.},
        {"noisy grey border around noisy black bars", day, {90., 90., 90., 90., 0.}, 0.01, 0., kSensitivity, false, 30, 0.3},
    };
    for (const auto& k : cases) {
        const std::string id = k.name;
        std::vector<float> pixels = k.image;
        addBars(k.bars, k.noise, k.ripple, &pixels);
        if (k.border > 0) {
            const double b = k.border;
            addBars({b, b, b, b, k.borderValue}, k.noise, 0., &pixels);
        }
        for (int y = 40; k.hasLogo && y < 90; ++y) { // less than a tenth of the length of the lower bar
            std::fill_n(pixels.begin() + static_cast<std::ptrdiff_t>(y) * kWidth + 1600, 150, 0.8f);
        }
        const Result r = findFrom({edgesOf(pixels, k.sensitivity)});
        check(r.status == Status::eFound, id + ": found");
        if (r.status != Status::eFound) {
            continue;
        }
        const auto isOnBar = [&k](const LensFindLines::Line& l) {
            const OfxPointD& a = l.points.front();
            const OfxPointD& b = l.points.back();
            const auto isAt = [](double p, double q, double v) { return v > 0. && std::fabs(p - v) < 2. && std::fabs(q - v) < 2.; };

            return isAt(a.x, b.x, k.bars.left) || isAt(kWidth - a.x, kWidth - b.x, k.bars.right) ||
                   isAt(a.y, b.y, k.bars.bottom) || isAt(kHeight - a.y, kHeight - b.y, k.bars.top);
        };
        check(std::none_of(r.lines.begin(), r.lines.end(), isOnBar), id + ": no line on a bar");
        const double error = solvedMapError(r);
        print( (id + ": lines").c_str(), static_cast<double>( r.lines.size() ) );
        print( (id + ": map error").c_str(), error );
        check(error < 0.3, id + ": map error");
    }

    // bars of different brightness that meet in a corner: the one on the left, too thin for its edge to be seen, is
    // clean only without the other
    std::vector<float> corner = day;
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            if (y >= kHeight - 60 || x < 1) {
                corner[static_cast<std::size_t>(y) * kWidth + x] = (y >= kHeight - 60) ? 0.f : 0.5f;
            }
        }
    }
    const ImageBars::Picture picture = ImageBars::withoutBars({corner.data(), kWidth, kHeight, kWidth}, 1., kSensitivity);
    check(picture.x >= 1 && picture.x <= 3 && picture.view.height >= kHeight - 63 && picture.view.height <= kHeight - 60,
          "two bars of different brightness: " + std::to_string(picture.x) + " columns are left out");

    const ImageView empty = {nullptr, 5, 0, 5};
    check( LensFindLines::findEdges(empty, kSensitivity).empty() && LensFindLines::findEdges({nullptr, 0, 5, 0}, kSensitivity).empty(),
           "an empty image: no edge" );

    // the same edges as those of the detector: a dark scene, a large plain area with one nearly straight side, as a roof
    // under a white sky, straight edges that aren't at the side of a plain area, and a part of an image
    EdgeDetector::Options options;
    options.lowThreshold = 0.015;
    options.highThreshold = 0.05;
    std::vector<Shape> roof = buildings;
    roof[0] = rectangle(960., 400., 2600., 1000., 0., -0.3);
    const std::vector<float> roofs = drawn(roof, *lens, 0., 1.);
    std::vector<Shape> level = clutter(500);
    level.push_back( rectangle(960., 540., 1500., 700., 0., 0.2) );
    const std::vector<float> levels = drawn(level, *newLens(kZero), 0.);
    const struct
    {
        const char* name;
        ImageView view;
    } whole[] = {
        {"no bar", {day.data(), kWidth, kHeight, kWidth}},
        {"no bar at night", {dark.data(), kWidth, kHeight, kWidth}},
        {"a roof under a white sky", {roofs.data(), kWidth, kHeight, kWidth}},
        {"a level building without a distortion, and things around it", {levels.data(), kWidth, kHeight, kWidth}},
        {"a part of an image", {day.data() + 150 * kWidth + 200, 1500, 800, kWidth}},
    };
    for (const auto& k : whole) {
        const auto points = [](const std::vector<Curve>& curves) {
            std::size_t n = 0;
            for (const Curve& c : curves) {
                n += c.points.size();
            }

            return n;
        };
        check(points( LensFindLines::findEdges(k.view, kSensitivity) ) == points( EdgeDetector::detect(k.view, options) ),
              std::string(k.name) + ": all its edges stay");
    }
}

// Level or upright stripes, as siding or blinds, look like a bar each: two are left out on a side at most, and a real bar
// around them is. A cancel is obeyed before the search for bars ends
void
testStripes()
{
    constexpr int kBar = 100;
    const struct
    {
        const char* name;
        bool isLevel;
        double noise;
        bool hasBars; // along the stripes
        int stripe = 40;
    } cases[] = {
        {"level stripes", true, 0., false}, {"noisy level stripes", true, 0.02, false},
        {"upright stripes", false, 0., false}, {"noisy upright stripes", false, 0.02, false},
        {"level stripes and bars", true, 0., true}, {"noisy level stripes and bars", true, 0.02, true},
        {"wide level stripes", true, 0.02, false, 250}, // two are more than 40 % of the image
    };
    for (const auto& k : cases) {
        const std::string id = k.name;
        Noise deviates(3);
        std::vector<float> pixels;
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                const double stripe = ( (k.isLevel ? y : x) / k.stripe ) % 2 ? 0.6 : 0.4;
                const bool isBar = k.hasBars && (std::min)(y, kHeight - 1 - y) < kBar;
                pixels.push_back( static_cast<float>( (isBar ? 0. : stripe) + deviates(k.noise) ) );
            }
        }
        const ImageView image = {pixels.data(), kWidth, kHeight, kWidth};
        for (double sensitivity : {kSensitivity, 1.}) {
            int calls = 0;
            const ImageBars::Picture picture = ImageBars::withoutBars(image, 1., sensitivity, [&calls] { return ++calls < 0; });
            const int lost = k.isLevel ? kHeight - picture.view.height : kWidth - picture.view.width;
            check( lost >= (k.hasBars ? 2 * kBar : 0) && lost <= 2 * ( (k.hasBars ? kBar : k.stripe) + k.stripe + 4 ) &&
                   (k.isLevel ? picture.view.width == kWidth : picture.view.height == kHeight),
                   id + ": " + std::to_string(lost) + " pixels are left out" );
            check(picture.x <= 0.4 * kWidth && picture.y <= 0.4 * kHeight, id + ": a side loses 40 percent at most");
            check(k.hasBars || calls >= 20, id + ": the search for bars asks for a cancel");
        }
        int calls = 0;
        check(LensFindLines::findEdges(image, kSensitivity, [&calls] { return ++calls >= 10; }).empty() && calls < 20,
              id + ": cancelled at once: " + std::to_string(calls));
    }
}

// What is kept of the edges of many frames: the longest ones
void
testLongEdges()
{
    std::vector<Curve> edges(4);
    const int lengths[] = {100, 400, 170, 300};
    for (int i = 0; i < 4; ++i) {
        for (int x = 0; x <= lengths[i]; ++x) {
            edges[i].points.push_back({100. + x, 100. * i});
        }
    }
    std::vector<Curve> all = edges;
    LensFindLines::keepLongEdges(kFormat, 1000, &all);
    check(all.size() == 2 && all[0].points.size() == 401 && all[1].points.size() == 301, "the edges longer than 180 pixels");
    LensFindLines::keepLongEdges(kFormat, 400, &all);
    check(all.size() == 1 && all[0].points.size() == 401, "the longest ones first");
}

// Snap to Edge, one line at a time
void
testSnapLine()
{
    const int kWidth = 600;
    const int kHeight = 200;
    const auto edgesOf = [&](const std::function<double(double x, double y)>& value) {
        std::vector<float> pixels;
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                double sum = 0.; // over the pixel
                for (int s = 0; s < 64; ++s) {
                    sum += value(x + (s % 8 + 0.5) / 8., y + (s / 8 + 0.5) / 8.);
                }
                pixels.push_back( static_cast<float>(sum / 64.) );
            }
        }

        return LensFindLines::findEdges({pixels.data(), kWidth, kHeight, kWidth}, kSensitivity);
    };
    const auto middle = [](double x) { return 100. + 0.05 * (x - 300.) + 1e-4 * (x - 300.) * (x - 300.); };
    Noise noise(5);
    const auto clicked = [&] {
        LensSolve::Polyline points;
        for (int i = 0; i < 7; ++i) {
            const double x = 60. + 80. * i;
            points.push_back({x + noise(1.), middle(x) + noise(1.)});
        }

        return points;
    };

    // along the middle of a bar: the points go to the same side, whichever is nearer to each. A point that is more than 5
    // pixels away from that side stays, and so does its line if that makes it less smooth: one line or so for a narrow bar,
    // and more for a wide one
    for (int thickness = 3; thickness <= 8; ++thickness) {
        const std::vector<Curve> edges = edgesOf([&](double x, double y) { return (std::fabs( y - middle(x) ) < 0.5 * thickness) ? 0.2 : 0.8; });
        int onBothSides = 0;
        int moved = 0;
        for (int draw = 0; draw < 20; ++draw) {
            const LensSolve::Polyline before = clicked();
            LensSolve::Polyline points = before;
            moved += LensFindLines::snapLine(edges, &points).moved;
            bool above = false;
            bool below = false;
            for (std::size_t i = 0; i < points.size(); ++i) {
                if (points[i].y != before[i].y) {
                    (( points[i].y > middle(points[i].x) ) ? above : below) = true;
                }
            }
            onBothSides += above && below;
        }
        const std::string id = "snap: a bar of " + std::to_string(thickness) + " pixels: ";
        check( onBothSides == 0, id + std::to_string(onBothSides) + " lines go to both sides" );
        check( moved >= ( (thickness <= 5) ? 130 : 40 ), id + std::to_string(moved) + " points moved" );
    }

    // along a bar of 6 pixels, nearer to its upper side, but with a point that is too far from that side: all go to the lower one
    {
        const std::vector<Curve> edges = edgesOf([&](double x, double y) { return (std::fabs( y - middle(x) ) < 3.) ? 0.2 : 0.8; });
        LensSolve::Polyline points;
        for (int i = 0; i < 7; ++i) {
            const double x = 60. + 80. * i;
            points.push_back({x, middle(x) + ( (i == 3) ? -2.5 : 0.8 )});
        }
        const LensFindLines::Snap snap = LensFindLines::snapLine(edges, &points);
        check(snap.moved == 7 && std::all_of(points.begin(), points.end(), [&](const OfxPointD& p) { return std::fabs(p.y - middle(p.x) + 3.) < 0.1; }),
              "snap: the farther side of a bar, when the nearer one is out of reach of a point: " + std::to_string(snap.moved));
    }

    // along a bar of 4 pixels, both sides are within reach of all the points: they go to the nearer one
    for (const double side : {-1., 1.}) {
        const std::vector<Curve> edges = edgesOf([&](double x, double y) { return (std::fabs( y - middle(x) ) < 2.) ? 0.2 : 0.8; });
        LensSolve::Polyline points;
        for (int i = 0; i < 7; ++i) {
            const double x = 60. + 80. * i;
            points.push_back({x, middle(x) + 0.5 * side});
        }
        const LensFindLines::Snap snap = LensFindLines::snapLine(edges, &points);
        check(snap.moved == 7 && std::all_of(points.begin(), points.end(), [&](const OfxPointD& p) { return std::fabs(p.y - middle(p.x) - 2. * side) < 0.1; }),
              "snap: the nearer side of a bar, " + std::to_string(side) + ": " + std::to_string(snap.moved));
    }

    // an edge whose bright side changes halfway: the points of the other half stay
    {
        const std::vector<Curve> edges = edgesOf([&](double x, double y) { return ( y < middle(x) ) ? 0.5 : ( (x < 340.) ? 0.9 : 0.1 ); });
        const LensSolve::Polyline before = clicked();
        LensSolve::Polyline points = before;
        const LensFindLines::Snap snap = LensFindLines::snapLine(edges, &points);
        check(snap.moved == 4 && points[5].x == before[5].x && points[5].y == before[5].y, "snap: the longer part of an edge that changes: " + std::to_string(snap.moved));
    }

    // steps of 7 pixels, as separate windows make: the line would be less smooth, and stays
    {
        const std::vector<Curve> edges = edgesOf([&](double x, double y) { return ( y < 100. + ( (static_cast<int>( (x + 60.) / 80. ) % 2 == 0) ? 3.5 : -3.5 ) ) ? 0.2 : 0.8; });
        LensSolve::Polyline points;
        for (int i = 0; i < 7; ++i) {
            points.push_back({60. + 80. * i, 100. + 0.2 * (i % 2)});
        }
        const LensSolve::Polyline before = points;
        const LensFindLines::Snap snap = LensFindLines::snapLine(edges, &points);
        check(snap.isLeft && snap.moved == 0 && std::equal(points.begin(), points.end(), before.begin(), [](const OfxPointD& a, const OfxPointD& b) { return a.x == b.x && a.y == b.y; }),
              "snap: a line that would be less smooth stays");
        points.resize(3);
        check(LensFindLines::snapLine(edges, &points).moved == 3, "snap: a line of 3 points is always smooth");
    }

    // points at the same place
    const std::vector<Curve> flat = { {{{0., 100.}, {600., 100.}}, false} };
    LensSolve::Polyline same(5, {300., 101.});
    check(LensFindLines::snapLine(flat, &same).moved == 0 && same[0].y == 101., "snap: a line without a direction");
    LensSolve::Polyline pairs = { {100., 101.}, {100., 101.}, {500., 102.}, {500., 102.} };
    check(LensFindLines::snapLine(flat, &pairs).isLeft && pairs[1].y == 101., "snap: points by pairs, whose ends have no direction and stay");
    LensSolve::Polyline none;
    check(LensFindLines::snapLine(flat, &none).moved == 0, "snap: no point");
}

void
testLimits()
{
    check(findFrom({}).status == Status::eNotEnough, "no image");
    check(findFrom({{}, {}}).status == Status::eNotEnough, "no edge");

    // the sides of a closed edge are whole, wherever it starts
    Curve square;
    square.closed = true;
    for (int i = 0; i < 2400; ++i) { // from the middle of the lower side
        const double s = (i + 300) % 2400;
        const double side = std::fmod(s, 600.);
        square.points.push_back( (s < 600.) ? EdgeDetector::Point{600. + side, 200.}
                                 : (s < 1200.) ? EdgeDetector::Point{1200., 200. + side}
                                 : (s < 1800.) ? EdgeDetector::Point{1200. - side, 800.}
                                 : EdgeDetector::Point{600., 800. - side} );
    }
    const Result sides = findFrom({{square}});
    check(sides.status == Status::eFound && sides.lines.size() == 4, "a closed edge: 4 sides");
    // smoothing rounds the corners: 5 points are left out there, and the first point is the mean of a 20th of the rest
    for (const LensFindLines::Line& l : sides.lines) {
        check(std::fabs(lengthOf(l) - (590. - 590. / 20.)) < 1.5, "a closed edge: nothing of the corners: " + std::to_string( lengthOf(l) ));
    }

    // more lines than can be kept: the longest ones stay
    const std::unique_ptr<DistortionModel> lens = newLens(kZero);
    Noise noise(4);
    Edges edges(1);
    for (int i = 0; i < 130; ++i) {
        const double y = -0.52 + 0.008 * i;
        edges[0].push_back( straightEdge({-0.9, y, -0.9 + ( (i < 100) ? 1.5 : 0.5 ), y}, *lens, 0., &noise) );
    }
    const Result many = findFrom(edges);
    check(many.status == Status::eFound && many.lines.size() == 100 &&
          std::all_of(many.lines.begin(), many.lines.end(), [](const LensFindLines::Line& l) {
        return l.points.back().x - l.points.front().x > 1000.;
    }), "the 100 longest lines");

    // an edge that is cut at every point takes a bounded time, here well under a second
    Curve zigzag;
    for (int i = 0; i < 50000; ++i) {
        zigzag.points.push_back({0.038 * i, 540. + 4. * (i % 2)});
    }
    check(findFrom({{zigzag}}).status == Status::eNotEnough, "a zigzag: no line");

    // stops as soon as it is asked to
    int calls = 0;
    const Result aborted = LensFindLines::find(problemFrom(kZero), edges, [&](double done) {
        check(done >= 0. && done < 1., "the progress");

        return ++calls == 200;
    });
    check(aborted.status == Status::eAborted && calls == 200 && aborted.lines.empty(), "aborted");
    edges[0].resize(5);
    calls = 0;
    check(LensFindLines::find(problemFrom(kZero), edges, [&](double) { return ++calls == 20; }).status == Status::eAborted && calls == 20,
          "aborted in the solver");
    // both starts give nothing here, and the progress still only grows
    double last = -1.;
    check(LensFindLines::find(problemFrom({1., -1., 0., 0.}), {{straightEdge(kLines12[0], *lens, 0., &noise)}}, [&](double done) {
        check(done >= last && done < 1., "the progress from two starts");
        last = done;

        return false;
    }).status == Status::eNotEnough && last > 0.4, "one line: not enough, from both starts");
}
} // namespace

int
main(int argc,
     char** argv)
{
    gPrint = (argc > 1) && (std::strcmp(argv[1], "--print") == 0);
    testEdges();
    testStart();
    testUnits();
    testImages();
    testScene();
    testBars();
    testStripes();
    testLongEdges();
    testSnapLine();
    testLimits();

    return SxCheck::summary("functional_lensdistortion_findlines");
}
