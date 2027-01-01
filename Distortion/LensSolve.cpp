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
 * The solver of LensDistortion's analysis (LensSolve.h; the method is described in Distortion.md, "Analysis").
 */

#include "LensSolve.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace LensSolve {
namespace {
using OFX::DistortionModel;

constexpr std::size_t kMinPoints = 3; // of a line: two points are always straight
constexpr std::size_t kMinLines = 2;
constexpr double kFlat = 1e-6; // of the determinant of the derivatives of undistort: less is the rounding of 0
constexpr double kPixelStep = 0.01; // for the derivatives of undistort, in pixels
constexpr double kCoefficientStep = 1e-5; // for the derivatives of the residuals, in units of Coefficient::scale
constexpr int kFitPasses = 3; // re-weighted fits of a line, after the unweighted one
constexpr int kMaxSteps = 50;
constexpr int kMaxTries = 15; // of a step, with more and more damping
constexpr double kMinDecrease = 1e-10; // of the cost, relative: less is converged
constexpr double kMinNoise = 0.05; // in pixels
constexpr double kMaxNoise = 1.;
constexpr double kThroughCenter = 0.01; // of the larger side of the format

} // namespace

// The branch is found by the test of the render: the determinant and the trace of the derivatives are positive
Branch
undistortPoint(const DistortionModel& model,
               const OfxPointD& d,
               Undistorted* out)
{
    OfxPointD x0, x1, y0, y1;

    if ( !model.undistortConverged(d.x, d.y, &out->u.x, &out->u.y) ||
         !model.undistortConverged(d.x - kPixelStep, d.y, &x0.x, &x0.y) ||
         !model.undistortConverged(d.x + kPixelStep, d.y, &x1.x, &x1.y) ||
         !model.undistortConverged(d.x, d.y - kPixelStep, &y0.x, &y0.y) ||
         !model.undistortConverged(d.x, d.y + kPixelStep, &y1.x, &y1.y) ) {
        return Branch::eFolded;
    }
    out->xx = (x1.x - x0.x) / (2. * kPixelStep);
    out->yx = (x1.y - x0.y) / (2. * kPixelStep);
    out->xy = (y1.x - y0.x) / (2. * kPixelStep);
    out->yy = (y1.y - y0.y) / (2. * kPixelStep);
    const double det = out->xx * out->yy - out->xy * out->yx;
    if ( !std::isfinite(out->u.x) || !std::isfinite(out->u.y) || !std::isfinite(det) ) {
        return Branch::eFolded;
    }
    if (std::fabs(det) <= kFlat) {
        return Branch::eFlat;
    }

    return ( (det > 0.) && (out->xx + out->yy > 0.) ) ? Branch::eImage : Branch::eFolded;
}

// The length of the gradient of n . u(d) over d: a move of 1 pixel of d moves u by up to this along n
double
gradientLength(const Undistorted& p,
               const OfxPointD& n)
{
    return std::hypot(p.xx * n.x + p.yx * n.y, p.xy * n.x + p.yy * n.y);
}

namespace {
// The positions where a model is checked for folds: nx by ny, over the format plus margin, relative, on each side
struct Grid
{
    int nx, ny;
    double margin;
};

constexpr Grid kSearchGrid = {17, 11, 0.05}; // for each step of a search
// For a solution: a narrow fold may pass between the positions of the other one. Without a margin, because a good
// solution may have such a fold just outside the image
constexpr Grid kSolutionGrid = {65, 41, 0.};

// Whether the model has no fold and no pole on a grid of positions, except those where it is flat. The derivatives
// alone may miss a pole of an anamorphic model, beyond which they are positive again, but u jumps there to the opposite
// side: from a position of the grid to the next, u must go the way that its derivatives say.
bool
isUnfolded(const DistortionModel& model,
           const OfxRectD& format,
           const Grid& positions)
{
    const int nx = positions.nx;
    const int ny = positions.ny;
    const double margin = positions.margin;
    const double w = format.x2 - format.x1;
    const double h = format.y2 - format.y1;
    std::vector<Undistorted> grid(nx * ny);
    std::vector<Branch> branch(nx * ny);

    for (int j = 0; j < ny; ++j) {
        for (int i = 0; i < nx; ++i) {
            const int k = j * nx + i;
            const OfxPointD d = { format.x1 + w * ( (1. + 2. * margin) * i / (nx - 1) - margin ),
                                  format.y1 + h * ( (1. + 2. * margin) * j / (ny - 1) - margin ) };
            const Undistorted& p = grid[k];
            branch[k] = undistortPoint(model, d, &grid[k]);
            if (branch[k] == Branch::eFolded) {
                return false;
            }
            if (branch[k] == Branch::eFlat) {
                continue;
            }
            if ( (i > 0) && (branch[k - 1] == Branch::eImage) ) {
                const Undistorted& left = grid[k - 1];
                if ( (p.u.x - left.u.x) * left.xx + (p.u.y - left.u.y) * left.yx <= 0. ) {
                    return false;
                }
            }
            if ( (j > 0) && (branch[k - nx] == Branch::eImage) ) {
                const Undistorted& below = grid[k - nx];
                if ( (p.u.x - below.u.x) * below.xy + (p.u.y - below.u.y) * below.yy <= 0. ) {
                    return false;
                }
            }
        }
    }

    return true;
}

// The line n . u = offset, in undistorted pixels
struct StraightLine
{
    OfxPointD n; // unit
    double offset;
};

// Fits a line to the undistorted points, and appends the signed distance of each point to it, in pixels of the
// original image, to residuals. Returns false if a point isn't on the branch of the image. A normal has no sign of its
// own: it takes the one closer to the normal of reference, if not null.
bool
fitLine(const DistortionModel& model,
        const Polyline& line,
        const StraightLine* reference,
        StraightLine* straight,
        std::vector<double>* residuals)
{
    std::vector<Undistorted> points( line.size() );

    for (std::size_t i = 0; i < line.size(); ++i) {
        if (undistortPoint(model, line[i], &points[i]) != Branch::eImage) {
            return false;
        }
    }
    OfxPointD n = {0., 0.};
    OfxPointD c = {0., 0.};
    for (int pass = 0; pass <= kFitPasses; ++pass) {
        const auto weight = [&](const Undistorted& p) {
            if (pass == 0) {
                return 1.;
            }
            const double g = gradientLength(p, n);

            return 1. / (g * g);
        };
        double sw = 0., sx = 0., sy = 0.;
        for (const Undistorted& p : points) {
            const double w = weight(p);
            sw += w;
            sx += w * p.u.x;
            sy += w * p.u.y;
        }
        c = {sx / sw, sy / sw};
        double sxx = 0., sxy = 0., syy = 0.;
        for (const Undistorted& p : points) {
            const double w = weight(p);
            const double x = p.u.x - c.x;
            const double y = p.u.y - c.y;
            sxx += w * x * x;
            sxy += w * x * y;
            syy += w * y * y;
        }
        const double angle = std::atan2(2. * sxy, sxx - syy) / 2.; // of the line
        n = {-std::sin(angle), std::cos(angle)};
    }
    if ( reference && (n.x * reference->n.x + n.y * reference->n.y < 0.) ) {
        n = {-n.x, -n.y};
    }
    *straight = {n, n.x * c.x + n.y * c.y};
    for (const Undistorted& p : points) {
        residuals->push_back( ( n.x * (p.u.x - c.x) + n.y * (p.u.y - c.y) ) / gradientLength(p, n) );
    }

    return true;
}

double
sumOfSquares(const std::vector<double>& v)
{
    double s = 0.;

    for (double x : v) {
        s += x * x;
    }

    return s;
}

// The Cholesky factor of a symmetric positive definite matrix, to solve linear systems
class Cholesky
{
public:
    // a is n x n, by rows
    Cholesky(std::vector<double> a,
             std::size_t n)
        : _l( std::move(a) )
        , _n(n)
    {
        for (std::size_t j = 0; j < _n; ++j) {
            for (std::size_t i = j; i < _n; ++i) {
                double s = _l[i * _n + j];
                for (std::size_t k = 0; k < j; ++k) {
                    s -= _l[i * _n + k] * _l[j * _n + k];
                }
                if (i == j) {
                    if ( !(s > 0.) ) {
                        _valid = false;

                        return;
                    }
                    _l[j * _n + j] = std::sqrt(s);
                } else {
                    _l[i * _n + j] = s / _l[j * _n + j];
                }
            }
        }
    }

    bool valid() const { return _valid; }

    std::vector<double> solve(std::vector<double> b) const
    {
        for (std::size_t i = 0; i < _n; ++i) {
            for (std::size_t k = 0; k < i; ++k) {
                b[i] -= _l[i * _n + k] * b[k];
            }
            b[i] /= _l[i * _n + i];
        }
        for (std::size_t i = _n; i-- > 0;) {
            for (std::size_t k = i + 1; k < _n; ++k) {
                b[i] -= _l[k * _n + i] * b[k];
            }
            b[i] /= _l[i * _n + i];
        }

        return b;
    }

private:
    std::vector<double> _l;
    std::size_t _n;
    bool _valid = true;
};

// Leaves a search that the caller stops
struct Aborted
{
};

// The coefficients are handled as their offsets from the defaults in units of their scale: 0 is the default, and the
// pull towards it is the same for all.
class Solver
{
public:
    enum class FoldCheck
    {
        eFormat, // no fold over the format
        eLines, // no fold at the points of the lines only
    };

    Solver(const Problem& problem,
           std::vector<Polyline> lines,
           double freedom,
           FoldCheck check,
           const std::function<bool()>& aborted)
        : _problem(problem)
        , _lines( std::move(lines) )
        , _freedom(freedom)
        , _check(check)
        , _aborted(aborted)
    {
    }

    // The residuals of all the points, and the straight lines
    struct Evaluation
    {
        std::vector<double> residuals;
        std::vector<StraightLine> straight;
        double refused = 0.; // the decrease of the cost that a fold stopped, when minimize() ends with eFold
    };

    enum class End
    {
        eConverged,
        eSteps, // too many steps
        eFold, // the cost decreases towards a fold, by about Evaluation::refused
    };

    // The noise of the points, in pixels, estimated from the residuals
    double noise(const Evaluation& e) const { return std::sqrt(sumOfSquares(e.residuals) / _freedom); }

    // The largest decrease of the cost that n coefficients get by following the noise of the points: at least the 99 %
    // quantile of a chi-square law with n degrees of freedom, for 2 coefficients or more
    static double noiseDecrease(double noise,
                                std::size_t n)
    {
        const double sigma = (std::max)(noise, kMinNoise);

        return (3. * static_cast<double>(n) + 4.) * sigma * sigma;
    }

    // false if the model has a fold. The normals take the signs of those of reference, if not null
    bool evaluate(const std::vector<double>& q,
                  const Evaluation* reference,
                  Evaluation* e) const
    {
        if ( _aborted && _aborted() ) {
            throw Aborted();
        }
        const std::unique_ptr<DistortionModel> model = _problem.model( values(q) );

        e->residuals.clear();
        e->straight.assign( _lines.size(), StraightLine() );
        if ( !model || ( (_check == FoldCheck::eFormat) && !isUnfolded(*model, _problem.format, kSearchGrid) ) ) {
            return false;
        }
        for (std::size_t l = 0; l < _lines.size(); ++l) {
            const StraightLine* old = reference ? &reference->straight[l] : nullptr;
            if ( !fitLine(*model, _lines[l], old, &e->straight[l], &e->residuals) ) {
                return false;
            }
        }

        return true;
    }

    std::vector<double> values(const std::vector<double>& q) const
    {
        std::vector<double> v( q.size() );

        for (std::size_t p = 0; p < q.size(); ++p) {
            const Coefficient& c = _problem.coefficients[p];
            v[p] = c.defaultValue + c.scale * q[p];
        }

        return v;
    }

    // The derivatives of the residuals e at q with respect to the active coefficients, one vector for each.
    // A coefficient whose step meets a fold gets a one-sided derivative.
    std::vector<std::vector<double> > derivatives(const std::vector<double>& q,
                                                  const std::vector<std::size_t>& active,
                                                  const Evaluation& e) const
    {
        std::vector<std::vector<double> > jacobian;

        for (std::size_t p : active) {
            Evaluation before, after;
            std::vector<double> q0 = q, q1 = q;
            q0[p] -= kCoefficientStep;
            q1[p] += kCoefficientStep;
            double width = 2. * kCoefficientStep;
            if ( !evaluate(q0, &e, &before) ) {
                before = e;
                width -= kCoefficientStep;
            }
            if ( !evaluate(q1, &e, &after) ) {
                after = e;
                width -= kCoefficientStep;
            }
            std::vector<double> column(e.residuals.size(), 0.);
            if (width > 0.) {
                for (std::size_t i = 0; i < column.size(); ++i) {
                    column[i] = (after.residuals[i] - before.residuals[i]) / width;
                }
            }
            jacobian.push_back( std::move(column) );
        }

        return jacobian;
    }

    // jacobian^T jacobian + diagonal
    static std::vector<double> normalMatrix(const std::vector<std::vector<double> >& jacobian,
                                            double diagonal)
    {
        const std::size_t n = jacobian.size();
        std::vector<double> a(n * n);

        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                double s = (i == j) ? diagonal : 0.;
                for (std::size_t k = 0; k < jacobian[i].size(); ++k) {
                    s += jacobian[i][k] * jacobian[j][k];
                }
                a[i * n + j] = s;
            }
        }

        return a;
    }

    // Levenberg-Marquardt on the active coefficients, from *q, whose residuals are *e
    End minimize(const std::vector<std::size_t>& active,
                 double noise,
                 std::vector<double>* q,
                 Evaluation* e) const
    {
        const std::size_t n = active.size();
        const double pull = noise * noise;
        double damping = 1e-3;
        double cost = sumOfSquares(e->residuals) + pull * sumOfSquares(*q);

        for (int step = 0; step < kMaxSteps; ++step) {
            const std::vector<std::vector<double> > jacobian = derivatives(*q, active, *e);
            const std::vector<double> a = normalMatrix(jacobian, pull);
            std::vector<double> descent(n);
            for (std::size_t i = 0; i < n; ++i) {
                double g = pull * (*q)[active[i]];
                for (std::size_t k = 0; k < e->residuals.size(); ++k) {
                    g += jacobian[i][k] * e->residuals[k];
                }
                descent[i] = -g;
            }
            bool folded = false;
            bool better = false;
            double decrease = 0.;
            for (int t = 0; t < kMaxTries && !better; ++t) {
                std::vector<double> damped = a;
                for (std::size_t i = 0; i < n; ++i) {
                    damped[i * n + i] *= 1. + damping;
                }
                const Cholesky factor(std::move(damped), n);
                if ( factor.valid() ) {
                    const std::vector<double> move = factor.solve(descent);
                    std::vector<double> trial = *q;
                    for (std::size_t i = 0; i < n; ++i) {
                        trial[active[i]] += move[i];
                    }
                    Evaluation trialEvaluation;
                    if ( !evaluate(trial, nullptr, &trialEvaluation) ) {
                        folded = true;
                    } else {
                        const double trialCost = sumOfSquares(trialEvaluation.residuals) + pull * sumOfSquares(trial);
                        if (trialCost < cost) {
                            better = true;
                            decrease = cost - trialCost;
                            cost = trialCost;
                            q->swap(trial);
                            *e = std::move(trialEvaluation);
                        }
                    }
                }
                damping = better ? (std::max)(damping / 10., 1e-12) : damping * 5.;
            }
            if ( !better || (decrease < kMinDecrease * cost) ) {
                if (!folded) {
                    return End::eConverged;
                }
                // the decrease that the whole step would give
                const std::vector<double> move = Cholesky(a, n).solve(descent);
                e->refused = 0.;
                for (std::size_t i = 0; i < n; ++i) {
                    e->refused += descent[i] * move[i];
                }

                return End::eFold;
            }
        }

        return End::eSteps;
    }

private:
    const Problem& _problem;
    std::vector<Polyline> _lines;
    double _freedom; // of the residuals: the measurements less the coefficients
    FoldCheck _check;
    const std::function<bool()>& _aborted;
};

// A search through folds may end at one, when the lines hardly tell the corners of the image. From the coefficients *p
// where it ended, finds the closest ones without a fold, among those that fit the lines as well up to their noise: for
// each coefficient, along the direction that the solution follows when this coefficient changes. Returns false if there
// are none. solver refuses all the folds, and linesOnly those at the points of the lines.
bool
unfold(const Solver& solver,
       const Solver& linesOnly,
       const std::vector<std::size_t>& all,
       std::vector<double>* p)
{
    constexpr int tries = 8;
    const std::size_t n = all.size();
    Solver::Evaluation e;

    if ( !linesOnly.evaluate(*p, nullptr, &e) ) {
        return false;
    }
    const double noise = (std::min)( (std::max)(linesOnly.noise(e), kMinNoise), kMaxNoise );
    const Cholesky information(Solver::normalMatrix(linesOnly.derivatives(*p, all, e), noise * noise), n);
    if ( !information.valid() ) {
        return false;
    }
    for (int t = 1; t <= tries; ++t) {
        // the cost grows by about the square of this length
        const double length = std::sqrt( Solver::noiseDecrease(noise, n) ) * t / tries;
        for (std::size_t c : all) {
            std::vector<double> direction(n, 0.);
            direction[c] = 1.;
            direction = information.solve(direction);
            for (double sign : {-1., 1.}) {
                std::vector<double> trial = *p;
                for (std::size_t i = 0; i < n; ++i) {
                    trial[i] += sign * length * direction[i] / std::sqrt(direction[c]);
                }
                if ( solver.evaluate(trial, nullptr, &e) ) {
                    p->swap(trial);

                    return true;
                }
            }
        }
    }

    return false;
}

} // namespace

int
missingPoints(std::size_t coefficients,
              const std::vector<Polyline>& lines)
{
    std::size_t used = 0;
    std::size_t measurements = 0;
    std::vector<std::size_t> toComplete(kMinLines, kMinPoints); // the points that new lines, or the short ones, lack

    for (const Polyline& line : lines) {
        if (line.size() >= kMinPoints) {
            ++used;
            measurements += line.size() - (kMinPoints - 1);
        } else {
            toComplete.push_back( kMinPoints - line.size() );
        }
    }
    std::sort( toComplete.begin(), toComplete.end() );
    std::size_t missing = 0;
    for (std::size_t i = 0; used < kMinLines; ++i) {
        missing += toComplete[i];
        ++used;
        ++measurements;
    }
    if (measurements < coefficients) {
        missing += coefficients - measurements;
    }

    return static_cast<int>(missing);
}

std::vector<double>
distances(const OFX::DistortionModel& model,
          const Polyline& line)
{
    StraightLine straight;
    std::vector<double> residuals;

    if ( !fitLine(model, line, nullptr, &straight, &residuals) ) {
        residuals.clear();
    }

    return residuals;
}

std::vector<double>
lineErrors(const OFX::DistortionModel& model,
           const std::vector<Polyline>& lines)
{
    std::vector<double> errors;

    for (const Polyline& line : lines) {
        double error = -1.;
        if (line.size() >= kMinPoints) {
            StraightLine straight;
            std::vector<double> residuals;
            error = fitLine(model, line, nullptr, &straight, &residuals) ?
                    std::sqrt( sumOfSquares(residuals) / static_cast<double>( line.size() ) ) :
                    std::numeric_limits<double>::infinity();
        }
        errors.push_back(error);
    }

    return errors;
}

static Solution
solveOrThrow(const Problem& problem,
             const std::vector<Polyline>& lines,
             Search search,
             const std::function<bool()>& aborted)
{
    Solution solution;
    const std::vector<Coefficient>& coefficients = problem.coefficients;
    const std::size_t n = coefficients.size();

    if ( (n == 0) || (missingPoints(n, lines) > 0) ) {
        return solution;
    }
    std::vector<Polyline> used;
    std::size_t points = 0;
    std::size_t measurements = 0; // two points of each line only place it
    for (const Polyline& line : lines) {
        if (line.size() >= kMinPoints) {
            used.push_back(line);
            points += line.size();
            measurements += line.size() - (kMinPoints - 1);
        }
    }
    const double freedom = static_cast<double>( (std::max)(measurements, n + 1) - n );
    const Solver solver(problem, used, freedom, Solver::FoldCheck::eFormat, aborted);

    // until there is a solution: the errors with the current values show which line is wrong
    solution.status = Status::eNoSolution;
    std::vector<double> current;
    for (const Coefficient& c : coefficients) {
        current.push_back(c.start);
    }
    const auto errorsWith = [&](const std::vector<double>& values) {
        const std::unique_ptr<DistortionModel> model = problem.model(values);

        return model ? lineErrors(*model, lines) : std::vector<double>( lines.size(), std::numeric_limits<double>::infinity() );
    };
    solution.lineErrors = errorsWith(current);

    const std::vector<double> defaults(n, 0.);
    Solver::Evaluation atDefaults;
    if ( !solver.evaluate(defaults, nullptr, &atDefaults) ) {
        return solution; // the other parameters of the model fold the image
    }
    std::vector<std::size_t> all(n);
    std::vector<double> start(n);
    int lastStage = 0;
    for (std::size_t p = 0; p < n; ++p) {
        all[p] = p;
        start[p] = (coefficients[p].start - coefficients[p].defaultValue) / coefficients[p].scale;
        lastStage = (std::max)(lastStage, coefficients[p].stage);
    }

    // The cost may have several minima, so several searches run, and the best solution is kept. A fold in a corner, far
    // from the lines, may also stand between the start and the solution: some searches go through it.
    const Solver linesOnly(problem, used, freedom, Solver::FoldCheck::eLines, aborted);
    struct Candidate
    {
        std::vector<double> q;
        Solver::Evaluation e;
    };
    std::vector<Candidate> candidates;
    const auto pullWeight = [](double noise) { return (std::min)( (std::max)(noise, kMinNoise), kMaxNoise ); };
    // Ends the search that arrived at p with a pass that refuses all folds and takes the noise estimated from the
    // residuals. From the defaults, too many steps are no failure.
    const auto finish = [&](std::vector<double> p, bool fromDefaults) {
        Solver::Evaluation at;
        if ( !solver.evaluate(p, nullptr, &at) &&
             !( unfold(solver, linesOnly, all, &p) && solver.evaluate(p, nullptr, &at) ) ) {
            return;
        }
        const Solver::End end = solver.minimize(all, pullWeight( solver.noise(at) ), &p, &at);
        const double noise = (std::min)(solver.noise(at), kMaxNoise); // a large error is not noise
        // A fold may stop the pass at the solution, if what remains to gain beyond the fold is no more than noise
        const bool ends = (end == Solver::End::eConverged) || ( fromDefaults && (end == Solver::End::eSteps) ) ||
                          ( (end == Solver::End::eFold) && (at.refused <= Solver::noiseDecrease(noise, n)) );
        if ( ends && isUnfolded(*problem.model( solver.values(p) ), problem.format, kSolutionGrid) ) {
            candidates.push_back({std::move(p), std::move(at)});
        }
    };
    // from the current values, through folds
    if (start != defaults) {
        std::vector<double> p = start;
        Solver::Evaluation at;
        if ( linesOnly.evaluate(p, nullptr, &at) &&
             (linesOnly.minimize(all, kMaxNoise, &p, &at) == Solver::End::eConverged) ) {
            finish(p, false);
        }
    }
    // from the defaults: in stages, then with all the coefficients at once, through folds
    struct FromDefaults
    {
        const Solver* solver;
        int firstStage;
    };
    std::vector<FromDefaults> searches;
    if ( candidates.empty() || (search == Search::eBest) ) {
        searches = { {&solver, 0}, {&linesOnly, lastStage} };
    }
    for (const FromDefaults& from : searches) {
        std::vector<double> p = defaults;
        Solver::Evaluation at = atDefaults;
        for (int stage = from.firstStage; stage <= lastStage; ++stage) {
            std::vector<std::size_t> active;
            for (std::size_t c : all) {
                if (coefficients[c].stage <= stage) {
                    active.push_back(c);
                }
            }
            const std::vector<double> before = p;
            const Solver::Evaluation evaluationBefore = at;
            const Solver::End end = from.solver->minimize(active, kMaxNoise, &p, &at);
            if ( (end == Solver::End::eFold) && (stage < lastStage) ) {
                // these coefficients made up for the missing ones: the next stage would not leave the fold
                p = before;
                at = evaluationBefore;
            }
        }
        finish(p, true);
    }
    if ( candidates.empty() ) {
        return solution;
    }
    // the smallest cost, with the same pull for all: the one of the smallest noise
    double weight = kMaxNoise;
    for (const Candidate& c : candidates) {
        weight = (std::min)( weight, pullWeight( solver.noise(c.e) ) );
    }
    const auto cost = [weight](const Candidate& c) {
        return sumOfSquares(c.e.residuals) + weight * weight * sumOfSquares(c.q);
    };
    const auto best = std::min_element(candidates.begin(), candidates.end(),
                                       [&cost](const Candidate& a, const Candidate& b) { return cost(a) < cost(b); });
    std::vector<double> q = std::move(best->q);
    Solver::Evaluation e = std::move(best->e);

    // Is the distortion visible? Not if the correction explains no more of the residuals than it would of noise. A
    // large error is not noise: it comes from a wrong line, which may hide the distortion that the others show.
    const double noise = solver.noise(e);
    const double sigma = (std::max)(noise, 1.); // for the uncertainty: a few perfect points are not certain
    const double decrease = sumOfSquares(atDefaults.residuals) - sumOfSquares(e.residuals);
    if ( (noise <= kMaxNoise) && (decrease <= Solver::noiseDecrease(noise, n)) ) {
        q = defaults;
        e = atDefaults;
        // the default correction keeps the center of the image, and lines straight
        const OfxRectD& f = problem.format;
        const OfxPointD center = {(f.x1 + f.x2) / 2., (f.y1 + f.y2) / 2.};
        const double tolerance = kThroughCenter * (std::max)(f.x2 - f.x1, f.y2 - f.y1);
        solution.throughCenter = std::all_of(e.straight.begin(), e.straight.end(), [&](const StraightLine& l) {
            return std::fabs(l.n.x * center.x + l.n.y * center.y - l.offset) <= tolerance;
        });
        solution.straight = !solution.throughCenter;
    }

    solution.status = Status::eSolved;
    solution.values = solver.values(q);
    solution.linesUsed = static_cast<int>( used.size() );
    solution.error = std::sqrt( sumOfSquares(e.residuals) / static_cast<double>(points) );
    solution.lineErrors = errorsWith(solution.values);

    // the covariance, in units of the scales, multiplied by 1 / sigma^2
    const Cholesky information(Solver::normalMatrix(solver.derivatives(q, all, e), sigma * sigma), n);
    for (std::size_t p : all) {
        std::vector<double> unit(n, 0.);
        unit[p] = 1.;
        solution.determined.push_back( information.valid() && (sigma * std::sqrt(information.solve(unit)[p]) <= 0.5) );
    }

    return solution;
}

Solution
solve(const Problem& problem,
      const std::vector<Polyline>& lines,
      Search search,
      const std::function<bool()>& aborted)
{
    try {
        return solveOrThrow(problem, lines, search, aborted);
    } catch (const Aborted&) {
        Solution solution;
        solution.status = Status::eAborted;

        return solution;
    }
}

bool
isOnImageBranch(const DistortionModel& model,
                const OfxPointD& d,
                const OfxPointD& u)
{
    constexpr double tolerance = 0.01; // in pixels, far above what is left by the inverses
    Undistorted p;

    return (undistortPoint(model, d, &p) == Branch::eImage) && (std::fabs(p.u.x - u.x) < tolerance) && (std::fabs(p.u.y - u.y) < tolerance);
}
} // namespace LensSolve
