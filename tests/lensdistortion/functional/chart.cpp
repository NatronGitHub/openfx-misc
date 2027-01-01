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

// functional_lensdistortion_chart: the chart detector of LensDistortion's analysis (Distortion/LensChart.h), with no
// host, on pictures of a chart seen through a known lens, drawn here.
//
// The points found are compared with the true ones: how many, how far, and whether each is at its place in the chart.
// Then the lines are solved (Distortion/LensSolve.h), and the correction is judged by the map error (synthetic.h). The
// bounds are a little above the values measured with Apple clang on arm64 and GCC on x86-64, which --print shows.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "SxCheck.h"

#include "Distortion/LensChart.h"
#include "Distortion/LensSolve.h"

#include "synthetic.h"

namespace {
using namespace LensChart;
using namespace Synthetic;

// The default model: K1, K2, and the center, or with 6 values, K1, K2, Asymmetric and the center
std::unique_ptr<DistortionModel>
newModel(const Values& v,
         const OfxRectD& format)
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

    return std::unique_ptr<DistortionModel>( new OFX::DistortionModelNuke(format, 1., p) );
}

typedef std::array<double, 9> Homography; // by rows: from the chart to the image, in half-widths from the center

constexpr double kInfinity = std::numeric_limits<double>::infinity();

const Homography kFacing = {1., 0., 0., 0., 1., 0., 0., 0., 1.};

// A filmed chart
struct Scene
{
    Type type = Type::eCheckerboard;
    int width = 1920;
    int height = 1080;
    Values lens = {-0.12, 0.02, 0., 0.};
    Homography view = kFacing;
    double spacing = 80.; // in pixels, before the lens and the view
    double size = 0.; // the radius of the dots, or the width of the lines, relative to the spacing; 0: usual ones
    int columns = 0, rows = 0; // the chart's squares, centered; 0: it has no end
    bool clutter = false; // around a chart that has an end: patches of random brightness, like a rotated checkerboard
    double dark = 0.1, light = 0.9;
    bool inverted = false; // light marks; for a checkerboard, the other squares
    double shade = 0.; // the light falls by this share from the left to the right
    double blur = 1., noise = 0.01; // standard deviations, in pixels and in the values of the image
    std::vector<std::array<double, 4>> covers; // things in front: x1, y1, x2, y2, in pixels
    std::array<int, 4> bars = {0, 0, 0, 0}; // rows or columns at the left, bottom, right and top of the picture
    double barValue = 0., barNoise = 0.; // black, and not quite uniform without noise
};

OfxRectD
formatOf(const Scene& s)
{
    return {0., 0., static_cast<double>(s.width), static_cast<double>(s.height)};
}

double
sizeOf(const Scene& s)
{
    return (s.size > 0.) ? s.size : (s.type == Type::eDots) ? 0.25 : 0.06;
}

struct Picture
{
    int width;
    int height;
    std::vector<float> data;

    ImageView view() const { return {data.data(), width, height, width}; }
};

OfxPointD
apply(const Homography& h,
      const OfxPointD& p)
{
    const double w = h[6] * p.x + h[7] * p.y + h[8];

    return {(h[0] * p.x + h[1] * p.y + h[2]) / w, (h[3] * p.x + h[4] * p.y + h[5]) / w};
}

// the adjugate, which is the inverse up to a factor
Homography
inverse(const Homography& h)
{
    return {h[4] * h[8] - h[5] * h[7], h[2] * h[7] - h[1] * h[8], h[1] * h[5] - h[2] * h[4],
            h[5] * h[6] - h[3] * h[8], h[0] * h[8] - h[2] * h[6], h[2] * h[3] - h[0] * h[5],
            h[3] * h[7] - h[4] * h[6], h[1] * h[6] - h[0] * h[7], h[0] * h[4] - h[1] * h[3]};
}

// Adds a noise, after a Gaussian blur
void
blurAndNoise(double blur,
             double noise,
             Picture* picture)
{
    const int w = picture->width, h = picture->height;
    const int radius = static_cast<int>( std::ceil(4. * blur) );
    std::vector<double> kernel(2 * radius + 1, 1.);
    double sum = 0.;
    for (int k = -radius; k <= radius; ++k) {
        kernel[k + radius] = (blur > 0.) ? std::exp(-0.5 * k * k / (blur * blur)) : 1.;
        sum += kernel[k + radius];
    }
    // the kernel is applied to whole rows, which compilers do several pixels at a time
    std::vector<double> sums(w);
    const auto store = [&](float* row) {
        for (int x = 0; x < w; ++x) {
            row[x] = static_cast<float>(sums[x] / sum);
            sums[x] = 0.;
        }
    };
    std::vector<float> line(w + 2 * radius);
    for (int y = 0; y < h; ++y) { // along x
        float* const row = picture->data.data() + static_cast<std::ptrdiff_t>(y) * w;
        for (int x = 0; x < w + 2 * radius; ++x) {
            line[x] = row[(std::min)( (std::max)(x - radius, 0), w - 1 )];
        }
        for (int k = 0; k <= 2 * radius; ++k) {
            for (int x = 0; x < w; ++x) {
                sums[x] += kernel[k] * line[x + k];
            }
        }
        store(row);
    }
    const std::vector<float> in = picture->data;
    for (int y = 0; y < h; ++y) { // along y
        for (int k = -radius; k <= radius; ++k) {
            const float* const row = in.data() + static_cast<std::ptrdiff_t>( (std::min)( (std::max)(y + k, 0), h - 1 ) ) * w;
            for (int x = 0; x < w; ++x) {
                sums[x] += kernel[k + radius] * row[x];
            }
        }
        store(picture->data.data() + static_cast<std::ptrdiff_t>(y) * w);
    }
    if (noise > 0.) {
        // the same for all the pictures, since making it takes longer than the rest
        static Noise deviate(1);
        static std::vector<float> deviates;
        while ( deviates.size() < picture->data.size() ) {
            deviates.push_back( static_cast<float>( deviate(1.) ) );
        }
        for (std::size_t i = 0; i < picture->data.size(); ++i) {
            picture->data[i] += static_cast<float>(noise) * deviates[i];
        }
    }
}

// Faster than std::floor() without SSE4.1, and called for each sample
int
floorOf(double x)
{
    const int i = static_cast<int>(x);

    return i - (i > x);
}

// The brightness of the chart at a position, in squares
double
chartValue(const Scene& s,
           const OfxPointD& p)
{
    const double size = sizeOf(s);

    if ( s.columns > 0 && (std::fabs(p.x) > s.columns / 2. || std::fabs(p.y) > s.rows / 2.) ) {
        if (!s.clutter) {
            return 0.5;
        }
        const double a = std::floor(0.7 * p.x + 0.4 * p.y), b = std::floor(0.9 * p.y - 0.5 * p.x);

        return std::fabs( std::fmod(43758.5453 * std::sin(12.9898 * a + 78.233 * b), 1.) );
    }
    // the corners of a checkerboard are at integers, and the other marks too
    const double x = p.x + s.columns / 2., y = p.y + s.rows / 2.;
    const double fx = x - floorOf(x + 0.5), fy = y - floorOf(y + 0.5);
    if (s.columns > 0 && s.type != Type::eCheckerboard) {
        // no mark on the sides, and lines from the first to the last
        const bool inX = x > 1. - size / 2. && x < s.columns - 1. + size / 2.;
        const bool inY = y > 1. - size / 2. && y < s.rows - 1. + size / 2.;
        if (s.type == Type::eLines ? !(inX && inY) :
            (std::min)(std::round(x), std::round(y)) < 1. || std::round(x) > s.columns - 1. || std::round(y) > s.rows - 1.) {
            return s.inverted ? s.dark : s.light;
        }
    }
    bool dark = false;
    switch (s.type) {
    case Type::eCheckerboard:
        dark = (floorOf(x) + floorOf(y)) % 2 == 0;
        break;
    case Type::eDots:
        dark = fx * fx + fy * fy < size * size;
        break;
    case Type::eLines:
        dark = (std::min)( std::fabs(fx), std::fabs(fy) ) < size / 2.;
        break;
    }

    return (dark != s.inverted) ? s.dark : s.light;
}

Picture
draw(const Scene& s)
{
    const std::unique_ptr<DistortionModel> lens = newModel( s.lens, formatOf(s) );
    const Homography toChart = inverse(s.view);
    const double half = s.width / 2.;
    Picture picture = {s.width, s.height, std::vector<float>(static_cast<std::size_t>(s.width) * s.height)};
    constexpr int samples = 4; // along each side of a pixel

    // at the corners of a row of pixels, and of the next one: where they are in the chart, in squares, and its brightness.
    // The position is linear enough within a pixel
    std::vector<OfxPointD> below(s.width + 1), above(s.width + 1);
    std::vector<double> belowValues(s.width + 1), aboveValues(s.width + 1);
    for (int y = 0; y <= s.height; ++y) {
        below.swap(above);
        belowValues.swap(aboveValues);
        for (int x = 0; x <= s.width; ++x) {
            OfxPointD u;
            lens->undistort(x, y, &u.x, &u.y);
            const OfxPointD c = apply( toChart, {(u.x - half) / half, (u.y - s.height / 2.) / half} );
            above[x] = {c.x * half / s.spacing, c.y * half / s.spacing};
            aboveValues[x] = chartValue(s, above[x]);
        }
        for (int x = 0; y > 0 && x < s.width; ++x) {
            const auto sample = [&](double fx, double fy) {
                const OfxPointD a = {below[x].x + fx * (below[x + 1].x - below[x].x),
                                     below[x].y + fx * (below[x + 1].y - below[x].y)};
                const OfxPointD b = {above[x].x + fx * (above[x + 1].x - above[x].x),
                                     above[x].y + fx * (above[x + 1].y - above[x].y)};

                return chartValue(s, {a.x + fy * (b.x - a.x), a.y + fy * (b.y - a.y)});
            };
            // most pixels are of one brightness: where the corners and the center agree
            double v = belowValues[x];
            if ( belowValues[x + 1] != v || aboveValues[x] != v || aboveValues[x + 1] != v || sample(0.5, 0.5) != v ) {
                v = 0.;
                for (int j = 0; j < samples; ++j) {
                    for (int i = 0; i < samples; ++i) {
                        v += sample( (i + 0.5) / samples, (j + 0.5) / samples ) / (samples * samples);
                    }
                }
            }
            v *= 1. - s.shade * (x + 0.5) / s.width;
            for (const auto& c : s.covers) {
                if (x >= c[0] && y - 1 >= c[1] && x < c[2] && y - 1 < c[3]) {
                    v = 0.35;
                }
            }
            picture.data[static_cast<std::size_t>(y - 1) * s.width + x] = static_cast<float>(v);
        }
    }
    blurAndNoise(s.blur, s.noise, &picture);
    std::mt19937 engine(9);
    std::normal_distribution<double> noise;
    for (int y = 0; y < s.height; ++y) {
        for (int x = 0; x < s.width; ++x) {
            if (x < s.bars[0] || y < s.bars[1] || x >= s.width - s.bars[2] || y >= s.height - s.bars[3]) {
                picture.data[static_cast<std::size_t>(y) * s.width + x] =
                    static_cast<float>( s.barValue + ( (s.barNoise > 0.) ? s.barNoise * noise(engine) : 0.02 * ( (x + y) % 2 ) ) );
            }
        }
    }

    return picture;
}

struct TruePoint
{
    OfxPointD position;
    int column, row;
    bool expected; // false near a side of the picture or something that covers the chart
};

// The points of the chart that are in the picture
std::vector<TruePoint>
truePoints(const Scene& s)
{
    const std::unique_ptr<DistortionModel> lens = newModel( s.lens, formatOf(s) );
    const double half = s.width / 2.;
    std::vector<TruePoint> points;
    // the corners of a checkerboard, the dots, and the crossings of the lines
    const int nx = s.columns > 0 ? s.columns : 400, ny = s.columns > 0 ? s.rows : 400;
    const double x0 = nx / 2., y0 = ny / 2.;
    const int first = (s.type == Type::eCheckerboard) ? 0 : 1;
    for (int r = first; r <= ny - first; ++r) {
        for (int c = first; c <= nx - first; ++c) {
            const double scale = s.spacing / half;
            const OfxPointD p = {(c - x0) * scale, (r - y0) * scale};
            if (s.view[6] * p.x + s.view[7] * p.y + s.view[8] <= 0.) {
                continue;
            }
            const OfxPointD v = apply(s.view, p);
            if (std::fabs(v.x) > 4. || std::fabs(v.y) > 4.) {
                continue; // far from what any of these lenses sees, and slow to distort
            }
            const OfxPointD u = {half + half * v.x, s.height / 2. + half * v.y};
            OfxPointD d;
            lens->distort(u.x, u.y, &d.x, &d.y);
            // to the sides of the picture, without its bars
            const double inside = (std::min)( (std::min)(d.x - s.bars[0], s.width - s.bars[2] - d.x),
                                              (std::min)(d.y - s.bars[1], s.height - s.bars[3] - d.y) );
            if ( !(inside > 0.) ) {
                continue;
            }
            const OfxPointD back = undistorted(*lens, d);
            if (std::hypot(back.x - u.x, back.y - u.y) > 0.5) {
                continue; // beyond what the lens sees
            }
            // on the sides of a board, what is around it may or may not make a corner or a crossing
            const bool side = s.type != Type::eDots && s.columns > 0 &&
                              ( (std::min)(c, r) == first || c == nx - first || r == ny - first );
            const double margin = (std::max)( 12., (s.type == Type::eDots ? 2. * sizeOf(s) : 0.25) * s.spacing );
            bool expected = !side && inside > margin;
            // a crossing is kept only with a whole cell of the grid
            const double away = (std::max)(margin, (s.type == Type::eLines ? 1. : 0.5) * s.spacing);
            for (const auto& k : s.covers) {
                expected = expected && !(d.x > k[0] - away && d.y > k[1] - away && d.x < k[2] + away && d.y < k[3] + away);
            }
            points.push_back({d, c, r, expected});
        }
    }

    return points;
}

// What was found, against the true points
struct Comparison
{
    std::size_t expected = 0; // true points
    std::size_t found = 0; // of them
    std::vector<double> errors; // distances of the points found to the nearest true ones, sorted
    int misplaced = 0; // points that aren't at their place in the chart
};

Comparison
compare(const Chart& chart,
        const std::vector<TruePoint>& truth)
{
    Comparison result;
    std::map<std::pair<int, int>, const TruePoint*> places; // by column and row in the chart found
    std::set<const TruePoint*> found;

    for (const ChartPoint& p : chart.points) {
        const auto squaredDistance = [&p](const TruePoint& t) {
            const double dx = t.position.x - p.position.x, dy = t.position.y - p.position.y;

            return dx * dx + dy * dy;
        };
        const TruePoint& nearest = *std::min_element( truth.begin(), truth.end(), [&](const TruePoint& a, const TruePoint& b) {
            return squaredDistance(a) < squaredDistance(b);
        } );
        result.errors.push_back( std::sqrt( squaredDistance(nearest) ) );
        places[{p.column, p.row}] = &nearest;
        found.insert(&nearest);
    }
    std::sort( result.errors.begin(), result.errors.end() );
    for (const TruePoint& t : truth) {
        result.expected += t.expected;
        result.found += t.expected && found.count(&t) > 0;
    }

    // the chart found may be rotated: the true steps of a column and of a row are those of most neighbors, then most
    // points tell where it starts
    typedef std::pair<int, int> Place;
    const auto most = [](const std::map<Place, int>& votes) {
        const auto fewer = [](const auto& a, const auto& b) { return a.second < b.second; };

        return votes.empty() ? Place(0, 0) : std::max_element(votes.begin(), votes.end(), fewer)->first;
    };
    const auto step = [&](int dc, int dr) {
        std::map<Place, int> votes;
        for (const auto& p : places) {
            const auto next = places.find({p.first.first + dc, p.first.second + dr});
            if ( next != places.end() ) {
                ++votes[{next->second->column - p.second->column, next->second->row - p.second->row}];
            }
        }

        return most(votes);
    };
    const Place u = step(1, 0), v = step(0, 1);
    std::map<Place, int> starts;
    for (const auto& p : places) {
        ++starts[{p.second->column - p.first.first * u.first - p.first.second * v.first,
                  p.second->row - p.first.first * u.second - p.first.second * v.second}];
    }
    result.misplaced = static_cast<int>( places.size() ) - starts[most(starts)];
    if (std::abs(u.first * v.second - u.second * v.first) != 1) {
        result.misplaced = static_cast<int>( places.size() ); // some points are skipped everywhere
    }

    return result;
}

// Solves the lens from the lines, and returns the map error, in pixels
double
solvedMapError(const Scene& s,
               const std::vector<Polyline>& lines)
{
    LensSolve::Problem problem;

    problem.format = formatOf(s);
    problem.model = [&problem](const Values& v) { return newModel(v, problem.format); };
    for (std::size_t p = 0; p < s.lens.size(); ++p) {
        const bool center = (p + 2 >= s.lens.size());
        LensSolve::Coefficient c;
        c.scale = center ? 0.2 : (p < 2) ? 1. : 0.1;
        c.stage = center ? 2 : (std::min)(static_cast<int>(p), 1);
        problem.coefficients.push_back(c);
    }
    const LensSolve::Solution solution = LensSolve::solve(problem, lines);

    return (solution.status == LensSolve::Status::eSolved) ?
           mapError(*newModel(solution.values, problem.format), *newModel(s.lens, problem.format), problem.format) : kInfinity;
}

Options
optionsOf(Type type)
{
    Options options;

    options.type = type;

    return options;
}

struct Bounds
{
    double median, worst; // errors of the points, in pixels
    double map; // the map error, in pixels; infinity for a chart that is too small to tell the lens
};

// Detects the chart, checks the points and the lines, solves, and checks the correction
void
checkScene(const std::string& name,
           const Scene& s,
           const Bounds& bounds)
{
    const std::optional<Chart> chart = detect( draw(s).view(), optionsOf(s.type) );
    check(chart.has_value(), name + ": a chart");
    if (!chart) {
        return;
    }
    const Comparison c = compare( *chart, truePoints(s) );
    const double median = c.errors[c.errors.size() / 2];
    const double map = solvedMapError(s, chart->lines);
    if (gPrint) {
        std::printf("%-44s %4zu points, %4zu of %4zu, median %.3f px, worst %.3f px, %3zu lines, map error %.4f px\n",
                    name.c_str(), chart->points.size(), c.found, c.expected, median, c.errors.back(), chart->lines.size(), map);
    }
    check(c.misplaced == 0, name + ": each point is at its place");
    check(static_cast<double>(c.found) >= 0.95 * static_cast<double>(c.expected), name + ": enough points");
    check(median < bounds.median, name + ": median error");
    check(c.errors.back() < bounds.worst, name + ": worst error");
    check(map <= bounds.map, name + ": map error");
}

const Homography kTilted = {1.05, 0.12, 0.03, -0.1, 1.1, 0.02, 0.22, 0.12, 1.};
const Values kOffCenter = {-0.12, 0.02, 0.06, -0.04};

struct TypeName
{
    Type type;
    const char* name;
};
const TypeName kTypes[] = {{Type::eCheckerboard, "checkerboard"}, {Type::eDots, "dots"}, {Type::eLines, "lines"}};

// The same scenes with each type of chart. The center of a dot isn't quite the center of its image, which a lens or a
// perspective bends, so its error grows with them
void
testScenes()
{
    const struct
    {
        const char* name;
        std::function<void(Scene*)> change;
        Bounds bounds[3]; // by type
    } cases[] = {
        {"plain", [](Scene*) {},
         {{0.04, 0.2, 0.01}, {0.07, 0.15, 0.03}, {0.05, 0.25, 0.025}}},
        {"blurred by 2 px, noise of 0.05", [](Scene* s) { s->blur = 2.; s->noise = 0.05; },
         {{0.09, 0.3, 0.03}, {0.08, 0.25, 0.04}, {0.13, 0.5, 0.04}}},
        {"tilted, lens off center", [](Scene* s) { s->view = kTilted; s->lens = kOffCenter; },
         {{0.03, 0.15, 0.01}, {0.11, 0.2, 0.04}, {0.05, 0.35, 0.03}}},
        {"strong barrel", [](Scene* s) { s->lens = {-0.35, 0.05, 0., 0.}; },
         {{0.03, 0.2, 0.02}, {0.13, 0.25, 0.12}, {0.06, 0.6, 0.06}}},
        {"pincushion", [](Scene* s) { s->lens = {0.1, 0.03, 0., 0.}; },
         {{0.04, 0.25, 0.015}, {0.13, 0.7, 0.15}, {0.07, 0.4, 0.05}}},
        {"inverted, darker to the right by 70 percent", [](Scene* s) { s->inverted = true; s->shade = 0.7; },
         {{0.05, 0.25, 0.015}, {0.15, 0.35, 0.04}, {0.1, 0.5, 0.03}}},
        {"partly covered", [](Scene* s) { s->covers = {{{700., 300., 1100., 700.}}, {{100., 900., 1000., 940.}}}; },
         {{0.04, 0.2, 0.015}, {0.07, 1., 0.05}, {0.05, 1., 0.05}}},
        {"squeezed by 2", [](Scene* s) { s->view = {0.5, 0., 0., 0., 1., 0., 0., 0., 1.}; },
         {{0.04, 0.2, 0.015}, {0.06, 0.25, 0.02}, {0.08, 0.5, 0.03}}},
        {"neighbors at 20 px", [](Scene* s) { s->width = 960; s->height = 540; s->spacing = 20.; },
         {{0.05, 0.3, 0.02}, {0.03, 0.15, 0.01}, {0.15, 0.6, 0.02}}},
    };

    for (std::size_t t = 0; t < 3; ++t) {
        for (const auto& c : cases) {
            Scene s;
            s.type = kTypes[t].type;
            c.change(&s);
            checkScene(std::string(kTypes[t].name) + ", " + c.name, s, c.bounds[t]);
        }
    }
}

// Bars, black or grey and noisy, or a thin border, don't change what is found in the picture: the marks near them aren't
// moved by their edges, and they make no mark
void
testBars()
{
    const Bounds bounds[] = {{0.05, 0.3, 0.1}, {0.1, 0.35, 0.1}, {0.1, 0.5, 0.1}}; // by type
    for (std::size_t t = 0; t < 3; ++t) {
        for (bool inverted : {false, true}) {
            Scene s;
            s.type = kTypes[t].type;
            s.width = 960;
            s.height = 540;
            s.spacing = 50.;
            s.inverted = inverted;
            const std::string name = std::string(kTypes[t].name) + (inverted ? ", inverted" : "");
            s.bars = {48, 65, 48, 65};
            checkScene(name + ", black bars", s, bounds[t]);
            s.bars = {0, 0, 0, 65};
            s.barValue = 0.5;
            s.barNoise = 0.02;
            checkScene(name + ", a noisy grey bar on one side", s, bounds[t]);
            s.barValue = s.barNoise = 0.;
            s.bars = {2, 2, 3, 4};
            s.view = kTilted; // so that there are marks at any distance of the border
            checkScene(name + ", thin border", s, bounds[t]);
        }
    }

    // but the uniform background of a chart isn't a bar
    Scene s;
    s.type = Type::eDots;
    s.width = 640;
    s.height = 360;
    s.lens = {0., 0., 0., 0.};
    s.spacing = 50.;
    s.columns = 11;
    s.rows = 7;
    s.inverted = true;
    s.noise = 0.;
    Picture picture = draw(s);
    for (float& v : picture.data) {
        v = (std::max)(v - 0.5f, 0.f); // the background and what is around the chart are black
    }
    const std::optional<Chart> chart = detect( picture.view(), optionsOf(s.type) );
    check(chart.has_value() && chart->points.size() == 10 * 6, "bars: a chart on a black background");
}

// With a chart that faces the camera, only the diagonals tell the asymmetric terms of an anamorphic lens
void
testAnamorphic()
{
    Scene s;
    s.lens = {-0.12, 0.02, 0.03, -0.02, 0.06, -0.04};
    const std::optional<Chart> chart = detect( draw(s).view(), optionsOf(s.type) );
    check(chart.has_value(), "anamorphic: a chart");
    if (!chart) {
        return;
    }
    const double with = solvedMapError(s, chart->lines);
    std::map<int, Polyline> rows, columns;
    for (const ChartPoint& p : chart->points) {
        rows[p.row].push_back(p.position);
        columns[p.column].push_back(p.position);
    }
    std::vector<Polyline> lines;
    for (const auto& all : {rows, columns}) {
        for (const auto& l : all) {
            lines.push_back(l.second);
        }
    }
    const double without = solvedMapError(s, lines);
    print("anamorphic: map error", with);
    print("anamorphic: map error without the diagonals", without);
    check(with < 0.03, "anamorphic: map error");
    check(without > 0.1, "anamorphic: the diagonals are needed");
}

// The lines are the rows, the columns and up to 8 diagonals each way, of 4 points or more, and a point that isn't found
// is only left out of them
void
testLines()
{
    Scene s;
    s.width = 960;
    s.height = 540;
    s.lens = {0., 0., 0., 0.};
    s.spacing = 60.;
    s.columns = 12;
    s.rows = 8;
    s.covers = {{{470., 260., 490., 280.}}}; // over the center, where there is a corner
    const std::optional<Chart> chart = detect( draw(s).view(), optionsOf(s.type) );
    check(chart.has_value() && chart->points.size() == 11 * 7 - 1, "lines: all the corners but one");
    if (!chart) {
        return;
    }
    check(chart->points.front().column == 0 && chart->points.front().row == 0 &&
          chart->points.back().column == 10 && chart->points.back().row == 6, "lines: the places");
    check(chart->points.back().position.x > chart->points.front().position.x &&
          chart->points.back().position.y > chart->points.front().position.y, "lines: columns to the right, rows upwards");
    check(chart->lines.size() == 7 + 11 + 2 * 8, "lines: 7 rows, 11 columns, 8 diagonals each way");
    check(chart->lines[0].size() == 11 && chart->lines[3].size() == 10, "lines: the missing corner");
    for (const Polyline& l : chart->lines) {
        check(l.size() >= 4, "lines: 4 points or more");
        // this lens keeps them straight, and they don't go back
        const OfxPointD d = {l.back().x - l.front().x, l.back().y - l.front().y};
        double last = -1.;
        for (const OfxPointD& p : l) {
            const OfxPointD e = {p.x - l.front().x, p.y - l.front().y};
            const double along = (e.x * d.x + e.y * d.y) / std::hypot(d.x, d.y);
            check(std::fabs(e.x * d.y - e.y * d.x) / std::hypot(d.x, d.y) < 0.2, "lines: straight");
            check(along > last, "lines: from one end to the other");
            last = along;
        }
    }
}

// Random lenses, views, sizes, blurs, noises, covers and surroundings, often harder than a usable shot. Few of the
// points may be found, but each must be at its place: a wrong one would bend the lines
void
testRandomScenes()
{
    for (const TypeName& t : kTypes) {
        std::size_t found = 0, expected = 0, points = 0, far = 0;
        int misplaced = 0;
        for (std::uint32_t seed = 0; seed < 25; ++seed) {
            std::mt19937 engine(seed);
            const auto random = [&engine](double a, double b) { return a + (b - a) * (engine() / 4294967296.); };
            Scene s;
            s.type = t.type;
            s.width = 960;
            s.height = 540;
            s.spacing = random(30., 80.);
            s.size = (t.type == Type::eDots) ? random(0.15, 0.35) : random(0.05, 0.12);
            s.lens = {random(-0.35, 0.1), 0.03, random(-0.06, 0.06), random(-0.06, 0.06)};
            const double angle = random(-OFXS_PI, OFXS_PI), scale = random(0.8, 1.2);
            s.view = {scale * std::cos(angle), -scale * std::sin(angle), random(-0.2, 0.2),
                      scale * std::sin(angle), scale * std::cos(angle), random(-0.1, 0.1),
                      random(-0.3, 0.3), random(-0.3, 0.3), 1.};
            if (seed % 2 == 0) {
                s.columns = 12;
                s.rows = 9;
                s.clutter = true;
            }
            s.inverted = (seed % 4 >= 2);
            s.dark = random(0.05, 0.3);
            s.light = random(0.5, 0.95);
            s.shade = random(0., 0.6);
            s.blur = random(0.4, 2.5);
            s.noise = random(0., 0.05);
            for (std::uint32_t k = 0; k < seed % 3; ++k) {
                const double x = random(0., 900.), y = random(0., 500.);
                s.covers.push_back({x, y, x + random(20., 300.), y + random(20., 200.)});
            }
            const std::vector<TruePoint> truth = truePoints(s);
            const std::optional<Chart> chart = detect( draw(s).view(), optionsOf(s.type) );
            if (!chart) {
                for (const TruePoint& p : truth) {
                    expected += p.expected;
                }
                continue;
            }
            const Comparison c = compare(*chart, truth);
            found += c.found;
            expected += c.expected;
            points += c.errors.size();
            misplaced += c.misplaced;
            far += static_cast<std::size_t>( c.errors.end() - std::upper_bound(c.errors.begin(), c.errors.end(), 2.) );
        }
        const std::string name = std::string("random scenes, ") + t.name;
        print( (name + ": points").c_str(), static_cast<double>(points) );
        print( (name + ": share of the true points").c_str(), static_cast<double>(found) / static_cast<double>(expected) );
        print( (name + ": points off by more than 2 px").c_str(), static_cast<double>(far) );
        check(misplaced == 0, name + ": each point is at its place");
        check(static_cast<double>(found) > 0.6 * static_cast<double>(expected), name + ": enough points");
        check(static_cast<double>(far) < 0.002 * static_cast<double>(points), name + ": few points are far");
    }
}

// Pictures without a chart
void
testNoChart()
{
    constexpr int w = 960, h = 540;
    std::array<std::array<double, 3>, 14> lines; // the direction of the normal, and the distance to the center
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const double n = static_cast<double>(i);
        lines[i] = { std::cos(2.4 * n), std::sin(2.4 * n), 250. * std::sin(7.1 * n) };
    }
    const struct
    {
        const char* name;
        std::function<double(double, double)> value;
        double noise;
    } cases[] = {
        {"uniform", [](double, double) { return 0.5; }, 0.},
        {"noise", [](double, double) { return 0.5; }, 0.1},
        {"gradient", [](double x, double y) { return x / w + y / h; }, 0.01},
        {"stripes", [](double x, double y) { return std::fmod(x + 0.3 * y, 60.) < 30. ? 0.1 : 0.9; }, 0.01},
        {"rings", [](double x, double y) { return 0.5 + 0.4 * std::sin(std::hypot(x - 300., y - 200.) / 8.); }, 0.01},
        {"patches", [](double x, double y) {
             Scene s;
             s.columns = s.rows = 1; // only what is around the chart
             s.clutter = true;
             return chartValue(s, {x / 40. + 1., y / 40.});
         }, 0.01},
        {"random lines", [&lines](double x, double y) {
             double v = 0.5;
             for (const auto& l : lines) {
                 v += ( (x - w / 2.) * l[0] + (y - h / 2.) * l[1] > l[2] ) ? 0.07 : -0.07;
             }
             return v;
         }, 0.01},
    };

    for (const auto& c : cases) {
        Picture picture = {w, h, std::vector<float>(static_cast<std::size_t>(w) * h)};
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                picture.data[static_cast<std::size_t>(y) * w + x] = static_cast<float>( c.value(x + 0.5, y + 0.5) );
            }
        }
        blurAndNoise(1., c.noise, &picture);
        for (const TypeName& t : kTypes) {
            for (double sensitivity : {0.5, 1.}) {
                Options o = optionsOf(t.type);
                o.sensitivity = sensitivity;
                check(!detect(picture.view(), o), std::string("no chart in ") + c.name + ": " + t.name);
            }
        }
    }
}

bool
sameChart(const std::optional<Chart>& a,
          const std::optional<Chart>& b)
{
    if (!a || !b || a->points.size() != b->points.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a->points.size(); ++i) {
        const ChartPoint& p = a->points[i];
        const ChartPoint& q = b->points[i];
        if (p.column != q.column || p.row != q.row || p.position.x != q.position.x || p.position.y != q.position.y) {
            return false;
        }
    }

    return true;
}

// Images with NaN, infinite or huge values, of any size and stride, and any options: no crash, and the chart is found
// where the image is good
void
testRobustness()
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    constexpr float infinity = std::numeric_limits<float>::infinity();
    for (const TypeName& t : kTypes) {
        const std::string name = t.name;
        Scene s;
        s.type = t.type;
        s.width = 640;
        s.height = 360;
        s.spacing = 40.;
        const Picture picture = draw(s);
        const std::optional<Chart> chart = detect( picture.view(), optionsOf(t.type) );
        check(sameChart( chart, detect( picture.view(), optionsOf(t.type) ) ), name + ": the same twice");

        // rows with a padding, and stored backwards
        Picture padded = {700, 360, std::vector<float>(700 * 360, nan)};
        Picture backwards = picture;
        for (int y = 0; y < 360; ++y) {
            std::copy_n(picture.data.begin() + y * 640, 640, padded.data.begin() + y * 700);
            std::copy_n(picture.data.begin() + y * 640, 640, backwards.data.begin() + (359 - y) * 640);
        }
        check(sameChart( chart, detect( {padded.data.data(), 640, 360, 700}, optionsOf(t.type) ) ), name + ": padded rows");
        check(sameChart( chart, detect( {backwards.data.data() + 359 * 640, 640, 360, -640}, optionsOf(t.type) ) ),
              name + ": rows stored backwards");

        Picture bad = picture;
        for (int y = 100; y < 130; ++y) {
            for (int x = 200; x < 260; ++x) {
                bad.data[static_cast<std::size_t>(y) * 640 + x] = (x % 3 == 0) ? nan : (x % 3 == 1) ? infinity : -infinity;
            }
        }
        const std::optional<Chart> around = detect( bad.view(), optionsOf(t.type) );
        check(around.has_value() && compare( *around, truePoints(s) ).misplaced == 0, name + ": around bad pixels");
        for (float v : {nan, infinity, std::numeric_limits<float>::max(), 0.f}) {
            std::fill(bad.data.begin(), bad.data.end(), v);
            check(!detect( bad.view(), optionsOf(t.type) ), name + ": nothing but bad pixels");
        }
        bad = picture;
        for (std::size_t i = 0; i < bad.data.size(); i += 997) {
            bad.data[i] = (i % 2 == 0) ? std::numeric_limits<float>::max() : std::numeric_limits<float>::lowest();
        }
        detect( bad.view(), optionsOf(t.type) ); // anything but a crash

        const std::pair<int, int> sizes[] = {{0, 0}, {1, 1}, {3, 200}, {200, 3}, {20, 20}};
        for (const auto& size : sizes) {
            check(!detect( {picture.data.data(), size.first, size.second, 640}, optionsOf(t.type) ), name + ": a tiny image");
        }

        // the spacing
        Options o = optionsOf(t.type);
        o.spacing = 30.;
        const std::optional<Chart> spaced = detect(picture.view(), o);
        check(spaced.has_value() && compare( *spaced, truePoints(s) ).misplaced == 0, name + ": with the spacing");
        for (double spacing : {400., 1e9, static_cast<double>(infinity)}) {
            o.spacing = spacing;
            check(!detect(picture.view(), o), name + ": a spacing that is too large");
        }
        o = optionsOf(t.type);
        for (double value : {-1., 0., 1., 2., static_cast<double>(nan)}) {
            o.sensitivity = value;
            o.spacing = (value > 0.) ? 0. : value;
            check(detect(picture.view(), o).has_value() || std::isnan(value), name + ": any sensitivity");
        }
    }
}
// A cancel is asked for in every step, and obeyed at once. Many dots that are linked but make no grid don't take long
void
testAborted()
{
    for (const TypeName& t : kTypes) {
        const std::string name = t.name;
        Scene s;
        s.type = t.type;
        s.width = 640;
        s.height = 360;
        s.spacing = 40.;
        const Picture picture = draw(s);
        int calls = 0;
        int last = std::numeric_limits<int>::max(); // the call that cancels
        const std::function<bool()> aborted = [&]() { return ++calls >= last; };
        const std::optional<Chart> chart = detect(picture.view(), optionsOf(t.type), aborted);
        check(sameChart( chart, detect( picture.view(), optionsOf(t.type) ) ), name + ": the same when not canceled");
        const int all = calls;
        check(all > 100, name + ": asks often");
        for (int part = 0; part <= 8; ++part) {
            last = 1 + part * (all - 1) / 8;
            calls = 0;
            check(!detect(picture.view(), optionsOf(t.type), aborted), name + ": canceled");
            check(calls == last, name + ": canceled at once");
        }
    }

    // dots 14 pixels apart, each moved by up to a quarter of that
    constexpr int w = 1920, h = 1080, step = 14;
    Picture picture = {w, h, std::vector<float>(static_cast<std::size_t>(w) * h)};
    std::mt19937 engine(1);
    for (int y = step / 2; y < h - step; y += step) {
        for (int x = step / 2; x < w - step; x += step) {
            const int cx = x + static_cast<int>(engine() % 8) - 3, cy = y + static_cast<int>(engine() % 8) - 3;
            for (int j = -3; j <= 3; ++j) {
                for (int i = -3; i <= 3; ++i) {
                    picture.data[static_cast<std::size_t>(cy + j) * w + cx + i] = (i * i + j * j < 12) ? 1.f : 0.f;
                }
            }
        }
    }
    int calls = 0;
    detect( picture.view(), optionsOf(Type::eDots), [&calls]() { ++calls; return false; } );
    print("irregular dots: questions", calls);
    check(calls < 6000, "irregular dots: the work stays in proportion to their number");
}
} // namespace

int
main(int argc,
     char** argv)
{
    gPrint = (argc > 1) && (std::strcmp(argv[1], "--print") == 0);
    testScenes();
    testBars();
    testAnamorphic();
    testLines();
    testRandomScenes();
    testNoChart();
    testRobustness();
    testAborted();

    return SxCheck::summary("functional_lensdistortion_chart");
}
