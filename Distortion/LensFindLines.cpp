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
 * Finds the lines of an ordinary shot for LensDistortion's analysis (LensFindLines.h).
 */

#include "LensFindLines.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <numeric>
#include <optional>
#include <utility>

#include "ImageBars.h"

namespace LensFindLines {
namespace {
using LensSolve::Polyline;
using LensSolve::Problem;
using LensSolve::Undistorted;
using OFX::DistortionModel;

// LensAnalysis.md, section 9.2, says why, and tests/lensdistortion how they were set
constexpr double kReferenceSize = 640.; // of the larger side of the image: the two lengths below grow with the image
constexpr double kFirstTolerance = 0.4; // in pixels
constexpr double kMinLength = 60.; // of a segment, in pixels
constexpr double kMinTolerance = 0.5; // in pixels of any image, as the errors of the edge detector
constexpr double kNoiseFactor = 7.; // the tolerance is this many standard deviations of the noise
constexpr double kDeviationOfMedian = 1.4826; // the standard deviation of normal deviates of median 1 (in magnitude)
constexpr double kSettled = 0.01; // the relative change of the error that ends a stage
constexpr int kMaxRounds = 20; // in a stage
constexpr std::size_t kCornerPoints = 5; // dropped at both ends of a segment, which smoothing bends at a corner
constexpr std::size_t kGroupPoints = 20; // the points of a segment are averaged by groups, which are solved much faster
constexpr std::size_t kMinGroups = 3;
// The longest segments say the most, and these two bound the time of a round on busy images and on many of them
constexpr std::size_t kMaxSolved = 200; // segments in a round
constexpr std::size_t kMaxSolvedPoints = 4000; // about
constexpr std::size_t kMaxPart = 1000; // points that are cut at once
constexpr std::size_t kMaxLines = 100;
constexpr std::size_t kMaxLinePoints = 20;

// Snapping points to edges (LensAnalysis.md, section 8), in pixels
constexpr double kMaxSnap = 5.;
constexpr double kMaxRoughness = 0.4; // of a line whose points move, unless it was rougher before

// The points of an edge, from one end to the other
struct Chain
{
    std::size_t image;
    Polyline points;
};

double
distanceBetween(const OfxPointD& a,
                const OfxPointD& b)
{
    return std::hypot(b.x - a.x, b.y - a.y);
}

double
scaleOf(const OfxRectD& format)
{
    return (std::max)(format.x2 - format.x1, format.y2 - format.y1) / kReferenceSize;
}

// The diagonal of the box around an edge: no segment of it is longer
double
extentOf(const EdgeDetector::Curve& curve)
{
    if ( curve.points.empty() ) {
        return 0.;
    }
    const auto x = std::minmax_element(curve.points.begin(), curve.points.end(),
                                       [](const EdgeDetector::Point& a, const EdgeDetector::Point& b) { return a.x < b.x; });
    const auto y = std::minmax_element(curve.points.begin(), curve.points.end(),
                                       [](const EdgeDetector::Point& a, const EdgeDetector::Point& b) { return a.y < b.y; });

    return std::hypot(x.second->x - x.first->x, y.second->y - y.first->y);
}

// The edges that are long enough to have a segment of this length
std::vector<Chain>
longChains(const std::vector<std::vector<EdgeDetector::Curve>>& edges,
           double minLength)
{
    std::vector<Chain> chains;

    for (std::size_t image = 0; image < edges.size(); ++image) {
        for (const EdgeDetector::Curve& curve : edges[image]) {
            if (extentOf(curve) < minLength) {
                continue;
            }
            Chain chain = {image, {}};
            for (const EdgeDetector::Point& p : curve.points) {
                chain.points.push_back({p.x, p.y});
            }
            if (curve.closed) {
                // start at the farthest point from any point, where a polygon has a corner
                const OfxPointD first = chain.points.front();
                const auto isCloser = [&](const OfxPointD& a, const OfxPointD& b) {
                    return distanceBetween(first, a) < distanceBetween(first, b);
                };
                std::rotate(chain.points.begin(),
                            std::max_element(chain.points.begin(), chain.points.end(), isCloser),
                            chain.points.end());
                chain.points.push_back( chain.points.front() );
            }
            chains.push_back( std::move(chain) );
        }
    }

    return chains;
}

// Points from first to last, last included
struct Range
{
    std::size_t first;
    std::size_t last;
};

// The farthest point from the straight line through both ends, and its distance in pixels of the original image
struct Farthest
{
    std::size_t index;
    double distance;
};

Farthest
farthestPoint(const std::vector<Undistorted>& points,
              const Range& range)
{
    const OfxPointD& a = points[range.first].u;
    const OfxPointD& b = points[range.last].u;
    const double length = distanceBetween(a, b);
    Farthest farthest = {range.first, 0.};

    for (std::size_t i = range.first + 1; i < range.last; ++i) {
        const OfxPointD& u = points[i].u;
        double distance;
        if (length > 0.) {
            const OfxPointD n = {(a.y - b.y) / length, (b.x - a.x) / length};
            distance = std::fabs( n.x * (u.x - a.x) + n.y * (u.y - a.y) ) / gradientLength(points[i], n);
        } else { // both ends of a closed edge
            distance = distanceBetween(a, u);
        }
        if (distance > farthest.distance) {
            farthest = {i, distance};
        }
    }

    return farthest;
}

// Cuts a range into pieces that are straight within tolerance, each starting at the end of the one before
std::vector<Range>
cutStraight(const std::vector<Undistorted>& points,
            const Range& range,
            double tolerance)
{
    std::vector<Range> pieces;
    std::vector<Range> toDo; // the first piece last

    // start with bounded parts, which are joined below if they are straight: a texture may give very long edges that
    // are cut everywhere, and the time of each cut is that of the whole part
    for (std::size_t last = range.last; last > range.first;) {
        const std::size_t first = range.first + (last - range.first - 1) / kMaxPart * kMaxPart;
        toDo.push_back({first, last});
        last = first;
    }
    while ( !toDo.empty() ) {
        const Range r = toDo.back();
        toDo.pop_back();
        const Farthest farthest = farthestPoint(points, r);
        if (farthest.distance > tolerance) {
            toDo.push_back({farthest.index, r.last});
            toDo.push_back({r.first, farthest.index});
        } else if ( !pieces.empty() &&
                    (farthestPoint(points, {pieces.back().first, r.last}).distance <= tolerance) ) {
            pieces.back().last = r.last; // the cut between them was for a point that is elsewhere now
        } else {
            pieces.push_back(r);
        }
    }

    return pieces;
}

// The straight segments of an edge with this model
std::vector<Chain>
segmentsOf(const Chain& chain,
           const DistortionModel& model,
           double tolerance,
           double minLength)
{
    std::vector<Chain> segments;
    std::vector<Undistorted> points( chain.points.size() );
    std::size_t first = 0;

    // the model may have no value at some points: the edge is cut there
    for (std::size_t i = 0; i <= points.size(); ++i) {
        if ( ( i < points.size() ) &&
             (undistortPoint(model, chain.points[i], &points[i]) == LensSolve::Branch::eImage) ) {
            continue;
        }
        if (i > first + 1) {
            for (const Range& r : cutStraight(points, {first, i - 1}, tolerance)) {
                if (r.last - r.first < 2 * kCornerPoints + 2) {
                    continue;
                }
                const auto begin = chain.points.begin() + r.first + kCornerPoints;
                const auto end = chain.points.begin() + r.last + 1 - kCornerPoints;
                if (distanceBetween( *begin, *(end - 1) ) >= minLength) {
                    segments.push_back({chain.image, Polyline(begin, end)});
                }
            }
        }
        first = i + 1;
    }

    return segments;
}

// The means of count groups of consecutive points
Polyline
averaged(const Polyline& points,
         std::size_t count)
{
    Polyline result;

    for (std::size_t g = 0; g < count; ++g) {
        const std::size_t first = g * points.size() / count;
        const std::size_t last = (g + 1) * points.size() / count;
        OfxPointD sum = {0., 0.};
        for (std::size_t i = first; i < last; ++i) {
            sum.x += points[i].x;
            sum.y += points[i].y;
        }
        const double n = static_cast<double>(last - first);
        result.push_back({sum.x / n, sum.y / n});
    }

    return result;
}

double
median(std::vector<double> values)
{
    const auto middle = values.begin() + values.size() / 2;

    std::nth_element( values.begin(), middle, values.end() );

    return *middle;
}

// The problem of solving only the active coefficients, the others keeping these values
Problem
activeProblem(const Problem& problem,
              const std::vector<std::size_t>& active,
              const std::vector<double>& values)
{
    Problem result;

    result.format = problem.format;
    for (std::size_t p : active) {
        result.coefficients.push_back(problem.coefficients[p]);
        result.coefficients.back().start = values[p];
    }
    result.model = [&problem, active, values](const std::vector<double>& solved) {
        std::vector<double> all = values;
        for (std::size_t i = 0; i < active.size(); ++i) {
            all[active[i]] = solved[i];
        }

        return problem.model(all);
    };

    return result;
}

// The root mean square and the median of the distances of all the points of the segments to their straight lines
struct Distances
{
    double rms;
    double median;
};

Distances
distancesOf(const std::vector<Chain>& segments,
            const DistortionModel& model)
{
    std::vector<double> distances;
    double squares = 0.;

    for (const Chain& s : segments) {
        for (double d : LensSolve::distances(model, s.points)) {
            distances.push_back( std::fabs(d) );
            squares += d * d;
        }
    }
    if ( distances.empty() ) {
        return {0., 0.};
    }
    const double rms = std::sqrt( squares / static_cast<double>( distances.size() ) );

    return { rms, median( std::move(distances) ) };
}

// Alternates between cutting and solving
class Finder
{
public:
    Finder(const Problem& problem,
           const std::vector<std::vector<EdgeDetector::Curve>>& edges,
           const std::function<bool(double)>& aborted)
        : _problem(problem)
        , _aborted(aborted)
        , _roundsBefore(0)
        , _rounds(0)
        , _firstTolerance( kFirstTolerance * scaleOf(problem.format) )
        , _minLength( kMinLength * scaleOf(problem.format) )
        , _chains( longChains(edges, _minLength) )
    {
    }

    Result run()
    {
        int lastStage = 0;
        for (const LensSolve::Coefficient& c : _problem.coefficients) {
            lastStage = (std::max)(lastStage, c.stage);
        }
        _rounds = (lastStage + 1) * kMaxRounds;
        if ( !chooseStarts() ) {
            _result.status = Status::eAborted;

            return std::move(_result);
        }
        for (const std::vector<double>& start : _starts) {
            _result.values = start;
            _result.tolerance = _firstTolerance;
            _result.rounds.clear();
            _result.status = Status::eFound;
            for (int stage = 0; stage <= lastStage && _result.status == Status::eFound; ++stage) {
                _result.status = runStage(stage);
                if ( (_result.status == Status::eNoSolution) && (stage < lastStage) ) {
                    _result.status = Status::eFound; // the next coefficients may be what is missing
                }
            }
            if ( (_result.status == Status::eFound) || (_result.status == Status::eAborted) ) {
                break;
            }
            _roundsBefore += _rounds;
        }
        // once more, with the last coefficients and the last tolerance
        if ( (_result.status == Status::eFound) && !cut(_rounds) ) {
            _result.status = Status::eAborted;
        }
        if (_result.status == Status::eFound) {
            keepLongest(kMaxLines);
            for (const Chain& s : _segments) {
                _result.lines.push_back({s.image, averaged( s.points, (std::min)(s.points.size(), kMaxLinePoints) )});
            }
        }

        return std::move(_result);
    }

private:
    // The current coefficients and the defaults, first those that leave the edges in the longer segments: coefficients
    // that are far off break them all, and short segments look straight with any coefficients. false if aborted
    bool chooseStarts()
    {
        std::vector<double> current, defaults;
        for (const LensSolve::Coefficient& c : _problem.coefficients) {
            current.push_back(c.start);
            defaults.push_back(c.defaultValue);
        }
        _starts = {current};
        if (current == defaults) {
            return true;
        }
        _starts.push_back(defaults);
        _result.tolerance = _firstTolerance;
        std::vector<double> lengths;
        for (const std::vector<double>& start : _starts) {
            _result.values = start;
            if ( !cut(0) ) {
                return false;
            }
            lengths.push_back( wholeness() );
            ++_roundsBefore;
        }
        if (lengths[1] > lengths[0]) {
            std::swap(_starts[0], _starts[1]);
        }

        return true;
    }

    // The sum of the squares of the numbers of points of the segments: larger for the same points in fewer segments
    double wholeness() const
    {
        double sum = 0.;
        for (const Chain& s : _segments) {
            const double points = static_cast<double>( s.points.size() );
            sum += points * points;
        }

        return sum;
    }

    // after this number of rounds from the current start
    bool isAborted(double roundsDone) const
    {
        const double starts = static_cast<double>( _starts.size() );
        const double comparisons = (_starts.size() > 1) ? starts : 0.;

        return _aborted( (_roundsBefore + roundsDone) / (comparisons + starts * _rounds + 1.) );
    }

    const Problem& _problem;
    const std::function<bool(double)>& _aborted;
    int _roundsBefore; // the current start, with the cuts that compare the starts
    int _rounds; // at most, in all the stages
    double _firstTolerance;
    double _minLength;
    std::vector<std::vector<double>> _starts; // the values to start from: the second ones if the first ones fail
    std::vector<Chain> _chains;
    std::vector<Chain> _segments;
    Result _result;

    // Rounds of cutting and solving the coefficients of the first stages, until the error settles
    Status runStage(int stage)
    {
        std::vector<std::size_t> active;
        for (std::size_t p = 0; p < _problem.coefficients.size(); ++p) {
            if (_problem.coefficients[p].stage <= stage) {
                active.push_back(p);
            }
        }
        double lastError = -1.;
        for (int round = 0; round < kMaxRounds; ++round) {
            if ( !cut(stage * kMaxRounds + round) ) {
                return Status::eAborted;
            }
            keepLongest(kMaxSolved);
            std::size_t points = 0;
            for (const Chain& s : _segments) {
                points += s.points.size();
            }
            const std::size_t group = (std::max)(kGroupPoints, points / kMaxSolvedPoints);
            std::vector<Polyline> lines;
            for (const Chain& s : _segments) {
                lines.push_back( averaged( s.points, (std::max)(s.points.size() / group, kMinGroups) ) );
            }
            // the next rounds only refine the values of the first one
            const LensSolve::Search search = (round == 0) ? LensSolve::Search::eBest : LensSolve::Search::eStart;
            const double done = stage * kMaxRounds + round + 1.;
            const LensSolve::Solution solution = solve( activeProblem(_problem, active, _result.values), lines, search,
                                                        [&] { return isAborted(done); } );
            if (solution.status == LensSolve::Status::eAborted) {
                return Status::eAborted;
            }
            if (solution.status != LensSolve::Status::eSolved) {
                return (solution.status == LensSolve::Status::eNotEnough) ? Status::eNotEnough : Status::eNoSolution;
            }
            for (std::size_t i = 0; i < active.size(); ++i) {
                _result.values[active[i]] = solution.values[i];
            }
            const Distances d = distancesOf( _segments, *_problem.model(_result.values) );
            _result.rounds.push_back({stage, _result.tolerance, _segments.size(), d.rms, _result.values});
            // before the correction, the tolerance allows for the bend of the lines; after it, only for the noise
            const double forNoise = kNoiseFactor * kDeviationOfMedian * d.median;
            const double tolerance = (std::min)( _result.tolerance, (std::max)(kMinTolerance, forNoise) );
            // an error that rises while the tolerance stays doesn't settle: other segments just become the longest ones
            const bool isSettled = std::fabs(d.rms - lastError) <= kSettled * lastError;
            const bool isRising = lastError > 0. && d.rms > lastError && tolerance >= _result.tolerance;
            _result.tolerance = tolerance;
            lastError = d.rms;
            if (isSettled || isRising) {
                break;
            }
        }

        return Status::eFound;
    }

    // Cuts the edges with the values and the tolerance of the result, after this number of rounds. false if aborted
    bool cut(int roundsDone)
    {
        const std::unique_ptr<DistortionModel> model = _problem.model(_result.values);
        _segments.clear();
        for (std::size_t i = 0; i < _chains.size(); ++i) {
            const double done = roundsDone + static_cast<double>(i) / static_cast<double>( _chains.size() );
            if ( isAborted(done) ) {
                return false;
            }
            for (Chain& s : segmentsOf(_chains[i], *model, _result.tolerance, _minLength)) {
                _segments.push_back( std::move(s) );
            }
        }

        return true;
    }

    // Keeps the longest segments, the longest first
    void keepLongest(std::size_t count)
    {
        const auto length = [](const Chain& c) { return distanceBetween( c.points.front(), c.points.back() ); };
        std::stable_sort(_segments.begin(), _segments.end(), [&](const Chain& a, const Chain& b) {
            return length(a) > length(b);
        });
        _segments.resize( (std::min)(_segments.size(), count) );
    }
};

// How far the points of a line are from a smooth curve: their RMS distance to the best parabola over its chord. 0 for
// less than 4 points, which a parabola goes through
double
roughnessOf(const Polyline& points)
{
    if (points.size() < 4) {
        return 0.;
    }
    const OfxPointD& first = points.front();
    const OfxPointD chord = {points.back().x - first.x, points.back().y - first.y};
    const double length = std::hypot(chord.x, chord.y);
    if ( !(length > 0.) ) {
        return 0.;
    }
    std::vector<double> x; // from 0 to 1 along the chord
    std::vector<double> rest; // the distances to the chord, then to the parabola
    for (const OfxPointD& p : points) {
        x.push_back( ( (p.x - first.x) * chord.x + (p.y - first.y) * chord.y ) / (length * length) );
        rest.push_back( ( (p.y - first.y) * chord.x - (p.x - first.x) * chord.y ) / length );
    }
    // takes out the projection on 1, x and x^2, each made orthogonal to those before
    std::vector<std::vector<double>> basis;
    for (int degree = 0; degree <= 2; ++degree) {
        std::vector<double> b;
        for (double t : x) {
            b.push_back( std::pow(t, degree) );
        }
        for (const std::vector<double>& other : basis) {
            const double projection = std::inner_product(b.begin(), b.end(), other.begin(), 0.);
            std::transform(b.begin(), b.end(), other.begin(), b.begin(), [projection](double v, double o) { return v - projection * o; });
        }
        const double norm = std::sqrt( std::inner_product(b.begin(), b.end(), b.begin(), 0.) );
        if ( !(norm > 1e-9) ) {
            break; // less than 3 different places: nothing is left of this power of x
        }
        for (double& v : b) {
            v /= norm;
        }
        const double projection = std::inner_product(rest.begin(), rest.end(), b.begin(), 0.);
        std::transform(rest.begin(), rest.end(), b.begin(), rest.begin(), [projection](double v, double o) { return v - projection * o; });
        basis.push_back( std::move(b) );
    }

    return std::sqrt( std::inner_product(rest.begin(), rest.end(), rest.begin(), 0.) / static_cast<double>( rest.size() ) );
}
} // namespace

std::vector<EdgeDetector::Curve>
findEdges(const ImageView& image,
          double sensitivity,
          const std::function<bool()>& aborted)
{
    const ImageBars::Picture picture = ImageBars::withoutBars(image, 1., sensitivity, aborted);
    std::vector<EdgeDetector::Curve> edges = EdgeDetector::detect(picture.view, ImageBars::edgeOptions(1., sensitivity), aborted);
    for (EdgeDetector::Curve& curve : edges) {
        for (EdgeDetector::Point& p : curve.points) {
            p = {p.x + picture.x, p.y + picture.y};
        }
    }

    return edges;
}

void
keepLongEdges(const OfxRectD& format,
              std::size_t maxPoints,
              std::vector<EdgeDetector::Curve>* edges)
{
    const double minLength = kMinLength * scaleOf(format);
    std::vector<std::pair<double, std::size_t>> longest; // the length of each, and its index

    for (std::size_t i = 0; i < edges->size(); ++i) {
        const double length = extentOf( (*edges)[i] );
        if (length >= minLength) {
            longest.emplace_back(-length, i);
        }
    }
    std::sort( longest.begin(), longest.end() );
    std::vector<EdgeDetector::Curve> kept;
    std::size_t points = 0;
    for (const std::pair<double, std::size_t>& l : longest) {
        if (points >= maxPoints) {
            break;
        }
        points += (*edges)[l.second].points.size();
        kept.push_back( std::move( (*edges)[l.second] ) );
    }
    edges->swap(kept);
}

Snap
snapLine(const std::vector<EdgeDetector::Curve>& edges,
         LensSolve::Polyline* points)
{
    // for each side that the bright part of an edge may be on: the line with its points moved, how many moved, and the sum
    // of the distances, the largest one for a point that stays
    struct Moves
    {
        Polyline points;
        int count;
        double distance;
    };
    std::array<Moves, 2> sides = { Moves{*points, 0, 0.}, Moves{*points, 0, 0.} };

    for (std::size_t i = 0; i < points->size(); ++i) {
        // the direction of the line before the moves, for all the points
        const OfxPointD& p = (*points)[i];
        const OfxPointD& a = (*points)[(i > 0) ? (i - 1) : 0];
        const OfxPointD& b = (*points)[(std::min)(i + 1, points->size() - 1)];
        const std::array<std::optional<EdgeDetector::Point>, 2> places = EdgeDetector::nearestOnNormal(edges, {p.x, p.y}, {a.y - b.y, b.x - a.x}, kMaxSnap);
        for (std::size_t side = 0; side < 2; ++side) {
            if (!places[side]) {
                sides[side].distance += kMaxSnap;
                continue;
            }
            const OfxPointD to = {places[side]->x, places[side]->y};
            sides[side].distance += distanceBetween(p, to);
            sides[side].points[i] = to;
            ++sides[side].count;
        }
    }
    const std::size_t nearer = (sides[1].distance < sides[0].distance) ? 1 : 0;
    Moves& other = sides[1 - nearer];
    // a few points may be too far from the nearer side, and all of them near the other one
    const bool takesOther = (roughnessOf(sides[nearer].points) > kMaxRoughness) && (other.count > 0) && (roughnessOf(other.points) <= kMaxRoughness);
    Moves& best = takesOther ? other : sides[nearer];
    const double roughness = roughnessOf(best.points);
    if ( (roughness > kMaxRoughness) && ( roughness > roughnessOf(*points) ) ) {
        return {0, true};
    }
    points->swap(best.points);

    return {best.count, false};
}

Result
find(const Problem& problem,
     const std::vector<std::vector<EdgeDetector::Curve>>& edges,
     const std::function<bool(double)>& aborted)
{
    return Finder(problem, edges, aborted).run();
}
} // namespace LensFindLines
