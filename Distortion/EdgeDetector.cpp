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
 * A sub-pixel edge detector (EdgeDetector.h; the method is described in EdgeDetector.md).
 */

#include "EdgeDetector.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

namespace EdgeDetector {
namespace {
// Strengths closer than this, relative to the range of the image, are equal: far above the rounding errors of the
// smoothing, and far below any visible edge
constexpr double kTie = 1e-12;
constexpr double kKernelRadius = 3.72; // in sigmas: the weights beyond are under 1/1000 of the central one
constexpr int kLinkReach = 2; // the largest distance between the pixels of two linked points, along each axis
constexpr double kLengthSteps = 1 << 20; // per square pixel, see Link
constexpr int kMargin = 2; // of the image, without edge points: they need the gradients of their neighbors
static_assert(kLinkReach <= kMargin, "the links of an edge point stay in the image");
constexpr int kNone = -1;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// An image in double precision, without padding
struct Plane
{
    int width;
    int height;
    std::vector<double> values;

    Plane(int w,
          int h,
          double value)
        : width(w)
        , height(h)
        , values(static_cast<std::size_t>(w) * h, value)
    {
    }

    std::size_t index(int x,
                      int y) const { return static_cast<std::size_t>(y) * width + x; }

    double* row(int y) { return values.data() + index(0, y); }

    const double* row(int y) const { return values.data() + index(0, y); }
};

struct Vector
{
    double x;
    double y;
};

double
dot(const Vector& a,
    const Vector& b)
{
    return a.x * b.x + a.y * b.y;
}

struct EdgePoint
{
    Vector position; // pixel centers are at integers here
    Vector gradient;
    double strength;
    int pixelX, pixelY; // the pixel that it belongs to
    // twice its center, which is halfway to the next pixel for a maximum shared by an even number of pixels
    int centerX2, centerY2;
};

// From one edge point to the next one on its curve
struct Link
{
    long long length; // squared, in steps, so that lengths that differ by rounding errors are equal
    int from;
    int to;
};

// The finite range of the image, false if it has no contrast
bool
getRange(const ImageView& image,
         double* minimum,
         double* maximum)
{
    *minimum = std::numeric_limits<double>::infinity();
    *maximum = -std::numeric_limits<double>::infinity();
    for (int y = 0; y < image.height; ++y) {
        const float* row = image.data + y * image.rowStride;
        for (int x = 0; x < image.width; ++x) {
            if ( std::isfinite(row[x]) ) {
                *minimum = (std::min)( *minimum, static_cast<double>(row[x]) );
                *maximum = (std::max)( *maximum, static_cast<double>(row[x]) );
            }
        }
    }

    return *minimum < *maximum;
}

// The pixel at i in a row or column of n pixels that is mirrored at its borders, as many times as needed
int
mirrored(int i,
         int n)
{
    const int period = 2 * n;
    const int j = ( (i % period) + period ) % period;

    return (j < n) ? j : (period - 1 - j);
}

// The weights of the Gaussian from its center to one end
std::vector<double>
halfKernel(double sigma)
{
    const int radius = static_cast<int>( std::ceil(kKernelRadius * sigma) );
    std::vector<double> kernel(radius + 1);
    double sum = 0.;
    for (int i = 0; i <= radius; ++i) {
        const double t = i / sigma;
        kernel[i] = std::exp(-0.5 * t * t);
        sum += (i == 0) ? kernel[i] : 2. * kernel[i];
    }
    for (double& k : kernel) {
        k /= sum;
    }

    return kernel;
}

using Aborted = std::function<bool()>;

// Whether to stop, asked at some of the rows or points
bool
stopsAt(std::size_t i,
        std::size_t step,
        const Aborted& aborted)
{
    return (i % step == 0) && aborted && aborted();
}

constexpr std::size_t kStopRows = 64;
constexpr std::size_t kStopPoints = 65536;

// Both passes add the two sides of the kernel first, so that a mirrored image gives exactly the mirrored result
void
smoothRows(const std::vector<double>& kernel,
           const Aborted& aborted,
           Plane* plane)
{
    const int radius = static_cast<int>(kernel.size()) - 1;
    std::vector<double> padded(static_cast<std::size_t>(plane->width) + 2 * radius);
    const double* center = padded.data() + radius;
    for (int y = 0; y < plane->height && !stopsAt(y, kStopRows, aborted); ++y) {
        double* row = plane->row(y);
        for (int x = -radius; x < plane->width + radius; ++x) {
            padded[x + radius] = row[mirrored(x, plane->width)];
        }
        for (int x = 0; x < plane->width; ++x) {
            row[x] = kernel[0] * center[x];
        }
        for (int i = 1; i <= radius; ++i) {
            for (int x = 0; x < plane->width; ++x) {
                row[x] += kernel[i] * (center[x - i] + center[x + i]);
            }
        }
    }
}

Plane
smoothColumns(const std::vector<double>& kernel,
              const Plane& plane,
              const Aborted& aborted)
{
    Plane result(plane.width, plane.height, 0.);
    const int radius = static_cast<int>(kernel.size()) - 1;
    for (int y = 0; y < plane.height && !stopsAt(y, kStopRows, aborted); ++y) {
        double* out = result.row(y);
        const double* center = plane.row(y);
        for (int x = 0; x < plane.width; ++x) {
            out[x] = kernel[0] * center[x];
        }
        for (int i = 1; i <= radius; ++i) {
            const double* before = plane.row( mirrored(y - i, plane.height) );
            const double* after = plane.row( mirrored(y + i, plane.height) );
            for (int x = 0; x < plane.width; ++x) {
                out[x] += kernel[i] * (before[x] + after[x]);
            }
        }
    }

    return result;
}

// The image minus offset, smoothed. NaN where the image is not finite, and as far as the kernel reaches from there
Plane
smoothedImage(const ImageView& image,
              double offset,
              double sigma,
              const Aborted& aborted)
{
    Plane plane(image.width, image.height, 0.);
    for (int y = 0; y < image.height; ++y) {
        const float* in = image.data + y * image.rowStride;
        double* out = plane.row(y);
        for (int x = 0; x < image.width; ++x) {
            out[x] = std::isfinite(in[x]) ? (in[x] - offset) : kNaN;
        }
    }
    if ( !(sigma > 0.) ) {
        return plane;
    }
    // a wider Gaussian leaves nothing to detect
    const double maxSigma = (std::max)(image.width, image.height);
    const std::vector<double> kernel = halfKernel( (std::min)(sigma, maxSigma) );
    smoothRows(kernel, aborted, &plane);

    return smoothColumns(kernel, plane, aborted);
}

// Not halved, see Options. For the pixels that have all their neighbors
Vector
gradientAt(const Plane& image,
           std::size_t i)
{
    const double* p = image.values.data() + i;

    return {p[1] - p[-1], p[image.width] - p[-image.width]};
}

// NaN on the outermost pixels, where no comparison is true and so no edge is found
Plane
strengthsOf(const Plane& image)
{
    Plane strengths(image.width, image.height, kNaN);
    for (int y = 1; y < image.height - 1; ++y) {
        double* out = strengths.row(y);
        for (int x = 1; x < image.width - 1; ++x) {
            const Vector g = gradientAt( image, image.index(x, y) );
            out[x] = std::sqrt( dot(g, g) );
        }
    }

    return strengths;
}

// Finds the edge points, and which pixel has which
class PointFinder
{
public:
    std::vector<EdgePoint> points;
    std::vector<int> grid; // for each pixel, its index in points, or kNone

    // tie: strengths closer than this are equal
    PointFinder(const Plane& image,
                double tie,
                const Aborted& aborted)
        : grid(image.values.size(), kNone)
        , _image(image)
        , _strengths( strengthsOf(image) )
        , _tie(tie)
        , _aborted(aborted)
    {
        findAlong(1, 0);
        findAlong(0, 1); // a pixel that has a point already keeps it
    }

private:
    const Plane& _image;
    Plane _strengths;
    double _tie;
    const Aborted& _aborted;

    // Finds the maxima of the strength along an axis, where that axis is the closest to the gradient
    void findAlong(int axisX,
                   int axisY)
    {
        for (int y = kMargin; y < _image.height - kMargin && !stopsAt(y, kStopRows, _aborted); ++y) {
            for (int x = kMargin; x < _image.width - kMargin; ++x) {
                addMaximum(x, y, axisX, axisY);
            }
        }
    }

    // Adds the maximum that starts at this pixel, if there is one: usually this pixel alone, but an edge halfway
    // between two pixels gives them the same strength, and a linear ramp gives it to many. The point is then in the
    // middle.
    void addMaximum(int x,
                    int y,
                    int axisX,
                    int axisY)
    {
        const std::ptrdiff_t step = axisX + static_cast<std::ptrdiff_t>(axisY) * _image.width;
        const std::size_t first = _image.index(x, y);
        const double* m = _strengths.values.data() + first;
        // written so that a NaN fails
        if ( !(m[0] - m[-step] >= _tie) ) {
            return;
        }
        int more = 0; // pixels after the first one
        while (std::abs(m[(more + 1) * step] - m[0]) < _tie) {
            ++more;
        }
        const double after = m[(more + 1) * step];
        if ( !(m[0] > after) ) {
            return;
        }

        // the pixel in the middle, or the two of them
        const int low = more / 2;
        const int high = more - low;
        const std::size_t middle = first + low * step;
        const Vector gLow = gradientAt(_image, middle);
        const Vector gHigh = gradientAt(_image, first + high * step);
        const Vector g = {0.5 * (gLow.x + gHigh.x), 0.5 * (gLow.y + gHigh.y)};
        const double along = axisX ? std::abs(g.x) : std::abs(g.y);
        const double across = axisX ? std::abs(g.y) : std::abs(g.x);
        if ( (along < across - _tie) || (grid[middle] != kNone) ) {
            return;
        }

        // the top of the parabola through the three strengths, at most half a pixel away
        const double rise = m[0] - m[-step];
        const double fall = m[0] - after;
        const double offset = (more == 0) ? (rise - fall) / ( 2. * (rise + fall) ) : 0.5 * more;
        grid[middle] = static_cast<int>( points.size() );
        points.push_back({
                {x + axisX * offset, y + axisY * offset}, g, m[0], x + axisX * low, y + axisY * low,
                2 * x + axisX * more, 2 * y + axisY * more
            });
    }
};

// All the links that two edge points may have, the shortest ones first
std::vector<Link>
possibleLinks(const PointFinder& finder,
              int width,
              bool linkCorners,
              const Aborted& aborted)
{
    const std::vector<EdgePoint>& points = finder.points;
    std::vector<Link> links;
    for (std::size_t i = 0; i < points.size() && !stopsAt(i, kStopPoints, aborted); ++i) {
        const EdgePoint& p = points[i];
        const Vector tangent = {p.gradient.y, -p.gradient.x};
        // kMargin keeps these pixels in the image
        for (int y = p.pixelY - kLinkReach; y <= p.pixelY + kLinkReach; ++y) {
            for (int x = p.pixelX - kLinkReach; x <= p.pixelX + kLinkReach; ++x) {
                const int j = finder.grid[static_cast<std::size_t>(y) * width + x];
                if ( (j == kNone) || (j == static_cast<int>(i)) ) {
                    continue;
                }
                const EdgePoint& q = points[j];
                if ( (std::abs(q.centerX2 - p.centerX2) > 2 * kLinkReach) ||
                     (std::abs(q.centerY2 - p.centerY2) > 2 * kLinkReach) ) {
                    continue;
                }
                // q must be ahead of p, and p behind q
                const Vector d = {q.position.x - p.position.x, q.position.y - p.position.y};
                const Vector tangentQ = {q.gradient.y, -q.gradient.x};
                if ( (dot(tangent, d) > 0.) && (dot(tangentQ, d) > 0.) &&
                     ( linkCorners || (dot(p.gradient, q.gradient) > 0.) ) ) {
                    links.push_back({std::llround(dot(d, d) * kLengthSteps), static_cast<int>(i), j});
                }
            }
        }
    }
    std::sort(links.begin(), links.end(), [](const Link& a, const Link& b) {
            return std::tie(a.length, a.from, a.to) < std::tie(b.length, b.from, b.to);
        });

    return links;
}

// The curves that the links make, each point having at most one link on each side
std::vector<Curve>
followLinks(const std::vector<EdgePoint>& points,
            const std::vector<Link>& links,
            const Options& options)
{
    const double low = (std::min)(options.lowThreshold, options.highThreshold);
    std::vector<int> next(points.size(), kNone);
    std::vector<int> previous(points.size(), kNone);
    for (const Link& link : links) {
        if ( (next[link.from] == kNone) && (previous[link.to] == kNone) ) {
            next[link.from] = link.to;
            previous[link.to] = link.from;
        }
    }
    // only now, so that the thresholds don't change which points are linked
    for (std::size_t i = 0; i < points.size(); ++i) {
        const int j = next[i];
        if ( (j != kNone) && ( (points[i].strength < low) || (points[j].strength < low) ) ) {
            next[i] = kNone;
            previous[j] = kNone;
        }
    }

    std::vector<Curve> curves;
    const auto follow = [&](int start) {
            Curve curve;
            bool strong = false;
            int i = start;
            while (i != kNone) {
                const EdgePoint& p = points[i];
                curve.points.push_back({p.position.x + 0.5, p.position.y + 0.5});
                strong = strong || (p.strength >= options.highThreshold);
                const int following = next[i];
                next[i] = kNone; // done
                curve.closed = (following == start);
                i = curve.closed ? kNone : following;
            }
            if (strong) {
                curves.push_back( std::move(curve) );
            }
        };
    for (std::size_t i = 0; i < points.size(); ++i) {
        if ( (previous[i] == kNone) && (next[i] != kNone) ) {
            follow( static_cast<int>(i) );
        }
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (next[i] != kNone) { // only the closed curves are left
            follow( static_cast<int>(i) );
        }
    }

    return curves;
}
} // namespace

std::vector<Curve>
detect(const ImageView& image,
       const Options& options,
       const std::function<bool()>& aborted)
{
    double minimum, maximum;
    if ( (image.width < 5) || (image.height < 5) || !getRange(image, &minimum, &maximum) ) {
        return {};
    }
    // around 0, a large constant in the image costs no precision
    const Plane smoothed = smoothedImage(image, 0.5 * (minimum + maximum), options.sigma, aborted);
    const PointFinder finder( smoothed, kTie * (maximum - minimum), aborted );
    const std::vector<Link> links = possibleLinks(finder, image.width, options.linkCorners, aborted);
    if ( aborted && aborted() ) {
        return {};
    }

    return followLinks(finder.points, links, options);
}

std::array<std::optional<Point>, 2>
nearestOnNormal(const std::vector<Curve>& curves,
                const Point& point,
                const Point& normal,
                double maxDistance)
{
    std::array<std::optional<Point>, 2> places;
    const double length = std::hypot(normal.x, normal.y);
    if ( !(length > 0.) || !std::isfinite(length) ) {
        return places;
    }
    const Vector n = {normal.x / length, normal.y / length};
    const auto along = [&](const Point& p) { return dot(n, {p.x - point.x, p.y - point.y}); };
    const auto across = [&](const Point& p) { return dot({n.y, -n.x}, {p.x - point.x, p.y - point.y}); };
    std::array<double, 2> nearest = {maxDistance, maxDistance};
    for (const Curve& curve : curves) {
        const std::size_t count = curve.points.size();
        for (std::size_t i = curve.closed ? 0 : 1; i < count; ++i) {
            const Point& a = curve.points[(i == 0) ? (count - 1) : (i - 1)];
            const Point& b = curve.points[i];
            const double acrossA = across(a);
            const double acrossB = across(b);
            const double width = acrossB - acrossA;
            const double height = along(b) - along(a);
            if ( (acrossA * acrossB > 0.) || (width == 0.) || ( std::abs(height) > std::abs(width) ) ) {
                continue;
            }
            const std::size_t side = (width > 0.) ? 0 : 1; // the bright side is on the left of the curve
            const double distance = along(a) - height * acrossA / width;
            if (std::abs(distance) <= nearest[side]) {
                nearest[side] = std::abs(distance);
                places[side] = Point{point.x + distance * n.x, point.y + distance * n.y};
            }
        }
    }

    return places;
}
} // namespace EdgeDetector
