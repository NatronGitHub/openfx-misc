/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2026 The Natron Developers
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
 * MatchGrade's computations (MatchGradeCore.h); each function names its section of MatchGrade.md.
 */

#include "MatchGradeCore.h"

#include "MatchGradeBases.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

#include "ofxsMacros.h" // OFXS_PI

namespace MatchGrade {

namespace {

constexpr double kBlack = 95.;
constexpr double kWhite = 685.;
constexpr double kDensityPerGamma = 0.002 / 0.6;
// beta, the linear offset of code 95
const double kBeta = std::pow(10., (kBlack - kWhite) * kDensityPerGamma);

template <class T>
T
clampv(T v,
       T lo,
       T hi)
{
    return std::min(std::max(v, lo), hi);
}

double
luma(const double v[3])
{
    return kLumaR * v[0] + kLumaG * v[1] + kLumaB * v[2];
}

// The domain of one clip (MatchGrade.md, section 5.2): the extremes of its finite samples, in the
// pre-LUT's units; a constant channel gets a domain 0.002 wide.
void
computeDomain(const std::vector<float>& colours,
              bool log,
              double lo[3],
              double hi[3])
{
    const std::size_t count = colours.size() / 3;
    for (int c = 0; c < 3; ++c) {
        double l = std::numeric_limits<double>::infinity();
        double h = -l;
        for (std::size_t s = 0; s < count; ++s) {
            const double v = colours[3 * s + c];
            l = std::min(l, v);
            h = std::max(h, v);
        }
        if (count == 0) {
            l = h = 0.;
        }
        if (log) {
            l = cineonCode(l);
            h = cineonCode(h);
        }
        if ( !(h > l) ) {
            l -= 0.001;
            h += 0.001;
        }
        lo[c] = l;
        hi[c] = h;
    }
}

// The node position of index i along channel c.
inline double
nodePosition(const double lo[3],
             const double hi[3],
             int n,
             int c,
             int i)
{
    return lo[c] + i * (hi[c] - lo[c]) / (n - 1);
}

// The trilinear cell and weights of x (in the pre-LUT's units) on the lattice.
inline void
lattice(const double lo[3],
        const double hi[3],
        int n,
        const double x[3],
        int i[3],
        double f[3])
{
    for (int c = 0; c < 3; ++c) {
        const double u = (x[c] - lo[c]) / (hi[c] - lo[c]) * (n - 1);
        i[c] = clampv(static_cast<int>( std::floor(u) ), 0, n - 2);
        f[c] = u - i[c];
    }
}

} // namespace

double
cineonLin(double v)
{
    return (std::pow(10., (1023. * v - kWhite) * kDensityPerGamma) - kBeta) / (1. - kBeta);
}

double
cineonCode(double x)
{
    return ( kWhite + std::log10( std::max(x * (1. - kBeta) + kBeta, 1e-6) ) / kDensityPerGamma ) / 1023.;
}

////////////////////////////////////////////////////////////////////////////////
// The application (MatchGrade.md, section 4)

Lut::Lut(const Analysis& a)
    : _n(a.n)
    , _log(a.log)
{
    const std::size_t nodes = a.nodeCount();
    for (int c = 0; c < 3; ++c) {
        _lo[c] = a.lo[c];
        _hi[c] = a.hi[c];
        if (_log) {
            _pos[c].resize(_n);
            for (int i = 0; i < _n; ++i) {
                _pos[c][i] = cineonLin( a.lo[c] + i * (a.hi[c] - a.lo[c]) / (_n - 1) );
            }
            _dlo[c] = _pos[c][0];
            _dhi[c] = _pos[c][_n - 1];
        } else {
            _dlo[c] = a.lo[c];
            _dhi[c] = a.hi[c];
        }
    }
    _v.resize(3 * nodes);
    for (std::size_t i = 0; i < 3 * nodes; ++i) {
        // with the log pre-LUT, the node values are linearised before the weighted sum (4.2)
        _v[i] = _log ? cineonLin(a.values[i]) : a.values[i];
    }
}

void
Lut::interpolate(const double x[3],
                 double y[3]) const
{
    int i[3];
    double f[3];
    for (int c = 0; c < 3; ++c) {
        if (_log) {
            // the cell of the positions that holds x, clamped to [0, n - 2] (4.2)
            const std::vector<double>& p = _pos[c];
            const int k = static_cast<int>( std::upper_bound(p.begin(), p.end(), x[c]) - p.begin() ) - 1;
            i[c] = clampv(k, 0, _n - 2);
            const double w = p[i[c] + 1] - p[i[c]];
            f[c] = (w > 0.) ? (x[c] - p[i[c]]) / w : 0.;
        } else {
            const double u = (x[c] - _lo[c]) / (_hi[c] - _lo[c]) * (_n - 1);
            i[c] = clampv(static_cast<int>( std::floor(u) ), 0, _n - 2);
            f[c] = u - i[c];
        }
    }
    y[0] = y[1] = y[2] = 0.;
    for (int db = 0; db < 2; ++db) {
        const double wb = db ? f[2] : 1. - f[2];
        for (int dg = 0; dg < 2; ++dg) {
            const double wg = dg ? f[1] : 1. - f[1];
            for (int dr = 0; dr < 2; ++dr) {
                const double w = (dr ? f[0] : 1. - f[0]) * wg * wb;
                const std::size_t node = (i[0] + dr) + static_cast<std::size_t>(_n) * ( (i[1] + dg) + static_cast<std::size_t>(_n) * (i[2] + db) );
                const double* v = &_v[3 * node];
                y[0] += w * v[0];
                y[1] += w * v[1];
                y[2] += w * v[2];
            }
        }
    }
}

void
Lut::apply(const double x[3],
           double y[3]) const
{
    if ( !std::isfinite(x[0]) || !std::isfinite(x[1]) || !std::isfinite(x[2]) ) {
        y[0] = y[1] = y[2] = std::numeric_limits<double>::quiet_NaN(); // section 4.3
        return;
    }
    double xc[3], e[3];
    double r2 = 0.;
    for (int c = 0; c < 3; ++c) {
        xc[c] = clampv(x[c], _dlo[c], _dhi[c]);
        e[c] = x[c] - xc[c];
        r2 += e[c] * e[c];
    }
    interpolate(xc, y);
    if (r2 > 0.) {
        // Outside the domain, the secant through T(xc) and an inner point 1/n back along the
        // excess, in Source values, clamped to the domain (4.1; the same rule with the log
        // pre-LUT, 4.2). The denominator stays lambda even where the clamp shortens the step.
        const double r = std::sqrt(r2);
        const double lambda = 1. / _n;
        double inner[3], ti[3];
        for (int c = 0; c < 3; ++c) {
            inner[c] = clampv(xc[c] - lambda * e[c] / r, _dlo[c], _dhi[c]);
        }
        interpolate(inner, ti);
        for (int c = 0; c < 3; ++c) {
            y[c] += r / lambda * (y[c] - ti[c]);
        }
    }
}

void
CDL::apply(const double x[3],
           double y[3]) const
{
    // section 4.5: OpenColorIO's CDLTransform under a version-1 configuration
    const bool unclamped = (power[0] == 1.) && (power[1] == 1.) && (power[2] == 1.);
    double q[3];
    for (int c = 0; c < 3; ++c) {
        const double z = slope[c] * x[c] + offset[c];
        q[c] = unclamped ? z : std::pow(std::max(z, 0.), power[c]);
    }
    const double Y = luma(q);
    for (int c = 0; c < 3; ++c) {
        y[c] = Y + saturation * (q[c] - Y);
    }
}

////////////////////////////////////////////////////////////////////////////////
// Auto Detect (MatchGrade.md, section 7)

bool
autoDetectScore(const std::vector<float>& colours,
                double* d)
{
    const std::size_t count = colours.size() / 3;
    if (count == 0) {
        return false;
    }
    // channels that each take at most two values: Linear
    bool fewValues = true;
    for (int c = 0; c < 3 && fewValues; ++c) {
        float v0 = colours[c], v1 = v0;
        bool two = false;
        for (std::size_t s = 0; s < count; ++s) {
            const float v = colours[3 * s + c];
            if (v == v0) {
                continue;
            }
            if (!two) {
                v1 = v;
                two = true;
            } else if (v != v1) {
                fewValues = false;
                break;
            }
        }
    }
    if (fewValues) {
        return false;
    }
    std::vector<double> mu(count);
    for (std::size_t s = 0; s < count; ++s) {
        mu[s] = ( static_cast<double>(colours[3 * s]) + colours[3 * s + 1] + colours[3 * s + 2] ) / 3.;
    }
    std::sort( mu.begin(), mu.end() );
    const double muMin = mu.front();
    const double muMax = mu.back();
    if ( !(muMax > muMin) ) {
        return false;
    }
    const double c0 = std::min(cineonCode(muMin), 1.);
    const double c1 = std::min(cineonCode(muMax), 1.);
    if ( !(c1 != c0) ) {
        return false;
    }
    const int G = 1024;
    double sumLin = 0., sumLog = 0.;
    for (int j = 0; j < G; ++j) {
        const double t = static_cast<double>(j) / (G - 1);
        const double cj = c0 + t * (c1 - c0);
        const double g = (j == 0) ? muMin : (j == G - 1) ? muMax : cineonLin(cj);
        // the right-continuous empirical distribution function
        const double F = static_cast<double>( std::upper_bound(mu.begin(), mu.end(), g) - mu.begin() ) / count;
        const double tLin = (g - muMin) / (muMax - muMin);
        sumLin += std::fabs(F - tLin);
        sumLog += std::fabs(F - t);
    }
    *d = sumLin / G - sumLog / G;

    return true;
}

bool
autoDetectLog(const std::vector<float>& colours)
{
    // NOT-REFERENCE-MATCH: MatchGrade.md section 13, "Auto Detect" (the reference's statistic is
    // not identified; this score disagrees with it on 18 % of the test Sources).
    double d;

    return autoDetectScore(colours, &d) && (d > 0.047);
}

////////////////////////////////////////////////////////////////////////////////
// The analysis of Match Graded Source (MatchGrade.md, section 5)

std::uint32_t
trustThreshold(std::size_t pixels,
               int n)
{
    const std::size_t nodes = static_cast<std::size_t>(n) * n * n;

    return static_cast<std::uint32_t>( clampv<std::size_t>(2 * (pixels / nodes), 10, 100) );
}

namespace {

// One level of the fill pyramid: m nodes per axis, a weight and an offset per node.
struct Level
{
    int m = 0;
    std::vector<double> w;  // m^3
    std::vector<double> d;  // 3 m^3
};

// The taps of one axis: for each output node, (input index, weight) pairs.
typedef std::vector<std::vector<std::pair<int, double> > > Taps;

// The pull's restriction, m to m / 2: coarse I takes fine 2I - 1 .. 2I + 2 with 1/3, 1, 1, 1/3.
Taps
restrictTaps(int m)
{
    const int mc = m / 2;
    Taps t(mc);
    const double tap[4] = {1. / 3., 1., 1., 1. / 3.};
    for (int I = 0; I < mc; ++I) {
        for (int k = 0; k < 4; ++k) {
            const int i = 2 * I - 1 + k;
            if ( (i >= 0) && (i < m) ) {
                t[I].push_back( std::make_pair(i, tap[k]) );
            }
        }
    }

    return t;
}

// The push's prolongation, mc to m: fine i reads the coarse level at (i + 1/2) / 2 - 1/2, linear
// taps, a tap outside the coarse grid dropped.
Taps
prolongTaps(int m,
            int mc)
{
    Taps t(m);
    for (int i = 0; i < m; ++i) {
        const double c = (i + 0.5) / 2. - 0.5;
        const int j = static_cast<int>( std::floor(c) );
        const double f = c - j;
        if ( (j >= 0) && (j < mc) ) {
            t[i].push_back( std::make_pair(j, 1. - f) );
        }
        if ( (j + 1 >= 0) && (j + 1 < mc) ) {
            t[i].push_back( std::make_pair(j + 1, f) );
        }
    }

    return t;
}

// Applies the same taps along the three axes of a field of k values per node (red index fastest).
std::vector<double>
separable(const std::vector<double>& in,
          int m,
          int k,
          const Taps& taps)
{
    const int mo = static_cast<int>( taps.size() );
    std::vector<double> cur = in;
    int dims[3] = {m, m, m};
    for (int axis = 0; axis < 3; ++axis) {
        int odims[3] = {dims[0], dims[1], dims[2]};
        odims[axis] = mo;
        std::vector<double> out(static_cast<std::size_t>(odims[0]) * odims[1] * odims[2] * k, 0.);
        for (int z = 0; z < odims[2]; ++z) {
            for (int y = 0; y < odims[1]; ++y) {
                for (int x = 0; x < odims[0]; ++x) {
                    const int o[3] = {x, y, z};
                    double* dst = &out[ (static_cast<std::size_t>(x) + static_cast<std::size_t>(odims[0]) * (y + static_cast<std::size_t>(odims[1]) * z) ) * k ];
                    for (const std::pair<int, double>& tap : taps[o[axis]]) {
                        int s[3] = {x, y, z};
                        s[axis] = tap.first;
                        const double* src = &cur[ (static_cast<std::size_t>(s[0]) + static_cast<std::size_t>(dims[0]) * (s[1] + static_cast<std::size_t>(dims[1]) * s[2]) ) * k ];
                        for (int c = 0; c < k; ++c) {
                            dst[c] += tap.second * src[c];
                        }
                    }
                }
            }
        }
        cur.swap(out);
        dims[axis] = mo;
    }

    return cur;
}

// The pull-push of one level and the levels above it; returns the filled offsets and weights K.
void
pullPush(const Level& level,
         std::vector<double>* filled,
         std::vector<double>* K)
{
    const int m = level.m;
    const std::size_t nodes = level.w.size();
    std::vector<double> a(nodes);
    for (std::size_t i = 0; i < nodes; ++i) {
        a[i] = std::min(level.w[i], 1.);
    }
    if (m <= 3) {
        *filled = level.d;
        *K = a;

        return;
    }
    // pull
    const Taps R = restrictTaps(m);
    const int mc = static_cast<int>( R.size() );
    std::vector<double> ad(3 * nodes);
    for (std::size_t i = 0; i < nodes; ++i) {
        for (int c = 0; c < 3; ++c) {
            ad[3 * i + c] = a[i] * level.d[3 * i + c];
        }
    }
    Level coarse;
    coarse.m = mc;
    coarse.w = separable(a, m, 1, R);
    coarse.d = separable(ad, m, 3, R);
    for (std::size_t I = 0; I < coarse.w.size(); ++I) {
        for (int c = 0; c < 3; ++c) {
            coarse.d[3 * I + c] = (coarse.w[I] > 0.) ? coarse.d[3 * I + c] / coarse.w[I] : 0.;
        }
    }
    std::vector<double> cd, ck;
    pullPush(coarse, &cd, &ck);
    // push
    const Taps P = prolongTaps(m, mc);
    std::vector<double> kd( cd.size() );
    for (std::size_t I = 0; I < ck.size(); ++I) {
        for (int c = 0; c < 3; ++c) {
            kd[3 * I + c] = ck[I] * cd[3 * I + c];
        }
    }
    const std::vector<double> den = separable(ck, mc, 1, P);
    const std::vector<double> num = separable(kd, mc, 3, P);
    filled->resize(3 * nodes);
    K->resize(nodes);
    for (std::size_t i = 0; i < nodes; ++i) {
        for (int c = 0; c < 3; ++c) {
            const double interp = (den[i] > 0.) ? num[3 * i + c] / den[i] : 0.;
            const double own = (level.w[i] > 0.) ? level.d[3 * i + c] : 0.;
            (*filled)[3 * i + c] = a[i] * own + (1. - a[i]) * interp;
        }
        (*K)[i] = a[i] + (1. - a[i]) * den[i];
    }
} // pullPush

} // namespace

void
fillOffsets(int n,
            const std::vector<char>& trusted,
            std::vector<double>* offsets)
{
    const std::size_t nodes = static_cast<std::size_t>(n) * n * n;
    Level level;
    level.m = n;
    level.w.resize(nodes);
    level.d.assign(3 * nodes, 0.);
    for (std::size_t i = 0; i < nodes; ++i) {
        level.w[i] = trusted[i] ? 1. : 0.;
        if (trusted[i]) {
            for (int c = 0; c < 3; ++c) {
                level.d[3 * i + c] = (*offsets)[3 * i + c];
            }
        }
    }
    std::vector<double> filled, K;
    pullPush(level, &filled, &K);
    for (std::size_t i = 0; i < nodes; ++i) {
        if (trusted[i]) {
            continue;
        }
        for (int c = 0; c < 3; ++c) {
            // a node whose K is 0 keeps the identity
            (*offsets)[3 * i + c] = (K[i] > 0.) ? filled[3 * i + c] : 0.;
        }
    }
}

Analysis
analyzeGraded(const GradedSamples& samples,
              int n,
              bool log,
              std::size_t* trustedCount)
{
    Analysis a;
    a.n = n;
    a.log = log;
    a.threshold = trustThreshold(samples.firstFramePixels, n);

    // the domain (5.2): the extremes of the finite Source samples, masked-out pixels included
    computeDomain(samples.domain, log, a.lo, a.hi);

    // the splat (5.3), in the pre-LUT's units, in a fixed order: the sums do not depend on the
    // number of threads
    // NOT-REFERENCE-MATCH: MatchGrade.md section 13, "The accumulation" (exact sums).
    const std::size_t nodes = a.nodeCount();
    std::vector<double> W(nodes, 0.);
    std::vector<double> S(3 * nodes, 0.);
    const std::size_t pairCount = samples.pairs.size() / 6;
    for (std::size_t s = 0; s < pairCount; ++s) {
        const float* p = &samples.pairs[6 * s];
        double x[3], d[3], f[3];
        int i[3];
        for (int c = 0; c < 3; ++c) {
            x[c] = log ? cineonCode(p[c]) : p[c];
            const double t = log ? cineonCode(p[3 + c]) : p[3 + c];
            d[c] = t - x[c];
            const double u = (x[c] - a.lo[c]) / (a.hi[c] - a.lo[c]) * (n - 1);
            i[c] = clampv(static_cast<int>( std::floor(u) ), 0, n - 2);
            f[c] = u - i[c];
        }
        for (int db = 0; db < 2; ++db) {
            const double wb = db ? f[2] : 1. - f[2];
            for (int dg = 0; dg < 2; ++dg) {
                const double wg = dg ? f[1] : 1. - f[1];
                for (int dr = 0; dr < 2; ++dr) {
                    const double w = (dr ? f[0] : 1. - f[0]) * wg * wb;
                    const std::size_t node = (i[0] + dr) + static_cast<std::size_t>(n) * ( (i[1] + dg) + static_cast<std::size_t>(n) * (i[2] + db) );
                    W[node] += w;
                    for (int c = 0; c < 3; ++c) {
                        S[3 * node + c] += w * d[c];
                    }
                }
            }
        }
    }

    // the threshold and the node means (5.4), the fill (5.5)
    std::vector<char> trusted(nodes, 0);
    std::vector<double> offsets(3 * nodes, 0.);
    std::size_t count = 0;
    for (std::size_t i = 0; i < nodes; ++i) {
        if (W[i] > a.threshold) {
            trusted[i] = 1;
            ++count;
            for (int c = 0; c < 3; ++c) {
                offsets[3 * i + c] = S[3 * i + c] / W[i];
            }
        }
    }
    if (count > 0) {
        fillOffsets(n, trusted, &offsets);
    }
    a.values.resize(3 * nodes);
    a.weights.resize(nodes);
    for (int k = 0; k < n; ++k) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const std::size_t node = i + static_cast<std::size_t>(n) * (j + static_cast<std::size_t>(n) * k);
                const int idx[3] = {i, j, k};
                for (int c = 0; c < 3; ++c) {
                    const double P = a.lo[c] + idx[c] * (a.hi[c] - a.lo[c]) / (n - 1);
                    a.values[3 * node + c] = static_cast<float>(P + offsets[3 * node + c]);
                }
                a.weights[node] = static_cast<float>(W[node]);
            }
        }
    }
    if (trustedCount) {
        *trustedCount = count;
    }

    return a;
} // analyzeGraded

////////////////////////////////////////////////////////////////////////////////
// The CDL fit (MatchGrade.md, section 8)
// NOT-REFERENCE-MATCH: MatchGrade.md section 13, "The CDL fit" and "The CDL fit in LAB" (the
// plug-in's own fit).

namespace {

struct FitData
{
    std::vector<double> P; // 3 per node, linear values
    std::vector<double> V;
};

double
renderError(const FitData& data,
            const CDL& cdl,
            double perChannel[3])
{
    double total = 0.;
    if (perChannel) {
        perChannel[0] = perChannel[1] = perChannel[2] = 0.;
    }
    const std::size_t count = data.P.size() / 3;
    for (std::size_t j = 0; j < count; ++j) {
        double y[3];
        cdl.apply(&data.P[3 * j], y);
        for (int c = 0; c < 3; ++c) {
            const double e = y[c] - data.V[3 * j + c];
            total += e * e;
            if (perChannel) {
                perChannel[c] += e * e;
            }
        }
    }

    return total;
}

// The slope, offset and power of one channel by Levenberg-Marquardt: minimises
// sum_j (q(P_j) - Vp_j)^2, q = max(s P + o, 0)^g (clamped) or s P + o (unclamped).
void
fitChannel(const std::vector<double>& P,
           const std::vector<double>& Vp,
           bool clamped,
           bool freeTerm[3],
           double theta[3]) // slope, offset, power
{
    const std::size_t count = P.size();
    int idx[3];
    int k = 0;
    for (int t = 0; t < 3; ++t) {
        if (freeTerm[t]) {
            idx[k++] = t;
        }
    }
    if (k == 0) {
        return;
    }
    auto model = [&](const double th[3], double p, double* q, double grad[3]) {
        const double z = th[0] * p + th[1];
        if (!clamped) {
            *q = z;
            grad[0] = p;
            grad[1] = 1.;
            grad[2] = 0.;
        } else if (z <= 0.) {
            *q = 0.;
            grad[0] = grad[1] = grad[2] = 0.;
        } else {
            const double zg = std::pow(z, th[2]);
            *q = zg;
            const double dz = th[2] * zg / z;
            grad[0] = dz * p;
            grad[1] = dz;
            grad[2] = zg * std::log(z);
        }
    };
    auto cost = [&](const double th[3]) {
        double s = 0.;
        for (std::size_t j = 0; j < count; ++j) {
            double q, g[3];
            model(th, P[j], &q, g);
            s += (q - Vp[j]) * (q - Vp[j]);
        }

        return s;
    };
    double c0 = cost(theta);
    double lambda = 1e-3;
    for (int it = 0; it < 100; ++it) {
        double JtJ[3][3] = {{0.}}, Jtr[3] = {0.};
        for (std::size_t j = 0; j < count; ++j) {
            double q, g[3];
            model(theta, P[j], &q, g);
            const double r = q - Vp[j];
            for (int a = 0; a < k; ++a) {
                Jtr[a] += g[idx[a]] * r;
                for (int b = 0; b < k; ++b) {
                    JtJ[a][b] += g[idx[a]] * g[idx[b]];
                }
            }
        }
        // (JtJ + lambda diag(JtJ)) delta = -Jtr, by Gaussian elimination with partial pivoting
        double A[3][4];
        for (int a = 0; a < k; ++a) {
            for (int b = 0; b < k; ++b) {
                A[a][b] = JtJ[a][b];
            }
            A[a][a] += lambda * std::max(JtJ[a][a], 1e-300);
            A[a][k] = -Jtr[a];
        }
        bool singular = false;
        for (int col = 0; col < k && !singular; ++col) {
            int piv = col;
            for (int r = col + 1; r < k; ++r) {
                if ( std::fabs(A[r][col]) > std::fabs(A[piv][col]) ) {
                    piv = r;
                }
            }
            if ( !(std::fabs(A[piv][col]) > 0.) ) {
                singular = true;
                break;
            }
            for (int cc = 0; cc <= k; ++cc) {
                std::swap(A[col][cc], A[piv][cc]);
            }
            for (int r = 0; r < k; ++r) {
                if (r != col) {
                    const double fct = A[r][col] / A[col][col];
                    for (int cc = col; cc <= k; ++cc) {
                        A[r][cc] -= fct * A[col][cc];
                    }
                }
            }
        }
        if (singular) {
            break; // no derivative: every sample is clamped
        }
        double trial[3] = {theta[0], theta[1], theta[2]};
        for (int a = 0; a < k; ++a) {
            trial[idx[a]] += A[a][k] / A[a][a];
        }
        // each trial step is projected onto [0.1, 10] in a fitted power; a locked power stays as set
        if (freeTerm[2]) {
            trial[2] = clampv(trial[2], 0.1, 10.);
        }
        const double c1 = cost(trial);
        if ( std::isfinite(c1) && (c1 < c0) ) {
            const bool smallStep = (c0 - c1) < 1e-14 * c0;
            theta[0] = trial[0];
            theta[1] = trial[1];
            theta[2] = trial[2];
            c0 = c1;
            lambda = std::max(lambda / 10., 1e-12);
            if (smallStep) {
                break;
            }
        } else {
            lambda *= 10.;
            if (lambda > 1e16) {
                break;
            }
        }
    }
} // fitChannel

} // namespace

void
fitCDL(const Analysis& a,
       const CDLLocks& locks,
       CDL* cdl,
       double error[3])
{
    // start values for the free terms
    for (int c = 0; c < 3; ++c) {
        if (!locks.slope) {
            cdl->slope[c] = 1.;
        }
        if (!locks.offset) {
            cdl->offset[c] = 0.;
        }
        if (!locks.power) {
            cdl->power[c] = 1.;
        }
    }
    if (!locks.saturation) {
        cdl->saturation = 1.;
    }
    error[0] = error[1] = error[2] = 0.;
    if ( a.empty() ) {
        return;
    }

    // the trusted nodes, in linear values
    FitData data;
    const int n = a.n;
    for (int k = 0; k < n; ++k) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const std::size_t node = i + static_cast<std::size_t>(n) * (j + static_cast<std::size_t>(n) * k);
                if ( !(a.weights[node] > a.threshold) ) {
                    continue;
                }
                const int idx[3] = {i, j, k};
                for (int c = 0; c < 3; ++c) {
                    const double P = a.lo[c] + idx[c] * (a.hi[c] - a.lo[c]) / (n - 1);
                    const double V = a.values[3 * node + c];
                    data.P.push_back(a.log ? cineonLin(P) : P);
                    data.V.push_back(a.log ? cineonLin(V) : V);
                }
            }
        }
    }
    const std::size_t count = data.P.size() / 3;
    if (count == 0) {
        return; // no trusted node: the start values, cdlError 0
    }
    // the clamp state of the model, fixed once per fit
    const bool clamped = !( locks.power && (cdl->power[0] == 1.) && (cdl->power[1] == 1.) && (cdl->power[2] == 1.) );
    bool freeTerm[3] = {!locks.slope, !locks.offset, !locks.power};
    const bool sopFree = freeTerm[0] || freeTerm[1] || freeTerm[2];

    double prev = renderError(data, *cdl, NULL);
    std::vector<double> Pc(count), Vc(count);
    for (int round = 0; round < 50; ++round) {
        // the saturation stage
        if (!locks.saturation) {
            CDL sop = *cdl;
            sop.saturation = 1.;
            double num = 0., den = 0.;
            for (std::size_t j = 0; j < count; ++j) {
                double Q[3];
                sop.apply(&data.P[3 * j], Q);
                const double YQ = luma(Q);
                for (int c = 0; c < 3; ++c) {
                    const double chi = Q[c] - YQ;
                    num += chi * (data.V[3 * j + c] - YQ);
                    den += chi * chi;
                }
            }
            cdl->saturation = (den > 0.) ? clampv(num / den, 0.1, 10.) : 1.;
        }
        // the slope, offset and power stage, on the data with the saturation removed
        if (sopFree) {
            const double sigma = cdl->saturation;
            const bool removeSat = std::fabs(sigma) >= 0.1;
            for (int c = 0; c < 3; ++c) {
                for (std::size_t j = 0; j < count; ++j) {
                    const double* V = &data.V[3 * j];
                    const double YV = luma(V);
                    Pc[j] = data.P[3 * j + c];
                    Vc[j] = removeSat ? YV + (V[c] - YV) / sigma : V[c];
                }
                double theta[3] = {cdl->slope[c], cdl->offset[c], cdl->power[c]};
                fitChannel(Pc, Vc, clamped, freeTerm, theta);
                cdl->slope[c] = theta[0];
                cdl->offset[c] = theta[1];
                cdl->power[c] = theta[2];
            }
        }
        const double cur = renderError(data, *cdl, NULL);
        const bool done = !(prev - cur >= 1e-12 * prev) || (cur == 0.);
        prev = cur;
        if (done) {
            break;
        }
    }
    renderError(data, *cdl, error);
    for (int c = 0; c < 3; ++c) {
        error[c] = std::sqrt(error[c] / count);
    }
} // fitCDL

////////////////////////////////////////////////////////////////////////////////
// Match Different Clip (MatchGrade.md, section 6)

namespace {

// YUV (6.2): (Y, 0.493 (B - Y), 0.877 (R - Y)), Y = 0.2989 R + 0.5866 G + 0.1145 B
const double kYUV[3][3] = {
    {0.2989, 0.5866, 0.1145},
    {-0.493 * 0.2989, -0.493 * 0.5866, 0.493 * (1. - 0.1145)},
    {0.877 * (1. - 0.2989), -0.877 * 0.5866, -0.877 * 0.1145},
};
// RGB to XYZ, the four-digit matrix of IEC 61966-2-1, and the white of LAB
const double kXYZ[3][3] = {
    {0.4124, 0.3576, 0.1805},
    {0.2126, 0.7152, 0.0722},
    {0.0193, 0.1192, 0.9505},
};
const double kLabWhite[3] = {0.950456, 1., 1.088754};

void
invert3(const double m[3][3],
        double out[3][3])
{
    const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                       m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                       m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    out[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / det;
    out[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / det;
    out[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / det;
    out[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) / det;
    out[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / det;
    out[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / det;
    out[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / det;
    out[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / det;
    out[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / det;
}

void
mul3(const double m[3][3],
     const double v[3],
     double out[3])
{
    for (int r = 0; r < 3; ++r) {
        out[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2];
    }
}

struct Inverses
{
    double yuv[3][3];
    double xyz[3][3];

    Inverses()
    {
        invert3(kYUV, yuv);
        invert3(kXYZ, xyz);
    }
};

const Inverses&
inverses()
{
    static const Inverses inv;

    return inv;
}

// The CIE f and its inverse, with the linear branches (6.2)
const double kEps = 216. / 24389.;
const double kKappa = 24389. / 27.;

double
labF(double t)
{
    return (t > kEps) ? std::cbrt(t) : (kKappa * t + 16.) / 116.;
}

double
labFInverse(double f)
{
    return (f > 6. / 29.) ? f * f * f : (116. * f - 16.) / kKappa;
}

// SplitMix64 (MatchGrade.md, section 6.4)
std::uint64_t
splitMix64(std::uint64_t* state)
{
    std::uint64_t z = (*state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;

    return z ^ (z >> 31);
}

// The 1D transfer of one axis (MatchGrade.md, section 6.3): moves the projections a of the Source
// nodes, given the weights of both clouds and the projections b of the Target nodes.
// NOT-REFERENCE-MATCH: MatchGrade.md section 13, "Match Different Clip on real footage", "Match
// Different Clip with the log pre-LUT on clamped or sparse code tails" and "Match Different Clip's
// first iteration" (where the reference's transfer is not identified).
void
transfer1D(std::vector<double>* a,
           const std::vector<double>& wa,
           const std::vector<double>& b,
           const std::vector<double>& wb,
           int M)
{
    // the joint range of the nodes of positive weight
    double d0 = std::numeric_limits<double>::infinity();
    double d1 = -d0;
    for (std::size_t i = 0; i < a->size(); ++i) {
        if (wa[i] > 0.) {
            d0 = std::min(d0, (*a)[i]);
            d1 = std::max(d1, (*a)[i]);
        }
    }
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (wb[i] > 0.) {
            d0 = std::min(d0, b[i]);
            d1 = std::max(d1, b[i]);
        }
    }
    if ( !(d1 > d0) ) {
        // a single value: the identity along this axis (a choice of the plug-in)
        // NOT-REFERENCE-MATCH: MatchGrade.md section 13, "Rules that were not measured".
        return;
    }
    const double scale = (M - 1) / (d1 - d0);
    // tent histograms, inclusive cumulative sums in double precision, normalised
    auto cdf = [&](const std::vector<double>& v, const std::vector<double>& w) {
        std::vector<double> h(M, 0.);
        for (std::size_t i = 0; i < v.size(); ++i) {
            if ( !(w[i] > 0.) ) {
                continue;
            }
            const double u = (v[i] - d0) * scale;
            const int k = clampv(static_cast<int>( std::floor(u) ), 0, M - 2);
            const double t = u - k;
            h[k] += w[i] * (1. - t);
            h[k + 1] += w[i] * t;
        }
        for (int k = 1; k < M; ++k) {
            h[k] += h[k - 1];
        }
        const double last = h[M - 1];
        for (int k = 0; k < M; ++k) {
            h[k] /= last;
        }

        return h;
    };
    const std::vector<double> FS = cdf(*a, wa);
    const std::vector<double> FT = cdf(b, wb);
    // f_j: the leftmost grid coordinate where F_T, linear between grid points, reaches F_S(j)
    std::vector<double> f(M);
    for (int j = 0; j < M; ++j) {
        const int i = static_cast<int>( std::lower_bound(FT.begin(), FT.end(), FS[j]) - FT.begin() );
        if (i == 0) {
            f[j] = 0.;
        } else if (i >= M) {
            f[j] = M - 1.;
        } else {
            const double d = FT[i] - FT[i - 1];
            f[j] = i - 1 + ( (d > 0.) ? (FS[j] - FT[i - 1]) / d : 1. );
        }
    }
    // the polyline through (j, f_j), continued outside through the half-bin identity anchors
    for (double& y : *a) {
        const double u = (y - d0) * scale;
        double g;
        if (u < 0.) {
            g = f[0] + u * (f[0] + 0.5) / 0.5;
        } else if (u > M - 1) {
            g = f[M - 1] + ( u - (M - 1) ) * ( (M - 0.5) - f[M - 1] ) / 0.5;
        } else {
            const int k = std::min(static_cast<int>( std::floor(u) ), M - 2);
            const double t = u - k;
            g = f[k] + t * (f[k + 1] - f[k]);
        }
        y = d0 + g / scale;
    }
} // transfer1D

// The lattice weights of one clip's selected samples (6.1), in the pre-LUT's units.
std::vector<double>
splatWeights(const std::vector<float>& colours,
             const double lo[3],
             const double hi[3],
             int n,
             bool log)
{
    std::vector<double> W(static_cast<std::size_t>(n) * n * n, 0.);
    const std::size_t count = colours.size() / 3;
    for (std::size_t s = 0; s < count; ++s) {
        double x[3], f[3];
        int i[3];
        for (int c = 0; c < 3; ++c) {
            x[c] = log ? cineonCode(colours[3 * s + c]) : colours[3 * s + c];
        }
        lattice(lo, hi, n, x, i, f);
        for (int db = 0; db < 2; ++db) {
            for (int dg = 0; dg < 2; ++dg) {
                for (int dr = 0; dr < 2; ++dr) {
                    const double w = (dr ? f[0] : 1. - f[0]) * (dg ? f[1] : 1. - f[1]) * (db ? f[2] : 1. - f[2]);
                    W[(i[0] + dr) + static_cast<std::size_t>(n) * ( (i[1] + dg) + static_cast<std::size_t>(n) * (i[2] + db) )] += w;
                }
            }
        }
    }

    return W;
}

} // namespace

// NOT-REFERENCE-MATCH: MatchGrade.md section 13, "Match Different Clip in YUV and LAB".
void
toWorkingSpace(Colourspace space,
               const double rgb[3],
               double out[3])
{
    switch (space) {
    case Colourspace::eRGB:
        std::copy(rgb, rgb + 3, out);
        break;
    case Colourspace::eYUV:
        mul3(kYUV, rgb, out);
        break;
    case Colourspace::eLAB: {
        double xyz[3];
        mul3(kXYZ, rgb, xyz);
        const double fx = labF(xyz[0] / kLabWhite[0]);
        const double fy = labF(xyz[1] / kLabWhite[1]);
        const double fz = labF(xyz[2] / kLabWhite[2]);
        out[0] = 116. * fy - 16.;
        out[1] = 500. * (fx - fy);
        out[2] = 200. * (fy - fz);
        break;
    }
    }
}

void
fromWorkingSpace(Colourspace space,
                 const double in[3],
                 double rgb[3])
{
    switch (space) {
    case Colourspace::eRGB:
        std::copy(in, in + 3, rgb);
        break;
    case Colourspace::eYUV:
        mul3(inverses().yuv, in, rgb);
        break;
    case Colourspace::eLAB: {
        const double fy = (in[0] + 16.) / 116.;
        const double fx = fy + in[1] / 500.;
        const double fz = fy - in[2] / 200.;
        const double xyz[3] = {labFInverse(fx) * kLabWhite[0], labFInverse(fy) * kLabWhite[1], labFInverse(fz) * kLabWhite[2]};
        mul3(inverses().xyz, xyz, rgb);
        break;
    }
    }
}

void
basis(int k,
      double E[3][3])
{
    double u[3]; // uz, ux, uy, in units of pi/4
    int perm[3] = {0, 1, 2};
    if (k <= kBasisCount) {
        const Basis& b = kBases[k - 1];
        u[0] = b.uz;
        u[1] = b.ux;
        u[2] = b.uy;
        std::copy(b.perm, b.perm + 3, perm);
    } else {
        // E_{60+q}: the outputs 3q - 2, 3q - 1 and 3q of SplitMix64 from the state 0
        // NOT-REFERENCE-MATCH: MatchGrade.md section 13, "Match Different Clip's bases beyond E_60".
        std::uint64_t state = 0;
        const int q = k - kBasisCount;
        for (int m = 1; m <= 3 * q; ++m) {
            const std::uint64_t x = splitMix64(&state);
            if (m > 3 * q - 3) {
                u[m - (3 * q - 2)] = static_cast<double>(x >> 11) * (1. / 9007199254740992.);
            }
        }
    }
    double c[3], s[3];
    for (int i = 0; i < 3; ++i) {
        const double theta = OFXS_PI / 4. * u[i];
        c[i] = std::cos(theta);
        s[i] = std::sin(theta);
    }
    const double Rz[3][3] = {{c[0], -s[0], 0.}, {s[0], c[0], 0.}, {0., 0., 1.}};
    const double Rx[3][3] = {{1., 0., 0.}, {0., c[1], -s[1]}, {0., s[1], c[1]}};
    const double Ry[3][3] = {{c[2], 0., s[2]}, {0., 1., 0.}, {-s[2], 0., c[2]}};
    double ZX[3][3], R[3][3];
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            ZX[r][col] = Rz[r][0] * Rx[0][col] + Rz[r][1] * Rx[1][col] + Rz[r][2] * Rx[2][col];
        }
    }
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            R[r][col] = ZX[r][0] * Ry[0][col] + ZX[r][1] * Ry[1][col] + ZX[r][2] * Ry[2][col];
        }
    }
    // row r of R is row perm[r] of E_k
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            E[perm[r]][col] = R[r][col];
        }
    }
} // basis

Analysis
identityDifferent(const DifferentSamples& samples,
                  int n,
                  bool log)
{
    Analysis a;
    a.n = n;
    a.log = log;
    a.threshold = trustThreshold(samples.firstFramePixels, n);
    computeDomain(samples.source.domain, log, a.lo, a.hi);
    const std::vector<double> W = splatWeights(samples.source.selected, a.lo, a.hi, n, log);
    const std::size_t nodes = a.nodeCount();
    a.values.resize(3 * nodes);
    a.weights.resize(nodes);
    for (int k = 0; k < n; ++k) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const std::size_t node = i + static_cast<std::size_t>(n) * (j + static_cast<std::size_t>(n) * k);
                const int idx[3] = {i, j, k};
                for (int c = 0; c < 3; ++c) {
                    a.values[3 * node + c] = static_cast<float>( nodePosition(a.lo, a.hi, n, c, idx[c]) );
                }
                a.weights[node] = static_cast<float>(W[node]);
            }
        }
    }

    return a;
}

Analysis
analyzeDifferent(const DifferentSamples& samples,
                 int n,
                 bool log,
                 Colourspace space,
                 int iterations,
                 std::size_t* trustedCount)
{
    // the two clouds (6.1), in the pre-LUT's units (6.5)
    // NOT-REFERENCE-MATCH: MatchGrade.md section 13, "Rules that were not measured" (the Target's
    // domain over its masked-out pixels, its constant channels, the threshold's N from the Source).
    Analysis a = identityDifferent(samples, n, log);
    double tlo[3], thi[3];
    computeDomain(samples.target.domain, log, tlo, thi);
    const std::vector<double> WT = splatWeights(samples.target.selected, tlo, thi, n, log);
    const std::size_t nodes = a.nodeCount();
    // the Source's weights in double precision for the transfer (the stored ones are float32)
    const std::vector<double> WS = splatWeights(samples.source.selected, a.lo, a.hi, n, log);

    // the node positions in the working space (6.2)
    std::vector<double> ys(3 * nodes), yt(3 * nodes);
    for (int k = 0; k < n; ++k) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const std::size_t node = i + static_cast<std::size_t>(n) * (j + static_cast<std::size_t>(n) * k);
                const int idx[3] = {i, j, k};
                double ps[3], pt[3];
                for (int c = 0; c < 3; ++c) {
                    ps[c] = nodePosition(a.lo, a.hi, n, c, idx[c]);
                    pt[c] = nodePosition(tlo, thi, n, c, idx[c]);
                }
                toWorkingSpace(space, ps, &ys[3 * node]);
                toWorkingSpace(space, pt, &yt[3 * node]);
            }
        }
    }

    // the iterations (6.3, 6.4)
    std::vector<double> pa(nodes), pb(nodes);
    std::vector<double> delta(3 * nodes);
    for (int it = 1; it <= iterations; ++it) {
        double E[3][3];
        basis(it, E);
        for (int r = 0; r < 3; ++r) {
            for (std::size_t i = 0; i < nodes; ++i) {
                pa[i] = E[r][0] * ys[3 * i] + E[r][1] * ys[3 * i + 1] + E[r][2] * ys[3 * i + 2];
                pb[i] = E[r][0] * yt[3 * i] + E[r][1] * yt[3 * i + 1] + E[r][2] * yt[3 * i + 2];
            }
            std::vector<double> moved = pa;
            transfer1D(&moved, WS, pb, WT, n);
            for (std::size_t i = 0; i < nodes; ++i) {
                delta[3 * i + r] = moved[i] - pa[i];
            }
        }
        // y + E^T delta
        for (std::size_t i = 0; i < nodes; ++i) {
            const double* d = &delta[3 * i];
            for (int c = 0; c < 3; ++c) {
                ys[3 * i + c] += E[0][c] * d[0] + E[1][c] * d[1] + E[2][c] * d[2];
            }
        }
    }

    // back to RGB, once: the table
    std::size_t count = 0;
    for (std::size_t i = 0; i < nodes; ++i) {
        double rgb[3];
        fromWorkingSpace(space, &ys[3 * i], rgb);
        for (int c = 0; c < 3; ++c) {
            a.values[3 * i + c] = static_cast<float>(rgb[c]);
        }
        if (a.weights[i] > a.threshold) {
            ++count;
        }
    }
    if (trustedCount) {
        *trustedCount = count;
    }

    return a;
} // analyzeDifferent

void
clipDomain(const std::vector<float>& colours,
           bool log,
           double lo[3],
           double hi[3])
{
    computeDomain(colours, log, lo, hi);
}

std::string
analysisSummary(const char* task,
                const Analysis& a,
                std::size_t trusted)
{
    char buf[256];
    std::snprintf(buf, sizeof buf, "%s, %s pre-LUT, LUT Resolution %d: %zu of %zu nodes trusted.", task,
                  a.log ? "Logarithmic" : "Linear", a.n, trusted, a.nodeCount() );

    return buf;
}

} // namespace MatchGrade
