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

// functional_lensdistortion_edges: the edge detector of LensDistortion's analysis (Distortion/EdgeDetector.h), with no
// host, on images given by a formula.
//
// The positions expected on ideal edges come from geometry, or from the exact differences of a blurred step. The other
// numbers (points on a slanted edge, radii of a disk, errors in noise) come from the specification that the detector
// was written from, where they were measured on a published implementation of the same method; the bounds around them
// are those that it suggests. The counts on noise with linkCorners were measured by its authors on their own trial of
// the same rules, without this detector.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed. --print also shows the
// values measured, and --time only times two large images.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ofxsMacros.h"

#include "SxCheck.h"

#include "Distortion/EdgeDetector.h"

namespace {
using namespace EdgeDetector;
using SxCheck::check;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInfinity = std::numeric_limits<float>::infinity();
bool gPrint = false;

struct Image
{
    int width;
    int height;
    std::vector<float> pixels;

    float& at(int x,
              int y) { return pixels[static_cast<std::size_t>(y) * width + x]; }

    float at(int x,
             int y) const { return pixels[static_cast<std::size_t>(y) * width + x]; }

    ImageView view() const { return {pixels.data(), width, height, width}; }
};

// value(x, y) for each pixel
template <class Function>
Image
makeImage(int width,
          int height,
          Function value)
{
    Image image = {width, height, {}};

    image.pixels.reserve(static_cast<std::size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            image.pixels.push_back( static_cast<float>( value(x, y) ) );
        }
    }

    return image;
}

Image
verticalStep(int width,
             int height,
             int first) // the first bright column
{
    return makeImage(width, height, [=](int x, int) { return (x >= first) ? 100. : 0.; });
}

// 0 at -infinity, 1 at infinity
double
normalCdf(double t)
{
    return 0.5 * std::erfc( -t / std::sqrt(2.) );
}

// Uniform noise from -0.5 to 0.5, the same on all platforms
Image
noiseImage(int width,
           int height)
{
    std::uint32_t state = 1;

    return makeImage(width, height, [&](int, int) {
            state = (1103515245U * state + 12345U) & 0x7fffffffU;

            return state / 2147483648. - 0.5;
        });
}

template <class Function>
Image
mapped(const Image& image,
       Function f)
{
    return makeImage( image.width, image.height, [&](int x, int y) { return f( image.at(x, y) ); } );
}

// The curves, with pixel centers at integers as in the formulas of the images
std::vector<Curve>
detectAtIntegers(const Image& image,
                 const Options& options)
{
    std::vector<Curve> curves = detect(image.view(), options);
    for (Curve& c : curves) {
        for (Point& p : c.points) {
            p.x -= 0.5;
            p.y -= 0.5;
        }
    }

    return curves;
}

Options
makeOptions(double sigma,
            double low = 0.,
            double high = 0.)
{
    Options o;

    o.sigma = sigma;
    o.lowThreshold = low;
    o.highThreshold = high;

    return o;
}

std::size_t
countPoints(const std::vector<Curve>& curves)
{
    std::size_t n = 0;
    for (const Curve& c : curves) {
        n += c.points.size();
    }

    return n;
}

int
countClosed(const std::vector<Curve>& curves)
{
    return static_cast<int>( std::count_if(curves.begin(), curves.end(), [](const Curve& c) { return c.closed; }) );
}

bool
isClose(double a,
        double b,
        double tolerance)
{
    return std::abs(a - b) <= tolerance; // false for NaN
}

// The rows of the points, in increasing order, if they are all at this x; else empty
std::vector<int>
rowsAt(const std::vector<Curve>& curves,
       double x,
       double tolerance)
{
    std::vector<int> rows;
    for (const Curve& c : curves) {
        for (const Point& p : c.points) {
            if ( !isClose(p.x, x, tolerance) ) {
                return {};
            }
            rows.push_back( static_cast<int>( std::lround(p.y) ) );
        }
    }
    std::sort( rows.begin(), rows.end() );

    return rows;
}

using Ranges = std::vector<std::pair<int, int>>; // first and last

std::vector<int>
expand(const Ranges& ranges)
{
    std::vector<int> rows;
    for (const auto& r : ranges) {
        for (int y = r.first; y <= r.second; ++y) {
            rows.push_back(y);
        }
    }

    return rows;
}

// An edge halfway between two pixels, which have the same strength, gives exactly one point per row; thresholds are
// inclusive; the brighter side is on the left if y points up
void
testStep()
{
    const Image image = verticalStep(64, 48, 30);
    for (double sigma : {0., 1., 2.}) {
        const std::vector<Curve> curves = detectAtIntegers( image, makeOptions(sigma) );
        const std::string id = "step, sigma " + std::to_string(sigma);
        check(curves.size() == 1 && !curves[0].closed, id + ": one open curve");
        check(rowsAt(curves, 29.5, 1e-9) == expand({{2, 45}}), id + ": at 29.5 on every row");
        check(!curves.empty() && curves[0].points.front().y > curves[0].points.back().y, id + ": direction");
    }

    const Image dark = mapped(image, [](float v) { return 100. - v; });
    const std::vector<Curve> reversed = detectAtIntegers( dark, makeOptions(0.) );
    check(rowsAt(reversed, 29.5, 1e-9) == expand({{2, 45}}), "step, dark on the right: the same points");
    check(!reversed.empty() && reversed[0].points.front().y < reversed[0].points.back().y,
          "step, dark on the right: the other direction");

    const std::vector<Curve> horizontal =
        detectAtIntegers( makeImage(64, 48, [](int, int y) { return (y >= 20) ? 100. : 0.; }), makeOptions(0.) );
    bool same = (horizontal.size() == 1) && (horizontal[0].points.size() == 60);
    for (std::size_t i = 0; same && i < 60; ++i) {
        same = isClose(horizontal[0].points[i].x, 2. + i, 1e-9) && isClose(horizontal[0].points[i].y, 19.5, 1e-9);
    }
    check(same, "horizontal step: y = 19.5 from x = 2 to 61");

    check(detect( image.view(), makeOptions(0., 0., 100.) ).size() == 1, "high threshold equal to the strength");
    check(detect( image.view(), makeOptions(0., 100., 100.) ).size() == 1, "both thresholds equal to the strength");
    check(detect( image.view(), makeOptions(0., 0., 100.0001) ).empty(), "high threshold above the strength");
    check(detect( image.view(), makeOptions(0., 200., 100.) ).size() == 1, "a low threshold above the high one");
    check(detect( image.view(), makeOptions(0., -5., -5.) ).size() == 1, "negative thresholds");
    check(detect( image.view(), makeOptions(-1.) ).size() == 1, "negative sigma: no smoothing");
}

// The position is the top of the parabola through the exact differences of the blurred step
void
testSubpixel()
{
    for (double sigma : {0.5, 1., 2.}) {
        for (int i = 0; i <= 5; ++i) {
            const double gamma = 0.1 * i;
            const auto strength = [&](int j) {
                    return normalCdf( (j + 1 - gamma) / sigma ) - normalCdf( (j - 1 - gamma) / sigma );
                };
            const double a = strength(-1);
            const double b = strength(0);
            const double c = strength(1);
            const double expected = 30. + (a - c) / ( 2. * (a - 2. * b + c) );
            const Image image = makeImage(64, 48, [&](int x, int) {
                    return 255. * normalCdf( (x - 30 - gamma) / sigma );
                });
            const std::vector<Curve> curves = detectAtIntegers( image, makeOptions(0.) );
            check(curves.size() == 1 && rowsAt(curves, expected, 1e-5) == expand({{2, 45}}),
                  "blurred step, sigma " + std::to_string(sigma) + ", offset " + std::to_string(gamma));
        }
    }
}

// The errors are those of the method on a slanted edge, and don't oscillate at 45 degrees
void
testSlanted()
{
    const double kQuarterDiagonal = std::sqrt(2.) / 4.;
    const struct
    {
        double degrees, offset, sigma;
        std::size_t points;
        double largest, mean, rms;
    } cases[] = {
        {0., 0.25, 0.5, 92, 0.0260, -0.0260, 0.0260},
        {0., 0.25, 1., 92, 0.0313, -0.0313, 0.0313},
        {10., 0., 0.5, 92, 0.0393, 0.0002, 0.0281},
        {10., 0., 1., 92, 0.0324, 0.0002, 0.0231},
        {30., 0., 0.5, 92, 0.0541, -0.0003, 0.0386},
        {30., 0., 1., 92, 0.0252, -0.0001, 0.0180},
        {60., 0., 0.5, 92, 0.0541, -0.0003, 0.0386},
        {60., 0., 1., 92, 0.0252, -0.0001, 0.0180},
        {45., 0., 0.5, 91, 0., 0., 0.},
        {45., 0., 1., 91, 0., 0., 0.},
        {45., 0.25, 0.5, 91, 0.0278, -0.0278, 0.0278},
        {45., 0.25, 1., 91, 0.0133, -0.0133, 0.0133},
        {45., kQuarterDiagonal, 0.5, 93, 0., 0., 0.},
        {45., kQuarterDiagonal, 1., 97, 0., 0., 0.},
    };
    for (const auto& k : cases) {
        const double angle = k.degrees * OFXS_PI / 180.;
        const auto distance = [&](double x, double y) {
                return (x - 47.) * std::cos(angle) + (y - 47.) * std::sin(angle) - k.offset;
            };
        const Image image = makeImage(96, 96, [&](int x, int y) {
                return 255. * normalCdf(distance(x, y) / k.sigma);
            });
        const std::vector<Curve> curves = detectAtIntegers( image, makeOptions(0.) );
        const std::string id = "slanted edge, " + std::to_string(k.degrees) + " degrees, offset " +
            std::to_string(k.offset) + ", sigma " + std::to_string(k.sigma);
        check(curves.size() == 1 && !curves[0].closed, id + ": one open curve");
        double largest = 0.;
        double sum = 0.;
        double squares = 0.;
        const std::size_t count = countPoints(curves);
        for (const Curve& c : curves) {
            for (const Point& p : c.points) {
                const double d = distance(p.x, p.y);
                largest = (std::max)( largest, std::abs(d) );
                sum += d;
                squares += d * d;
            }
        }
        const double mean = sum / count;
        const double rms = std::sqrt(squares / count);
        if (gPrint) {
            std::printf("%s: %d points, error at most %.4f, mean %.4f, RMS %.4f\n", id.c_str(),
                        static_cast<int>(count), largest, mean, rms);
        }
        // at 45 degrees, the points at the ends depend on ties
        const std::size_t tolerance = (k.degrees == 45.) ? 6 : 0;
        check(count + tolerance >= k.points && count <= k.points + tolerance, id + ": points");
        check(isClose(largest, k.largest, 1e-4) && isClose(mean, k.mean, 1e-4) && isClose(rms, k.rms, 1e-4),
              id + ": errors");
    }
}

// A disk is one closed curve around it, a little inside when smoothed
void
testDisk()
{
    const double kX = 40.3;
    const double kY = 39.6;
    const struct
    {
        double radius, sigma, expected;
        std::size_t points;
    } cases[] = {
        {20., 0., 19.988, 113}, {20., 1., 19.962, 113}, {20., 2., 19.887, 112},
        {8., 0., 7.969, 45}, {8., 1., 7.904, 44}, {8., 2., 7.723, 44},
        {4., 0., 3.941, 22}, {4., 1., 3.815, 21}, {4., 2., 3.600, 20},
    };
    for (const auto& k : cases) {
        const Image image = makeImage(81, 81, [&](int x, int y) {
                int inside = 0;
                for (int j = 0; j < 8; ++j) {
                    for (int i = 0; i < 8; ++i) {
                        const double dx = x + (2 * i + 1) / 16. - 0.5 - kX;
                        const double dy = y + (2 * j + 1) / 16. - 0.5 - kY;
                        inside += (dx * dx + dy * dy < k.radius * k.radius);
                    }
                }

                return 200. * inside / 64.;
            });
        const std::vector<Curve> curves = detectAtIntegers( image, makeOptions(k.sigma, 5., 15.) );
        const std::string id = "disk of radius " + std::to_string(k.radius) + ", sigma " + std::to_string(k.sigma);
        check(curves.size() == 1 && curves[0].closed, id + ": one closed curve");
        // the centroid of the polygon, and the mean distance to the center
        double area = 0.;
        double cx = 0.;
        double cy = 0.;
        double radius = 0.;
        const std::size_t count = countPoints(curves);
        for (const Curve& c : curves) {
            for (std::size_t i = 0; i < c.points.size(); ++i) {
                const Point p = {c.points[i].x - kX, c.points[i].y - kY};
                const Point& following = c.points[(i + 1) % c.points.size()];
                const Point q = {following.x - kX, following.y - kY};
                const double cross = p.x * q.y - p.y * q.x;
                area += cross / 2.;
                cx += (p.x + q.x) * cross / 6.;
                cy += (p.y + q.y) * cross / 6.;
                radius += std::hypot(p.x, p.y) / count;
            }
        }
        cx /= area;
        cy /= area;
        if (gPrint) {
            std::printf("%s: %d points, mean radius %.4f, center off by (%.4f, %.4f)\n", id.c_str(),
                        static_cast<int>(count), radius, cx, cy);
        }
        check(area > 0., id + ": counterclockwise if y points up, the disk being brighter");
        check(count == k.points, id + ": points");
        check(isClose(radius, k.expected, 0.001), id + ": radius");
        check(isClose(cx, 0., 0.01) && isClose(cy, 0., 0.01), id + ": center");
    }
}

// Whether a curve goes through a point, to 0.001
bool
goesThrough(const std::vector<Curve>& curves,
            const Point& expected)
{
    for (const Curve& c : curves) {
        for (const Point& p : c.points) {
            if ( isClose(p.x, expected.x, 1e-3) && isClose(p.y, expected.y, 1e-3) ) {
                return true;
            }
        }
    }

    return false;
}

void
testCorner()
{
    const Image image = makeImage(64, 48, [](int x, int y) { return (x >= 30 && y >= 20) ? 100. : 0.; });
    const std::vector<Curve> sharp = detectAtIntegers( image, makeOptions(0.) );
    check(sharp.size() == 1 && sharp[0].points.size() == 57, "corner: one curve of 57 points");
    check(goesThrough(sharp, {29.5, 21.}) && goesThrough(sharp, {30., 20.}) && goesThrough(sharp, {31., 19.5}),
          "corner: its points");
    const std::vector<Curve> smooth = detectAtIntegers( image, makeOptions(1.) );
    check(smooth.size() == 1 && smooth[0].points.size() == 56, "corner, sigma 1: one curve of 56 points");
    check(goesThrough(smooth, {29.603, 21.}) && goesThrough(smooth, {31., 19.603}), "corner, sigma 1: its points");
    check(detect( image.view(), makeOptions(2.) ).size() == 1, "corner, sigma 2: one curve");
}

// The two sides of a line are found apart, too far from each other if it is thin
void
testThinLines()
{
    const struct
    {
        int width;
        double sigma;
        double distance; // from the axis to each side
    } cases[] = {{1, 0., 1.}, {1, 1., 1.2626}, {1, 2., 2.1548}, {3, 0., 1.5}, {3, 1., 1.6366}, {3, 2., 2.3069}};
    for (const auto& k : cases) {
        const Image image = makeImage(64, 48, [&](int x, int) { return (x >= 30 && x < 30 + k.width) ? 100. : 0.; });
        const std::vector<Curve> curves = detectAtIntegers( image, makeOptions(k.sigma) );
        const std::string id = "line of width " + std::to_string(k.width) + ", sigma " + std::to_string(k.sigma);
        check(curves.size() == 2, id + ": two curves");
        if (curves.size() != 2) {
            continue;
        }
        const double axis = 29.5 + k.width / 2.;
        const int left = (curves[0].points[0].x < axis) ? 0 : 1;
        check(rowsAt({curves[left]}, axis - k.distance, 1e-4) == expand({{2, 45}}), id + ": left side");
        check(rowsAt({curves[1 - left]}, axis + k.distance, 1e-4) == expand({{2, 45}}), id + ": right side");
        check( ( curves[0].points[0].y < curves[0].points[1].y ) != ( curves[1].points[0].y < curves[1].points[1].y ),
               id + ": opposite directions" );
    }
}

// The gradients around a single bright pixel are perpendicular from a point to the next: a curve with linkCorners only
void
testSinglePixel()
{
    const Image image = makeImage(9, 9, [](int x, int y) { return (x == 4 && y == 4) ? 100. : 0.; });
    for (double sigma : {0., 1.}) {
        Options options = makeOptions(sigma);
        check(detect(image.view(), options).empty(), "single pixel: no curve");
        options.linkCorners = true;
        const std::vector<Curve> curves = detectAtIntegers(image, options);
        const double r = (sigma == 0.) ? 1. : 1.26255;
        check(curves.size() == 1 && curves[0].closed && curves[0].points.size() == 4,
              "single pixel, corners linked: a closed curve");
        check(goesThrough(curves, {4. + r, 4.}) && goesThrough(curves, {4., 4. + r}) &&
              goesThrough(curves, {4. - r, 4.}) && goesThrough(curves, {4., 4. - r}),
              "single pixel, corners linked: its points");
    }
}

// An edge of varying contrast is cut below the low threshold, and its parts are kept if they reach the high one
void
testThresholds()
{
    const Image image = makeImage(64, 48, [](int x, int y) { return (x >= 30) ? (10. + std::abs(y - 24)) : 0.; });
    const struct
    {
        double low, high;
        Ranges rows;
    } cases[] = {
        {20., 30., {{2, 14}, {34, 45}}}, {20., 31.5, {{2, 14}}}, {20., 40., {}},
        {15., 30., {{2, 19}, {29, 45}}}, {12., 12., {{2, 22}, {26, 45}}}, {5., 30., {{2, 45}}},
    };
    for (const auto& k : cases) {
        const std::vector<Curve> curves = detectAtIntegers( image, makeOptions(0., k.low, k.high) );
        check(curves.size() == k.rows.size() && rowsAt(curves, 29.5, 0.021) == expand(k.rows),
              "thresholds " + std::to_string(k.low) + ", " + std::to_string(k.high));
    }

    // a closed curve cut once is an open one
    const Image disk = makeImage(48, 48, [](int x, int y) {
            return ( std::hypot(x - 24., y - 24.) < 12. ) ? ( (x > 28) ? 50. : 100. ) : 0.;
        });
    const std::vector<Curve> whole = detect( disk.view(), makeOptions(1., 0., 50.) );
    const std::vector<Curve> cut = detect( disk.view(), makeOptions(1., 40., 50.) );
    check(whole.size() == 1 && whole[0].closed, "disk: closed");
    check(cut.size() == 1 && !cut[0].closed && countPoints(cut) < countPoints(whole), "disk with a weak side: open");
}

// A linear ramp has the same strength everywhere: the point is in the middle
void
testPlateau()
{
    for (int last : {30, 31}) { // an odd and an even number of pixels
        const Image image = makeImage(64, 48, [&](int x, int) { return 10. * (std::min)( (std::max)(x, 20), last ); });
        for (double sigma : {0., 1.}) {
            check(rowsAt(detectAtIntegers( image, makeOptions(sigma) ), (20 + last) / 2., 1e-6) == expand({{2, 45}}),
                  "ramp to " + std::to_string(last) + ", sigma " + std::to_string(sigma) + ": in the middle");
        }
    }
    // a slope that gets steeper has no edge where it does
    const Image bend = makeImage(64, 48, [](int x, int) { return (std::max)(x, 20) + 2. * (std::max)(x, 40); });
    check(detect( bend.view(), makeOptions(0.) ).empty(), "a slope that gets steeper has no edge");
}

// Curves as sets that can be compared: each as its sorted segments, to 1e-6 pixel, whatever their direction and order
using Segment = std::pair<std::pair<long, long>, std::pair<long, long>>;

template <class Function>
std::vector<Segment>
segmentsOf(const std::vector<Curve>& curves,
           Function place) // where each point was in the original image
{
    const auto rounded = [&](const Point& p) {
            const Point q = place(p);

            return std::make_pair( std::lround(q.x * 1e6), std::lround(q.y * 1e6) );
        };
    std::vector<Segment> segments;
    for (const Curve& c : curves) {
        for (std::size_t i = c.closed ? 0 : 1; i < c.points.size(); ++i) {
            const auto a = rounded(c.points[(i == 0) ? (c.points.size() - 1) : (i - 1)]);
            const auto b = rounded(c.points[i]);
            segments.push_back( (a < b) ? Segment(a, b) : Segment(b, a) );
        }
    }
    std::sort( segments.begin(), segments.end() );

    return segments;
}

// The number of segments of a and b that are only in one of them, with a tolerance of 2e-6
std::size_t
countDifferences(const std::vector<Segment>& a,
                 const std::vector<Segment>& b)
{
    const auto isNear = [](const std::pair<long, long>& p, const std::pair<long, long>& q) {
            return std::labs(p.first - q.first) <= 2 && std::labs(p.second - q.second) <= 2;
        };
    const auto missing = [&](const std::vector<Segment>& from, const std::vector<Segment>& in) {
            std::size_t n = 0;
            for (const Segment& s : from) {
                const Segment lowest = {{s.first.first - 2, std::numeric_limits<long>::min()}, {0, 0}};
                bool found = false;
                for (auto i = std::lower_bound(in.begin(), in.end(), lowest);
                     !found && i != in.end() && i->first.first <= s.first.first + 2; ++i) {
                    // two ends in the same column may be in either order
                    found = ( isNear(i->first, s.first) && isNear(i->second, s.second) ) ||
                            ( isNear(i->first, s.second) && isNear(i->second, s.first) );
                }
                n += !found;
            }

            return n;
        };

    return missing(a, b) + missing(b, a);
}

// On noise, the curves are the same whatever the orientation, the sign, the offset and the scale of the image
void
testSymmetries()
{
    const int kSize = 128;
    const Image noise = noiseImage(kSize, kSize);
    check(isClose(noise.at(0, 0), 0.01387008, 1e-7) && isClose(noise.at(127, 127), 0.25164032, 1e-7),
          "noise: the generator");
    const Image image = mapped(noise, [](float v) { return 100. * v; });
    const auto same = [](const Point& p) { return p; };
    const struct
    {
        const char* name;
        Image image;
        Point (* place)(const Point&);
    } cases[] = {
        {"transposed", makeImage(kSize, kSize, [&](int x, int y) { return image.at(y, x); }),
         [](const Point& p) { return Point{p.y, p.x}; }},
        {"mirrored in x", makeImage(kSize, kSize, [&](int x, int y) { return image.at(kSize - 1 - x, y); }),
         [](const Point& p) { return Point{kSize - p.x, p.y}; }},
        {"mirrored in y", makeImage(kSize, kSize, [&](int x, int y) { return image.at(x, kSize - 1 - y); }),
         [](const Point& p) { return Point{p.x, kSize - p.y}; }},
        {"a quarter turn", makeImage(kSize, kSize, [&](int x, int y) { return image.at(y, kSize - 1 - x); }),
         [](const Point& p) { return Point{p.y, kSize - p.x}; }},
        {"negated", mapped(image, [](float v) { return -v; }), same},
        {"divided by 256", mapped(image, [](float v) { return v / 256.; }), same},
    };
    const struct Counts
    {
        std::size_t curves;
        int closed;
        std::size_t points;
    } kCounts[] = {{812, 64, 5039}, {456, 39, 4989}, {309, 5, 3329}}; // for a sigma of 0, 1 and 2
    for (double sigma : {0., 1., 2.}) {
        for (bool linkCorners : {false, true}) {
            Options options = makeOptions(sigma);
            options.linkCorners = linkCorners;
            const std::vector<Curve> curves = detect(image.view(), options);
            const std::vector<Segment> reference = segmentsOf(curves, same);
            if (gPrint) {
                std::printf( "noise, sigma %g%s: %d curves, %d closed, %d points\n", sigma,
                             linkCorners ? ", corners linked" : "", static_cast<int>( curves.size() ),
                             countClosed(curves), static_cast<int>( countPoints(curves) ) );
            }
            if (linkCorners) {
                const Counts& expected = kCounts[static_cast<int>(sigma)];
                check(curves.size() == expected.curves && countClosed(curves) == expected.closed &&
                      countPoints(curves) == expected.points, "noise, sigma " + std::to_string(sigma) + ": counts");
            }
            for (const auto& k : cases) {
                const std::string id = std::string("noise, sigma ") + std::to_string(sigma) + ", " + k.name;
                const std::vector<Segment> segments = segmentsOf(detect(k.image.view(), options), k.place);
                const std::size_t n = countDifferences(segments, reference);
                check(!reference.empty() && n == 0, id + ": " + std::to_string(n) + " links differ");
            }
        }
    }
    // the float image has fewer digits left with an offset, so only the rounding of the pixels moves the points
    const std::vector<Curve> offset =
        detect( mapped(image, [](float v) { return v + 1024.; }).view(), makeOptions(1.) );
    const std::vector<Curve> curves = detect( image.view(), makeOptions(1.) );
    check(offset.size() == curves.size() && countPoints(offset) == countPoints(curves),
          "noise plus 1024: the same curves");

    // the rows stored from the last to the first, and in a wider buffer
    const Image wide = makeImage(kSize + 5, kSize, [&](int x, int y) {
            return (x < kSize) ? image.at(x, kSize - 1 - y) : kNaN;
        });
    const ImageView view = {&wide.pixels[wide.width * (kSize - 1)], kSize, kSize, -wide.width};
    check(segmentsOf(detect( view, makeOptions(1.) ), same) == segmentsOf(curves, same), "negative row stride");

    // noise alone doesn't reach these thresholds
    check(detect( image.view(), makeOptions(1., 20., 40.) ).empty(), "noise below the threshold, sigma 1");
    check(detect( image.view(), makeOptions(2., 10., 20.) ).empty(), "noise below the threshold, sigma 2");
}

// Part of an image gives the same edge points as the whole, away from its borders
void
testCrop()
{
    const Image image = noiseImage(128, 128);
    const ImageView part = {&image.pixels[40 * 128 + 30], 60, 50, 128};
    const double kBorder = 4. + 3.; // the reach of the kernel, and the margin
    std::vector<Point> inPart;
    std::vector<Point> inWhole;
    const auto collect = [&](const std::vector<Curve>& curves, double x0, double y0, std::vector<Point>* points) {
            for (const Curve& c : curves) {
                for (const Point& p : c.points) {
                    const Point q = {p.x - x0, p.y - y0};
                    if (q.x > kBorder && q.x < 60. - kBorder && q.y > kBorder && q.y < 50. - kBorder) {
                        points->push_back(q);
                    }
                }
            }
            std::sort(points->begin(), points->end(), [](const Point& a, const Point& b) {
                return std::make_pair( std::lround(a.x * 1e6), a.y ) < std::make_pair( std::lround(b.x * 1e6), b.y );
            });
        };
    collect(detect( part, makeOptions(1.) ), 0., 0., &inPart);
    collect(detect( image.view(), makeOptions(1.) ), 30., 40., &inWhole);
    bool same = ( inPart.size() == inWhole.size() ) && !inPart.empty();
    for (std::size_t i = 0; same && i < inPart.size(); ++i) {
        same = isClose(inPart[i].x, inWhole[i].x, 1e-6) && isClose(inPart[i].y, inWhole[i].y, 1e-6);
    }
    check(same, "a part of the image: the same points");
}

// An edge in noise stays one curve, within the errors that the noise gives
void
testStepInNoise()
{
    const Image noise = noiseImage(128, 128);
    const struct
    {
        double amplitude, sigma, rms, largest;
    } cases[] = {{20., 1., 0.047, 0.109}, {20., 2., 0.041, 0.115}, {50., 1., 0.116, 0.279}, {50., 2., 0.102, 0.272}};
    for (const auto& k : cases) {
        const Image image = makeImage(128, 128, [&](int x, int y) {
                return ( (x >= 64) ? 100. : 0. ) + k.amplitude * noise.at(x, y);
            });
        const std::vector<Curve> curves = detectAtIntegers( image, makeOptions(k.sigma, 15., 30.) );
        const std::string id = "step in noise of " + std::to_string(k.amplitude) + ", sigma " + std::to_string(k.sigma);
        check(curves.size() == 1 && rowsAt(curves, 63.5, 1.) == expand({{2, 125}}), id + ": one curve");
        double squares = 0.;
        double largest = 0.;
        for (const Curve& c : curves) {
            for (const Point& p : c.points) {
                squares += (p.x - 63.5) * (p.x - 63.5);
                largest = (std::max)( largest, std::abs(p.x - 63.5) );
            }
        }
        const double rms = std::sqrt( squares / countPoints(curves) );
        if (gPrint) {
            std::printf("%s: RMS %.4f, largest %.4f\n", id.c_str(), rms, largest);
        }
        check(isClose(rms, k.rms, 6e-4) && isClose(largest, k.largest, 6e-4), id + ": errors");
    }
}

void
testNoEdge()
{
    for (double sigma : {0., 1., 1.3}) {
        const Options options = makeOptions(sigma);
        check(detect(makeImage(40, 30, [](int, int) { return 0.1; }).view(), options).empty(), "constant: no curve");
        check(detect(makeImage(40, 30, [](int, int) { return kNaN; }).view(), options).empty(), "all NaN: no curve");
        check(detect(makeImage(40, 30, [](int, int) { return kInfinity; }).view(), options).empty(),
              "all infinite: no curve");
        const std::pair<int, int> sizes[] = {{0, 0}, {1, 1}, {1, 20}, {20, 1}, {4, 4}, {4, 5}, {5, 5}, {50, 3}};
        for (const auto& size : sizes) {
            check(detect(verticalStep(size.first, size.second, size.first / 2).view(), options).empty(),
                  "size " + std::to_string(size.first) + "x" + std::to_string(size.second) + ": no curve");
        }
        // smoothing a constant part leaves rounding errors there, which are not edges
        const Image two = makeImage(64, 48, [](int x, int) { return (x < 10) ? 0.1 : 0.7; });
        const std::vector<Curve> curves = detectAtIntegers(two, options);
        check(curves.size() == 1 && rowsAt(curves, 9.5, 1e-6).size() == 44, "two constant parts: one curve");
    }
    const Image narrow = makeImage(7, 50, [](int, int y) { return (y >= 25) ? 1. : 0.; });
    check(detect( narrow.view(), makeOptions(5.) ).size() == 1, "a kernel wider than the image");
}

// Edges need two more pixels on both sides
void
testBorders()
{
    for (int b : {1, 2, 3, 61, 62, 63}) {
        const std::vector<Curve> curves = detectAtIntegers( verticalStep(64, 48, b), makeOptions(0.) );
        const std::string id = "step at column " + std::to_string(b);
        if (b < 3 || b > 61) {
            check(curves.empty(), id + ": too close to the border");
        } else {
            check(rowsAt(curves, b - 0.5, 1e-9) == expand({{2, 45}}), id + ": found");
        }
    }
}

// A NaN or infinite pixel cuts the edges near it, and changes nothing else
void
testNotFinite()
{
    for (float value : {kNaN, kInfinity, -kInfinity}) {
        for (int x : {5, 14, 16}) {
            for (double sigma : {0., 1.}) {
                Image image = verticalStep(32, 32, 16);
                image.at(x, 10) = value;
                Ranges expected = {{2, 29}};
                if (x != 5) {
                    expected = (sigma == 0.) ? Ranges{{2, 8}, {12, 29}} : Ranges{{2, 4}, {16, 29}};
                }
                for (bool linkCorners : {false, true}) {
                    Options options = makeOptions(sigma);
                    options.linkCorners = linkCorners;
                    check(rowsAt(detectAtIntegers(image, options), 15.5, 1e-6) == expand(expected),
                          "pixel (" + std::to_string(x) + ", 10) at " + std::to_string(value) + ", sigma " +
                          std::to_string(sigma));
                }
            }
        }
    }
}

// The thresholds are the only absolute numbers: any scale of the image gives the same edges
void
testScale()
{
    for (double scale : {1e-40, 1e-14, 1e30}) {
        const Image image = makeImage(64, 48, [=](int x, int) { return (x >= 30) ? scale : 0.; });
        check(rowsAt(detectAtIntegers( image, makeOptions(1.) ), 29.5, 1e-6) == expand({{2, 45}}),
              "step times 10 to the " + std::to_string( std::log10(scale) ) );
    }
}

void
testNearestOnNormal()
{
    // a dark to bright edge of slope 1/4, and a bright to dark one 4 pixels away along its normal: the sides of a bar
    const double kX = 40.;
    const auto edge = [&](double y) { return kX + 0.25 * (y - 24.); };
    const Image image = makeImage(96, 48, [&](int x, int y) {
            const double d = (x + 0.5 - edge(y + 0.5)) * std::cos( std::atan(0.25) );

            return 100. * normalCdf(d / 0.5) - 100. * normalCdf( (d - 4.) / 0.5 );
        });
    const std::vector<Curve> curves = detect( image.view(), makeOptions(1., 5., 20.) );
    check(curves.size() == 2, "snap: two edges");
    const double kWidth = 4. * std::sqrt(1. + 0.25 * 0.25); // of the bar, along x
    for (int y = 8; y < 40; y += 4) {
        const Point clicked = {edge(y + 0.3) + 1.2, y + 0.3};
        const auto places = nearestOnNormal(curves, clicked, {10., 0.}, 4.);
        check(places[0] && isClose(places[0]->x, edge(clicked.y), 0.08) && places[0]->y == clicked.y, "snap: the side that is bright on the right");
        check(places[1] && isClose(places[1]->x, edge(clicked.y) + kWidth, 0.08) && places[1]->y == clicked.y, "snap: the side that is bright on the left");
        const auto turned = nearestOnNormal(curves, clicked, {-10., 0.}, 4.);
        check(turned[0] && turned[1] && turned[0]->x == places[1]->x && turned[1]->x == places[0]->x, "snap: the opposite normal exchanges them");
        // along the normal of the edge
        const auto across = nearestOnNormal(curves, clicked, {4., -1.}, 4.);
        check(across[0] && isClose(across[0]->x, edge(across[0]->y), 0.08) && isClose( (across[0]->x - clicked.x) + 4. * (across[0]->y - clicked.y), 0., 1e-9 ),
              "snap: on the edge, along its normal");
        const auto within = nearestOnNormal(curves, clicked, {1., 0.}, 2.);
        check(within[0] && !within[1], "snap: the other edge is too far");
        const auto follows = nearestOnNormal(curves, clicked, {0., 1.}, 50.);
        check(!follows[0] && !follows[1], "snap: not to an edge across the line");
    }
    const auto isNone = [](const std::array<std::optional<Point>, 2>& places) { return !places[0] && !places[1]; };
    check(isNone( nearestOnNormal(curves, {40., 24.}, {0., 0.}, 6.) ), "snap: no normal");
    check(isNone( nearestOnNormal(curves, {40., 24.}, {kNaN, 1.}, 6.) ), "snap: NaN normal");
    check(isNone( nearestOnNormal(curves, {kNaN, 24.}, {1., 0.}, 6.) ), "snap: NaN point");
    check(isNone( nearestOnNormal({}, {40., 24.}, {1., 0.}, 6.) ), "snap: no curve");
    // the nearest of two edges with the same bright side, and the segment that closes a curve
    const std::vector<Curve> two = { {{{3., -1.}, {3., 1.}}, false}, {{{-2., -1.}, {-2., 1.}}, false} };
    const auto nearest = nearestOnNormal(two, {0., 0.}, {1., 0.}, 5.);
    check(!nearest[0] && nearest[1] && isClose(nearest[1]->x, -2., 1e-12), "snap: the nearest one");
    const std::vector<Curve> square = { {{{0., 0.}, {0., 1.}, {1., 1.}, {1., 0.}}, true} };
    const auto closing = nearestOnNormal(square, {0.5, -0.25}, {0., 2.}, 0.5);
    check(!closing[0] && closing[1] && isClose(closing[1]->y, 0., 1e-12), "snap: the segment that closes a curve");
}

void
printTimes()
{
    const std::pair<int, int> sizes[] = {{1920, 1080}, {4096, 2160}};
    for (const auto& size : sizes) {
        const Image waves = makeImage(size.first, size.second, [](int x, int y) {
                return 255. * std::sin(x / 9.) + 100. * std::cos(y / 7.);
            });
        const Image noise = mapped(noiseImage(size.first, size.second), [](float v) { return 100. * v; });
        for (const auto& image : {std::make_pair("waves", &waves), std::make_pair("noise", &noise)}) {
            for (double sigma : {0., 1., 2.}) {
                const auto start = std::chrono::steady_clock::now();
                const std::vector<Curve> curves = detect( image.second->view(), makeOptions(sigma, 5., 15.) );
                const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
                std::printf( "%dx%d %s, sigma %g: %.0f ms, %d curves, %d points\n", size.first, size.second,
                             image.first, sigma, elapsed.count(), static_cast<int>( curves.size() ),
                             static_cast<int>( countPoints(curves) ) );
            }
        }
    }
}
} // namespace

int
main(int argc,
     char** argv)
{
    if ( (argc > 1) && (std::strcmp(argv[1], "--time") == 0) ) {
        printTimes();

        return 0;
    }
    gPrint = (argc > 1) && (std::strcmp(argv[1], "--print") == 0);
    testStep();
    testSubpixel();
    testSlanted();
    testDisk();
    testCorner();
    testThinLines();
    testSinglePixel();
    testThresholds();
    testPlateau();
    testSymmetries();
    testCrop();
    testStepInNoise();
    testNoEdge();
    testBorders();
    testNotFinite();
    testScale();
    testNearestOnNormal();

    return SxCheck::summary("functional_lensdistortion_edges");
}
