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
 * MatchGrade's Match Different Clip (Pitié): the regraining (MatchGrade.md, section 12.7).
 *
 * A clean-room implementation of the regraining of F. Pitié, A. Kokaram and R. Dahyot (CVMP 2005;
 * CVIU 2007, doi:10.1016/j.cviu.2006.11.011, section 4, equations 11 to 14), written from a
 * specification; the authors' MATLAB implementation, https://github.com/frcs/colour-transfer, is
 * the origin of the method (its constants and its pyramid schedule) and is not used.
 */

#include "MatchGradeRegrain.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>

namespace MatchGrade {

namespace {

constexpr double kEps = std::numeric_limits<double>::epsilon(); // 2^-52
constexpr int kMaxLevel = 5;                                      // six levels at most
constexpr int kLevelIterations[kMaxLevel + 1] = {4, 16, 32, 64, 64, 64};
constexpr int kMinHalf = 20;                                      // a coarser level needs halves above this

// The regraining's input domain: 0 for a non-finite value, else the sRGB encoding of the value
// clamped to [0, 1], rounded to float.
[[maybe_unused]] float
toDomain(float v)
{
    if ( !std::isfinite(v) ) {
        return 0.f;
    }
    const double d = (std::min)( (std::max)(static_cast<double>(v), 0.), 1. );
    const double e = (d <= 0.0031308) ? 12.92 * d : 1.055 * std::pow(d, 1. / 2.4) - 0.055;

    return static_cast<float>(e);
}

// The sRGB decoding of a float value, in double, rounded to float.
[[maybe_unused]] float
fromDomain(float v)
{
    const double d = v;
    const double x = (d <= 0.04045) ? d / 12.92 : std::pow( (d + 0.055) / 1.055, 2.4 );

    return static_cast<float>(x);
}

// The taps of a 1D bilinear resize from N to N2 samples: for each output sample, its input
// indices and normalised weights.
struct Taps
{
    int count = 0;              // taps per output sample
    std::vector<int> index;     // N2 * count, 0-based, mirrored into [0, N)
    std::vector<double> weight; // N2 * count
};

Taps
resizeTaps(int N,
           int N2)
{
    const double s = static_cast<double>(N2) / static_cast<double>(N);
    const bool shrink = (s < 1.);
    const double width = shrink ? 2. / s : 2.;
    Taps t;
    t.count = static_cast<int>( std::ceil(width) ) + 2;
    t.index.resize(static_cast<std::size_t>(N2) * t.count);
    t.weight.resize(static_cast<std::size_t>(N2) * t.count);
    auto kernel = [](double z) { return (std::max)(0., 1. - std::fabs(z) ); };
    for (int o = 1; o <= N2; ++o) {
        const double mu = o / s + 0.5 * (1. - 1. / s);       // 1-based input coordinate
        const double left = std::floor(mu - width / 2.);
        double* w = &t.weight[static_cast<std::size_t>(o - 1) * t.count];
        int* idx = &t.index[static_cast<std::size_t>(o - 1) * t.count];
        double sum = 0.;
        for (int p = 0; p < t.count; ++p) {
            const double q = left + p;
            w[p] = shrink ? s * kernel( s * (mu - q) ) : kernel(mu - q);
            sum += w[p];
            // symmetric padding: the edge sample repeated once
            long long m = ( static_cast<long long>(q) - 1 ) % (2LL * N);
            if (m < 0) {
                m += 2LL * N;
            }
            idx[p] = static_cast<int>( (m < N) ? m : 2LL * N - 1 - m );
        }
        for (int p = 0; p < t.count; ++p) {
            w[p] = w[p] / sum;
        }
    }

    return t;
}

// The weights psi and phi of one level: equations 14 and 12 of the CVIU paper, scaled as in the
// authors' code (MatchGrade.md, section 12.7).
void
levelWeights(const std::vector<double>& I0,
             int w,
             int h,
             int level,
             double smoothness,
             std::vector<double>* psi,
             std::vector<double>* phi)
{
    const std::size_t count = static_cast<std::size_t>(w) * h;
    psi->resize(count);
    phi->resize(count);
    const double levelFactor = std::ldexp(1., -level);
    const double sm = (std::max)(smoothness, kEps);
    for (int y = 0; y < h; ++y) {
        const int yu = (std::max)(y - 1, 0), yd = (std::min)(y + 1, h - 1);
        for (int x = 0; x < w; ++x) {
            const int xl = (std::max)(x - 1, 0), xr = (std::min)(x + 1, w - 1);
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            double sum = 0.;
            for (int a = 0; a < 3; ++a) {
                const double gx = I0[3 * (static_cast<std::size_t>(y) * w + xr) + a] -
                                  I0[3 * (static_cast<std::size_t>(y) * w + xl) + a];
                const double gy = I0[3 * (static_cast<std::size_t>(yd) * w + x) + a] -
                                  I0[3 * (static_cast<std::size_t>(yu) * w + x) + a];
                sum += gx * gx + gy * gy;
            }
            const double g = std::sqrt(sum);
            (*psi)[i] = (std::min)(256. * g / 5., 1.);
            (*phi)[i] = ( 30. / (1. + 10. * g / sm) ) * levelFactor;
        }
    }
}

// The Jacobi iterations of one level, on J in place. False if aborted.
bool
levelIterations(const std::vector<double>& I0,
                const std::vector<double>& IR,
                int w,
                int h,
                int level,
                double smoothness,
                const std::function<bool()>& aborted,
                std::vector<double>* J)
{
    std::vector<double> psi, phi;
    levelWeights(I0, w, h, level, smoothness, &psi, &phi);
    std::vector<double> next( J->size() );
    for (int it = 0; it < kLevelIterations[level]; ++it) {
        if ( aborted() ) {
            return false;
        }
        const std::vector<double>& Jc = *J;
        for (int y = 0; y < h; ++y) {
            const int yu = (std::max)(y - 1, 0), yd = (std::min)(y + 1, h - 1);
            for (int x = 0; x < w; ++x) {
                const int xl = (std::max)(x - 1, 0), xr = (std::min)(x + 1, w - 1);
                const std::size_t c = static_cast<std::size_t>(y) * w + x;
                // the neighbours: right, down (towards the bottom row), left, up
                const std::size_t q[4] = {
                    static_cast<std::size_t>(y) * w + xr, static_cast<std::size_t>(yd) * w + x,
                    static_cast<std::size_t>(y) * w + xl, static_cast<std::size_t>(yu) * w + x,
                };
                double phiBar[4];
                for (int k = 0; k < 4; ++k) {
                    phiBar[k] = (phi[q[k]] + phi[c]) / 2.;
                }
                const double den = ( ( ( (psi[c] + phiBar[0]) + phiBar[1] ) + phiBar[2] ) + phiBar[3] ) + kEps;
                for (int a = 0; a < 3; ++a) {
                    double num = psi[c] * IR[3 * c + a];
                    for (int k = 0; k < 4; ++k) {
                        num += phiBar[k] * ( (Jc[3 * q[k] + a] - I0[3 * q[k] + a]) + I0[3 * c + a] );
                    }
                    next[3 * c + a] = (num / den) * (1. - 0.2) + 0.2 * Jc[3 * c + a];
                }
            }
        }
        J->swap(next);
    }

    return true;
}

// The solution J at a level and every coarser one (section 12.7), J holding the starting value.
[[maybe_unused]] bool
solveLevel(const std::vector<double>& I0,
           const std::vector<double>& IR,
           int w,
           int h,
           int level,
           double smoothness,
           const std::function<bool()>& aborted,
           std::vector<double>* J)
{
    const int w2 = (w + 1) / 2, h2 = (h + 1) / 2;
    if ( (level < kMaxLevel) && (w2 > kMinHalf) && (h2 > kMinHalf) ) {
        std::vector<double> I0c, IRc, Jc;
        regrainResize(I0, w, h, w2, h2, &I0c);
        regrainResize(IR, w, h, w2, h2, &IRc);
        regrainResize(*J, w, h, w2, h2, &Jc);
        if ( !solveLevel(I0c, IRc, w2, h2, level + 1, smoothness, aborted, &Jc) ) {
            return false;
        }
        // the coarser solution, resized up, replaces this level's J
        regrainResize(Jc, w2, h2, w, h, J);
    }

    return levelIterations(I0, IR, w, h, level, smoothness, aborted, J);
}

} // namespace

void
regrainResize(const std::vector<double>& in,
              int W,
              int H,
              int W2,
              int H2,
              std::vector<double>* out)
{
    // along the vertical axis first (each column, H to H2), then along the horizontal axis
    const Taps tv = resizeTaps(H, H2);
    std::vector<double> mid(static_cast<std::size_t>(3) * W * H2);
    for (int o = 0; o < H2; ++o) {
        const int* idx = &tv.index[static_cast<std::size_t>(o) * tv.count];
        const double* wt = &tv.weight[static_cast<std::size_t>(o) * tv.count];
        for (int x = 0; x < W; ++x) {
            for (int a = 0; a < 3; ++a) {
                double s = 0.;
                for (int p = 0; p < tv.count; ++p) {
                    s += wt[p] * in[3 * (static_cast<std::size_t>(idx[p]) * W + x) + a];
                }
                mid[3 * (static_cast<std::size_t>(o) * W + x) + a] = s;
            }
        }
    }
    const Taps th = resizeTaps(W, W2);
    out->assign(static_cast<std::size_t>(3) * W2 * H2, 0.);
    for (int y = 0; y < H2; ++y) {
        for (int o = 0; o < W2; ++o) {
            const int* idx = &th.index[static_cast<std::size_t>(o) * th.count];
            const double* wt = &th.weight[static_cast<std::size_t>(o) * th.count];
            for (int a = 0; a < 3; ++a) {
                double s = 0.;
                for (int p = 0; p < th.count; ++p) {
                    s += wt[p] * mid[3 * (static_cast<std::size_t>(y) * W + idx[p]) + a];
                }
                (*out)[3 * (static_cast<std::size_t>(y) * W2 + o) + a] = s;
            }
        }
    }
}

IdtStatus
regrainGraded(const std::vector<float>& source,
              const std::vector<float>& graded,
              int w,
              int h,
              double smoothness,
              const std::function<bool()>& aborted,
              std::vector<float>* out)
{
#ifndef MATCHGRADE_NO_PITIE
    assert( (w >= 0) && (h >= 0) && (source.size() == static_cast<std::size_t>(3) * w * h) &&
            (graded.size() == source.size()) );
    if ( (smoothness > 0.) && (w > 0) && (h > 0) ) {
        // the frames in the regraining's domain: float values, then double
        const std::size_t n = static_cast<std::size_t>(3) * w * h;
        std::vector<double> I0(n), IR(n);
        for (std::size_t i = 0; i < n; ++i) {
            I0[i] = toDomain(source[i]);
            IR[i] = toDomain(graded[i]);
        }
        std::vector<double> J = I0;
        if ( !solveLevel(I0, IR, w, h, 0, smoothness, aborted, &J) ) {
            return IdtStatus::eAborted;
        }
        out->resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const float g = graded[i];
            (*out)[i] = ( (g >= 0.f) && (g <= 1.f) ) ? fromDomain( static_cast<float>(J[i]) ) : g;
        }

        return IdtStatus::eOK;
    }
#else
    (void)source;
    (void)w;
    (void)h;
    (void)smoothness;
    (void)aborted;
#endif
    // Smoothness 0 (or a build without the task): the graded frame, unchanged
    *out = graded;

    return IdtStatus::eOK;
} // regrainGraded

} // namespace MatchGrade
