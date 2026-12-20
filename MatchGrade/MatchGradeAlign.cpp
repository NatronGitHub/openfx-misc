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
 * Align Target to Source (MatchGradeAlign.h). The step numbers are those of MatchGrade.md's
 * appendix "The alignment, step by step". Images are row-major, rows from the bottom (y up).
 */

#include "MatchGradeAlign.h"
#include "MatchGradeUtil.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <numeric>

#include "pocketfft_hdronly.h"

#include "ofxsMacros.h" // OFXS_PI

namespace MatchGrade {

namespace {

typedef std::complex<double> cplx;

constexpr double kInset = 2.;        // the filter's support (steps 7 and 12)
constexpr int kMaxDim = 1024;        // step 1
constexpr int kMapN = 128;           // the log-log and log-polar maps (step 4)
constexpr int kAngles = 180;
constexpr double kFminBins = 4.;
constexpr double kFmax = 0.40;
constexpr double kScaleMax = 2.;     // |ln s| <= ln 2
constexpr double kTaper = 0.25;      // the translation's Tukey window (step 5)
constexpr int kMaxSamples = 65536;   // the refinement's samples (step 7)
constexpr int kPhotoDeg = 3;         // the cubic Q
constexpr double kNoiseFloor = 0.01; // step 10
// section 10's thresholds
constexpr double kThrZncc = 0.5;
constexpr double kThrCond = 1500.;
constexpr double kThrSigma = 0.1;
constexpr double kThrPsr = 8.;
constexpr double kAmbK = 1.5;
constexpr double kAmbEps = 0.01;
constexpr double kAmbOverlap = 0.7;
constexpr double kThrRotDeg = 0.5;
constexpr double kMinOverlap = 0.2;

// A real image, row-major, rows from the bottom.
struct Grid
{
    int w = 0, h = 0;
    std::vector<double> v;

    Grid() {}
    Grid(int w_, int h_, double fill = 0.) : w(w_), h(h_), v(static_cast<std::size_t>(w_) * h_, fill) {}
    double& at(int x, int y) { return v[static_cast<std::size_t>(y) * w + x]; }
    double at(int x, int y) const { return v[static_cast<std::size_t>(y) * w + x]; }
};

// x0, x1, y0, y1 (half-open), as the prototype's boxes
struct Box
{
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    int width() const { return x1 - x0; }
    int height() const { return y1 - y0; }
};

// numpy.percentile's default (linear) of an unsorted copy
double
percentile(std::vector<double> a, double q)
{
    std::sort(a.begin(), a.end());
    const double pos = q / 100. * (a.size() - 1);
    const std::size_t i = static_cast<std::size_t>( std::floor(pos) );
    const double f = pos - i;
    if (i + 1 >= a.size()) {
        return a.back();
    }

    return a[i] + f * (a[i + 1] - a[i]);
}

double
median(std::vector<double> a)
{
    const std::size_t n = a.size();
    std::nth_element(a.begin(), a.begin() + n / 2, a.end());
    const double hi = a[n / 2];
    if (n % 2) {
        return hi;
    }
    const double lo = *std::max_element(a.begin(), a.begin() + n / 2);

    return (lo + hi) / 2.;
}

// the smallest 2^a 3^b 5^c >= n
int
fastLen(int n)
{
    int best = 1;
    while (best < n) {
        best *= 2;
    }
    for (long a = 1; a < 2L * n; a *= 2) {
        for (long b = a; b < 2L * n; b *= 3) {
            for (long c = b; c < best; c *= 5) {
                if (c >= n) {
                    best = static_cast<int>(c);
                }
            }
        }
    }

    return best;
}

// step 1: Rec. 709 luma (a non-finite value counts as 0), box-averaged by d
Grid
lumaGrid(const AlignImage& img, int d)
{
    const int w2 = img.width / d, h2 = img.height / d;
    Grid g(w2, h2);
    for (int y = 0; y < h2 * d; ++y) {
        for (int x = 0; x < w2 * d; ++x) {
            const float* p = &img.rgb[3 * ( static_cast<std::size_t>(y) * img.width + x )];
            double l = kLumaR * p[0] + kLumaG * p[1] + kLumaB * p[2];
            if ( !std::isfinite(l) ) {
                l = 0.;
            }
            g.at(x / d, y / d) += l;
        }
    }
    for (double& v : g.v) {
        v /= double(d) * d;
    }

    return g;
}

// step 2
bool
contentBox(const Grid& L, Box* box)
{
    if ( L.v.empty() ) {
        return false;
    }
    const double lo = percentile(L.v, 1.), hi = percentile(L.v, 99.);
    const double tol = 1e-3 * std::max(hi - lo, 1e-12);
    const double mn = *std::min_element( L.v.begin(), L.v.end() );
    const double mx = *std::max_element( L.v.begin(), L.v.end() );
    if ( (hi - lo <= 1e-12) && (mx - mn <= 1e-12) ) {
        return false;
    }
    std::vector<double> rmin(L.h, std::numeric_limits<double>::infinity()), rmax(L.h, -std::numeric_limits<double>::infinity());
    std::vector<double> cmin(L.w, std::numeric_limits<double>::infinity()), cmax(L.w, -std::numeric_limits<double>::infinity());
    for (int y = 0; y < L.h; ++y) {
        for (int x = 0; x < L.w; ++x) {
            const double v = L.at(x, y);
            rmin[y] = std::min(rmin[y], v);
            rmax[y] = std::max(rmax[y], v);
            cmin[x] = std::min(cmin[x], v);
            cmax[x] = std::max(cmax[x], v);
        }
    }
    int y0 = 0, y1 = L.h, x0 = 0, x1 = L.w;
    while (y0 < L.h && !(rmax[y0] - rmin[y0] > tol)) {
        ++y0;
    }
    while (y1 > y0 && !(rmax[y1 - 1] - rmin[y1 - 1] > tol)) {
        --y1;
    }
    while (x0 < L.w && !(cmax[x0] - cmin[x0] > tol)) {
        ++x0;
    }
    while (x1 > x0 && !(cmax[x1 - 1] - cmin[x1 - 1] > tol)) {
        --x1;
    }
    if ( (y0 >= y1) || (x0 >= x1) ) {
        return false;
    }
    box->x0 = x0;
    box->x1 = x1;
    box->y0 = y0;
    box->y1 = y1;

    return true;
}

// step 3: the rank, ties at their mean rank, over n - 1; 0 outside the box
Grid
rankGrid(const Grid& L, const Box& b)
{
    Grid out(L.w, L.h);
    const std::size_t n = static_cast<std::size_t>( b.width() ) * b.height();
    std::vector<double> vals(n);
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            vals[static_cast<std::size_t>(y - b.y0) * b.width() + (x - b.x0)] = L.at(x, y);
        }
    }
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t(0));
    std::stable_sort( order.begin(), order.end(), [&](std::size_t a, std::size_t c) { return vals[a] < vals[c]; } );
    const double denom = static_cast<double>( std::max<std::size_t>(n - 1, 1) );
    std::size_t i = 0;
    while (i < n) {
        std::size_t j = i + 1;
        while ( j < n && !(vals[order[j]] != vals[order[i]]) ) {
            ++j;
        }
        const double r = (i + j - 1) / 2.;
        for (std::size_t k = i; k < j; ++k) {
            const std::size_t p = order[k];
            out.at(b.x0 + static_cast<int>( p % b.width() ), b.y0 + static_cast<int>( p / b.width() )) = r / denom;
        }
        i = j;
    }

    return out;
}

std::vector<double>
tukey(int n, double frac)
{
    std::vector<double> w(std::max(n, 0), 1.);
    if (n <= 1) {
        return w;
    }
    const int m = static_cast<int>( std::nearbyint( frac * (n - 1) / 2. ) );
    for (int k = 0; k < m; ++k) {
        w[k] = 0.5 * ( 1. - std::cos(OFXS_PI * k / m) );
        w[n - 1 - k] = w[k];
    }

    return w;
}

// numpy.hanning
std::vector<double>
hanning(int n)
{
    std::vector<double> w(n, 1.);
    if (n > 1) {
        for (int k = 0; k < n; ++k) {
            w[k] = 0.5 - 0.5 * std::cos(2. * OFXS_PI * k / (n - 1));
        }
    }

    return w;
}

// P inside the box, its window-weighted mean removed, times a separable Tukey window on the box
Grid
windowed(const Grid& P, const Box& b, double frac)
{
    Grid out(P.w, P.h);
    const std::vector<double> wy = tukey(b.height(), frac), wx = tukey(b.width(), frac);
    double sw = 0., swv = 0.;
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            const double w = wy[y - b.y0] * wx[x - b.x0];
            sw += w;
            swv += w * P.at(x, y);
        }
    }
    const double m = swv / sw;
    for (int y = b.y0; y < b.y1; ++y) {
        for (int x = b.x0; x < b.x1; ++x) {
            out.at(x, y) = ( P.at(x, y) - m ) * ( wy[y - b.y0] * wx[x - b.x0] );
        }
    }

    return out;
}

// ---- FFTs (numpy.fft's conventions)

// rfft2 of g zero-padded to ny x nx: ny x (nx / 2 + 1)
std::vector<cplx>
rfft2(const Grid& g, int ny, int nx)
{
    std::vector<double> in(static_cast<std::size_t>(ny) * nx, 0.);
    for (int y = 0; y < std::min(g.h, ny); ++y) {
        for (int x = 0; x < std::min(g.w, nx); ++x) {
            in[static_cast<std::size_t>(y) * nx + x] = g.at(x, y);
        }
    }
    const int nc = nx / 2 + 1;
    std::vector<cplx> out(static_cast<std::size_t>(ny) * nc);
    pocketfft::r2c<double>( { std::size_t(ny), std::size_t(nx) }, { std::ptrdiff_t(sizeof(double) * nx), std::ptrdiff_t( sizeof(double) ) },
                            { std::ptrdiff_t(sizeof(cplx) * nc), std::ptrdiff_t( sizeof(cplx) ) }, { 0, 1 }, pocketfft::FORWARD,
                            in.data(), out.data(), 1. );

    return out;
}

Grid
irfft2(const std::vector<cplx>& spec, int ny, int nx)
{
    const int nc = nx / 2 + 1;
    Grid out(nx, ny);
    pocketfft::c2r<double>( { std::size_t(ny), std::size_t(nx) }, { std::ptrdiff_t(sizeof(cplx) * nc), std::ptrdiff_t( sizeof(cplx) ) },
                            { std::ptrdiff_t(sizeof(double) * nx), std::ptrdiff_t( sizeof(double) ) }, { 0, 1 }, pocketfft::BACKWARD,
                            spec.data(), out.v.data(), 1. / (double(ny) * nx) );

    return out;
}

// fft2 (forward) or ifft2 (backward) of a complex ny x nx array, in place
void
fft2(std::vector<cplx>* a, int ny, int nx, bool forward)
{
    const pocketfft::stride_t st = { std::ptrdiff_t(sizeof(cplx) * nx), std::ptrdiff_t( sizeof(cplx) ) };
    pocketfft::c2c<double>( { std::size_t(ny), std::size_t(nx) }, st, st, { 0, 1 }, forward, a->data(), a->data(),
                            forward ? 1. : 1. / (double(ny) * nx) );
}

// a real grid zero-padded to ny x nx, as complex values
std::vector<cplx>
padComplex(const Grid& g, int ny, int nx)
{
    std::vector<cplx> out(static_cast<std::size_t>(ny) * nx, cplx(0., 0.));
    for (int y = 0; y < g.h; ++y) {
        for (int x = 0; x < g.w; ++x) {
            out[static_cast<std::size_t>(y) * nx + x] = g.at(x, y);
        }
    }

    return out;
}

// X /= |X| + 1e-3 mean |X| + 1e-30
void
normaliseCrossPower(std::vector<cplx>* X)
{
    double mean = 0.;
    for (const cplx& c : *X) {
        mean += std::abs(c);
    }
    mean /= X->size();
    for (cplx& c : *X) {
        c /= std::abs(c) + 1e-3 * mean + 1e-30;
    }
}

// the phase correlation of a and b (same size): its peak is at d where b(x) ~ a(x + d)
Grid
phaseCorr(const Grid& a, const Grid& b)
{
    std::vector<cplx> Fa = rfft2(a, a.h, a.w);
    const std::vector<cplx> Fb = rfft2(b, a.h, a.w);
    for (std::size_t i = 0; i < Fa.size(); ++i) {
        Fa[i] *= std::conj(Fb[i]);
    }
    normaliseCrossPower(&Fa);

    return irfft2(Fa, a.h, a.w);
}

struct Peak
{
    double v, j, i; // value, row and column with sub-pixel offsets
};

// the top k local maxima, suppression radius excl, with parabolic sub-pixel offsets
std::vector<Peak>
peaks(const Grid& r, int k, int excl)
{
    const int h = r.h, w = r.w;
    std::vector<double> rr = r.v;
    std::vector<Peak> out;
    auto par = [](double m, double c, double p) {
        if ( !std::isfinite(m) || !std::isfinite(p) ) {
            return 0.;
        }
        const double den = m - 2. * c + p;

        return (den >= 0.) ? 0. : std::min( std::max(0.5 * (m - p) / den, -0.5), 0.5 );
    };
    for (int n = 0; n < k; ++n) {
        const std::size_t idx = std::max_element( rr.begin(), rr.end() ) - rr.begin();
        if ( !std::isfinite(rr[idx]) ) {
            break;
        }
        const int j = static_cast<int>(idx / w), i = static_cast<int>(idx % w);
        const double v = r.at(i, j);
        const double dx = par( r.at( (i - 1 + w) % w, j ), v, r.at( (i + 1) % w, j ) );
        const double dy = par( r.at( i, (j - 1 + h) % h ), v, r.at( i, (j + 1) % h ) );
        out.push_back({ v, j + dy, i + dx });
        for (int yy = j - excl; yy <= j + excl; ++yy) {
            for (int xx = i - excl; xx <= i + excl; ++xx) {
                rr[static_cast<std::size_t>( ( (yy % h) + h ) % h ) * w + ( (xx % w) + w ) % w] = -std::numeric_limits<double>::infinity();
            }
        }
    }

    return out;
}

// the peak-to-sidelobe ratio, outside a (2 excl + 1)^2 neighbourhood
double
psr(const Grid& r, double j, double i, int excl = 5)
{
    const int h = r.h, w = r.w;
    const int jr = static_cast<int>( std::nearbyint(j) ), ir = static_cast<int>( std::nearbyint(i) );
    std::vector<char> keep(r.v.size(), 1);
    for (int yy = jr - excl; yy <= jr + excl; ++yy) {
        for (int xx = ir - excl; xx <= ir + excl; ++xx) {
            keep[static_cast<std::size_t>( ( (yy % h) + h ) % h ) * w + ( (xx % w) + w ) % w] = 0;
        }
    }
    double s = 0., s2 = 0.;
    std::size_t n = 0;
    for (std::size_t q = 0; q < r.v.size(); ++q) {
        if (keep[q]) {
            s += r.v[q];
            ++n;
        }
    }
    const double mean = s / n;
    for (std::size_t q = 0; q < r.v.size(); ++q) {
        if (keep[q]) {
            s2 += (r.v[q] - mean) * (r.v[q] - mean);
        }
    }
    const double sd = std::sqrt(s2 / n);

    return ( r.at( ( (ir % w) + w ) % w, ( (jr % h) + h ) % h ) - mean ) / (sd + 1e-30);
}

double
wrap(double v, int n)
{
    return (v > n / 2.) ? v - n : v;
}

// ---- sampling

// step 11: Keys cubic at fractional index coordinates, indices clamped; valid = the 4 x 4 support
// inside the grid
double
sampleCubic(const Grid& g, double x, double y, bool* valid = NULL)
{
    const double fx0 = std::floor(x), fy0 = std::floor(y);
    const int ix = static_cast<int>(fx0), iy = static_cast<int>(fy0);
    const double fx = x - fx0, fy = y - fy0;
    if (valid) {
        *valid = (ix >= 1) && (ix <= g.w - 3) && (iy >= 1) && (iy <= g.h - 3);
    }
    const double wx[4] = { keys(fx + 1.), keys(fx), keys(fx - 1.), keys(fx - 2.) };
    const double wy[4] = { keys(fy + 1.), keys(fy), keys(fy - 1.), keys(fy - 2.) };
    double out = 0.;
    for (int j = 0; j < 4; ++j) {
        const int yy = std::min(std::max(iy + j - 1, 0), g.h - 1);
        double row = 0.;
        for (int i = 0; i < 4; ++i) {
            const int xx = std::min(std::max(ix + i - 1, 0), g.w - 1);
            row += wx[i] * g.at(xx, yy);
        }
        out += wy[j] * row;
    }

    return out;
}

// bilinear with periodic wrap, on a ny x nc array (an rfft layout)
double
sampleBilinearPeriodic(const std::vector<double>& M, int h, int w, double kx, double ky)
{
    const double fx0 = std::floor(kx), fy0 = std::floor(ky);
    const long x0 = static_cast<long>(fx0), y0 = static_cast<long>(fy0);
    const double fx = kx - fx0, fy = ky - fy0;
    auto md = [](long a, long n) { return static_cast<std::size_t>( ( (a % n) + n ) % n ); };
    const std::size_t x0m = md(x0, w), x1m = md(x0 + 1, w), y0m = md(y0, h), y1m = md(y0 + 1, h);

    return (1. - fy) * ( (1. - fx) * M[y0m * w + x0m] + fx * M[y0m * w + x1m] ) +
           fy * ( (1. - fx) * M[y1m * w + x0m] + fx * M[y1m * w + x1m] );
}

// separable Gaussian, radius 3 sigma, edges repeated (rows first, then columns)
Grid
gaussBlur(const Grid& g, double sigma)
{
    if (sigma <= 0.) {
        return g;
    }
    const int r = std::max( 1, static_cast<int>( std::ceil(3. * sigma) ) );
    std::vector<double> k(2 * r + 1);
    double sum = 0.;
    for (int i = -r; i <= r; ++i) {
        k[i + r] = std::exp( -0.5 * (i / sigma) * (i / sigma) );
        sum += k[i + r];
    }
    for (double& v : k) {
        v /= sum;
    }
    Grid a(g.w, g.h), b(g.w, g.h);
    // along the rows' axis (y), then along x, accumulating in kernel order as the prototype
    for (int y = 0; y < g.h; ++y) {
        for (int x = 0; x < g.w; ++x) {
            double acc = 0.;
            for (int i = 0; i <= 2 * r; ++i) {
                acc += k[i] * g.at( x, std::min(std::max(y + i - r, 0), g.h - 1) );
            }
            a.at(x, y) = acc;
        }
    }
    for (int y = 0; y < g.h; ++y) {
        for (int x = 0; x < g.w; ++x) {
            double acc = 0.;
            for (int i = 0; i <= 2 * r; ++i) {
                acc += k[i] * a.at(std::min(std::max(x + i - r, 0), g.w - 1), y);
            }
            b.at(x, y) = acc;
        }
    }

    return b;
}

// numpy.gradient: central differences, one-sided at the edges
void
gradient(const Grid& g, Grid* gx, Grid* gy)
{
    *gx = Grid(g.w, g.h);
    *gy = Grid(g.w, g.h);
    for (int y = 0; y < g.h; ++y) {
        for (int x = 0; x < g.w; ++x) {
            if (g.w > 1) {
                gx->at(x, y) = (x == 0) ? g.at(1, y) - g.at(0, y) :
                               (x == g.w - 1) ? g.at(x, y) - g.at(x - 1, y) : ( g.at(x + 1, y) - g.at(x - 1, y) ) / 2.;
            }
            if (g.h > 1) {
                gy->at(x, y) = (y == 0) ? g.at(x, 1) - g.at(x, 0) :
                               (y == g.h - 1) ? g.at(x, y) - g.at(x, y - 1) : ( g.at(x, y + 1) - g.at(x, y - 1) ) / 2.;
            }
        }
    }
}

// ---- small dense linear algebra

typedef std::vector<double> Mat; // row-major, n x n

// solves A x = b by Gaussian elimination with partial pivoting; false if A is singular
bool
solve(Mat A, std::vector<double> b, int n, std::vector<double>* x)
{
    for (int c = 0; c < n; ++c) {
        int p = c;
        for (int r = c + 1; r < n; ++r) {
            if ( std::fabs(A[r * n + c]) > std::fabs(A[p * n + c]) ) {
                p = r;
            }
        }
        if ( !(A[p * n + c] != 0.) ) {
            return false;
        }
        if (p != c) {
            for (int k = 0; k < n; ++k) {
                std::swap(A[c * n + k], A[p * n + k]);
            }
            std::swap(b[c], b[p]);
        }
        for (int r = c + 1; r < n; ++r) {
            const double f = A[r * n + c] / A[c * n + c];
            for (int k = c; k < n; ++k) {
                A[r * n + k] -= f * A[c * n + k];
            }
            b[r] -= f * b[c];
        }
    }
    x->assign(n, 0.);
    for (int r = n - 1; r >= 0; --r) {
        double s = b[r];
        for (int k = r + 1; k < n; ++k) {
            s -= A[r * n + k] * (*x)[k];
        }
        (*x)[r] = s / A[r * n + r];
    }

    return true;
}

bool
inverse(const Mat& A, int n, Mat* inv)
{
    inv->assign(static_cast<std::size_t>(n) * n, 0.);
    for (int c = 0; c < n; ++c) {
        std::vector<double> e(n, 0.), col;
        e[c] = 1.;
        if ( !solve(A, e, n, &col) ) {
            return false;
        }
        for (int r = 0; r < n; ++r) {
            (*inv)[r * n + c] = col[r];
        }
    }

    return true;
}

// the eigenvalues of a symmetric matrix (cyclic Jacobi), ascending
std::vector<double>
eigenvaluesSymmetric(Mat A, int n)
{
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0.;
        for (int p = 0; p < n; ++p) {
            for (int q = p + 1; q < n; ++q) {
                off += A[p * n + q] * A[p * n + q];
            }
        }
        if (off < 1e-300) {
            break;
        }
        for (int p = 0; p < n; ++p) {
            for (int q = p + 1; q < n; ++q) {
                const double apq = A[p * n + q];
                if (apq == 0.) {
                    continue;
                }
                const double theta = (A[q * n + q] - A[p * n + p]) / (2. * apq);
                const double t = ( (theta >= 0.) ? 1. : -1. ) / ( std::fabs(theta) + std::sqrt(theta * theta + 1.) );
                const double c = 1. / std::sqrt(t * t + 1.), s = t * c;
                for (int k = 0; k < n; ++k) {
                    const double akp = A[k * n + p], akq = A[k * n + q];
                    A[k * n + p] = c * akp - s * akq;
                    A[k * n + q] = s * akp + c * akq;
                }
                for (int k = 0; k < n; ++k) {
                    const double apk = A[p * n + k], aqk = A[q * n + k];
                    A[p * n + k] = c * apk - s * aqk;
                    A[q * n + k] = s * apk + c * aqk;
                }
            }
        }
    }
    std::vector<double> ev(n);
    for (int k = 0; k < n; ++k) {
        ev[k] = A[k * n + k];
    }
    std::sort( ev.begin(), ev.end() );

    return ev;
}

// ---- step 4: the scale

// the high-pass emphasis on the rfft grid, times |F|
std::vector<double>
magnitude(const Grid& P, int ny, int nx)
{
    const std::vector<cplx> F = rfft2(P, ny, nx);
    const int nc = nx / 2 + 1;
    std::vector<double> M(F.size());
    for (int y = 0; y < ny; ++y) {
        // numpy.fft.fftfreq
        const double fy = ( (y < (ny + 1) / 2) ? y : y - ny ) / double(ny);
        for (int x = 0; x < nc; ++x) {
            const double fx = x / double(nx);
            const double X = std::cos(OFXS_PI * fx) * std::cos(OFXS_PI * fy);
            M[static_cast<std::size_t>(y) * nc + x] = std::abs(F[static_cast<std::size_t>(y) * nc + x]) * (1. - X) * (2. - X);
        }
    }

    return M;
}

double
magAt(const std::vector<double>& M, int ny, int nx, double fx, double fy)
{
    const double ky = fy * ny;

    return sampleBilinearPeriodic( M, ny, nx / 2 + 1, fx * nx, std::fmod( std::fmod(ky, double(ny)) + ny, double(ny) ) );
}

// log(q + 1e-3 max q + 1e-30)
void
mapLog(std::vector<double>* q)
{
    const double mx = *std::max_element( q->begin(), q->end() );
    for (double& v : *q) {
        v = std::log(v + 1e-3 * mx + 1e-30);
    }
}

std::vector<double>
linspace(double a, double b, int n)
{
    std::vector<double> out(n);
    const double step = (b - a) / (n - 1);
    for (int i = 0; i < n; ++i) {
        out[i] = a + i * step;
    }
    out[n - 1] = b;

    return out;
}

// a mask of the rows / columns within lim of 0 (circularly) on n samples
std::vector<char>
searchMask(int n, int lim)
{
    std::vector<char> m(n, 0);
    for (int i = 0; i <= lim && i < n; ++i) {
        m[i] = 1;
    }
    for (int i = std::max(0, n - lim); i < n; ++i) {
        m[i] = 1;
    }

    return m;
}

struct ScaleCandidate
{
    double lsx, lsy;
};

// the log-log maps: peaks of the summed cross-power of the two quadrants
std::vector<ScaleCandidate>
scaleLogLog(const std::vector<double>& Ma, const std::vector<double>& Mb, int ny, int nx)
{
    const int n = kMapN, n2 = 2 * n;
    const double fmin = kFminBins / std::min(nx, ny);
    const std::vector<double> a = linspace(std::log(fmin), std::log(kFmax), n);
    const double step = a[1] - a[0];
    const std::vector<double> han = hanning(n);
    std::vector<cplx> acc(static_cast<std::size_t>(n2) * n2, cplx(0., 0.));
    for (int quad = 0; quad < 2; ++quad) {
        std::vector<cplx> F[2];
        for (int img = 0; img < 2; ++img) {
            const std::vector<double>& M = img ? Mb : Ma;
            std::vector<double> q(static_cast<std::size_t>(n) * n);
            for (int j = 0; j < n; ++j) {
                const double fy = std::exp(a[j]) * (quad ? -1. : 1.);
                for (int i = 0; i < n; ++i) {
                    q[static_cast<std::size_t>(j) * n + i] = magAt( M, ny, nx, std::exp(a[i]), fy );
                }
            }
            mapLog(&q);
            const double mean = std::accumulate( q.begin(), q.end(), 0. ) / q.size();
            Grid g(n, n);
            for (int j = 0; j < n; ++j) {
                for (int i = 0; i < n; ++i) {
                    g.at(i, j) = ( q[static_cast<std::size_t>(j) * n + i] - mean ) * (han[j] * han[i]);
                }
            }
            F[img] = padComplex(g, n2, n2);
            fft2(&F[img], n2, n2, true);
        }
        for (std::size_t k = 0; k < acc.size(); ++k) {
            acc[k] += F[0][k] * std::conj(F[1][k]);
        }
    }
    normaliseCrossPower(&acc);
    fft2(&acc, n2, n2, false);
    Grid r(n2, n2);
    for (std::size_t k = 0; k < acc.size(); ++k) {
        r.v[k] = acc[k].real();
    }
    const int lim = static_cast<int>( std::ceil(std::log(kScaleMax) / step) ) + 1;
    const std::vector<char> mk = searchMask(n2, lim);
    Grid m(n2, n2, -std::numeric_limits<double>::infinity());
    for (int j = 0; j < n2; ++j) {
        for (int i = 0; i < n2; ++i) {
            if (mk[j] && mk[i]) {
                m.at(i, j) = r.at(i, j);
            }
        }
    }
    std::vector<ScaleCandidate> out;
    for (const Peak& p : peaks(m, 3, 3)) {
        // a peak at d where B(a) = A(a + d): ln s = -d
        out.push_back({ -wrap(p.i, n2) * step, -wrap(p.j, n2) * step });
    }

    return out;
}

// the log-polar map: an isotropic log scale
double
scaleLogPolar(const std::vector<double>& Ma, const std::vector<double>& Mb, int ny, int nx)
{
    const int nr = kMapN, nt = kAngles, nr2 = 2 * nr;
    const double fmin = kFminBins / std::min(nx, ny);
    const std::vector<double> rho = linspace(std::log(fmin), std::log(kFmax), nr);
    const double step = rho[1] - rho[0];
    const std::vector<double> han = hanning(nr);
    std::vector<cplx> F[2];
    for (int img = 0; img < 2; ++img) {
        const std::vector<double>& M = img ? Mb : Ma;
        std::vector<double> q(static_cast<std::size_t>(nr) * nt);
        for (int j = 0; j < nr; ++j) {
            const double R = std::exp(rho[j]);
            for (int i = 0; i < nt; ++i) {
                const double th = i * OFXS_PI / nt;
                const double fx = R * std::cos(th), fy = R * std::sin(th);
                const double sgn = (fx < 0.) ? -1. : 1.;
                q[static_cast<std::size_t>(j) * nt + i] = magAt(M, ny, nx, std::fabs(fx), fy * sgn);
            }
        }
        mapLog(&q);
        const double mean = std::accumulate( q.begin(), q.end(), 0. ) / q.size();
        Grid g(nt, nr);
        for (int j = 0; j < nr; ++j) {
            for (int i = 0; i < nt; ++i) {
                g.at(i, j) = ( q[static_cast<std::size_t>(j) * nt + i] - mean ) * han[j];
            }
        }
        F[img] = padComplex(g, nr2, nt);
        fft2(&F[img], nr2, nt, true);
    }
    std::vector<cplx> X(F[0].size());
    for (std::size_t k = 0; k < X.size(); ++k) {
        X[k] = F[0][k] * std::conj(F[1][k]);
    }
    normaliseCrossPower(&X);
    fft2(&X, nr2, nt, false);
    const int lim = static_cast<int>( std::ceil(std::log(kScaleMax) / step) ) + 1;
    const std::vector<char> mk = searchMask(nr2, lim);
    Grid m(nt, nr2, -std::numeric_limits<double>::infinity());
    for (int j = 0; j < nr2; ++j) {
        if (mk[j]) {
            for (int i = 0; i < nt; ++i) {
                m.at(i, j) = X[static_cast<std::size_t>(j) * nt + i].real();
            }
        }
    }
    const std::vector<Peak> pk = peaks(m, 1, 4);

    return pk.empty() ? 0. : -wrap(pk[0].j, nr2) * step;
}

// ---- step 7: the refinement

struct Model
{
    double M[2][2] = { {1., 0.}, {0., 1.} };
    double t[2] = {0., 0.};
};

struct RefineInfo
{
    bool fail = false;
    std::string failure;  // "overlap" or "singular"
    double sigmaPx = std::numeric_limits<double>::infinity();
    double cond = std::numeric_limits<double>::quiet_NaN();
    long overlap = 0;
    bool measured = false; // sigmaPx and cond were computed
};

// the robust Gauss-Newton fit of B(u) ~ Q(A(M u + t)), coarse to fine over sigmas
Model
refine(const Grid& A, const Grid& B, const Box& bA, const Box& bB, const Model& start, const std::vector<double>& sigmas,
       int iters, int minStep, bool affine, RefineInfo* info)
{
    Model m = start;
    const int deg = kPhotoDeg;
    const int np = deg + 1;
    const int ng = affine ? 6 : 4;
    const int nu = ng + np;
    const int autoStep = std::max( 1, static_cast<int>( std::ceil( std::sqrt( double( bB.width() ) * bB.height() / kMaxSamples ) ) ) );
    const int step = std::max(minStep, autoStep);
    std::vector<double> ux, uy;
    for (double y = bB.y0 + kInset; y < bB.y1 - kInset; y += step) {
        for (double x = bB.x0 + kInset; x < bB.x1 - kInset; x += step) {
            ux.push_back(x);
            uy.push_back(y);
        }
    }
    std::vector<double> coef(np, 0.);
    coef[1] = 1.;
    std::vector<double> boxVals;
    for (int y = bA.y0; y < bA.y1; ++y) {
        for (int x = bA.x0; x < bA.x1; ++x) {
            boxVals.push_back( A.at(x, y) );
        }
    }
    const double lo = percentile(boxVals, 0.5), hi = percentile(boxVals, 99.5);
    const double scA = 1. / std::max(hi - lo, 1e-12);
    for (double sig : sigmas) {
        Grid As = gaussBlur(A, sig), Bs = gaussBlur(B, sig);
        for (double& v : As.v) {
            v = (v - lo) * scA;
        }
        for (double& v : Bs.v) {
            v = (v - lo) * scA;
        }
        Grid gx, gy;
        gradient(As, &gx, &gy);
        std::vector<double> H, res, w;
        for (int it = 0; it < iters; ++it) {
            H.assign(static_cast<std::size_t>(nu) * nu, 0.);
            std::vector<double> rhs(nu, 0.);
            res.clear();
            w.clear();
            std::vector<std::vector<double> > rows;
            for (std::size_t k = 0; k < ux.size(); ++k) {
                const double qx = m.M[0][0] * ux[k] + m.M[0][1] * uy[k] + m.t[0];
                const double qy = m.M[1][0] * ux[k] + m.M[1][1] * uy[k] + m.t[1];
                if ( !( (qx >= bA.x0 + kInset) && (qx <= bA.x1 - 1 - kInset) && (qy >= bA.y0 + kInset) && (qy <= bA.y1 - 1 - kInset) ) ) {
                    continue;
                }
                const double av = sampleCubic(As, qx, qy);
                const double ax = sampleCubic(gx, qx, qy);
                const double ay = sampleCubic(gy, qx, qy);
                std::vector<double> row(nu);
                double pv = 0., dP = 0., pw = 1.;
                for (int p = 0; p <= deg; ++p) {
                    row[ng + p] = pw;
                    pv += coef[p] * pw;
                    pw *= av;
                }
                for (int p = 1; p <= deg; ++p) {
                    dP += p * coef[p] * std::pow(av, p - 1);
                }
                const double bv = Bs.at( static_cast<int>(ux[k]), static_cast<int>(uy[k]) );
                const double gxp = dP * ax, gyp = dP * ay;
                if (affine) {
                    row[0] = gxp * ux[k];
                    row[1] = gxp * uy[k];
                    row[2] = gyp * ux[k];
                    row[3] = gyp * uy[k];
                    row[4] = gxp;
                    row[5] = gyp;
                } else {
                    row[0] = gxp * ux[k];
                    row[1] = gyp * uy[k];
                    row[2] = gxp;
                    row[3] = gyp;
                }
                rows.push_back( std::move(row) );
                res.push_back(pv - bv);
            }
            if (res.size() < 50) {
                info->fail = true;
                info->failure = "overlap";

                return m;
            }
            const double med = median(res);
            std::vector<double> dev( res.size() );
            for (std::size_t k = 0; k < res.size(); ++k) {
                dev[k] = std::fabs(res[k] - med);
            }
            const double sc = std::max(1.4826 * median(dev), 1e-6);
            const double hk = 1.345 * sc;
            w.resize( res.size() );
            for (std::size_t k = 0; k < res.size(); ++k) {
                const double ar = std::fabs(res[k]);
                w[k] = (ar <= hk) ? 1. : hk / std::max(ar, 1e-30);
                const std::vector<double>& J = rows[k];
                for (int a = 0; a < nu; ++a) {
                    const double ja = J[a] * w[k];
                    for (int b = 0; b < nu; ++b) {
                        H[a * nu + b] += ja * J[b];
                    }
                    rhs[a] += ja * res[k];
                }
            }
            double tr = 0.;
            for (int a = 0; a < nu; ++a) {
                tr += H[a * nu + a];
            }
            Mat Hr = H;
            for (int a = 0; a < nu; ++a) {
                Hr[a * nu + a] += 1e-9 * tr;
            }
            std::vector<double> d;
            if ( !solve(Hr, rhs, nu, &d) ) {
                info->fail = true;
                info->failure = "singular";

                return m;
            }
            for (double& v : d) {
                v = -v;
            }
            double dt;
            if (affine) {
                m.M[0][0] += d[0];
                m.M[0][1] += d[1];
                m.M[1][0] += d[2];
                m.M[1][1] += d[3];
                m.t[0] += d[4];
                m.t[1] += d[5];
                dt = std::max( std::fabs(d[4]), std::fabs(d[5]) ) +
                     128. * std::max( std::max( std::fabs(d[0]), std::fabs(d[1]) ), std::max( std::fabs(d[2]), std::fabs(d[3]) ) );
            } else {
                m.M[0][0] += d[0];
                m.M[1][1] += d[1];
                m.t[0] += d[2];
                m.t[1] += d[3];
                dt = std::max( std::fabs(d[2]), std::fabs(d[3]) ) + 128. * std::max( std::fabs(d[0]), std::fabs(d[1]) );
            }
            for (int p = 0; p < np; ++p) {
                coef[p] += d[ng + p];
            }
            info->overlap = static_cast<long>( res.size() );
            if (dt < 1e-4) {
                break;
            }
        }
        // the covariance of the geometric block and the conditioning (step 10)
        Mat Hinv;
        if ( !inverse(H, nu, &Hinv) ) {
            info->sigmaPx = std::numeric_limits<double>::infinity();
            continue;
        }
        double wrr = 0.;
        for (std::size_t k = 0; k < res.size(); ++k) {
            wrr += w[k] * res[k] * res[k];
        }
        const double s2 = std::max( wrr / std::max<double>(static_cast<double>( res.size() ) - nu, 1.), kNoiseFloor * kNoiseFloor );
        double sd = 0.;
        const double corners[4][2] = {
            { double(bB.x0), double(bB.y0) }, { double(bB.x1 - 1), double(bB.y0) }, { double(bB.x0), double(bB.y1 - 1) },
            { double(bB.x1 - 1), double(bB.y1 - 1) },
        };
        for (const auto& c : corners) {
            double gxv[6] = {0., 0., 0., 0., 0., 0.}, gyv[6] = {0., 0., 0., 0., 0., 0.};
            if (affine) {
                gxv[0] = c[0];
                gxv[1] = c[1];
                gxv[4] = 1.;
                gyv[2] = c[0];
                gyv[3] = c[1];
                gyv[5] = 1.;
            } else {
                gxv[0] = c[0];
                gxv[2] = 1.;
                gyv[1] = c[1];
                gyv[3] = 1.;
            }
            double vx = 0., vy = 0.;
            for (int a = 0; a < ng; ++a) {
                for (int b = 0; b < ng; ++b) {
                    vx += gxv[a] * s2 * Hinv[a * nu + b] * gxv[b];
                    vy += gyv[a] * s2 * Hinv[a * nu + b] * gyv[b];
                }
            }
            sd = std::max( sd, std::max( std::sqrt( std::max(vx, 0.) ), std::sqrt( std::max(vy, 0.) ) ) );
        }
        info->sigmaPx = sd;
        info->measured = true;
        // the Schur complement of the photometric block, the scales as displacements at the box's
        // half size
        Mat Hpp(static_cast<std::size_t>(np) * np);
        for (int a = 0; a < np; ++a) {
            for (int b = 0; b < np; ++b) {
                Hpp[a * np + b] = H[(ng + a) * nu + ng + b] + ( (a == b) ? 1e-12 : 0. );
            }
        }
        Mat Hs(static_cast<std::size_t>(ng) * ng);
        bool okS = true;
        for (int b = 0; b < ng && okS; ++b) {
            std::vector<double> col(np), x;
            for (int a = 0; a < np; ++a) {
                col[a] = H[(ng + a) * nu + b]; // Hgp^T column b
            }
            okS = solve(Hpp, col, np, &x);
            for (int a = 0; a < ng && okS; ++a) {
                double s = 0.;
                for (int p = 0; p < np; ++p) {
                    s += H[a * nu + ng + p] * x[p];
                }
                Hs[a * ng + b] = H[a * nu + b] - s;
            }
        }
        if (okS) {
            const double hw = std::max(bB.width() / 2., 1.), hh = std::max(bB.height() / 2., 1.);
            std::vector<double> dm = affine ? std::vector<double>{ 1. / hw, 1. / hh, 1. / hw, 1. / hh, 1., 1. } :
                                     std::vector<double>{ 1. / hw, 1. / hh, 1., 1. };
            for (int a = 0; a < ng; ++a) {
                for (int b = 0; b < ng; ++b) {
                    Hs[a * ng + b] *= dm[a] * dm[b];
                }
            }
            const std::vector<double> ev = eigenvaluesSymmetric(Hs, ng);
            info->cond = ev.back() / std::max(ev.front(), 1e-300);
        }
    }

    return m;
} // refine

// the ZNCC of the two rank images over the overlap, on images already blurred
double
znccAt(const Grid& As, const Grid& Bs, const Box& bA, const Box& bB, const Model& m, int step, long* count)
{
    double sa = 0., sb = 0.;
    std::vector<double> av, bv;
    for (double y = bB.y0 + kInset; y < bB.y1 - kInset; y += step) {
        for (double x = bB.x0 + kInset; x < bB.x1 - kInset; x += step) {
            const double qx = m.M[0][0] * x + m.M[0][1] * y + m.t[0];
            const double qy = m.M[1][0] * x + m.M[1][1] * y + m.t[1];
            if ( (qx >= bA.x0 + kInset) && (qx <= bA.x1 - 1 - kInset) && (qy >= bA.y0 + kInset) && (qy <= bA.y1 - 1 - kInset) ) {
                av.push_back( sampleCubic(As, qx, qy) );
                bv.push_back( Bs.at( static_cast<int>(x), static_cast<int>(y) ) );
                sa += av.back();
                sb += bv.back();
            }
        }
    }
    if (count) {
        *count = static_cast<long>( av.size() );
    }
    if (av.size() < 50) {
        return -1.;
    }
    sa /= av.size();
    sb /= bv.size();
    double ab = 0., aa = 0., bb = 0.;
    for (std::size_t k = 0; k < av.size(); ++k) {
        const double a = av[k] - sa, b = bv[k] - sb;
        ab += a * b;
        aa += a * a;
        bb += b * b;
    }

    return ab / std::sqrt(aa * bb + 1e-30);
}

Model
diagModel(double sx, double sy, double tx, double ty)
{
    Model m;
    m.M[0][0] = sx;
    m.M[1][1] = sy;
    m.t[0] = tx;
    m.t[1] = ty;

    return m;
}

int
analysisLevel(int maxDim)
{
    return std::max( 1, static_cast<int>( std::ceil( double(maxDim) / kMaxDim ) ) );
}

} // namespace

bool
alignContentBox(const AlignImage& image,
                int maxDim,
                int box[4])
{
    const int d = analysisLevel(maxDim);
    Box b;
    if ( !contentBox(lumaGrid(image, d), &b) ) {
        return false;
    }
    box[0] = b.x0 * d;
    box[1] = b.y0 * d;
    box[2] = std::min(b.x1 * d, image.width);
    box[3] = std::min(b.y1 * d, image.height);

    return true;
}

// NOT-REFERENCE-MATCH: MatchGrade.md section 13, "The alignment" (the plug-in's own estimator).
AlignResult
alignImages(const AlignImage& source,
            const AlignImage& target,
            const int sourceFormat[4],
            const std::function<bool(double)>& cancel)
{
    AlignResult out;
    // done: the fraction of the estimate done so far, for the host's progress bar
    auto cancelled = [&](double done) {
        if ( cancel(done) ) {
            out.ok = false;
            out.reason = "cancelled";

            return true;
        }

        return false;
    };
    // steps 1 to 3
    const int d = analysisLevel( std::max( std::max(source.width, source.height), std::max(target.width, target.height) ) );
    const Grid LA = lumaGrid(source, d), LB = lumaGrid(target, d);
    Box boxA, boxB;
    const bool hasA = contentBox(LA, &boxA), hasB = contentBox(LB, &boxB);
    if (!hasA || !hasB) {
        out.reason = hasA ? "no detail in the Target" : "no detail in the Source";

        return out;
    }
    const Grid PA = rankGrid(LA, boxA), PB = rankGrid(LB, boxB);
    if ( cancelled(0.1) ) {
        return out;
    }

    // step 4: the scale candidates
    const int ny = fastLen( std::max(LA.h, LB.h) ), nx = fastLen( std::max(LA.w, LB.w) );
    const std::vector<double> Ma = magnitude(windowed(PA, boxA, 1.), ny, nx);
    const std::vector<double> Mb = magnitude(windowed(PB, boxB, 1.), ny, nx);
    const double lrho = scaleLogPolar(Ma, Mb, ny, nx);
    std::vector<ScaleCandidate> scands = scaleLogLog(Ma, Mb, ny, nx);
    scands.push_back({ lrho, lrho });
    scands.push_back({ 0., 0. });
    std::vector<ScaleCandidate> uniq;
    for (const ScaleCandidate& c : scands) {
        bool distinct = true;
        for (const ScaleCandidate& u : uniq) {
            if ( !(std::fabs(c.lsx - u.lsx) > 2e-3 || std::fabs(c.lsy - u.lsy) > 2e-3) ) {
                distinct = false;
            }
        }
        if (distinct) {
            uniq.push_back(c);
        }
    }
    if ( cancelled(0.2) ) {
        return out;
    }

    // step 5: the translation of each scale candidate
    const int hA = LA.h, wA = LA.w;
    Grid WA2(nx, ny);
    {
        const Grid WA = windowed(PA, boxA, kTaper);
        for (int y = 0; y < hA; ++y) {
            for (int x = 0; x < wA; ++x) {
                WA2.at(x, y) = WA.at(x, y);
            }
        }
    }
    struct Trial
    {
        double top;
        double s[2];
        Grid r;
        std::vector<Peak> pk;
    };
    std::vector<Trial> trials;
    for (const ScaleCandidate& c : uniq) {
        if ( cancelled( 0.2 + 0.4 * double(&c - uniq.data()) / uniq.size() ) ) {
            return out;
        }
        const double s[2] = { std::exp(c.lsx), std::exp(c.lsy) };
        Grid C(wA, hA);
        for (int y = 0; y < hA; ++y) {
            for (int x = 0; x < wA; ++x) {
                bool valid;
                const double v = sampleCubic(PB, x / s[0], y / s[1], &valid);
                C.at(x, y) = valid ? v : 0.;
            }
        }
        Box bC;
        bC.x0 = std::max( 0, static_cast<int>( std::ceil(boxB.x0 * s[0]) ) + 2 );
        bC.x1 = std::min( wA, static_cast<int>( std::floor( (boxB.x1 - 1) * s[0] ) ) - 1 );
        bC.y0 = std::max( 0, static_cast<int>( std::ceil(boxB.y0 * s[1]) ) + 2 );
        bC.y1 = std::min( hA, static_cast<int>( std::floor( (boxB.y1 - 1) * s[1] ) ) - 1 );
        if ( (bC.width() < 16) || (bC.height() < 16) ) {
            continue;
        }
        const Grid WC = windowed(C, bC, kTaper);
        Grid WC2(nx, ny);
        for (int y = 0; y < hA; ++y) {
            for (int x = 0; x < wA; ++x) {
                WC2.at(x, y) = WC.at(x, y);
            }
        }
        Trial t;
        t.r = phaseCorr(WA2, WC2);
        t.pk = peaks(t.r, 3, 4);
        if ( t.pk.empty() ) {
            continue;
        }
        t.top = t.pk[0].v;
        t.s[0] = s[0];
        t.s[1] = s[1];
        trials.push_back( std::move(t) );
    }
    if ( trials.empty() ) {
        out.reason = "the overlap is too small";

        return out;
    }
    std::stable_sort( trials.begin(), trials.end(), [](const Trial& a, const Trial& b) { return a.top > b.top; } );
    const Trial& best = trials[0];
    const double s[2] = { best.s[0], best.s[1] };
    const double tpsr = psr(best.r, best.pk[0].j, best.pk[0].i);

    // step 6: the position candidates, scored by ZNCC (sigma 1)
    struct Cand
    {
        double z, tx, ty;
    };
    std::vector<Cand> cands;
    {
        const Grid A1 = gaussBlur(PA, 1.), B1 = gaussBlur(PB, 1.);
        const int zstep = std::max(1, std::min(LB.w, LB.h) / 128);
        const double nb = double( boxB.width() ) * boxB.height() / (double(zstep) * zstep);
        for (const Peak& p : best.pk) {
            const double wi = wrap(p.i, nx), wj = wrap(p.j, ny);
            const double txs[2] = { wi, wi + ( (wi < 0.) ? nx : -nx ) };
            const double tys[2] = { wj, wj + ( (wj < 0.) ? ny : -ny ) };
            for (double txc : txs) {
                for (double tyc : tys) {
                    long n = 0;
                    const double z = znccAt(A1, B1, boxA, boxB, diagModel(s[0], s[1], txc, tyc), zstep, &n);
                    cands.push_back({ (n >= kMinOverlap * nb * 0.5) ? z : -1., txc, tyc });
                }
            }
        }
    }
    std::stable_sort( cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.z > b.z; } );
    const double cBx = (boxB.x0 + boxB.x1) / 2., cBy = (boxB.y0 + boxB.y1) / 2.;
    const double z1 = cands[0].z;
    const Cand* bestC = NULL;
    double bestMove = 0.;
    for (const Cand& c : cands) {
        if (c.z >= z1 - 0.01) {
            const double mv = std::hypot(s[0] * cBx + c.tx - cBx, s[1] * cBy + c.ty - cBy);
            if (!bestC || mv < bestMove) {
                bestC = &c;
                bestMove = mv;
            }
        }
    }
    const double t0[2] = { bestC->tx, bestC->ty };
    std::vector<Cand> others;
    for (const Cand& c : cands) {
        if (std::hypot(c.tx - t0[0], c.ty - t0[1]) > 2.) {
            others.push_back(c);
        }
    }
    if ( cancelled(0.6) ) {
        return out;
    }

    // step 7: the refinement at the analysis level, then at full resolution
    RefineInfo info;
    Model m = refine(PA, PB, boxA, boxB, diagModel(s[0], s[1], t0[0], t0[1]), { 2., 1., 0.5 }, 8, 1, false, &info);
    const long overlap0 = info.overlap ? info.overlap : 1;
    double z;
    Grid PFA, PFB;
    Box bFA, bFB;
    if (d > 1) {
        const double c = (d - 1) / 2.;
        Model mf = m;
        mf.t[0] = d * m.t[0] + c - m.M[0][0] * c;
        mf.t[1] = d * m.t[1] + c - m.M[1][1] * c;
        const Grid FA = lumaGrid(source, 1), FB = lumaGrid(target, 1);
        bFA = { boxA.x0 * d, std::min(boxA.x1 * d, FA.w), boxA.y0 * d, std::min(boxA.y1 * d, FA.h) };
        bFB = { boxB.x0 * d, std::min(boxB.x1 * d, FB.w), boxB.y0 * d, std::min(boxB.y1 * d, FB.h) };
        PFA = rankGrid(FA, bFA);
        PFB = rankGrid(FB, bFB);
        if ( cancelled(0.7) ) {
            return out;
        }
        // as the prototype: the full-resolution refinement runs even after a failed one, and its
        // measures replace those of the analysis level when it makes them
        RefineInfo info2;
        m = refine(PFA, PFB, bFA, bFB, diagModel(mf.M[0][0], mf.M[1][1], mf.t[0], mf.t[1]), { 1. }, 3, d, false, &info2);
        if (info2.measured) {
            info.sigmaPx = info2.sigmaPx;
            info.cond = info2.cond;
        }
        if (info2.overlap) {
            info.overlap = info2.overlap;
        }
        if (info2.fail) {
            info.fail = true;
            info.failure = info2.failure;
        }
        z = znccAt(gaussBlur(PFA, 0.5), gaussBlur(PFB, 0.5), bFA, bFB, m, d, NULL);
    } else {
        z = znccAt(gaussBlur(PA, 0.5), gaussBlur(PB, 0.5), boxA, boxB, m, 1, NULL);
    }
    const double sf[2] = { m.M[0][0], m.M[1][1] };
    const double tp[2] = { m.t[0], m.t[1] };
    if ( cancelled(0.8) ) {
        return out;
    }

    // step 8: the ambiguity
    double z2r = -1.;
    {
        const Grid A05 = gaussBlur(PA, 0.5), B05 = gaussBlur(PB, 0.5);
        for (std::size_t k = 0; k < others.size() && k < 2; ++k) {
            const Cand& c = others[k];
            if (c.z < 0.5 * z1) {
                break;
            }
            RefineInfo inf2;
            Model m2 = refine(PA, PB, boxA, boxB, diagModel(s[0], s[1], c.tx, c.ty), { 2., 1. }, 6, 1, false, &inf2);
            if (inf2.fail) {
                continue;
            }
            double tt2[2] = { m2.t[0], m2.t[1] };
            if (d > 1) {
                const double cc = (d - 1) / 2.;
                tt2[0] = d * m2.t[0] + cc - m2.M[0][0] * cc;
                tt2[1] = d * m2.t[1] + cc - m2.M[1][1] * cc;
            }
            const double cx2 = cBx * d, cy2 = cBy * d;
            const double moved = std::hypot( (m2.M[0][0] - sf[0]) * cx2 + tt2[0] - tp[0], (m2.M[1][1] - sf[1]) * cy2 + tt2[1] - tp[1] );
            if ( (moved > 1.) && (inf2.overlap >= kAmbOverlap * overlap0) ) {
                // m2 is at the analysis level already
                const double zz = znccAt(A05, B05, boxA, boxB, m2, 1, NULL);
                z2r = std::max(z2r, zz);
            }
        }
    }

    // back to pixels: t = t' - s (oT + 0.5) + oS + 0.5
    out.s[0] = sf[0];
    out.s[1] = sf[1];
    out.t[0] = tp[0] - sf[0] * (target.x1 + 0.5) + source.x1 + 0.5;
    out.t[1] = tp[1] - sf[1] * (target.y1 + 0.5) + source.y1 + 0.5;
    if ( cancelled(0.9) ) {
        return out;
    }

    // step 9: the rotation check
    double rotDeg = 0.;
    {
        const Grid& PA_ = (d > 1) ? PFA : PA;
        const Grid& PB_ = (d > 1) ? PFB : PB;
        const Box& bA_ = (d > 1) ? bFA : boxA;
        const Box& bB_ = (d > 1) ? bFB : boxB;
        RefineInfo infR;
        const Model ma = refine(PA_, PB_, bA_, bB_, diagModel(sf[0], sf[1], tp[0], tp[1]), { 1. }, 4,
                                std::max(1, std::min(PB_.w, PB_.h) / 256), true, &infR);
        rotDeg = ( 0.5 * (ma.M[1][0] / ma.M[1][1] - ma.M[0][1] / ma.M[0][0]) ) * 180. / OFXS_PI;
    }

    // step 12: the crop
    {
        const double p0[2] = { double(boxB.x0 * d + target.x1), double(boxB.y0 * d + target.y1) };
        const double p1[2] = { double(std::min(boxB.x1 * d, target.width) + target.x1), double(std::min(boxB.y1 * d, target.height) + target.y1) };
        for (int a = 0; a < 2; ++a) {
            const double q0 = sf[a] * p0[a] + out.t[a], q1 = sf[a] * p1[a] + out.t[a];
            const double lo = std::max(std::min(q0, q1), double(sourceFormat[a])) + kInset;
            const double hi = std::min(std::max(q0, q1), double(sourceFormat[2 + a])) - kInset;
            out.crop[a] = static_cast<int>( std::ceil(lo) );
            out.crop[2 + a] = static_cast<int>( std::floor(hi) );
        }
    }

    // step 10: the decision
    const double areaA = double( boxA.width() ) * boxA.height(), areaB = double( boxB.width() ) * boxB.height();
    out.overlap = double(out.crop[2] - out.crop[0]) * (out.crop[3] - out.crop[1]) /
                  std::max( 1., std::min(areaA, areaB) * d * d * std::min(sf[0] * sf[1], 1.) );
    out.zncc = z;
    out.cond = info.cond;
    out.sigmaPx = info.sigmaPx;
    out.psr = tpsr;
    out.znccAlt = z2r;
    out.rotationDeg = rotDeg;
    std::vector<std::string> reasons;
    if ( !( (sf[0] >= 1. / kScaleMax) && (sf[0] <= kScaleMax) && (sf[1] >= 1. / kScaleMax) && (sf[1] <= kScaleMax) ) ) {
        reasons.push_back("the scale is out of range");
    }
    if ( (info.fail && info.failure == "overlap") || (out.crop[2] - out.crop[0] < 16) || (out.crop[3] - out.crop[1] < 16) ||
         !(out.overlap >= kMinOverlap) ) {
        reasons.push_back("the overlap is too small");
    }
    if ( !(info.cond <= kThrCond) ) {
        reasons.push_back("too little detail: the content fixes the position but not the scale");
    }
    if ( (info.fail && info.failure == "singular") || !(info.sigmaPx <= kThrSigma) ) {
        reasons.push_back("the estimate is uncertain");
    }
    if ( !(tpsr >= kThrPsr) ) {
        reasons.push_back("the correlation peak is not distinct");
    }
    if ( (z > 0.) && ( (1. - z2r) <= kAmbK * (1. - z) + kAmbEps ) ) {
        reasons.push_back("the match is ambiguous");
    }
    if ( !(z >= kThrZncc) ) {
        reasons.push_back("the aligned images do not match");
    }
    if ( !(std::fabs(rotDeg) <= kThrRotDeg) ) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "rotation of %.1f\xC2\xB0 detected: the alignment has no rotation", rotDeg);
        reasons.push_back(buf);
    }
    for (std::size_t k = 0; k < reasons.size(); ++k) {
        out.reason += (k ? "; " : "") + reasons[k];
    }
    out.ok = reasons.empty();

    return out;
} // alignImages

} // namespace MatchGrade
