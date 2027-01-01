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
 * The chart detector of LensDistortion's analysis (LensChart.h).
 *
 * At each of a few scales, the image is smoothed, and the marks (the points of the chart) are the extrema of the
 * determinant of its Hessian: negative at the corner of a checkerboard, a saddle, and positive at a dot or at the
 * crossing of two lines. A mark must then look like one on a circle around it (an idea of S. Bennett and J. Lasenby,
 * "ChESS - Quick and robust detection of chess-board features", 2014, https://doi.org/10.1016/j.cviu.2013.10.008).
 *
 * The chart grows from a mark and its four neighbors, each new mark being near where its neighbors predict it
 * (as in A. Geiger et al., "Automatic camera and range sensor calibration using a single shot", 2012,
 * https://doi.org/10.1109/ICRA.2012.6224570). The image must show what lies between two neighbors, an edge or a line, so
 * that no mark is skipped. Only the marks of complete cells are kept. A wrong place in the chart would bend the lines,
 * whereas a missing mark costs nothing.
 */

#include "LensChart.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "ofxsMacros.h" // OFXS_PI

#include "ImageBars.h"

namespace LensChart {
namespace {
// Lengths are in pixels of the image that is searched, which is reduced for the large scales. Sigma is that of the
// Gaussian that smooths it
constexpr double kMaxSigma = 6.; // an image is reduced so that sigma is less
constexpr int kCircleSamples = 48;
constexpr double kMinSector = 30.; // between two edges or lines around a mark, in degrees
constexpr double kMaxBend = 20.; // of an edge or a line at a mark, in degrees
constexpr double kMaxLinkAngle = 15.; // between the direction of an edge at a mark and the next mark, in degrees
constexpr double kMinLink = 1.2; // from a mark to the next, relative to the radius of their circles
constexpr double kMinLineSpacing = 7.; // relative to sigma
constexpr double kMinContrast = 0.3; // of an edge or a line between two marks, relative to that around the marks
constexpr double kMinLineContrast = 0.2; // of a line to the background next to it, relative to the range on the circle
constexpr double kMinDotContrast = 0.5; // of a dot to the nearest brightness on the circle, relative to the farthest
constexpr std::size_t kNearest = 12; // the neighbors that are tried around the first mark
constexpr double kMinAxisAngle = 25.; // between rows and columns, in degrees
constexpr double kMaxOpposite = 15.; // between two opposite neighbors, in degrees
constexpr double kMaxPrediction = 0.25; // from the predicted position to the mark, relative to the shorter step
constexpr double kMaxLengthChange = 0.25; // between opposite sides of a cell, relative to the longer
constexpr double kMaxAngleChange = 20.; // between opposite sides of a cell, in degrees
constexpr double kMaxStray = 0.04; // from a point to where its neighbors put it, relative to their distance
constexpr std::size_t kMinPoints = 12;
constexpr int kMinSide = 3; // rows and columns
constexpr std::size_t kMinLinePoints = 4;
constexpr double kMinGain = 1.1; // in points, to prefer another scale to the first ones
constexpr int kMaxDiagonals = 8; // in each direction

// The radii of the circles around a mark that are tried, relative to sigma, the smallest first
std::vector<double>
circles(Type type)
{
    switch (type) {
    case Type::eCheckerboard:
        break;
    case Type::eDots:
        return {1.5, 2., 2.5, 3., 4.};
    case Type::eLines:
        return {2.5, 3.5, 5., 7., 10.};
    }

    return {2.5};
}

constexpr double
radians(double degrees)
{
    return degrees * OFXS_PI / 180.;
}

OfxPointD
operator+(const OfxPointD& a,
          const OfxPointD& b)
{
    return {a.x + b.x, a.y + b.y};
}

OfxPointD
operator-(const OfxPointD& a,
          const OfxPointD& b)
{
    return {a.x - b.x, a.y - b.y};
}

OfxPointD
operator*(double s,
          const OfxPointD& a)
{
    return {s * a.x, s * a.y};
}

double
length(const OfxPointD& a)
{
    return std::hypot(a.x, a.y);
}

double
angleOf(const OfxPointD& a)
{
    return std::atan2(a.y, a.x);
}

// Between two directions, from 0 to pi
double
angleBetween(double a,
             double b)
{
    return std::fabs( std::remainder(a - b, 2. * OFXS_PI) );
}

struct Image
{
    int width;
    int height;
    std::vector<float> data;

    Image(int w,
          int h)
        : width(w), height(h), data(static_cast<std::size_t>(w) * h) {}

    float* row(int y) { return data.data() + static_cast<std::ptrdiff_t>(y) * width; }

    const float* row(int y) const { return data.data() + static_cast<std::ptrdiff_t>(y) * width; }

    // bilinear, with the centers of the pixels at half-integers, and the nearest pixel outside
    double at(const OfxPointD& p) const
    {
        const double x = (std::min)( (std::max)(p.x - 0.5, 0.), width - 1. );
        const double y = (std::min)( (std::max)(p.y - 0.5, 0.), height - 1. );
        const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
        const int x1 = (std::min)(x0 + 1, width - 1), y1 = (std::min)(y0 + 1, height - 1);
        const double fx = x - x0, fy = y - y0;

        return (1. - fy) * ( (1. - fx) * row(y0)[x0] + fx * row(y0)[x1] ) +
               fy * ( (1. - fx) * row(y1)[x0] + fx * row(y1)[x1] );
    }
};

// Of an image at a pixel that isn't on its border, by differences
struct Derivatives
{
    double gx, gy, xx, yy, xy;

    Derivatives(const Image& image,
                int x,
                int y)
    {
        const float* const a = image.row(y - 1) + x;
        const float* const b = image.row(y) + x;
        const float* const c = image.row(y + 1) + x;
        gx = (static_cast<double>(b[1]) - b[-1]) / 2.;
        gy = (static_cast<double>(c[0]) - a[0]) / 2.;
        xx = static_cast<double>(b[-1]) - 2. * b[0] + b[1];
        yy = static_cast<double>(a[0]) - 2. * b[0] + c[0];
        xy = (static_cast<double>(a[-1]) - a[1] - c[-1] + c[1]) / 4.;
    }

    double determinant() const { return xx * yy - xy * xy; }
};

// Whether to stop: once the caller says so, the answer stays yes, so that every loop that asks at its start ends, and
// what it gives doesn't matter
class Stop
{
public:
    explicit Stop(const std::function<bool()>& aborted)
        : _aborted(aborted) {}

    bool operator()()
    {
        _stopped = _stopped || ( _aborted && _aborted() );

        return _stopped;
    }

private:
    const std::function<bool()>& _aborted;
    bool _stopped = false;
};

constexpr int kStopRows = 16; // rows of an image between two questions
constexpr std::size_t kStopMarks = 256; // marks between two questions

// Most of the range of the values, from about 100 x 100 pixels
double
rangeOf(const ImageView& in)
{
    std::vector<double> values;

    for (int y = 0; y < in.height; y += 1 + in.height / 100) {
        for (int x = 0; x < in.width; x += 1 + in.width / 100) {
            const float v = in.data[y * in.rowStride + x];
            values.push_back(std::isfinite(v) ? v : 0.);
        }
    }
    if ( values.empty() ) {
        return 0.;
    }
    std::sort( values.begin(), values.end() );

    return values[values.size() * 95 / 100] - values[values.size() * 5 / 100];
}

// The image with its size divided by factor, each pixel being the mean of factor x factor; the last ones that don't
// make a whole pixel are left out
Image
reduced(const ImageView& in,
        int factor,
        Stop& stop)
{
    Image out(in.width / factor, in.height / factor);
    const float scale = 1.f / (static_cast<float>(factor) * factor);

    for (int y = 0; y < out.height; ++y) {
        if ( y % kStopRows == 0 && stop() ) {
            return out;
        }
        float* const o = out.row(y);
        for (int k = 0; k < factor; ++k) {
            const float* i = in.data + (static_cast<std::ptrdiff_t>(y) * factor + k) * in.rowStride;
            for (int x = 0; x < out.width; ++x) {
                for (int l = 0; l < factor; ++l, ++i) {
                    o[x] += std::isfinite(*i) ? scale * *i : 0.f;
                }
            }
        }
    }

    return out;
}

// By a Gaussian; the image is continued by its border
Image
smoothed(const Image& in,
         double sigma,
         Stop& stop)
{
    const int radius = static_cast<int>( std::ceil(4. * sigma) );
    std::vector<float> kernel(radius + 1);
    double sum = 0.;
    for (int k = 0; k <= radius; ++k) {
        const double v = std::exp(-0.5 * k * k / (sigma * sigma));
        kernel[k] = static_cast<float>(v);
        sum += (k == 0) ? v : 2. * v;
    }
    for (float& k : kernel) {
        k = static_cast<float>(k / sum);
    }

    const int w = in.width, h = in.height;
    Image out(w, h);
    std::vector<float> line(w + 2 * radius);
    float* const center = line.data() + radius;
    for (int y = 0; y < h; ++y) {
        if ( y % kStopRows == 0 && stop() ) {
            return out;
        }
        // along y
        for (int x = 0; x < w; ++x) {
            center[x] = kernel[0] * in.row(y)[x];
        }
        for (int k = 1; k <= radius; ++k) {
            const float* const a = in.row( (std::max)(y - k, 0) );
            const float* const b = in.row( (std::min)(y + k, h - 1) );
            for (int x = 0; x < w; ++x) {
                center[x] += kernel[k] * (a[x] + b[x]);
            }
        }
        // along x
        std::fill(line.data(), center, center[0]);
        std::fill(center + w, center + w + radius, center[w - 1]);
        float* const o = out.row(y);
        for (int k = 1; k <= radius; ++k) {
            for (int x = 0; x < w; ++x) {
                o[x] += kernel[k] * (center[x - k] + center[x + k]);
            }
        }
        for (int x = 0; x < w; ++x) {
            o[x] += kernel[0] * center[x];
        }
    }

    return out;
}

typedef std::pair<int, int> Place; // in the chart: column, row
typedef std::map<Place, OfxPointD> Positions; // in the image

// The places of the largest block of cells that share sides, from the first place of each cell
std::set<Place>
largestBlock(std::set<Place> cells)
{
    std::set<Place> best;

    while ( !cells.empty() ) {
        std::set<Place> block;
        std::vector<Place> queue = { *cells.begin() };
        cells.erase( cells.begin() );
        while ( !queue.empty() ) {
            const int x = queue.back().first, y = queue.back().second;
            queue.pop_back();
            block.insert({ Place(x, y), Place(x + 1, y), Place(x, y + 1), Place(x + 1, y + 1) });
            for (const Place& p : { Place(x - 1, y), Place(x + 1, y), Place(x, y - 1), Place(x, y + 1) }) {
                if (cells.erase(p) > 0) {
                    queue.push_back(p);
                }
            }
        }
        if ( block.size() > best.size() ) {
            best.swap(block);
        }
    }

    return best;
}

// A point that may be one of the chart
struct Mark
{
    OfxPointD position;
    bool dark; // a dot or a line darker than what is around; for a checkerboard, always true
    double radius; // of the circle around it where it looks like a mark
    double contrast; // the range of the image on the circle around it, and for a dot, in its center too
    // For a checkerboard, the edges that leave the mark, and for lines, the lines: their directions, counterclockwise
    std::array<double, 4> directions;
    bool bright; // for a checkerboard, whether the sector from the first direction to the second is the bright one
};

// The search at one scale
class Detector
{
public:
    // spacing is the smallest distance between marks, or 0
    Detector(const ImageView& image,
             Type type,
             double sensitivity,
             double spacing,
             double sigma,
             Stop& stop)
        : _type(type)
        , _factor( (std::max)( 1, static_cast<int>(std::floor(2. * sigma / kMaxSigma)) ) )
        , _sigma(sigma / _factor)
        , _spacing(spacing / _factor)
        , _stop(stop)
        , _image( smoothed(reduced(image, _factor, stop), _sigma, stop) )
    {
        findMarks(sensitivity);
    }

    // The largest chart, in pixels of the whole image
    Positions largestChart() const;

private:
    typedef std::map<Place, int> Places; // to the index of the mark
    typedef std::array<double, kCircleSamples> Circle; // the image on a circle, counterclockwise from the right

    struct Extremum
    {
        int x, y;
        float size;
    };

    void findMarks(double sensitivity);
    std::vector<Extremum> findExtrema() const;
    bool locate(const Extremum& e, Mark* mark) const;
    Circle circle(const OfxPointD& center, double radius) const;
    bool measureCircle(Mark* mark) const;
    bool measureDot(const Circle& v, Mark* mark) const;
    static bool measureCorner(const Circle& v, Mark* mark);
    static bool measureCrossing(Circle v, Mark* mark);
    static bool oppositePairs(const std::array<double, 4>& directions);
    bool linked(const Mark& a, const Mark& b) const;
    std::vector<int> nearestMarks(const OfxPointD& p, std::size_t count, double maxDistance) const;
    bool firstAxes(int mark, OfxPointD* u, OfxPointD* v) const;
    Places grow(int first, const OfxPointD& u, const OfxPointD& v) const;
    Places completeCells(const Places& places) const;

    Type _type;
    int _factor; // of the reduced image
    double _sigma;
    double _spacing;
    Stop& _stop;
    Image _image;
    std::vector<Mark> _marks;
    // The marks by square of kCell pixels, for nearestMarks()
    static constexpr int kCell = 32;
    int _cellsX = 0, _cellsY = 0;
    std::vector<std::vector<int>> _cells;
};

// Where the determinant of the Hessian is the largest within about sigma, and how large it is, times sigma^4
std::vector<Detector::Extremum>
Detector::findExtrema() const
{
    const int w = _image.width, h = _image.height;
    // positive at a saddle, or for the other types, at a minimum (a dark mark), and negative at a maximum
    Image response(w, h);
    const double s4 = _sigma * _sigma * _sigma * _sigma;
    for (int y = 1; y < h - 1 && !( y % kStopRows == 1 && _stop() ); ++y) {
        float* const o = response.row(y);
        for (int x = 1; x < w - 1; ++x) {
            const Derivatives d(_image, x, y);
            const double det = s4 * d.determinant();
            o[x] = static_cast<float>(_type == Type::eCheckerboard ? (std::max)(-det, 0.) :
                                      (det > 0.) ? (d.xx + d.yy > 0. ? det : -det) : 0.);
        }
    }

    std::vector<Extremum> extrema;
    const int margin = static_cast<int>( std::ceil(circles(_type).front() * _sigma) ) + 1;
    const int r = (std::max)( static_cast<int>( std::lround(_sigma) ), static_cast<int>( (std::min)(_spacing / 2., 1e4) ) );
    for (int y = margin; y < h - margin && !( y % kStopRows == 0 && _stop() ); ++y) {
        for (int x = margin; x < w - margin; ++x) {
            const float v = response.row(y)[x];
            const float sign = v > 0.f ? 1.f : -1.f;
            if ( !(v != 0.f) ||
                 !(sign * v > sign * response.row(y)[x - 1]) || !(sign * v >= sign * response.row(y)[x + 1]) ) {
                continue;
            }
            bool largest = true;
            for (int j = (std::max)(y - r, 0); largest && j <= (std::min)(y + r, h - 1); ++j) {
                const float* const o = response.row(j);
                for (int i = (std::max)(x - r, 0); largest && i <= (std::min)(x + r, w - 1); ++i) {
                    // of two equal ones, the first
                    const bool before = (j < y) || (j == y && i < x);
                    largest = before ? sign * v > sign * o[i] : sign * v >= sign * o[i];
                }
            }
            if (largest) {
                extrema.push_back({x, y, std::fabs(v)});
            }
        }
    }

    return extrema;
}

// Goes from an extremum to where the gradient of the image is zero, by Newton's method on the local quadratics: a few
// pixels away, where two lines cross at an angle. False if that isn't near, or isn't a saddle, a minimum or a maximum
// as expected
bool
Detector::locate(const Extremum& e,
                 Mark* mark) const
{
    const int reach = static_cast<int>( std::ceil(2. * _sigma) );
    int x = e.x, y = e.y;
    for (int step = 0; step < 10; ++step) {
        const Derivatives d(_image, x, y);
        const double det = d.determinant();
        const double dx = (d.xy * d.gy - d.yy * d.gx) / det;
        const double dy = (d.xy * d.gx - d.xx * d.gy) / det;
        if ( (det > 0.) == (_type == Type::eCheckerboard) || !(std::fabs(dx) <= reach && std::fabs(dy) <= reach) ) {
            return false;
        }
        if (std::fabs(dx) <= 0.75 && std::fabs(dy) <= 0.75) {
            mark->position = {x + 0.5 + dx, y + 0.5 + dy};
            mark->dark = _type == Type::eCheckerboard || d.xx + d.yy > 0.;

            return true;
        }
        x += static_cast<int>( std::lround(dx) );
        y += static_cast<int>( std::lround(dy) );
        if ( std::abs(x - e.x) > reach || std::abs(y - e.y) > reach ||
             x < 1 || y < 1 || x > _image.width - 2 || y > _image.height - 2 ) {
            return false;
        }
    }

    return false;
}

void
Detector::findMarks(double sensitivity)
{
    const std::vector<Extremum> extrema = findExtrema();

    if ( extrema.empty() ) {
        return;
    }
    std::vector<float> sizes;
    for (const Extremum& e : extrema) {
        sizes.push_back(e.size);
    }
    const auto percentile = sizes.begin() + static_cast<std::ptrdiff_t>( 0.95 * static_cast<double>(sizes.size() - 1) );
    std::nth_element(sizes.begin(), percentile, sizes.end());
    const double threshold = 0.4 * std::pow( 0.04, (std::min)( (std::max)(sensitivity, 0.), 1. ) ) * *percentile;

    _cellsX = _image.width / kCell + 1;
    _cellsY = _image.height / kCell + 1;
    _cells.resize(static_cast<std::size_t>(_cellsX) * _cellsY);
    for (std::size_t i = 0; i < extrema.size() && !( i % kStopMarks == 0 && _stop() ); ++i) {
        const Extremum& e = extrema[i];
        Mark mark = {};
        // two extrema may lead to the same mark
        if ( e.size >= threshold && locate(e, &mark) && nearestMarks(mark.position, 1, 1.).empty() && measureCircle(&mark) ) {
            const std::size_t cell = static_cast<std::size_t>(mark.position.y / kCell) * _cellsX +
                                     static_cast<std::size_t>(mark.position.x / kCell);
            _cells[cell].push_back( static_cast<int>( _marks.size() ) );
            _marks.push_back(mark);
        }
    }
}

Detector::Circle
Detector::circle(const OfxPointD& center,
                 double radius) const
{
    static const std::array<OfxPointD, kCircleSamples> directions = []() {
        std::array<OfxPointD, kCircleSamples> d;
        for (int k = 0; k < kCircleSamples; ++k) {
            const double a = 2. * OFXS_PI * k / kCircleSamples;
            d[k] = {std::cos(a), std::sin(a)};
        }

        return d;
    }();
    Circle v;
    for (int k = 0; k < kCircleSamples; ++k) {
        v[k] = _image.at(center + radius * directions[k]);
    }

    return v;
}

// Whether the image looks like a mark on a circle around it, of one of a few radii: larger than the mark, and smaller
// than the distance to the next one. For a corner or a crossing, the smallest is the best; for a dot, that with the
// most contrast, since a small circle may be inside the dot
bool
Detector::measureCircle(Mark* mark) const
{
    bool found = false;

    for (double radius : circles(_type)) {
        radius *= _sigma;
        if ( mark->position.x < radius || mark->position.y < radius ||
             mark->position.x > _image.width - radius || mark->position.y > _image.height - radius ) {
            break;
        }
        Mark m = *mark;
        m.radius = radius;
        const Circle v = circle(m.position, radius);
        const bool good = (_type == Type::eDots) ? measureDot(v, &m) :
                          ( (_type == Type::eLines) ? measureCrossing(v, &m) : measureCorner(v, &m) ) &&
                          oppositePairs(m.directions);
        if ( good && (!found || m.contrast > mark->contrast) ) {
            *mark = m;
            found = true;
            if (_type != Type::eDots) {
                break;
            }
        }
    }

    return found;
}

// Around a dot, there is only the background, unless something covers a part of the dot
bool
Detector::measureDot(const Circle& v,
                     Mark* mark) const
{
    const double center = _image.at(mark->position);
    const auto range = std::minmax_element( v.begin(), v.end() );
    const double least = mark->dark ? *range.first - center : center - *range.second;
    mark->contrast = mark->dark ? *range.second - center : center - *range.first;

    return least > kMinDotContrast * mark->contrast;
}

// On a circle around the corner of a checkerboard, the image crosses the middle of its range four times, where the
// edges are, and goes about as far from it in the four sectors
bool
Detector::measureCorner(const Circle& v,
                        Mark* mark)
{
    const auto range = std::minmax_element( v.begin(), v.end() );
    const double middle = (*range.first + *range.second) / 2.;
    mark->contrast = *range.second - *range.first;
    std::array<double, 4> peaks = {0., 0., 0., 0.}; // of the sector that ends at each crossing
    std::size_t count = 0;
    double peak = 0.;
    for (int k = 0; k < kCircleSamples; ++k) {
        const double a = v[k] - middle, b = v[(k + 1) % kCircleSamples] - middle;
        peak = (std::max)( peak, std::fabs(a) );
        if ( (a > 0.) != (b > 0.) ) {
            if (count == 4) {
                return false;
            }
            if (count == 0) {
                mark->bright = b > 0.;
            }
            mark->directions[count] = 2. * OFXS_PI * ( k + a / (a - b) ) / kCircleSamples;
            peaks[count] = peak;
            ++count;
            peak = 0.;
        }
    }
    peaks[0] = (std::max)(peaks[0], peak); // the last samples are in the sector of the first ones

    return count == 4 && *std::min_element( peaks.begin(), peaks.end() ) > kMinContrast * mark->contrast / 2.;
}

// On a circle around the crossing of two lines, there are four lines, maybe of different contrasts, and the background
// between them
bool
Detector::measureCrossing(Circle v,
                          Mark* mark)
{
    const auto range = std::minmax_element( v.begin(), v.end() );
    mark->contrast = *range.second - *range.first;
    if (!mark->dark) {
        for (double& x : v) {
            x = -x;
        }
    }
    // the minima and the maxima in turn, from the brightest place: each differs from the previous one by a part of the
    // contrast
    const int start = static_cast<int>( std::max_element( v.begin(), v.end() ) - v.begin() );
    const double least = kMinLineContrast * mark->contrast;
    std::vector<int> extrema = {start}; // may be beyond the last sample: modulo kCircleSamples
    const auto at = [&v](int k) { return v[k % kCircleSamples]; };
    for (int k = start + 1; k <= start + kCircleSamples; ++k) {
        const double sign = (extrema.size() % 2 == 1) ? 1. : -1.; // the last one is a maximum
        const double change = sign * ( at( extrema.back() ) - at(k) );
        if (change < 0.) {
            extrema.back() = k;
        } else if (change > least) {
            extrema.push_back(k);
        }
    }
    if (extrema.size() != 9) { // the last one is the first one again
        return false;
    }
    for (std::size_t i = 0; i < 4; ++i) {
        // the middle of the line, half way to the background
        const int k = extrema[2 * i + 1];
        const double level = ( at(k) + (std::min)( at(extrema[2 * i]), at(extrema[2 * i + 2]) ) ) / 2.;
        int a = k, b = k;
        while (at(a - 1) < level) {
            --a;
        }
        while (at(b + 1) < level) {
            ++b;
        }
        const double first = a - ( level - at(a) ) / ( at(a - 1) - at(a) );
        const double last = b + ( level - at(b) ) / ( at(b + 1) - at(b) );
        mark->directions[i] = OFXS_PI * (first + last) / kCircleSamples;
    }

    return true;
}

// Whether the edges or lines that leave a mark continue each other
bool
Detector::oppositePairs(const std::array<double, 4>& directions)
{
    for (std::size_t i = 0; i < 4; ++i) {
        const double next = (i < 3) ? directions[i + 1] : directions[0] + 2. * OFXS_PI;
        if ( next - directions[i] < radians(kMinSector) ||
             (i < 2 && angleBetween(directions[i], directions[i + 2]) < OFXS_PI - radians(kMaxBend)) ) {
            return false;
        }
    }

    return true;
}

// Whether the image shows that the marks are neighbors: what is between them, and for a checkerboard and lines, the
// directions of the edges or lines at both ends. Marks that are two apart fail: the edge changes sign between them, or
// another line or dot crosses
bool
Detector::linked(const Mark& a,
                 const Mark& b) const
{
    const OfxPointD ab = b.position - a.position;
    const double l = length(ab);

    // where lines are close for this scale, the light between them looks like the crossings of light lines
    if ( a.dark != b.dark || !(l > 0.8 * _spacing) || !(l > kMinLink * (std::max)(a.radius, b.radius)) ||
         (_type == Type::eLines && l < kMinLineSpacing * _sigma) ) {
        return false;
    }
    if (_type == Type::eDots) {
        const double small = (std::min)(a.contrast, b.contrast), large = (std::max)(a.contrast, b.contrast);
        const double sign = a.dark ? 1. : -1.;
        const double middle = _image.at(a.position + 0.5 * ab);
        const double da = sign * ( middle - _image.at(a.position) ), db = sign * ( middle - _image.at(b.position) );

        // the circles must be out of the dots, in the background that is between them too
        return small > large / 3. && da > 0. && db > 0. &&
               a.contrast > kMinDotContrast * da && b.contrast > kMinDotContrast * db;
    }

    const double angle = angleOf(ab);
    const auto nearest = [](const Mark& m, double direction) {
        std::size_t best = 0;
        for (std::size_t i = 1; i < 4; ++i) {
            if ( angleBetween(m.directions[i], direction) < angleBetween(m.directions[best], direction) ) {
                best = i;
            }
        }

        return best;
    };
    const std::size_t i = nearest(a, angle);
    const std::size_t j = nearest(b, angle + OFXS_PI);
    if ( angleBetween(a.directions[i], angle) > radians(kMaxLinkAngle) ||
         angleBetween(b.directions[j], angle + OFXS_PI) > radians(kMaxLinkAngle) ) {
        return false;
    }
    // the brightness on the left of the edge, seen from a
    const bool left = a.bright == (i % 2 == 0);
    if ( _type == Type::eCheckerboard && left == ( b.bright == (j % 2 == 0) ) ) {
        return false;
    }
    const double minimum = kMinContrast * (std::min)(a.contrast, b.contrast);
    const OfxPointD normal = (1. / l) * OfxPointD{-ab.y, ab.x};
    const double side = (std::min)(2.5 * _sigma, 0.35 * l);
    for (double t : {0.25, 0.375, 0.5, 0.625, 0.75}) {
        const OfxPointD p = a.position + t * ab;
        const double v0 = _image.at(p + side * normal), v1 = _image.at(p - side * normal);
        if (_type == Type::eCheckerboard) {
            if ( !( (left ? v0 - v1 : v1 - v0) > minimum ) ) {
                return false;
            }
        } else {
            const double v = _image.at(p);
            if ( !( (a.dark ? (std::min)(v0, v1) - v : v - (std::max)(v0, v1)) > minimum ) ) {
                return false;
            }
        }
    }

    return true;
}

// At most count marks within maxDistance of p, the nearest first
std::vector<int>
Detector::nearestMarks(const OfxPointD& p,
                       std::size_t count,
                       double maxDistance) const
{
    std::vector<std::pair<double, int>> found;
    // after the squares at a distance of n around that of p, all the marks within n * kCell are found
    const int cx = static_cast<int>( std::floor(p.x / kCell) ), cy = static_cast<int>( std::floor(p.y / kCell) );
    const int last = (std::min)( (std::max)(_cellsX, _cellsY), static_cast<int>(maxDistance / kCell) + 1 );
    for (int n = 0; n <= last; ++n) {
        for (int y = (std::max)(cy - n, 0); y <= (std::min)(cy + n, _cellsY - 1); ++y) {
            const int step = (std::abs(y - cy) == n) ? 1 : (std::max)(2 * n, 1);
            for (int x = cx - n; x <= cx + n; x += step) {
                if (x < 0 || x >= _cellsX) {
                    continue;
                }
                for (int m : _cells[static_cast<std::size_t>(y) * _cellsX + x]) {
                    const double d = length(_marks[m].position - p);
                    if (d <= maxDistance) {
                        found.emplace_back(d, m);
                    }
                }
            }
        }
        if (found.size() >= count) {
            std::sort( found.begin(), found.end() );
            if (found[count - 1].first <= n * static_cast<double>(kCell)) {
                break;
            }
        }
    }
    std::sort( found.begin(), found.end() );
    std::vector<int> marks;
    for (std::size_t i = 0; i < found.size() && i < count; ++i) {
        marks.push_back(found[i].second);
    }

    return marks;
}

// The two shortest steps to neighbors that a mark has on both sides
bool
Detector::firstAxes(int mark,
                    OfxPointD* u,
                    OfxPointD* v) const
{
    const Mark& m = _marks[mark];
    std::vector<OfxPointD> steps;
    for (int n : nearestMarks( m.position, kNearest + 1, (std::max)(_image.width, _image.height) )) {
        if ( n != mark && linked(m, _marks[n]) ) {
            steps.push_back(_marks[n].position - m.position);
        }
    }
    std::vector<OfxPointD> axes;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        for (std::size_t j = i + 1; j < steps.size(); ++j) {
            const double a = length(steps[i]), b = length(steps[j]);
            if ( angleBetween( angleOf(steps[i]), angleOf(steps[j]) ) > OFXS_PI - radians(kMaxOpposite) &&
                 std::fabs(a - b) < 0.35 * (std::max)(a, b) ) {
                axes.push_back( 0.5 * (steps[i] - steps[j]) );
            }
        }
    }
    std::stable_sort( axes.begin(), axes.end(), [](const OfxPointD& a, const OfxPointD& b) {
        return length(a) < length(b);
    } );
    for (std::size_t i = 1; i < axes.size(); ++i) {
        const double a = angleBetween( angleOf(axes[0]), angleOf(axes[i]) );
        if ( (std::min)(a, OFXS_PI - a) > radians(kMinAxisAngle) ) {
            *u = axes[0];
            *v = axes[i];

            // nothing between dots tells a side of a cell from its diagonal, which is longer: at the sides of the
            // chart, only the diagonal may have neighbors on both sides
            return _type != Type::eDots || (std::min)( length(*u + *v), length(*u - *v) ) > 0.95 * length(*v);
        }
    }

    return false;
}

// The marks that are reached from the first one, a step at a time
Detector::Places
Detector::grow(int first,
               const OfxPointD& u,
               const OfxPointD& v) const
{
    struct Node
    {
        Place place;
        OfxPointD u, v; // the steps to the next column and row
    };
    Places places = { {Place(0, 0), first} };
    std::vector<bool> used(_marks.size(), false);
    used[first] = true;
    std::vector<Node> queue = { {Place(0, 0), u, v} };

    for (std::size_t q = 0; q < queue.size() && !( q % kStopMarks == kStopMarks - 1 && _stop() ); ++q) {
        Node node = queue[q];
        const OfxPointD p = _marks[places[node.place]].position;
        // update a step from the neighbors that are known
        const auto update = [&](int dx, int dy, OfxPointD* step) {
            const auto next = places.find( Place(node.place.first + dx, node.place.second + dy) );
            const auto previous = places.find( Place(node.place.first - dx, node.place.second - dy) );
            const bool n = next != places.end(), o = previous != places.end();
            if (n || o) {
                const OfxPointD a = n ? _marks[next->second].position : p;
                const OfxPointD b = o ? _marks[previous->second].position : p;
                *step = ( (n && o) ? 0.5 : 1. ) * (a - b);
            }
        };
        update(1, 0, &node.u);
        update(0, 1, &node.v);
        const double tolerance = kMaxPrediction * (std::min)( length(node.u), length(node.v) );
        const struct { int dx, dy; OfxPointD step; } steps[] = {
            {1, 0, node.u}, {-1, 0, -1. * node.u}, {0, 1, node.v}, {0, -1, -1. * node.v},
        };
        for (const auto& s : steps) {
            const Place place(node.place.first + s.dx, node.place.second + s.dy);
            if ( places.count(place) ) {
                continue;
            }
            for (int m : nearestMarks(p + s.step, 4, tolerance)) {
                if ( !used[m] && linked(_marks[places[node.place]], _marks[m]) ) {
                    places[place] = m;
                    used[m] = true;
                    queue.push_back({place, node.u, node.v});
                    break;
                }
            }
        }
    }

    return places;
}

// The marks of the largest set of cells that share sides. A cell has four marks that are linked, and its opposite
// sides are about equal
Detector::Places
Detector::completeCells(const Places& places) const
{
    const auto similar = [](const OfxPointD& a, const OfxPointD& b) {
        const double la = length(a), lb = length(b);

        return std::fabs(la - lb) < kMaxLengthChange * (std::max)(la, lb) &&
               angleBetween( angleOf(a), angleOf(b) ) < radians(kMaxAngleChange);
    };
    std::set<Place> cells;
    std::size_t done = 0;
    for (const auto& p : places) {
        if ( done++ % kStopMarks == kStopMarks - 1 && _stop() ) {
            break;
        }
        const int x = p.first.first, y = p.first.second;
        const auto b = places.find( Place(x + 1, y) ), c = places.find( Place(x, y + 1) ), d = places.find( Place(x + 1, y + 1) );
        if ( b == places.end() || c == places.end() || d == places.end() ) {
            continue;
        }
        const Mark& ma = _marks[p.second];
        const Mark& mb = _marks[b->second];
        const Mark& mc = _marks[c->second];
        const Mark& md = _marks[d->second];
        if ( similar(mb.position - ma.position, md.position - mc.position) &&
             similar(mc.position - ma.position, md.position - mb.position) &&
             linked(ma, mb) && linked(mc, md) && linked(ma, mc) && linked(mb, md) ) {
            cells.insert(p.first);
        }
    }
    Places block;
    for (const Place& p : largestBlock( std::move(cells) )) {
        block[p] = places.at(p);
    }

    return block;
}

Positions
Detector::largestChart() const
{
    std::vector<bool> done(_marks.size(), false);
    Places best;

    for (std::size_t m = 0; m < _marks.size() && !( m % kStopMarks == 0 && _stop() ); ++m) {
        OfxPointD u, v;
        if ( done[m] || !firstAxes(static_cast<int>(m), &u, &v) ) {
            continue;
        }
        // the marks that are linked but make no cell aren't tried again either: where they are many, the time would grow
        // as the square of their number
        const Places reached = grow(static_cast<int>(m), u, v);
        for (const auto& p : reached) {
            done[p.second] = true;
        }
        const Places chart = completeCells(reached);
        if ( chart.size() > best.size() ) {
            best = chart;
        }
    }
    Positions positions;
    for (const auto& p : best) {
        positions[p.first] = static_cast<double>(_factor) * _marks[p.second].position;
    }

    return positions;
}

// The Gaussian that finds a mark best, with neighbors at this distance
double
bestSigma(Type type,
          double spacing)
{
    switch (type) {
    case Type::eCheckerboard:
        // the noise of the position doesn't depend on it, and its bias where the edges are curved grows with it
        return (std::min)( (std::max)(0.1 * spacing, 1.5), 3. );
    case Type::eDots:
        return (std::max)(0.175 * spacing, 1.);
    case Type::eLines:
        break;
    }

    return (std::max)(0.1 * spacing, 1.);
}

// Moves the position to where the gradient of the image smoothed by a Gaussian is zero, by Newton's method, with the
// derivatives of the Gaussian centered there. False if that isn't near
bool
refinePosition(const ImageView& image,
               double sigma,
               OfxPointD* position)
{
    const int radius = static_cast<int>( std::ceil(4. * sigma) );
    const double s2 = sigma * sigma;
    OfxPointD p = *position;
    std::vector<double> wx(2 * radius + 1);

    for (int step = 0; step < 10; ++step) {
        const int cx = static_cast<int>( std::floor(p.x) ), cy = static_cast<int>( std::floor(p.y) );
        for (int i = -radius; i <= radius; ++i) {
            const double x = cx + i + 0.5 - p.x;
            wx[i + radius] = std::exp(-0.5 * x * x / s2);
        }
        double gx = 0., gy = 0., xx = 0., yy = 0., xy = 0.;
        for (int j = -radius; j <= radius; ++j) {
            const double y = cy + j + 0.5 - p.y;
            const float* const row = image.data + (std::min)( (std::max)(cy + j, 0), image.height - 1 ) * image.rowStride;
            double m0 = 0., m1 = 0., m2 = 0.;
            for (int i = -radius; i <= radius; ++i) {
                const float v = row[(std::min)( (std::max)(cx + i, 0), image.width - 1 )];
                const double x = cx + i + 0.5 - p.x;
                const double w = std::isfinite(v) ? wx[i + radius] * v : 0.;
                m0 += w;
                m1 += w * x;
                m2 += w * (x * x - s2);
            }
            const double w = std::exp(-0.5 * y * y / s2);
            gx += w * m1;
            gy += w * y * m0;
            xx += w * m2;
            yy += w * (y * y - s2) * m0;
            xy += w * y * m1;
        }
        // times sigma^2 for the gradient, and sigma^4 for the Hessian
        const double det = xx * yy - xy * xy;
        const OfxPointD d = {s2 * (xy * gy - yy * gx) / det, s2 * (xy * gx - xx * gy) / det};
        p = p + d;
        // near a side of the image, too much is unknown
        const double margin = 2. * sigma;
        if ( !(length(p - *position) <= sigma) || p.x < margin || p.y < margin ||
             p.x > image.width - margin || p.y > image.height - margin ) {
            return false;
        }
        if (length(d) < 1e-3) {
            break;
        }
    }
    *position = p;

    return true;
}

// Finds the positions again in the whole image, at the best scale for the distance of each mark to its neighbors
Positions
refined(const ImageView& image,
        Type type,
        const Positions& positions,
        Stop& stop)
{
    Positions result;
    std::size_t done = 0;

    for (const auto& p : positions) {
        if ( done++ % 16 == 0 && stop() ) { // the large Gaussians of a chart of a few points take a while
            break;
        }
        const int x = p.first.first, y = p.first.second;
        double spacing = std::numeric_limits<double>::infinity();
        for (const Place& n : { Place(x - 1, y), Place(x + 1, y), Place(x, y - 1), Place(x, y + 1) }) {
            const auto neighbor = positions.find(n); // there is one at least, since the mark is in a cell
            if ( neighbor != positions.end() ) {
                spacing = (std::min)( spacing, length(neighbor->second - p.second) );
            }
        }
        OfxPointD position = p.second;
        if ( refinePosition(image, bestSigma(type, spacing), &position) ) {
            result[p.first] = position;
        }
    }

    return result;
}

// Solves the normal equations a x = b of a least-squares problem by Cholesky's method, for two right-hand sides; false
// if they are singular
constexpr int kTerms = 6;
bool
solveNormal(std::array<std::array<double, kTerms>, kTerms> a,
            std::array<OfxPointD, kTerms>* b)
{
    for (int i = 0; i < kTerms; ++i) {
        for (int j = 0; j <= i; ++j) {
            double v = a[i][j];
            for (int k = 0; k < j; ++k) {
                v -= a[i][k] * a[j][k];
            }
            if (i == j) {
                if ( !(v > 1e-9) ) {
                    return false;
                }
                a[i][i] = std::sqrt(v);
            } else {
                a[i][j] = v / a[j][j];
            }
        }
        for (int k = 0; k < i; ++k) {
            (*b)[i] = (*b)[i] - a[i][k] * (*b)[k];
        }
        (*b)[i] = (1. / a[i][i]) * (*b)[i];
    }
    for (int i = kTerms - 1; i >= 0; --i) {
        for (int k = i + 1; k < kTerms; ++k) {
            (*b)[i] = (*b)[i] - a[k][i] * (*b)[k];
        }
        (*b)[i] = (1. / a[i][i]) * (*b)[i];
    }

    return true;
}

// How far a point is from where the others put it, relative to the distance of its neighbors: a quadratic function of the
// column and the row is fitted to the points at most 2 away. Nothing if they are too few
std::optional<double>
strayOf(const Positions& positions,
        const Positions::value_type& point)
{
    std::array<std::array<double, kTerms>, kTerms> a = {};
    std::array<OfxPointD, kTerms> b = {};

    for (int dr = -2; dr <= 2; ++dr) {
        for (int dc = -2; dc <= 2; ++dc) {
            const auto q = positions.find( Place(point.first.first + dc, point.first.second + dr) );
            if ( (dc == 0 && dr == 0) || q == positions.end() ) {
                continue;
            }
            const double c = dc, r = dr;
            const std::array<double, kTerms> t = {1., c, r, c * c, c * r, r * r};
            for (int i = 0; i < kTerms; ++i) {
                for (int j = 0; j < kTerms; ++j) {
                    a[i][j] += t[i] * t[j];
                }
                b[i] = b[i] + t[i] * (q->second - point.second);
            }
        }
    }
    if ( !solveNormal(a, &b) ) {
        return std::nullopt;
    }

    return length(b[0]) / (std::min)( length(b[1]), length(b[2]) );
}

// Removes the points that are away from where the others put them: an object in front of the chart may look like a mark
// near the place of one. A point that the others can't check is removed too, and what is no longer connected
void
removeStrays(Positions* positions,
             Stop& stop)
{
    for (;;) {
        std::map<Place, double> strays;
        std::vector<Place> unchecked;
        std::size_t done = 0;
        for (const auto& p : *positions) {
            if ( done++ % kStopMarks == 0 && stop() ) {
                return;
            }
            const std::optional<double> stray = strayOf(*positions, p);
            if (!stray) {
                unchecked.push_back(p.first);
            } else if (*stray > kMaxStray) {
                strays[p.first] = *stray;
            }
        }
        // the worst one of a neighborhood first, since it spoils the places of the others
        for (const auto& s : strays) {
            bool worst = true;
            for (int dr = -2; dr <= 2; ++dr) {
                for (int dc = -2; dc <= 2; ++dc) {
                    const auto q = strays.find( Place(s.first.first + dc, s.first.second + dr) );
                    worst = worst && ( q == strays.end() || q->second <= s.second );
                }
            }
            if (worst) {
                positions->erase(s.first);
            }
        }
        if ( !strays.empty() ) {
            continue;
        }
        for (const Place& p : unchecked) {
            positions->erase(p);
        }
        std::set<Place> cells;
        for (const auto& p : *positions) {
            const int x = p.first.first, y = p.first.second;
            if ( positions->count( Place(x + 1, y) ) && positions->count( Place(x, y + 1) ) &&
                 positions->count( Place(x + 1, y + 1) ) ) {
                cells.insert(p.first);
            }
        }
        const std::set<Place> block = largestBlock( std::move(cells) );
        if ( block.size() == positions->size() ) {
            return; // the same points, all checked
        }
        for (auto p = positions->begin(); p != positions->end();) {
            p = block.count(p->first) ? std::next(p) : positions->erase(p);
        }
    }
}

// The mean step to the next column, or to the next row
OfxPointD
meanStep(const std::vector<ChartPoint>& points,
         bool row)
{
    // by least squares: the slope of the positions against the column and the row
    double cc = 0., rr = 0., cr = 0., c0 = 0., r0 = 0.;
    OfxPointD p0 = {0., 0.}, cp = {0., 0.}, rp = {0., 0.};
    const double n = static_cast<double>( points.size() );
    for (const ChartPoint& p : points) {
        c0 += p.column / n;
        r0 += p.row / n;
        p0 = p0 + (1. / n) * p.position;
    }
    for (const ChartPoint& p : points) {
        const double c = p.column - c0, r = p.row - r0;
        cc += c * c;
        rr += r * r;
        cr += c * r;
        cp = cp + c * (p.position - p0);
        rp = rp + r * (p.position - p0);
    }

    return row ? cc * rp - cr * cp : rr * cp - cr * rp; // times a positive number
}

// Columns to the right, rows upwards, and both from 0
void
orient(std::vector<ChartPoint>* points)
{
    const OfxPointD u = meanStep(*points, false), v = meanStep(*points, true);
    const bool swap = std::fabs(u.x) * length(v) < std::fabs(v.x) * length(u);
    const int c = ( (swap ? v.x : u.x) < 0. ) ? -1 : 1;
    const int r = ( (swap ? u.y : v.y) < 0. ) ? -1 : 1;

    for (ChartPoint& p : *points) {
        if (swap) {
            std::swap(p.column, p.row);
        }
        p.column *= c;
        p.row *= r;
    }
    const auto byColumn = [](const ChartPoint& a, const ChartPoint& b) { return a.column < b.column; };
    const auto byRow = [](const ChartPoint& a, const ChartPoint& b) { return a.row < b.row; };
    const int c0 = std::min_element(points->begin(), points->end(), byColumn)->column;
    const int r0 = std::min_element(points->begin(), points->end(), byRow)->row;
    for (ChartPoint& p : *points) {
        p.column -= c0;
        p.row -= r0;
    }
    std::sort( points->begin(), points->end(), [](const ChartPoint& a, const ChartPoint& b) {
        return std::make_pair(a.row, a.column) < std::make_pair(b.row, b.column);
    } );
}

typedef std::vector<OfxPointD> Line;

// The points by their value of key, those of a line in the order of the points
template <class Key>
std::vector<Line>
linesBy(const std::vector<ChartPoint>& points,
        Key key)
{
    std::map<int, Line> byKey;
    for (const ChartPoint& p : points) {
        byKey[key(p)].push_back(p.position);
    }
    std::vector<Line> lines;
    for (auto& l : byKey) {
        if (l.second.size() >= kMinLinePoints) {
            lines.push_back( std::move(l.second) );
        }
    }

    return lines;
}

// kMaxDiagonals of those that have at least half the points of the longest one, spread evenly
std::vector<Line>
spread(std::vector<Line> lines)
{
    std::size_t longest = 0;
    for (const Line& l : lines) {
        longest = (std::max)( longest, l.size() );
    }
    lines.erase(std::remove_if( lines.begin(), lines.end(), [longest](const Line& l) { return 2 * l.size() < longest; } ),
                lines.end());
    if (lines.size() <= kMaxDiagonals) {
        return lines;
    }
    std::vector<Line> chosen;
    for (std::size_t i = 0; i < kMaxDiagonals; ++i) {
        chosen.push_back(lines[i * (lines.size() - 1) / (kMaxDiagonals - 1)]);
    }

    return chosen;
}
} // namespace

std::optional<Chart>
detect(const ImageView& wholeImage,
       const Options& options,
       const std::function<bool()>& aborted)
{
    Stop stop(aborted);
    // the sides of bars would move the marks nearby, or look like some
    const double range = rangeOf(wholeImage);
    const ImageBars::Picture picture = (range > 0.) ? ImageBars::withoutBars( wholeImage, range, 0.5, [&stop] { return stop(); } )
                                                    : ImageBars::Picture{wholeImage, 0, 0};
    const ImageView& image = picture.view;
    const OfxPointD corner = {static_cast<double>(picture.x), static_cast<double>(picture.y)};
    const double spacing = (options.spacing > 0.) ? options.spacing : 0.;
    std::vector<double> sigmas;
    if (spacing > 0.) {
        sigmas = { bestSigma(options.type, spacing) };
    } else if (options.type == Type::eCheckerboard) {
        sigmas = {3., 1.5, 6.};
    } else {
        sigmas = {3., 4.2, 6., 8.5, 12., 17., 24., 34., 48., 2.1, 1.5};
    }
    Positions found;
    for (double sigma : sigmas) {
        if ( !( sigma < (std::min)(image.width, image.height) / 6. ) ) {
            continue; // there is no room for a chart
        }
        Positions positions = Detector(image, options.type, options.sensitivity, spacing, sigma, stop).largestChart();
        if ( static_cast<double>( positions.size() ) > kMinGain * static_cast<double>( found.size() ) ) {
            found.swap(positions);
        }
    }
    found = refined(image, options.type, found, stop);
    removeStrays(&found, stop);
    if (stop() || found.size() < kMinPoints) {
        return std::nullopt;
    }
    std::vector<ChartPoint> best;
    for (const auto& p : found) {
        best.push_back({corner + p.second, p.first.first, p.first.second});
    }
    orient(&best);
    int columns = 0;
    for (const ChartPoint& p : best) {
        columns = (std::max)(columns, p.column + 1);
    }
    if (columns < kMinSide || best.back().row + 1 < kMinSide) {
        return std::nullopt;
    }

    Chart chart;
    chart.lines = linesBy( best, [](const ChartPoint& p) { return p.row; } );
    for (std::vector<Line> lines : { linesBy( best, [](const ChartPoint& p) { return p.column; } ),
                                     spread( linesBy( best, [](const ChartPoint& p) { return p.column - p.row; } ) ),
                                     spread( linesBy( best, [](const ChartPoint& p) { return p.column + p.row; } ) ) }) {
        chart.lines.insert( chart.lines.end(), lines.begin(), lines.end() );
    }
    chart.points = std::move(best);

    return chart;
}
} // namespace LensChart
