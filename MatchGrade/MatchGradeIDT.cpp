/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2026 The Natron Developers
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
 * MatchGrade's Match Different Clip (Pitié): the iterative distribution transfer, its transport
 * and its bake (MatchGrade.md, sections 12.1 to 12.6).
 *
 * A clean-room implementation of the colour distribution transfer of F. Pitié, A. Kokaram and
 * R. Dahyot (ICCV 2005, doi:10.1109/ICCV.2005.166; CVIU 2007, doi:10.1016/j.cviu.2006.11.011),
 * written from a specification; the authors' MATLAB implementation,
 * https://github.com/frcs/colour-transfer, is the origin of the method and is not used.
 */

#include "MatchGradeIDT.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>

#include "MatchGradeCore.h"
#include "MatchGradeIDTAxes.h"
#include "MatchGradeUtil.h"
#include "ofxsMacros.h" // OFXS_PI

namespace MatchGrade {

namespace {

// The fixed constants of the task (MatchGrade.md, section 12 and the appendix).
constexpr double kEps = std::numeric_limits<double>::epsilon(); // 2^-52
constexpr double kDamping = 1e-6;            // added to every histogram count
constexpr std::size_t kSubsetSize = 262144;  // 2^18 samples per clip
// the subset's generator states ([[maybe_unused]]: a build without the task has no analysis)
[[maybe_unused]] constexpr std::uint64_t kSourceState = 0;
[[maybe_unused]] constexpr std::uint64_t kTargetState = 1;
constexpr int kMaxBins = 1 << 20;            // the decoder's limit on N_b
constexpr std::size_t kCancelEvery = 65536;  // samples between two checks while histogramming

// U[0,1) and U(0,1] of a generator output (section 12.1).
inline double
uniformClosedOpen(std::uint64_t x)
{
    return static_cast<double>(x >> 11) * (1. / 9007199254740992.);
}

inline double
uniformOpenClosed(std::uint64_t x)
{
    return static_cast<double>( (x >> 11) + 1 ) * (1. / 9007199254740992.);
}

// The projection of x on the axis r, in the order of section 12.3.
inline double
project(const double r[3],
        const double x[3])
{
    return (r[0] * x[0] + r[1] * x[1]) + r[2] * x[2];
}

// The least-squares inverse of the axes R (K rows): (R^T R)^-1 R^T. False if R^T R is singular.
bool
leastSquaresInverse(int K,
                    const double R[kIdtMaxAxes][3],
                    double Rplus[3][kIdtMaxAxes])
{
    double G[3][3];
    for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 3; ++b) {
            double s = 0.;
            for (int p = 0; p < K; ++p) {
                s += R[p][a] * R[p][b];
            }
            G[a][b] = s;
        }
    }
    // the cofactors, and the determinant along the first row
    double C[3][3];
    for (int a = 0; a < 3; ++a) {
        const int a1 = (a + 1) % 3, a2 = (a + 2) % 3;
        for (int b = 0; b < 3; ++b) {
            const int b1 = (b + 1) % 3, b2 = (b + 2) % 3;
            C[a][b] = G[a1][b1] * G[a2][b2] - G[a1][b2] * G[a2][b1];
        }
    }
    const double det = (G[0][0] * C[0][0] + G[0][1] * C[0][1]) + G[0][2] * C[0][2];
    if ( (det == 0.) || !std::isfinite(det) ) {
        return false;
    }
    double Ginv[3][3];
    for (int a = 0; a < 3; ++a) {
        for (int b = 0; b < 3; ++b) {
            Ginv[a][b] = C[b][a] / det; // the adjugate is the transposed cofactor matrix
        }
    }
    for (int a = 0; a < 3; ++a) {
        for (int p = 0; p < K; ++p) {
            Rplus[a][p] = (Ginv[a][0] * R[p][0] + Ginv[a][1] * R[p][1]) + Ginv[a][2] * R[p][2];
        }
    }

    return true;
}

// The 1D transfer of one axis (section 12.2): fills pass->d0[p], pass->d1[p] and the N_b map
// values of axis p from the projections s (Source) and t (Target). False if cancelled.
bool
transferAxis(const std::vector<double>& s,
             const std::vector<double>& t,
             int p,
             IdtPass* pass,
             const std::function<bool()>& cancelled)
{
    const int N = pass->bins;
    double lo = s[0], hi = s[0];
    for (double v : s) {
        lo = (std::min)(lo, v);
        hi = (std::max)(hi, v);
    }
    for (double v : t) {
        lo = (std::min)(lo, v);
        hi = (std::max)(hi, v);
    }
    const double d0 = lo - kEps;
    const double d1 = hi + kEps;
    pass->d0[p] = d0;
    pass->d1[p] = d1;

    // the bin centres and the N_b - 1 edges between them
    std::vector<double> u(N), e(N - 1);
    for (int k = 0; k < N; ++k) {
        u[k] = ( static_cast<double>(k) / static_cast<double>(N - 1) ) * (d1 - d0) + d0;
    }
    for (int k = 0; k + 1 < N; ++k) {
        e[k] = u[k] + (u[k + 1] - u[k]) / 2.;
    }

    // the histograms: a projection falls in the bin whose index is the number of edges strictly
    // below it
    auto histogram = [&](const std::vector<double>& v, std::vector<double>* F) {
        std::vector<std::size_t> h(N, 0);
        for (std::size_t i = 0; i < v.size(); ++i) {
            if ( (i % kCancelEvery == 0) && (i > 0) && cancelled() ) {
                return false;
            }
            const std::size_t b = std::lower_bound(e.begin(), e.end(), v[i]) - e.begin();
            ++h[b];
        }
        // the damped running sums, then the cumulative distribution
        F->resize(N);
        double c = 0.;
        for (int k = 0; k < N; ++k) {
            const double term = static_cast<double>(h[k]) + kDamping;
            c = c + term;
            (*F)[k] = c;
        }
        for (int k = 0; k < N; ++k) {
            (*F)[k] = (*F)[k] / c;
        }

        return true;
    };
    std::vector<double> FS, FT;
    if ( !histogram(s, &FS) || !histogram(t, &FT) ) {
        return false;
    }

    // the inverse Target distribution at the Source distribution's values, in bin coordinates
    double* f = &pass->f[static_cast<std::size_t>(p) * N];
    for (int k = 0; k < N; ++k) {
        const double x = FS[k];
        if ( !(x > FT[0]) ) {
            f[k] = 0.;
        } else if (x >= FT[N - 1]) {
            f[k] = N - 1;
        } else {
            // j: the largest index with FT[j] <= x, so 0 <= j <= N - 2
            const int j = static_cast<int>( std::upper_bound(FT.begin(), FT.end(), x) - FT.begin() ) - 1;
            const double slope = ( static_cast<double>(j + 1) - static_cast<double>(j) ) / (FT[j + 1] - FT[j]);
            f[k] = slope * (x - FT[j]) + static_cast<double>(j);
        }
    }

    return true;
} // transferAxis

// The six axes of the first Random iteration: the RGB axes, then the rows of B_6.
void
randomFirstAxes(double R1[6][3])
{
    const double a = 2. / 3., b = -1. / 3.;
    const double B[6][3] = {
        {1., 0., 0.}, {0., 1., 0.}, {0., 0., 1.},
        {a, a, b}, {a, b, a}, {b, a, a},
    };
    std::copy(&B[0][0], &B[0][0] + 18, &R1[0][0]);
}

// The axes of the next Random iteration after the first: R_1 Q, with Q drawn from state.
void
randomNextAxes(std::uint64_t* state,
               double R[6][3])
{
    double Q[3][3];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            const double u1 = uniformOpenClosed( splitMix64(state) );
            const double u2 = uniformOpenClosed( splitMix64(state) );
            Q[r][c] = std::sqrt(-2. * std::log(u1) ) * std::cos(2. * OFXS_PI * u2);
        }
    }
    // Gram-Schmidt on the rows, in order
    for (int j = 0; j < 3; ++j) {
        for (int k = 0; k < j; ++k) {
            const double d = (Q[j][0] * Q[k][0] + Q[j][1] * Q[k][1]) + Q[j][2] * Q[k][2];
            for (int c = 0; c < 3; ++c) {
                Q[j][c] = Q[j][c] - d * Q[k][c];
            }
        }
        const double norm = std::sqrt( (Q[j][0] * Q[j][0] + Q[j][1] * Q[j][1]) + Q[j][2] * Q[j][2] );
        for (int c = 0; c < 3; ++c) {
            Q[j][c] = Q[j][c] / norm;
        }
    }
    double R1[6][3];
    randomFirstAxes(R1);
    for (int p = 0; p < 6; ++p) {
        for (int k = 0; k < 3; ++k) {
            R[p][k] = (R1[p][0] * Q[0][k] + R1[p][1] * Q[1][k]) + R1[p][2] * Q[2][k];
        }
    }
}

// The working-space encoding of a linear colour, and its decoding.
inline void
encode(bool acescct,
       const double x[3],
       double w[3])
{
    for (int c = 0; c < 3; ++c) {
        w[c] = acescct ? idtEncodeACEScct(x[c]) : x[c];
    }
}

inline void
decode(bool acescct,
       const double w[3],
       double x[3])
{
    for (int c = 0; c < 3; ++c) {
        x[c] = acescct ? idtDecodeACEScct(w[c]) : w[c];
    }
}

// The kept samples of a clip (section 12.1), encoded to the working space: 3 doubles each.
[[maybe_unused]] std::vector<double>
encodedSubset(const std::vector<float>& selected,
              std::uint64_t state,
              bool acescct)
{
    const std::size_t count = selected.size() / 3;
    std::vector<double> out;
    auto add = [&](std::size_t i) {
        const double x[3] = { selected[3 * i], selected[3 * i + 1], selected[3 * i + 2] };
        double w[3];
        encode(acescct, x, w);
        out.insert(out.end(), w, w + 3);
    };
    if (count <= kSubsetSize) {
        out.reserve(3 * count);
        for (std::size_t i = 0; i < count; ++i) {
            add(i);
        }
    } else {
        out.reserve(3 * kSubsetSize);
        for (std::size_t i : idtSubset(count, state)) {
            add(i);
        }
    }

    return out;
}

} // namespace

////////////////////////////////////////////////////////////////////////////////
// One iteration

bool
IdtPass::prepare()
{
    const int N = bins;
    centres.resize(static_cast<std::size_t>(axes) * N);
    for (int p = 0; p < axes; ++p) {
        for (int k = 0; k < N; ++k) {
            centres[static_cast<std::size_t>(p) * N + k] =
                ( static_cast<double>(k) / static_cast<double>(N - 1) ) * (d1[p] - d0[p]) + d0[p];
        }
    }

    return leastSquaresInverse(axes, R, Rplus);
}

double
IdtPass::map(int p,
             double v) const
{
    const int N = bins;
    const double* u = &centres[static_cast<std::size_t>(p) * N];
    const double* fp = &f[static_cast<std::size_t>(p) * N];
    const double vbar = (std::min)( (std::max)(v, d0[p]), d1[p] );
    // the piecewise-linear interpolation of (u_k, f_k) at vbar
    double ft;
    if ( !(vbar > u[0]) ) {
        ft = fp[0];
    } else if (vbar >= u[N - 1]) {
        ft = fp[N - 1];
    } else {
        int j = static_cast<int>(std::upper_bound(u, u + N, vbar) - u) - 1;
        j = (std::min)( (std::max)(j, 0), N - 2 );
        const double sigma = (fp[j + 1] - fp[j]) / (u[j + 1] - u[j]);
        ft = sigma * (vbar - u[j]) + fp[j];
    }
    // back to the axis, and the translation outside the range
    return ( (ft / static_cast<double>(N - 1) ) * (d1[p] - d0[p]) + d0[p] ) + (v - vbar);
}

void
IdtPass::move(double x[3]) const
{
    double m[kIdtMaxAxes];
    for (int p = 0; p < axes; ++p) {
        const double v = project(R[p], x);
        m[p] = map(p, v) - v;
    }
    for (int a = 0; a < 3; ++a) {
        double delta = 0.;
        for (int p = 0; p < axes; ++p) {
            delta += Rplus[a][p] * m[p];
        }
        x[a] = relaxation * delta + x[a];
    }
}

////////////////////////////////////////////////////////////////////////////////
// The stored transport (section 12.5)

std::vector<unsigned char>
IdtMap::encode() const
{
    std::vector<unsigned char> b;
    putU32(&b, _acescct ? 1u : 0u);
    putU32( &b, static_cast<std::uint32_t>( _passes.size() ) );
    for (const IdtPass& p : _passes) {
        putU32( &b, static_cast<std::uint32_t>(p.axes) );
        putU32( &b, static_cast<std::uint32_t>(p.bins) );
        putF64(&b, p.relaxation);
        for (int a = 0; a < p.axes; ++a) {
            for (int c = 0; c < 3; ++c) {
                putF64(&b, p.R[a][c]);
            }
        }
        for (int a = 0; a < p.axes; ++a) {
            putF64(&b, p.d0[a]);
        }
        for (int a = 0; a < p.axes; ++a) {
            putF64(&b, p.d1[a]);
        }
        for (double v : p.f) {
            putF64(&b, v);
        }
    }

    return b;
}

bool
IdtMap::decode(const std::vector<unsigned char>& tail)
{
    _passes.clear();
#ifdef MATCHGRADE_NO_PITIE
    // the task is not part of this build: its tail is never read (MatchGrade.md, section 12)
    (void)tail;

    return false;
#else
    const unsigned char* q = tail.data();
    const unsigned char* const end = tail.data() + tail.size();
    auto avail = [&](std::size_t k) { return static_cast<std::size_t>(end - q) >= k; };
    if ( !avail(8) ) {
        return false;
    }
    const std::uint32_t space = getU32(q);
    const std::uint32_t count = getU32(q + 4);
    q += 8;
    if (space > 1) {
        return false;
    }
    std::vector<IdtPass> passes;
    for (std::uint32_t it = 0; it < count; ++it) {
        if ( !avail(16) ) {
            return false;
        }
        IdtPass p;
        const std::uint32_t K = getU32(q);
        const std::uint32_t N = getU32(q + 4);
        if ( (K < 1) || (K > static_cast<std::uint32_t>(kIdtMaxAxes)) || (N < 2) ||
             (N > static_cast<std::uint32_t>(kMaxBins)) ) {
            return false;
        }
        p.axes = static_cast<int>(K);
        p.bins = static_cast<int>(N);
        p.relaxation = getF64(q + 8);
        q += 16;
        const std::size_t doubles = 3 * static_cast<std::size_t>(K) + 2 * static_cast<std::size_t>(K) +
                                    static_cast<std::size_t>(K) * N;
        if ( !avail(8 * doubles) ) {
            return false;
        }
        bool ok = std::isfinite(p.relaxation);
        for (int a = 0; a < p.axes; ++a) {
            for (int c = 0; c < 3; ++c) {
                p.R[a][c] = getF64(q);
                q += 8;
                ok = ok && std::isfinite(p.R[a][c]);
            }
        }
        for (int a = 0; a < p.axes; ++a) {
            p.d0[a] = getF64(q);
            q += 8;
        }
        for (int a = 0; a < p.axes; ++a) {
            p.d1[a] = getF64(q);
            q += 8;
            // d1 == d0 is accepted: the fit makes such a range when the margin rounds away
            // (MatchGrade.md, section 12.2), and map() is then the identity on that axis.
            ok = ok && std::isfinite(p.d0[a]) && std::isfinite(p.d1[a]) && (p.d1[a] >= p.d0[a]);
        }
        p.f.resize(static_cast<std::size_t>(K) * N);
        for (double& v : p.f) {
            v = getF64(q);
            q += 8;
            ok = ok && std::isfinite(v);
        }
        if ( !ok || !p.prepare() ) {
            return false;
        }
        passes.push_back( std::move(p) );
    }
    if (q != end) {
        return false;
    }
    _acescct = (space == 1);
    _passes = std::move(passes);

    return true;
#endif // ifdef MATCHGRADE_NO_PITIE
} // IdtMap::decode

void
IdtMap::moveEncoded(double w[3]) const
{
    for (const IdtPass& p : _passes) {
        p.move(w);
    }
}

void
IdtMap::apply(const double x[3],
              double y[3]) const
{
    if ( !std::isfinite(x[0]) || !std::isfinite(x[1]) || !std::isfinite(x[2]) ) {
        y[0] = y[1] = y[2] = std::numeric_limits<double>::quiet_NaN();

        return;
    }
    double w[3];
    MatchGrade::encode(_acescct, x, w);
    moveEncoded(w);
    MatchGrade::decode(_acescct, w, y);
}

////////////////////////////////////////////////////////////////////////////////
// The pieces of the analysis

std::vector<std::size_t>
idtSubset(std::size_t count,
          std::uint64_t state)
{
    if (count <= kSubsetSize) {
        std::vector<std::size_t> idx(count);
        for (std::size_t i = 0; i < count; ++i) {
            idx[i] = i;
        }

        return idx;
    }
    // The first 2^18 entries of a partial Fisher-Yates shuffle of 0..count-1, holding only the
    // entries that moved: position i holds displaced[i] if it is there, i otherwise. Step m reads
    // positions m and j >= m, and later steps read only positions above m.
    std::vector<std::size_t> idx(kSubsetSize);
    std::unordered_map<std::size_t, std::size_t> displaced;
    displaced.reserve(kSubsetSize);
    auto at = [&displaced](std::size_t i) {
        const auto e = displaced.find(i);

        return e == displaced.end() ? i : e->second;
    };
    for (std::size_t m = 0; m < kSubsetSize; ++m) {
        const double u = uniformClosedOpen( splitMix64(&state) );
        const std::size_t j = m + static_cast<std::size_t>( std::floor( u * static_cast<double>(count - m) ) );
        const std::size_t atJ = at(j);
        displaced[j] = at(m);
        idx[m] = atJ;
    }

    return idx;
}

double
idtEncodeACEScct(double x)
{
    if (x <= 0.0078125) { // 2^-7
        return 10.5402377416545 * x + 0.0729055341958355;
    }

    return (std::log2(x) + 9.72) / 17.52;
}

double
idtDecodeACEScct(double y)
{
    if (y <= 0.155251141552511) {
        return (y - 0.0729055341958355) / 10.5402377416545;
    }

    return (std::min)(std::exp2(y * 17.52 - 9.72), 65504.);
}

std::vector<double>
idtRandomAxes(int count,
              std::uint64_t seed)
{
    std::vector<double> out;
    std::uint64_t state = seed;
    for (int it = 0; it < count; ++it) {
        double R[6][3];
        if (it == 0) {
            randomFirstAxes(R);
        } else {
            randomNextAxes(&state, R);
        }
        out.insert(out.end(), &R[0][0], &R[0][0] + 18);
    }

    return out;
}

IdtStatus
idtFit(std::vector<double>* source,
       const std::vector<double>& target,
       const IdtSettings& settings,
       const std::function<bool(double)>& cancelled,
       IdtMap* map)
{
    map->reset(settings.acescct);
    const std::size_t NS = source->size() / 3;
    const std::size_t NT = target.size() / 3;
    if ( (NS == 0) || (NT == 0) ) {
        return IdtStatus::eOK; // no transfer, the identity transport: the parameters are not checked
    }
    const int I = settings.iterations;
    if ( (I < 0) || (!settings.random && (I > kIdtOptimisedBases) ) || (settings.bins < 2) ||
         (settings.bins > kMaxBins) || !std::isfinite(settings.relaxation) || (settings.relaxation < 0.) ) {
        return IdtStatus::eInvalid;
    }
    std::uint64_t state = settings.seed;
    std::vector<double> s(NS), t(NT);
    for (int it = 0; it < I; ++it) {
        IdtPass pass;
        pass.bins = settings.bins;
        pass.relaxation = settings.relaxation;
        if (settings.random) {
            pass.axes = 6;
            if (it == 0) {
                randomFirstAxes(pass.R);
            } else {
                randomNextAxes(&state, pass.R);
            }
        } else {
            pass.axes = 3;
            for (int p = 0; p < 3; ++p) {
                for (int c = 0; c < 3; ++c) {
                    pass.R[p][c] = kIdtOptimisedAxes[it][3 * p + c];
                }
            }
        }
        // refuse singular axes before the histograms; prepare() computes pass.Rplus again below
        double Rplus[3][kIdtMaxAxes];
        if ( !leastSquaresInverse(pass.axes, pass.R, Rplus) ) {
            return IdtStatus::eInvalid;
        }
        pass.f.resize(static_cast<std::size_t>(pass.axes) * pass.bins);
        for (int p = 0; p < pass.axes; ++p) {
            const double done = 0.9 * (it * pass.axes + p) / (static_cast<double>(I) * pass.axes);
            auto stop = [&cancelled, done]() { return cancelled(done); };
            if ( stop() ) {
                return IdtStatus::eAborted;
            }
            // the projections of the samples as they are at the start of the iteration
            for (std::size_t i = 0; i < NS; ++i) {
                s[i] = project(pass.R[p], &(*source)[3 * i]);
            }
            for (std::size_t i = 0; i < NT; ++i) {
                t[i] = project(pass.R[p], &target[3 * i]);
            }
            if ( !transferAxis(s, t, p, &pass, stop) ) {
                return IdtStatus::eAborted;
            }
        }
        if ( !pass.prepare() ) {
            return IdtStatus::eInvalid;
        }
        // every Source sample moves once all the axes are done
        for (std::size_t i = 0; i < NS; ++i) {
            pass.move(&(*source)[3 * i]);
        }
        map->append( std::move(pass) );
    }

    return IdtStatus::eOK;
} // idtFit

bool
idtBake(const IdtMap& map,
        int n,
        bool log,
        const double lo[3],
        const double hi[3],
        const std::function<bool(double)>& cancelled,
        std::vector<float>* values)
{
    // the linear value of node i along channel c
    std::vector<double> lin[3];
    for (int c = 0; c < 3; ++c) {
        lin[c].resize(n);
        for (int i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(n - 1);
            const double v = lo[c] + t * (hi[c] - lo[c]);
            lin[c][i] = log ? cineonLin(v) : v;
        }
    }
    const std::size_t nn = static_cast<std::size_t>(n);
    values->assign(3 * nn * nn * nn, 0.f);
    for (int k = 0; k < n; ++k) {
        if ( cancelled(0.9 + 0.1 * k / n) ) {
            return false;
        }
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const double x[3] = { lin[0][i], lin[1][j], lin[2][k] };
                double y[3];
                map.apply(x, y);
                const std::size_t node = i + nn * (j + nn * k);
                for (int c = 0; c < 3; ++c) {
                    (*values)[3 * node + c] = static_cast<float>( log ? cineonCode(y[c]) : y[c] );
                }
            }
        }
    }

    return true;
}

IdtStatus
analyzeIdt(const DifferentSamples& samples,
           int n,
           bool log,
           const IdtSettings& settings,
           const std::function<bool(double)>& cancelled,
           Analysis* out)
{
#ifdef MATCHGRADE_NO_PITIE
    // the task is not part of this build (MatchGrade.md, section 12)
    (void)samples;
    (void)n;
    (void)log;
    (void)settings;
    (void)cancelled;
    (void)out;

    return IdtStatus::eInvalid;
#else
    std::vector<double> source = encodedSubset(samples.source.selected, kSourceState, settings.acescct);
    const std::vector<double> target = encodedSubset(samples.target.selected, kTargetState, settings.acescct);
    IdtMap map;
    const IdtStatus st = idtFit(&source, target, settings, cancelled, &map);
    if (st != IdtStatus::eOK) {
        return st;
    }
    Analysis a;
    a.n = n;
    a.log = log;
    a.threshold = 0;
    clipDomain(samples.source.domain, log, a.lo, a.hi);
    if ( !idtBake(map, n, log, a.lo, a.hi, cancelled, &a.values) ) {
        return IdtStatus::eAborted;
    }
    a.weights.assign(a.nodeCount(), 1.f);
    a.transport = map.encode();
    *out = std::move(a);

    return IdtStatus::eOK;
#endif
} // analyzeIdt

} // namespace MatchGrade
