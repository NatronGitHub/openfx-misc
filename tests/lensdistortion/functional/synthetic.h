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

// Lines distorted by a known lens, with or without noise, and the distance between two corrections: for the tests of
// LensDistortion's analysis.

#ifndef openfx_misc_tests_lensdistortion_synthetic_h
#define openfx_misc_tests_lensdistortion_synthetic_h

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include "ofxCore.h" // OfxPointD, OfxRectD
#include "ofxsMacros.h"

#include "SxCheck.h"

#include "Distortion/DistortionModel.h"
#include "Distortion/LensSolve.h"

namespace Synthetic {
using LensSolve::Polyline;
using OFX::DistortionModel;
using SxCheck::check;
typedef std::vector<double> Values;

inline bool gPrint = false;

inline void
print(const char* what,
      double value)
{
    if (gPrint) {
        std::printf("%-60s %.6g\n", what, value);
    }
}

inline OfxPointD
centerOf(const OfxRectD& format)
{
    return {(format.x1 + format.x2) / 2., (format.y1 + format.y2) / 2.};
}

inline OfxPointD
undistorted(const DistortionModel& model,
            const OfxPointD& d)
{
    OfxPointD u = {0., 0.};

    check(model.undistortConverged(d.x, d.y, &u.x, &u.y), "the test's model undistorts");

    return u;
}

// The inverse of undistort. If the model doesn't give it in closed form, by Newton's method down to the rounding, as
// distort() stops at about 1e-4 pixel; along the segment from the center of the image, where a fisheye would otherwise
// start too far from the solution
inline OfxPointD
distorted(const DistortionModel& model,
          const OfxPointD& center,
          const OfxPointD& u)
{
    OfxPointD d = center;

    if ( !model.distortIsNumerical() ) {
        model.distort(u.x, u.y, &d.x, &d.y);

        return d;
    }
    constexpr double h = 0.01;
    constexpr int steps = 10;
    for (int i = 1; i <= 2 * steps; ++i) {
        const double t = (std::min)( 1., static_cast<double>(i) / steps );
        const OfxPointD f = undistorted(model, d);
        const OfxPointD fx = undistorted(model, {d.x + h, d.y});
        const OfxPointD fy = undistorted(model, {d.x, d.y + h});
        const double a = (fx.x - f.x) / h, b = (fy.x - f.x) / h, c = (fx.y - f.y) / h, e = (fy.y - f.y) / h;
        const double x = center.x + t * (u.x - center.x) - f.x;
        const double y = center.y + t * (u.y - center.y) - f.y;
        const double det = a * e - b * c;
        d.x += (e * x - b * y) / det;
        d.y += (a * y - c * x) / det;
    }
    const OfxPointD f = undistorted(model, d);
    check(std::hypot(f.x - u.x, f.y - u.y) < 1e-6, "the test's lines are exact");

    return d;
}

// Portable normal deviates (std::normal_distribution differs between libraries): Box-Muller on the Mersenne Twister
class Noise
{
public:
    explicit Noise(std::uint32_t seed) : _engine(seed) {}

    double operator()(double sigma)
    {
        const double a = (_engine() + 0.5) / 4294967296.;
        const double b = (_engine() + 0.5) / 4294967296.;

        return sigma * std::sqrt( -2. * std::log(a) ) * std::cos(2. * OFXS_PI * b);
    }

private:
    std::mt19937 _engine;
};

// A straight segment, in undistorted coordinates from the center of the image: the unit is half its width along x, and
// half its height times 16/9 along y, so that in HD it is the half-width for both
struct Segment
{
    double x0, y0, x1, y1;
};

// The segment, distorted
inline Polyline
lineOf(const Segment& s,
       const DistortionModel& truth,
       const OfxRectD& format,
       int points)
{
    const OfxPointD c = centerOf(format);
    const double sx = (format.x2 - format.x1) / 2.;
    const double sy = (format.y2 - format.y1) / 2. * 16. / 9.;
    Polyline line;

    for (int i = 0; i < points; ++i) {
        const double t = static_cast<double>(i) / (points - 1);
        const OfxPointD u = {c.x + sx * ( s.x0 + t * (s.x1 - s.x0) ), c.y + sy * ( s.y0 + t * (s.y1 - s.y0) )};
        line.push_back( distorted(truth, c, u) );
    }

    return line;
}

inline std::vector<Polyline>
linesOf(const std::vector<Segment>& segments,
        const DistortionModel& truth,
        const OfxRectD& format,
        int points)
{
    std::vector<Polyline> lines;

    for (const Segment& s : segments) {
        lines.push_back( lineOf(s, truth, format, points) );
    }

    return lines;
}

inline void
addNoise(double sigma,
         std::uint32_t seed,
         std::vector<Polyline>* lines)
{
    Noise noise(seed);

    for (Polyline& line : *lines) {
        for (OfxPointD& p : line) {
            p.x += noise(sigma);
            p.y += noise(sigma);
        }
    }
}

inline Segment
horizontal(double y)
{
    return {-0.92, y, 0.92, y};
}

inline Segment
vertical(double x)
{
    return {x, -0.5, x, 0.5};
}

// Horizontal and vertical lines in turn, the outer ones first: the first 4 and 8 lines are test cases too
inline const std::vector<Segment> kLines12 = {
    horizontal(0.5), vertical(0.92), horizontal(-0.5), vertical(-0.92),
    horizontal(0.25), vertical(0.5), horizontal(-0.25), vertical(-0.5),
    horizontal(0.38), vertical(0.7), horizontal(-0.38), vertical(-0.7),
};

inline std::vector<Segment>
firstLines(int count)
{
    return std::vector<Segment>(kLines12.begin(), kLines12.begin() + count);
}

// The map error, in pixels: the RMS distance over the image between the correction found and the true one, once the
// homography between them is removed, as lines can't tell it
inline double
mapError(const DistortionModel& found,
         const DistortionModel& truth,
         const OfxRectD& format)
{
    const OfxPointD center = centerOf(format);
    const double half = (format.x2 - format.x1) / 2.;
    std::vector<OfxPointD> from, to; // from the center, in half-widths

    for (int j = 0; j < 11; ++j) {
        for (int i = 0; i < 17; ++i) {
            const OfxPointD d = {format.x1 + (format.x2 - format.x1) * i / 16.,
                                 format.y1 + (format.y2 - format.y1) * j / 10.};
            const OfxPointD a = undistorted(found, d);
            const OfxPointD b = undistorted(truth, d);
            from.push_back({(a.x - center.x) / half, (a.y - center.y) / half});
            to.push_back({(b.x - center.x) / half, (b.y - center.y) / half});
        }
    }
    // the homography h (h[8] = 1), by linear least squares, weighted by its last denominators so that the distances
    // are minimised
    double h[9] = {1., 0., 0., 0., 1., 0., 0., 0., 1.};
    for (int pass = 0; pass < 5; ++pass) {
        double m[8][9] = {};
        for (std::size_t k = 0; k < from.size(); ++k) {
            const OfxPointD& p = from[k];
            const OfxPointD& q = to[k];
            const double w = h[6] * p.x + h[7] * p.y + 1.;
            const double rows[2][9] = {
                {p.x, p.y, 1., 0., 0., 0., -q.x * p.x, -q.x * p.y, q.x},
                {0., 0., 0., p.x, p.y, 1., -q.y * p.x, -q.y * p.y, q.y},
            };
            for (const auto& row : rows) {
                for (int r = 0; r < 8; ++r) {
                    for (int c = 0; c < 9; ++c) {
                        m[r][c] += row[r] * row[c] / (w * w);
                    }
                }
            }
        }
        // Gauss-Jordan: the matrix is symmetric positive definite, no pivoting is needed
        for (int i = 0; i < 8; ++i) {
            for (int r = 0; r < 8; ++r) {
                const double f = m[r][i] / m[i][i];
                for (int c = i; r != i && c < 9; ++c) {
                    m[r][c] -= f * m[i][c];
                }
            }
        }
        for (int i = 0; i < 8; ++i) {
            h[i] = m[i][8] / m[i][i];
        }
    }
    double sum = 0.;
    for (std::size_t k = 0; k < from.size(); ++k) {
        const OfxPointD& p = from[k];
        const double w = h[6] * p.x + h[7] * p.y + 1.;
        const double x = (h[0] * p.x + h[1] * p.y + h[2]) / w - to[k].x;
        const double y = (h[3] * p.x + h[4] * p.y + h[5]) / w - to[k].y;
        sum += x * x + y * y;
    }

    return half * std::sqrt( sum / static_cast<double>( from.size() ) );
}

inline double
largestDifference(const Values& a,
                  const Values& b)
{
    double d = 0.;

    for (std::size_t i = 0; i < a.size(); ++i) {
        d = (std::max)( d, std::fabs(a[i] - b[i]) );
    }

    return d;
}
} // namespace Synthetic

#endif // openfx_misc_tests_lensdistortion_synthetic_h
