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
 * The apertures (blur kernels, or bokeh) of the CImg lens blurs, ZDefocusCImg and DefocusCImg:
 * the Gaussian, the Disc filters, their blend, the Bladed filter and the Image filter (a kernel
 * from the Filter input), how a blur chooses between a direct convolution and the FFT, the
 * loading of the Source, the output mix, and the params of the Bladed and Image filters.
 * ZDefocus.md (in CImg/ZDefocus) describes them.
 */

#ifndef CImg_CImgAperture_h
#define CImg_CImgAperture_h

#include <cfloat> // FLT_MAX, DBL_MAX
#include <cmath>
#include <cassert>
#include <algorithm>
#include <utility>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsFilter.h" // the resize filters of the Image filter
#include "ofxsMaskMix.h"

#include "CImgFilter.h" // CImg.h, with the abort mechanism used by all CImg plugins
#include "CImgFFTConvolve.h" // FFT convolution, shared with ConvolveCImg

namespace CImgAperture {
using namespace OFX;
using namespace cimg_library;

// The Disc filter (see kParamFilterShapeHint): a Gaussian at Filter Shape 0, the antialiased disc
// at 1, and a blend in between.
enum ApertureEnum
{
    eApertureGaussian = 0,
    eApertureDisc,
    eApertureBlend,
    eApertureBladed,
    eApertureImage,
    eApertureSpanDisc, // DefocusCImg's Disc (see spanDiscBlur())
};

// Below this, a blurred weight (the coverage, 1 - a slice mask) is 0.
constexpr float kMinWeight = 1e-6f;

// The cost of an FFT convolution, in direct convolution taps per pixel of the padded FFT image
// (see convolutionCost())
constexpr double kFFTCost = 100.; // measured with pocketfft on 1920x1080 frames

// The standard deviation of the Gaussian aperture of blur radius r is r/sqrt(8), and the kernel
// is truncated to |dx|, |dy| <= r.
constexpr double kGaussianSigmaPerRadius = 0.35355339059327376; // 1/sqrt(8)

// Number of pixels read on each side of a pixel to blur it with a kernel of radius radiusPixels,
// for all the apertures. Used for the render window padding, which the caller's render and
// getRegionsOfInterest() must share, and for the bounding boxes of what gets blurred.
inline int
blurPadding(double radiusPixels)
{
    return static_cast<int>( std::ceil(radiusPixels) ) + 1;
}

// Whether the render scale is reduced (proxy). These renders, as the draft renders, use the
// Gaussian filter whatever the Filter Shape.
inline bool
isProxyScale(const OfxPointD& renderScale)
{
    return (renderScale.x < 1.) || (renderScale.y < 1.);
}

// The blur radii in pixels at the render scale of a canonical blur radius (see kParamSizeHint):
// the horizontal radius is the vertical one divided by the pixel aspect ratio par, so that the
// blur is a circle on the displayed image.
inline OfxPointD
pixelRadius(double radius,
            const OfxPointD& renderScale,
            double par)
{
    return { radius * renderScale.x / par, radius * renderScale.y };
}

// The render window padding, in pixels at the render scale, for the maximum blur radius (Maximum
// Size), on pixels of aspect ratio par. The caller's render and getRegionsOfInterest() must use the
// same padding. Along x, it covers the radius in pixels of the Image filter too (which ignores
// par).
inline OfxPointI
renderPadding(double maxRadius,
              const OfxPointD& renderScale,
              double par)
{
    const OfxPointD radius = pixelRadius( (std::max)(0., maxRadius), renderScale, (std::min)(par, 1.) );

    return { blurPadding(radius.x), blurPadding(radius.y) };
}

// Pixel aspect ratio of a clip, falling back to 1 if the host returns an invalid value.
inline double
clipPAR(const Clip* clip)
{
    return Coords::parOrOne( clip ? clip->getPixelAspectRatio() : 1. );
}

// the options of kParamImageFilter, in the order of the reference (SupportExt's Box is not one of them)
constexpr FilterEnum kImageFilters[] = { eFilterImpulse, eFilterBilinear, eFilterCubic, eFilterKeys, eFilterSimon, eFilterRifman,
                                         eFilterMitchell, eFilterParzen, eFilterNotch, eFilterLanczos4, eFilterLanczos6, eFilterSinc4 };
constexpr int kImageFilterDefault = 2; // Cubic

// The 1D Gaussian kernel of standard deviation sigma, truncated to |x| <= half, normalized.
inline CImg<cimgpix_t>
truncatedGaussianKernel(double sigma,
                        int half)
{
    CImg<cimgpix_t> k(2 * half + 1, 1, 1, 1, 0.f);
    cimg_forX(k, x) {
        const double d = x - half;
        k(x) = static_cast<cimgpix_t>( std::exp( -d * d / (2 * sigma * sigma) ) );
    }
    k /= static_cast<cimgpix_t>( k.sum() );

    return k;
}

// The costs, in direct convolution taps, of convolving img by a kernel directly, at directTaps
// taps per pixel, and with the FFT of the image zero-padded to (at least) paddedW x paddedH
// pixels, at kFFTCost taps per pixel of the FFT image (see cimgFFTSize()).
struct ConvolutionCost
{
    double direct;
    double fft;
};

inline ConvolutionCost
convolutionCost(const CImg<cimgpix_t>& img,
                double directTaps,
                int paddedW,
                int paddedH)
{
    const double fftArea = static_cast<double>( cimgFFTSize( static_cast<unsigned int>(paddedW) ) ) *
                           cimgFFTSize( static_cast<unsigned int>(paddedH) );

    return { directTaps * img.width() * img.height(), kFFTCost * fftArea };
}

// In-place convolution of all channels of img by the centered kernel k times scale, with the FFT.
inline void
convolveAllChannelsFFT(CImg<cimgpix_t>& img,
                       const CImg<cimgpix_t>& k,
                       double scale,
                       const ImageEffect& effect)
{
    std::vector<int> chans( img.spectrum() );
    for (int c = 0; c < img.spectrum(); ++c) {
        chans[c] = c;
    }
    cimgConvolveFFT( img, chans, k, scale, -(k.width() / 2), -(k.height() / 2), effect );
}

// In-place separable Gaussian blur of all channels of img, of standard deviations (sigmaX,
// sigmaY), truncated to |dx| <= halfX and |dy| <= halfY, with zero boundary conditions (as the
// other apertures). Large kernels use the FFT, whose cost does not depend on the kernel size,
// with the same (separable) kernel; small ones a direct convolution along each axis. Without
// allowFFT, every kernel uses the direct convolution.
inline void
truncatedGaussianBlur(CImg<cimgpix_t>& img,
                      double sigmaX,
                      double sigmaY,
                      int halfX,
                      int halfY,
                      const ImageEffect& effect,
                      bool allowFFT = true)
{
    const bool blurX = (halfX > 0) && (sigmaX > 0.);
    const bool blurY = (halfY > 0) && (sigmaY > 0.);
    if (!blurX && !blurY) {
        return;
    }
    const CImg<cimgpix_t> kx = blurX ? truncatedGaussianKernel(sigmaX, halfX) : CImg<cimgpix_t>(1, 1, 1, 1, 1.f);
    const CImg<cimgpix_t> ky = blurY ? truncatedGaussianKernel(sigmaY, halfY).get_transpose() : CImg<cimgpix_t>(1, 1, 1, 1, 1.f);
    // the direct convolution costs one tap per pixel and kernel pixel along each axis
    const ConvolutionCost cost = convolutionCost( img, kx.width() + ky.height(),
                                                  img.width() + kx.width() - 1, img.height() + ky.height() - 1 );
    if ( allowFFT && (cost.direct > cost.fft) ) {
        CImg<cimgpix_t> k( kx.width(), ky.height() );
        cimg_forXY(k, x, y) {
            k(x, y) = kx(x) * ky(0, y);
        }
        convolveAllChannelsFFT(img, k, 1., effect);

        return;
    }
    for (int c = 0; c < img.spectrum() && !effect.abort(); ++c) {
        CImg<cimgpix_t> channel = img.get_shared_channel(c);
        if (blurX) {
            channel.convolve(kx, 0);
        }
        if (blurY) {
            channel.convolve(ky, 0);
        }
    }
}

// In-place Gaussian blur of all channels of img for the blur radii (rx, ry) (see
// kGaussianSigmaPerRadius).
inline void
gaussianBlur(CImg<cimgpix_t>& img,
             double rx,
             double ry,
             const ImageEffect& effect,
             bool allowFFT = true)
{
    truncatedGaussianBlur( img, rx * kGaussianSigmaPerRadius, ry * kGaussianSigmaPerRadius,
                           static_cast<int>( std::floor(rx) ), static_cast<int>( std::floor(ry) ), effect, allowFFT );
}

// The edge of the Disc aperture is kDiscEdgeInset pixel inside the blur radius along the larger
// axis of the ellipse (and kDiscEdgeInset*ry/rx along the smaller one). A radius of at most
// kDiscEdgeInset has no area. In the default build, along the larger axis, the kernel pixels
// (those that the disc covers, even partly) are those whose centers are within the blur radius;
// with ZDEFOCUS_NK_COMPAT, see discEdgeWeight() and discReach().
// ZDEFOCUS_NK_COMPAT must be defined for the whole CImg bundle (CImgDefocus.cpp includes this
// header too): ZDefocus-compat.md, section 1.
#ifdef ZDEFOCUS_NK_COMPAT
// ZDefocus-compat.md, section 2.1: the reference's softer edge, about 0.57 pixel inside the blur
// radius (see discEdgeWeight()). The default build keeps the exact area coverage of the ellipse,
// the more principled antialiasing. kDiscEdgeInset and kDiscEdgeSigma were fitted to the
// reference's renders of an impulse and a ramp at Sizes 8 to 20, Maximum Size 10 and 40
// (ZDefocus-compat.md, section 2.1).
constexpr double kDiscEdgeInset = 0.57;

// The reference's disc edge (ZDefocus-compat.md, section 2.1): a step at the edge, smoothed by a
// Gaussian of standard deviation kDiscEdgeSigma pixel across it (fitted, see above). Farther than
// kDiscEdgeSupport from the edge, the weight is 0 outside and 1 inside: that truncation is ours,
// not a fit, and the Gaussian's tail there is 8.7e-7.
constexpr double kDiscEdgeSigma = 0.23;
constexpr double kDiscEdgeSupport = 1.1;

// The weight of the point (x, y) (in pixels from the kernel center) of the reference's Disc whose
// edge is the ellipse of radii (ex, ey): 0.5*erfc((d - ey)/(kDiscEdgeSigma*sqrt(2))), with d the
// distance of the point to the center in the metric where the ellipse is the circle of radius ey.
inline double
discEdgeWeight(double x,
               double y,
               double ex,
               double ey)
{
    if ( !(ex > 0.) || !(ey > 0.) ) {
        return 0.;
    }
    const double t = std::hypot(x * ey / ex, y) - ey;
    if ( !(t <= kDiscEdgeSupport) ) { // NaN too
        return 0.;
    }
    if (t < -kDiscEdgeSupport) {
        return 1.;
    }

    return 0.5 * std::erfc( t / ( kDiscEdgeSigma * std::sqrt(2.) ) );
}

// The reach of the reference's Disc kernel whose edge is the ellipse of radii (ex, ey) (both
// positive), in pixels from its center along x and y: the farthest offsets at which
// discEdgeWeight() is not 0. In the metric of discEdgeWeight(), the kernel ends kDiscEdgeSupport
// beyond the edge, so along x it ends ex/ey times that far: with ex > ey (a large Aspect Ratio),
// the reach along x is more than kDiscEdgeSupport beyond the edge.
inline OfxPointD
discReach(double ex,
          double ey)
{
    return { ex * (ey + kDiscEdgeSupport) / ey, ey + kDiscEdgeSupport };
}

// The reach (see discReach()) of the Disc kernel of blur radii (rx, ry) in pixels, whose edge is
// kDiscEdgeInset inside them (see apertureBlur()); 0 if the disc has no area.
inline OfxPointD
discBlurReach(double rx,
              double ry)
{
    const double e = (std::max)(rx, ry);
    if ( !(e > kDiscEdgeInset) || !(rx > 0.) || !(ry > 0.) ) {
        return {0., 0.};
    }
    const double f = (e - kDiscEdgeInset) / e;

    return discReach(rx * f, ry * f);
}

// The number of pixels read on each side of a pixel to blur it with the Disc kernel of blur radii
// r (see blurPadding()): along the larger axis of a thin disc, the soft edge reaches past the blur
// padding.
inline OfxPointI
discPadding(const OfxPointD& r)
{
    const OfxPointD reach = discBlurReach(r.x, r.y);

    return { (std::max)( blurPadding(r.x), static_cast<int>( std::floor(reach.x) ) ),
             (std::max)( blurPadding(r.y), static_cast<int>( std::floor(reach.y) ) ) };
}

#else
constexpr double kDiscEdgeInset = 0.5;
#endif

// The area of the part of the disc of radius R centered at the origin that is within [0, x] x
// [0, y], for x, y >= 0.
inline double
discQuadrantArea(double x,
                 double y,
                 double R)
{
    x = (std::min)(x, R);
    y = (std::min)(y, R);
    if ( !(x > 0.) || !(y > 0.) ) {
        return 0.;
    }
    // the edge of the disc is at the height y at the abscissa xc: the rectangle [0, xc] x [0, y]
    // is inside it, and the part of [xc, x] below the edge
    const double xc = std::sqrt( (std::max)(0., R * R - y * y) );
    if (x <= xc) {
        return x * y;
    }
    // the integral of sqrt(R^2 - u^2)
    const auto primitive = [R](double u) {
        return 0.5 * ( u * std::sqrt( (std::max)(0., R * R - u * u) ) + R * R * std::asin( (std::min)(1., u / R) ) );
    };

    return xc * y + primitive(x) - primitive(xc);
}

// The signed area of the part of the disc of radius R centered at the origin between the axes
// and (x, y): the area within [0, x] x [0, y], negative if one of x and y is.
inline double
discCornerArea(double x,
               double y,
               double R)
{
    const double a = discQuadrantArea(std::abs(x), std::abs(y), R);

    return ( (x < 0.) != (y < 0.) ) ? -a : a;
}

// The area of the part of the rectangle [x1, x2] x [y1, y2] that is inside the ellipse of radii
// (ex, ey) centered at the origin (scaled along x, the ellipse is the circle of radius ey).
inline double
ellipseCoverage(double x1,
                double x2,
                double y1,
                double y2,
                double ex,
                double ey)
{
    if ( !(ex > 0.) || !(ey > 0.) ) {
        return 0.;
    }
    const double s = ey / ex;
    const double area = discCornerArea(x2 * s, y2, ey) - discCornerArea(x1 * s, y2, ey) -
                        discCornerArea(x2 * s, y1, ey) + discCornerArea(x1 * s, y1, ey);

    return area / s;
}

// The weight of the kernel pixel (dx, dy) of the Disc aperture whose edge is the ellipse of radii
// ex, ey (in pixels): the fraction of the pixel's area that is inside the ellipse (with
// ZDEFOCUS_NK_COMPAT, the reference's soft edge at the pixel center, see discEdgeWeight()).
inline double
discWeight(int dx,
           int dy,
           double ex,
           double ey)
{
#ifdef ZDEFOCUS_NK_COMPAT
    return discEdgeWeight(dx, dy, ex, ey);
#else
    return ellipseCoverage(dx - 0.5, dx + 0.5, dy - 0.5, dy + 0.5, ex, ey);
#endif
}

// The weight of the kernel pixel (dx, dy) of the span disc of radii (rx, ry) in pixels (see
// spanDiscBlur()).
inline double
spanDiscWeight(int dx,
               int dy,
               double rx,
               double ry)
{
    const int ady = std::abs(dy);
    // the coverage of the row: the last one is partially covered
    const double row = (std::min)( 1., (std::max)(0., ry - (ady - 1) ) );
    if ( !(row > 0.) ) {
        return 0.;
    }
    // the half-width of the row, from the axis of the quarter of the disc
    const double t = (std::max)(0, ady - 1);
    const double u = (ry > 0.) ? (t / ry) : 0.;
    const double w = rx * std::sqrt( (std::max)(0., 1. - u * u) );

    return row * (std::min)( 1., (std::max)(0., w - (std::abs(dx) - 1) ) );
}

// The edge of a disc kernel (see boxRowKernel()): the fraction of each pixel's area inside the
// ellipse (discWeight(), ZDefocusCImg's Disc), or the spans of the span disc (spanDiscWeight(),
// DefocusCImg's Disc).
enum DiscEdgeEnum
{
    eDiscEdgeArea,
    eDiscEdgeSpan,
};

// Below this, the difference between the weights of two kernel pixels is a rounding error.
constexpr double kWeightEpsilon = 1e-9;

// A kernel whose rows are sums of nested centered boxes (see boxRowKernel()): the kernel of
// (2*Rx + 1) x (2*Ry + 1) pixels whose pixel (dx, dy) has the weight half(|dx|, dy + Ry), not
// normalized (the weights sum to total).
struct BoxRowKernel
{
    struct Box
    {
        int half; // the pixels |dx| <= half of the row
        double weight; // get this weight
    };

    int Rx = 0;
    int Ry = 0;
    std::vector<std::vector<Box> > rows; // the boxes of each row dy, at index dy + Ry
    CImg<double> half; // the weights of the pixels dx >= 0
    double total = 0.; // the sum of the kernel weights

    // the number of boxes of all the rows
    double boxCount() const
    {
        double n = 0.;
        for (const std::vector<Box>& r : rows) {
            n += r.size();
        }

        return n;
    }

    // the kernel as an image, not normalized
    CImg<cimgpix_t> image() const
    {
        CImg<cimgpix_t> k(2 * Rx + 1, 2 * Ry + 1);
        cimg_forXY(k, x, y) {
            k(x, y) = static_cast<cimgpix_t>( half(std::abs(x - Rx), y) );
        }

        return k;
    }
};

// The disc kernel of (2*Rx + 1) x (2*Ry + 1) pixels whose pixel (dx, dy) has the weight
// discWeight(dx, dy, ex, ey) (spanDiscWeight() with eDiscEdgeSpan), as nested boxes. The weights
// of each row decrease away from its center (each row is symmetric), so that the row is a sum of
// nested centered boxes: a box of half-width j with the weight w(j) - w(j + 1). The pixels well
// inside the disc have the weight 1 up to rounding errors, so its inside is a single box per row.
inline BoxRowKernel
boxRowKernel(int Rx,
             int Ry,
             double ex,
             double ey,
             DiscEdgeEnum edge = eDiscEdgeArea)
{
    BoxRowKernel k;
    k.Rx = Rx;
    k.Ry = Ry;
    k.rows.resize(2 * Ry + 1);
    k.half.assign(Rx + 1, 2 * Ry + 1);
    for (int dy = -Ry; dy <= Ry; ++dy) {
        std::vector<BoxRowKernel::Box>& boxes = k.rows[dy + Ry];
        double next = 0.; // the weight of pixel j + 1: the sum of the boxes so far
        for (int j = Rx; j >= 0; --j) {
            const double w = (edge == eDiscEdgeSpan) ? spanDiscWeight(j, dy, ex, ey) : discWeight(j, dy, ex, ey);
            k.half(j, dy + Ry) = w;
            k.total += (j == 0) ? w : 2 * w;
            if (w - next > kWeightEpsilon) {
                boxes.push_back( {j, w - next} );
                next = w;
            }
        }
    }

    return k;
}

// The smallest image (in pixels) whose rows boxRowConvolve() processes in parallel, in CImg's default
// OpenMP mode (cimg_openmp_if_size(): mode 0 never does, mode 1 always does).
constexpr double kParallelMinPixels = 65536.;

// In-place direct convolution of all channels of img by the box-row kernel k, times norm. Each
// box costs one difference of the prefix sums of its row, so a pixel costs one lookup per box.
// Pixels outside of the image are zero. The prefix sums leave out the non-finite pixels (NaN or
// +-inf), which would make every later prefix sum of the row non-finite, and so every box to their
// right (inf - inf is NaN): a box that holds one is summed pixel by pixel, so that the non-finite
// value only reaches the pixels whose kernel covers it, as with any direct convolution. With
// rowStep > 1, only the rows y of img where y + rowOrigin is a multiple of rowStep are used (the
// others must be zero).
// Each output row is summed box by box over the whole row (the inner loop runs along x, on
// contiguous prefix sums), and the rows in parallel (OpenMP, see kParallelMinPixels): each pixel
// adds the same terms in the same order as a pixel-by-pixel loop, so the result does not depend on
// the loop order or on the number of threads. The non-finite counts are only read on the rows that
// have one.
inline void
boxRowConvolve(CImg<cimgpix_t>& img,
               const BoxRowKernel& k,
               double norm,
               const ImageEffect& effect,
               int rowStep = 1,
               int rowOrigin = 0)
{
    const int W = img.width();
    const int H = img.height();
    rowStep = (std::max)(1, rowStep);
    CImg<double> prefix(W + 1, H);
    CImg<int> nonFinite(W + 1, H); // the same prefix counts of the non-finite pixels
    CImg<double> acc(W, H); // the sums of the output pixels
    for (int c = 0; c < img.spectrum(); ++c) {
        if ( effect.abort() ) {
            return;
        }
        // prefix(x, y): the sum of the finite pixels of row y left of x
        cimg_pragma_openmp(parallel for cimg_openmp_if_size(static_cast<double>(W) * H, kParallelMinPixels))
        for (int y = 0; y < H; ++y) {
            double sum = 0.;
            int count = 0;
            prefix(0, y) = 0.;
            nonFinite(0, y) = 0;
            for (int x = 0; x < W; ++x) {
                const cimgpix_t v = img(x, y, 0, c);
                if ( std::isfinite(v) ) {
                    sum += v;
                } else {
                    ++count;
                }
                prefix(x + 1, y) = sum;
                nonFinite(x + 1, y) = count;
            }
        }
        cimg_pragma_openmp(parallel for cimg_openmp_if_size(static_cast<double>(W) * H, kParallelMinPixels))
        for (int y = 0; y < H; ++y) {
            double* const s = acc.data(0, y);
            std::fill(s, s + W, 0.);
            // the first kernel row dy whose row yy = y + dy is used: y + dy + rowOrigin is a
            // multiple of rowStep; then every rowStep-th row
            const int dy0 = -k.Ry + ( ( -(y - k.Ry + rowOrigin) ) % rowStep + rowStep ) % rowStep;
            for (int dy = dy0; dy <= k.Ry; dy += rowStep) {
                const int yy = y + dy;
                if ( (yy < 0) || (yy >= H) ) {
                    continue;
                }
                const double* const p = prefix.data(0, yy);
                const int* const n = nonFinite.data(0, yy);
                const bool rowNonFinite = (n[W] != 0);
                const cimgpix_t* const row = img.data(0, yy, 0, c);
                for (const BoxRowKernel::Box& b : k.rows[dy + k.Ry]) {
                    const double w = b.weight;
                    const int h = b.half;
                    // the pixels x in [x1, x2) of the box at x, clamped to the row
                    const auto addClamped = [&](int xBegin, int xEnd) {
                        for (int x = xBegin; x < xEnd; ++x) {
                            const int x1 = (std::max)(x - h, 0);
                            const int x2 = (std::min)(x + h + 1, W);
                            if ( rowNonFinite && (n[x2] != n[x1]) ) {
                                double box = 0.;
                                for (int xx = x1; xx < x2; ++xx) {
                                    box += row[xx];
                                }
                                s[x] += w * box;
                            } else {
                                s[x] += w * (p[x2] - p[x1]);
                            }
                        }
                    };
                    // on a row of finite pixels, the boxes x in [h, W - h) are within the row
                    const int in1 = (std::min)(h, W);
                    const int in2 = rowNonFinite ? in1 : (std::max)(in1, W - h);
                    addClamped(0, in1);
                    for (int x = in1; x < in2; ++x) {
                        s[x] += w * (p[x + h + 1] - p[x - h]);
                    }
                    addClamped(in2, W);
                }
            }
        }
        cimgpix_t* const out = img.data(0, 0, 0, c);
        const double* const a = acc.data();
        for (std::size_t i = 0, size = static_cast<std::size_t>(W) * H; i < size; ++i) {
            out[i] = static_cast<cimgpix_t>(a[i] * norm);
        }
    }
}

// In-place blur of all channels of a planar image by the disc kernel of (2*Rx + 1) x (2*Ry + 1)
// pixels of edge radii ex, ey and edge edge (see boxRowKernel()), normalized. Pixels outside of
// the image are zero, as with the other apertures. The direct convolution costs about two taps
// per box and pixel (its two prefix sums): O(width*height*(Rx + Ry)) per channel. Large kernels
// use the FFT of the same kernel, whose cost does not depend on its size (unless allowFFT is
// false). With rowStep > 1, only the rows y of img where y + rowOrigin is a multiple of rowStep
// may be non-zero (the others must be zero): the direct convolution skips the others.
inline void
boxRowBlur(CImg<cimgpix_t>& img,
           int Rx,
           int Ry,
           double ex,
           double ey,
           const ImageEffect& effect,
           DiscEdgeEnum edge = eDiscEdgeArea,
           bool allowFFT = true,
           int rowStep = 1,
           int rowOrigin = 0)
{
    const int W = img.width();
    const int H = img.height();
    if ( (W <= 0) || (H <= 0) || (Rx < 0) || (Ry < 0) ) {
        return;
    }
    const BoxRowKernel k = boxRowKernel(Rx, Ry, ex, ey, edge);
    if ( !(k.total > 0.) ) {
        return;
    }
    const double norm = 1. / k.total;
    rowStep = (std::max)(1, rowStep);
    const ConvolutionCost cost = convolutionCost(img, 2. * k.boxCount() / rowStep, W + 2 * Rx, H + 2 * Ry);
    if ( allowFFT && (cost.direct > cost.fft) ) {
        convolveAllChannelsFFT(img, k.image(), norm, effect);

        return;
    }
    boxRowConvolve(img, k, norm, effect, rowStep, rowOrigin);
}

// In-place disc blur of all channels of a planar image, by the disc whose antialiased edge is the
// ellipse of radii ex, ey (in pixels): each kernel pixel has the weight discWeight(), the
// fraction of its area inside the ellipse (with ZDEFOCUS_NK_COMPAT, the reference's soft edge, see
// discEdgeWeight()), normalized (see boxRowBlur()).
inline void
discBlur(CImg<cimgpix_t>& img,
         double ex,
         double ey,
         const ImageEffect& effect,
         bool allowFFT = true)
{
    if ( !(ex > 0.) || !(ey > 0.) ) {
        return;
    }
#ifdef ZDEFOCUS_NK_COMPAT
    // the kernel rows |dy| <= Ry and columns |dx| <= Rx: the pixels within kDiscEdgeSupport of
    // the ellipse, in the metric of discEdgeWeight() (see discReach())
    const OfxPointD reach = discReach(ex, ey);
    const int Ry = static_cast<int>( std::floor(reach.y) );
    const int Rx = static_cast<int>( std::floor(reach.x) );
#else
    // the kernel rows |dy| <= Ry and columns |dx| <= Rx: the pixels that the ellipse covers
    const int Ry = static_cast<int>( std::floor(ey + 0.5) );
    const int Rx = static_cast<int>( std::floor(ex + 0.5) );
#endif
    boxRowBlur(img, Rx, Ry, ex, ey, effect, eDiscEdgeArea, allowFFT);
}

// Whether img has a pixel that is not finite (NaN or +-inf).
inline bool
hasNonFinite(const CImg<cimgpix_t>& img)
{
    cimg_for(img, p, cimgpix_t) {
        if ( !std::isfinite(*p) ) {
            return true;
        }
    }

    return false;
}

// In-place blur of all channels of a planar image by the span disc of radii (rx, ry) in pixels
// (DefocusCImg's Disc): the ellipse of radii (rx, ry) whose four quarters are pulled one pixel
// apart along both axes, so that a radius of 1 is a 3x3 box and the kernel is 2*ceil(r) + 1 pixels
// wide. Each row dy is a span of half-width w = rx*sqrt(1 - (max(0, |dy| - 1)/ry)^2) whose end
// pixel has the fraction of it that the span covers, min(1, max(0, w - (|dx| - 1))); the rows have
// the weight min(1, max(0, ry - (|dy| - 1))), so that the last one counts for the fraction of it
// that the disc covers. The reference's renders of an impulse are this kernel within 3e-9 (their
// float rounding), at radii 0.5 to 30, aspect ratios 0.5 and 2, and a pixel aspect ratio of 2.
inline void
spanDiscBlur(CImg<cimgpix_t>& img,
             double rx,
             double ry,
             const ImageEffect& effect,
             bool allowFFT = true,
             int rowStep = 1,
             int rowOrigin = 0)
{
    if ( !(rx >= 0.) || !(ry >= 0.) || ( (rx <= 0.) && (ry <= 0.) ) ) {
        return;
    }
    const int Rx = static_cast<int>( std::ceil(rx) );
    const int Ry = static_cast<int>( std::ceil(ry) );
    boxRowBlur(img, Rx, Ry, rx, ry, effect, eDiscEdgeSpan, allowFFT, rowStep, rowOrigin);
}

// In-place direct convolution of all channels of img by the centered kernel k (of odd sizes),
// normalized by sum, with zero boundary conditions. The non-finite pixels (NaN or +-inf) are left
// out of the convolution, which would give 0 * inf = NaN at the output pixels where their kernel
// weight is 0, and their products by the kernel are then added over their footprint where the
// weight is not 0, as cimgConvolveFFT() does: they only reach the pixels whose kernel covers them.
inline void
kernelConvolveDirect(CImg<cimgpix_t>& img,
                     const CImg<cimgpix_t>& k,
                     double sum,
                     const ImageEffect& effect)
{
    const CImg<cimgpix_t> kn = k / static_cast<cimgpix_t>(sum);
    const int cx = k.width() / 2;
    const int cy = k.height() / 2;
    struct NonFinite
    {
        int x, y;
        cimgpix_t v;
    };
    std::vector<NonFinite> nonFinite;
    for (int c = 0; c < img.spectrum() && !effect.abort(); ++c) {
        CImg<cimgpix_t> channel = img.get_shared_channel(c);
        nonFinite.clear();
        cimg_forXY(channel, x, y) {
            if ( !std::isfinite( channel(x, y) ) ) {
                nonFinite.push_back( { x, y, channel(x, y) } );
                channel(x, y) = 0.f;
            }
        }
        channel.convolve(kn, 0); // zero boundary conditions, centered kernel
        // a convolution: the pixel p reaches the pixels p + (kx - cx, ky - cy) with the weight
        // kn(kx, ky)
        for (const NonFinite& p : nonFinite) {
            cimg_forXY(kn, kx, ky) {
                const int x = p.x + kx - cx;
                const int y = p.y + ky - cy;
                if ( (kn(kx, ky) != 0) && (x >= 0) && ( x < channel.width() ) && (y >= 0) && ( y < channel.height() ) ) {
                    channel(x, y) += kn(kx, ky) * p.v;
                }
            }
        }
    }
}

// In-place blur of all channels of img by the centered kernel k (of odd sizes), normalized. Pixels
// outside of the image are zero. The direct convolution (see kernelConvolveDirect()) is used for
// small kernels, and for every kernel without allowFFT; the FFT for the others, and also for the
// small kernels of an image with non-finite pixels (which keeps ZDefocusCImg's renders), as both
// keep the non-finite pixels within their kernel.
inline void
kernelBlur(CImg<cimgpix_t>& img,
           const CImg<cimgpix_t>& k,
           const ImageEffect& effect,
           bool allowFFT = true)
{
    const double sum = k.sum();
    if ( !(sum > 0.) ) {
        return;
    }
    // the direct convolution costs one tap per pixel and kernel pixel
    const ConvolutionCost cost = convolutionCost( img, static_cast<double>( k.size() ),
                                                  img.width() + k.width() - 1, img.height() + k.height() - 1 );
    if ( !allowFFT || ( (cost.direct < cost.fft) && !hasNonFinite(img) ) ) {
        kernelConvolveDirect(img, k, sum, effect);

        return;
    }
    convolveAllChannelsFFT(img, k, 1. / sum, effect);
}

// The Image filter (see kParamBokehFilterOptionImage): the kernel images (the Filter channel, and with
// Use Input Channels one per Source channel), within the Filter's region of definition, and how they
// are resized.
struct ImageFilter
{
    std::vector<CImg<cimgpix_t> > kernels; // [0]: the Filter Channel; then the kernel of each Source channel, if any
    int nComps = 0; // the number of Source channels (the colors of each group, see imageBlur())
    bool perChannel = false; // Use Input Channels: the color channel c of a layer uses kernels[1 + c]
    FilterEnum filter = eFilterCubic;
    bool clamp = false;

    bool empty() const { return kernels.empty() || kernels[0].is_empty(); }
};

// The resampling weights from the n pixels of a Filter image to the 2h + 1 kernel pixels at the
// offsets -h..h from the kernel center (rows: kernel pixels, columns: Filter pixels), for the scale
// s (kernel pixels per Filter pixel): the Filter's center is the kernel center (the center of
// the pixel at offset 0). The filter samples the Filter at the center of the kernel pixel's
// footprint, widened by 1/s when s < 1 (impulse: the nearest Filter pixel).
inline CImg<double>
resampleWeights(int n,
                int h,
                double s,
                FilterEnum filter)
{
    CImg<double> w(n, 2 * h + 1, 1, 1, 0.);
    const double widen = (std::max)(1., 1. / s);
    const double radius = ofxsFilterRadius(filter) * widen;
    for (int o = -h; o <= h; ++o) {
        const double u = 0.5 * n + o / s; // in Filter pixels, the pixel i spanning [i, i + 1]
        double* row = w.data(0, o + h);
        if (filter == eFilterImpulse) {
            const int i = static_cast<int>( std::floor(u) );
            if ( (i >= 0) && (i < n) ) {
                row[i] = 1.;
            }
        } else {
            const int i1 = (std::max)( 0, static_cast<int>( std::floor(u - radius) ) );
            const int i2 = (std::min)( n - 1, static_cast<int>( std::ceil(u + radius) ) );
            for (int i = i1; i <= i2; ++i) {
                row[i] = ofxsFilterKernel( filter, (i + 0.5 - u) / widen ) / widen;
            }
        }
    }

    return w;
}

// The [first, last + 1) span of the non-zero weights of each row of w (see resampleWeights()).
inline std::vector<std::pair<int, int> >
weightSpans(const CImg<double>& w)
{
    std::vector<std::pair<int, int> > spans( w.height(), std::make_pair(0, 0) );
    cimg_forY(w, y) {
        int i1 = 0;
        while ( (i1 < w.width()) && (w(i1, y) == 0.) ) {
            ++i1;
        }
        int i2 = w.width();
        while ( (i2 > i1) && (w(i2 - 1, y) == 0.) ) {
            --i2;
        }
        spans[y] = std::make_pair(i1, i2);
    }

    return spans;
}

// The kernel of the Filter image k for the blur radii (rx, ry) in pixels: k is scaled so that its
// larger dimension spans twice the blur radius (2*rx pixels along x if it is its width, 2*ry along
// y if it is its height), the other one in proportion, its center on the kernel center, and it is
// resampled with the filter. The size follows the blur radius continuously. (The reference's
// kernel is half a pixel off its center, to the bottom left of the blurred pixel, and its size goes
// in steps of two pixels: neither is copied, see tests/nuke.)
inline CImg<cimgpix_t>
resizeImageKernel(const CImg<cimgpix_t>& k,
                  double rx,
                  double ry,
                  const ImageFilter& f)
{
    const int kw = k.width();
    const int kh = k.height();
    const double m = (std::max)(kw, kh);
    // the scales, in kernel pixels per Filter pixel
    const double sx = 2. * rx / m;
    const double sy = 2. * ry / m;
    if ( !(sx > 0.) || !(sy > 0.) ) {
        return CImg<cimgpix_t>();
    }
    // the scaled Filter, up to the reach of the filter, but within the blur padding (see
    // blurPadding())
    const double reach = ofxsFilterRadius(f.filter);
    const int hx = (std::min)( static_cast<int>( std::ceil( 0.5 * kw * sx + reach * (std::max)(1., sx) ) ), blurPadding(rx) );
    const int hy = (std::min)( static_cast<int>( std::ceil( 0.5 * kh * sy + reach * (std::max)(1., sy) ) ), blurPadding(ry) );
    const CImg<double> wx = resampleWeights(kw, hx, sx, f.filter);
    const CImg<double> wy = resampleWeights(kh, hy, sy, f.filter);
    // out = wy * k * wx^T, in two passes, over the few non-zero weights of each row
    const std::vector<std::pair<int, int> > spanY = weightSpans(wy);
    const std::vector<std::pair<int, int> > spanX = weightSpans(wx);
    CImg<double> tmp(kw, 2 * hy + 1, 1, 1, 0.);
    cimg_forXY(tmp, x, y) {
        double v = 0.;
        for (int j = spanY[y].first; j < spanY[y].second; ++j) {
            v += wy(j, y) * k(x, j);
        }
        tmp(x, y) = v;
    }
    CImg<cimgpix_t> out(2 * hx + 1, 2 * hy + 1, 1, 1, 0);
    cimg_forXY(out, x, y) {
        double v = 0.;
        for (int i = spanX[x].first; i < spanX[x].second; ++i) {
            v += wx(i, x) * tmp(i, y);
        }
        out(x, y) = static_cast<cimgpix_t>( f.clamp ? (std::max)(0., v) : v );
    }

    return out;
}

// In-place blur of all channels of a planar image by the Image filter, with the blur radii (rx, ry)
// in pixels. Pixels outside of the image are zero. With Use Input Channels, the channels are
// groups of nComps + 1: nComps colors, each blurred by its own kernel, then a mask, blurred by
// the Filter Channel kernel.
inline void
imageBlur(CImg<cimgpix_t>& img,
          const ImageFilter& f,
          double rx,
          double ry,
          const ImageEffect& effect,
          bool allowFFT = true)
{
    if ( f.empty() || !(rx > 0.) || !(ry > 0.) ) {
        return;
    }
    const CImg<cimgpix_t> k0 = resizeImageKernel(f.kernels[0], rx, ry, f);
    if ( !f.perChannel || (f.nComps <= 0) ) {
        kernelBlur(img, k0, effect, allowFFT);

        return;
    }
    std::vector<CImg<cimgpix_t> > kc;
    for (int c = 0; c < f.nComps; ++c) {
        kc.push_back( resizeImageKernel(f.kernels[1 + c], rx, ry, f) );
    }
    for (int c = 0; c < img.spectrum() && !effect.abort(); ++c) {
        const int comp = c % (f.nComps + 1); // nComps is the mask of the group
        CImg<cimgpix_t> channel = img.get_shared_channel(c);
        kernelBlur(channel, (comp < f.nComps) ? kc[comp] : k0, effect, allowFFT);
    }
} // imageBlur

// The weight of the Disc filter of Filter Shape shape in (0, 1) at the normalized distance d from
// its center (d = 1 at the blur radius, see kParamFilterShapeHint): 1 up to shape, then the
// Gaussian exp(-4*t^2) of the distance t = (d - shape)/(1 - shape) beyond it, which is the
// Gaussian aperture at shape 0 (standard deviation radius/sqrt(8)). The reference's filter shape
// setup matches this profile within 0.005 at Filter Shape 0.5.
inline double
blendWeight(double d,
            double shape)
{
    const double t = (d - shape) / (1. - shape);

    return (t > 0.) ? std::exp(-4. * t * t) : 1.;
}

// In-place blur of all channels of img by the Disc filter of Filter Shape shape in (0, 1), with
// the blur radii (rx, ry) in pixels, truncated to |dx| <= rx and |dy| <= ry as the Gaussian.
inline void
blendBlur(CImg<cimgpix_t>& img,
          double rx,
          double ry,
          double shape,
          const ImageEffect& effect,
          bool allowFFT = true)
{
    const int hx = static_cast<int>( std::floor(rx) );
    const int hy = static_cast<int>( std::floor(ry) );
    if ( (hx <= 0) && (hy <= 0) ) {
        return;
    }
    CImg<cimgpix_t> k(2 * hx + 1, 2 * hy + 1);
    cimg_forXY(k, x, y) {
        const double dx = (hx > 0) ? (x - hx) / rx : 0.;
        const double dy = (hy > 0) ? (y - hy) / ry : 0.;
        k(x, y) = static_cast<cimgpix_t>( blendWeight(std::hypot(dx, dy), shape) );
    }
    kernelBlur(img, k, effect, allowFFT);
}

// The Bladed filter (see kParamBokehFilterOptionBladed), in coordinates where the radius of its
// corners is 1: n corners on the unit circle, the first one at the angle Rotation; each side is
// (1 - Roundness)*(the straight side) + Roundness*(the arc of the unit circle between its ends),
// both parametrized evenly between the corners. Along each ray from the center, at the fraction p
// of the distance to the edge, the filter is Inner Brightness up to the smaller of Inner Size and
// Inner Feather, 1 beyond the larger one, and linear in between (Inner Brightness may be any value,
// and Inner Size above 1 ends the ramp beyond the edge); with Catadioptric, it is 0 within
// Catadioptric Size of the center. Roundness beyond -1 and 1 extends the same blend (above 1, the
// sides bulge out of the unit circle). These fit the reference's filter shape setup and its
// renders of an impulse within about 0.5 pixel for Roundness from -0.5 to 1 (up to 2.5 pixels
// at Roundness -1, where the sides are the most concave).
class BladedFilter
{
public:
    BladedFilter(int blades,
                 double roundness,
                 double rotationDegrees,
                 double innerSize,
                 double innerFeather,
                 double innerBrightness,
                 bool catadioptric,
                 double catadioptricSize)
        : _blades( (std::max)(2, blades) )
        , _rotation(rotationDegrees * OFXS_PI / 180.)
        , _rampStart( (std::min)(innerSize, innerFeather) )
        , _rampEnd( (std::max)(innerSize, innerFeather) )
        , _innerBrightness(innerBrightness)
        , _scale( (std::max)( 1., std::abs(innerBrightness) ) )
        , _hole(catadioptric ? catadioptricSize : 0.)
    {
        if ( !(std::isfinite(_rotation)) ) {
            _rotation = 0.;
        }
        if ( (_rampStart >= 1.) && (_innerBrightness == 0.) ) {
            // Inner Size and Inner Feather both at 1 or more: the whole inside of the edge is the
            // inner polygon, at Inner Brightness. Normalized, any other Inner Brightness gives the
            // uniform polygon, and 0 gives the limit as Inner Brightness goes to 0, the same
            // polygon, not a filter of no area
            _innerBrightness = 1.;
        }
        double rho = std::isfinite(roundness) ? roundness : 0.;
        if (_blades == 2) {
            // the two sides bound the same lens whichever way they curve
            rho = std::abs(rho);
        } else {
            // the sides curve inwards at most until they leave the corners along the radius, so
            // that the edge stays star-shaped (this limits Roundness to -0.705 at 3 blades)
            const double side = 2. * OFXS_PI / _blades;
            rho = (std::max)( rho, -std::sin(side) / ( side - std::sin(side) ) );
        }
        setSides(rho);
    }

    // The kernel of (2*hx + 1) x (2*hy + 1) pixels, with the radii of the corners (rx, ry) in
    // pixels along x and y: each pixel is the average of the filter over its area (the pixels near
    // the edges are supersampled). A filter with no area (2 blades of Roundness 0, or a hole that
    // covers it) keeps some area: a lens of half-width half a pixel (a line up to one pixel thick),
    // or the tips of its corners, half a pixel deep.
    CImg<cimgpix_t> kernel(int hx,
                           int hy,
                           double rx,
                           double ry) const
    {
        CImg<cimgpix_t> k(2 * hx + 1, 2 * hy + 1, 1, 1, 0);
        if ( !(rx > 0.) || !(ry > 0.) ) {
            return k;
        }
        const double onePixel = 1. / (std::min)(rx, ry); // about one pixel, in filter units
        if ( (_blades == 2) && (_roundness < 0.5 * onePixel) ) {
            // the half width of the lens is its roundness
            BladedFilter thick(*this);
            thick.setSides(0.5 * onePixel);

            return thick.kernel(hx, hy, rx, ry);
        }
        const double hole = holeRadius(onePixel);
        // the step at the inner polygon, if its feather is shorter than a pixel
        const bool innerStep = (_innerBrightness != 1.) && (_rampEnd - _rampStart < onePixel);
        cimg_forXY(k, x, y) {
            const double u = (x - hx) / rx;
            const double v = (y - hy) / ry;
            const double r = std::hypot(u, v);
            const double edge = edgeRadius( std::atan2(v, u) );
            const bool smooth = (std::abs(r - edge) > onePixel) && ( (hole <= 0.) || (std::abs(r - hole) > onePixel) ) &&
                                ( !innerStep || (std::abs(r - _rampStart * edge) > onePixel) );
            if (smooth) {
                k(x, y) = static_cast<cimgpix_t>( value(u, v, hole) );
                continue;
            }
            double sum = 0.;
            for (int j = 0; j < kSuperSampling; ++j) {
                for (int i = 0; i < kSuperSampling; ++i) {
                    sum += value( (x - hx + (i + 0.5) / kSuperSampling - 0.5) / rx,
                                  (y - hy + (j + 0.5) / kSuperSampling - 0.5) / ry, hole );
                }
            }
            k(x, y) = static_cast<cimgpix_t>( sum / (kSuperSampling * kSuperSampling) );
        }

        return k;
    }

private:
    // The radius of the hole, with one pixel in filter units: Catadioptric Size up to one pixel
    // within the farthest edge, then half as fast, so that a hole that covers the whole filter
    // leaves the tips of the edge half a pixel deep, and the tips still thin continuously up to
    // there (a larger Catadioptric Size is the edge's radius).
    double holeRadius(double onePixel) const
    {
        const double size = (std::min)(_hole, _maxEdge);
        const double lastPixel = _maxEdge - onePixel;

        return (size <= lastPixel) ? size : lastPixel + 0.5 * (size - lastPixel);
    }

    // Tabulate the edge radius as a function of the angle within a side, of roundness rho: each
    // side is (1 - rho)*(the straight side) + rho*(the arc between its ends).
    void setSides(double rho)
    {
        _roundness = rho;
        const double side = 2. * OFXS_PI / _blades;
        _angles.resize(kSideSamples + 1);
        _radii.resize(kSideSamples + 1);
        for (int i = 0; i <= kSideSamples; ++i) {
            const double t = static_cast<double>(i) / kSideSamples;
            const double x = (1. - rho) * ( 1. + t * (std::cos(side) - 1.) ) + rho * std::cos(t * side);
            const double y = (1. - rho) * t * std::sin(side) + rho * std::sin(t * side);
            _angles[i] = std::atan2(y, x);
            _radii[i] = std::hypot(x, y);
        }
        // the corners are on the unit circle: pinned, so that a huge rho can't move them by cancellation
        // (with them, the table stays sorted for any finite rho)
        _angles.front() = 0.;
        _radii.front() = 1.;
        _angles.back() = side;
        _radii.back() = 1.;
        // edgeRadius() searches the angles
        assert( std::is_sorted( _angles.begin(), _angles.end() ) );
        _maxEdge = *std::max_element( _radii.begin(), _radii.end() );
    }

    // the filter at (x, y), in units of the radius of the corners, before antialiasing, with a
    // hole of that radius, divided by max(1, |Inner Brightness|) (the kernel is normalized, so the
    // scale changes nothing but keeps every value within [-1, 1], in float range)
    double value(double x,
                 double y,
                 double hole) const
    {
        const double r = std::hypot(x, y);
        if (r < hole) {
            return 0.;
        }
        const double edge = edgeRadius( std::atan2(y, x) );
        if ( !(r <= edge) ) {
            return 0.;
        }
        const double p = r / edge;
        if (p <= _rampStart) {
            return _innerBrightness / _scale;
        }
        if ( (p >= _rampEnd) || !(_rampEnd > _rampStart) ) {
            return 1. / _scale;
        }

        return ( _innerBrightness + (1. - _innerBrightness) * (p - _rampStart) / (_rampEnd - _rampStart) ) / _scale;
    }

    // the radius of the edge in the direction theta
    double edgeRadius(double theta) const
    {
        const double side = 2. * OFXS_PI / _blades;
        double a = std::fmod(theta - _rotation, side);
        if (a < 0.) {
            a += side;
        }
        // _angles is sorted (from 0 to side)
        const std::vector<double>::const_iterator it = std::upper_bound(_angles.begin(), _angles.end(), a);
        if ( it == _angles.begin() ) {
            return _radii.front();
        }
        if ( it == _angles.end() ) {
            return _radii.back();
        }
        const size_t i = static_cast<size_t>( it - _angles.begin() );
        const double t = (a - _angles[i - 1]) / (_angles[i] - _angles[i - 1]);

        return _radii[i - 1] + t * (_radii[i] - _radii[i - 1]);
    }

    static constexpr int kSideSamples = 1024;
    static constexpr int kSuperSampling = 8;
    int _blades;
    double _rotation; // radians
    double _rampStart;
    double _rampEnd;
    double _innerBrightness;
    double _scale; // max(1, |_innerBrightness|), see value()
    double _hole; // the radius of the catadioptric hole (0 if none)
    double _roundness = 0.; // after the limits of the constructor
    double _maxEdge = 1.; // the largest edge radius
    std::vector<double> _angles; // the angle of the edge at kSideSamples + 1 even steps along a side
    std::vector<double> _radii; // the radius of the edge there
};

// In-place blur of all channels of img by the Bladed filter, with the blur radii (rx, ry) in
// pixels. The radius of its corners is r + 1 along each axis, so that its size follows the blur
// radius continuously. (The reference's corners are at ceil(r) + 1/2, so its size goes in steps of
// one pixel; r + 1 is the middle of these steps, within half a pixel of them.)
inline void
bladedBlur(CImg<cimgpix_t>& img,
           const BladedFilter& filter,
           double rx,
           double ry,
           const ImageEffect& effect,
           bool allowFFT = true)
{
    if ( !(rx > 0.) || !(ry > 0.) ) {
        return;
    }
    const double cx = rx + 1.;
    const double cy = ry + 1.;
    // the box of the pixels that the filter covers, even partially
    const int hx = static_cast<int>( std::ceil(cx - 0.5) );
    const int hy = static_cast<int>( std::ceil(cy - 0.5) );
    CImg<cimgpix_t> k = filter.kernel(hx, hy, cx, cy);
    // a negative Inner Brightness can make the sum of the filter negative: it is still normalized
    // by its sum, whose gain grows without bound near a sum of 0 (at the defaults, an Inner
    // Brightness of about -0.23). A sum whose magnitude is at most 1e-6 times the sum of the
    // magnitudes is taken as 0, and leaves the image as it is, as kernelBlur() does for a sum of 0
    // or less: the other sums keep the normalized weights (at most 1 in magnitude, see
    // BladedFilter::value()) finite in float.
    double sum = 0.;
    double sumAbs = 0.;
    cimg_for(k, p, cimgpix_t) {
        sum += *p;
        sumAbs += std::abs(*p);
    }
    if ( !(std::abs(sum) > 1e-6 * sumAbs) ) {
        return;
    }
    if (sum < 0.) {
        k *= -1;
    }
    kernelBlur(img, k, effect, allowFFT);
}

// In-place blur of all channels of img by the aperture, with the blur radii (rx, ry) in pixels.
// The Image filter is only used by eApertureImage, the Filter Shape shape by eApertureBlend,
// and the bladed filter by eApertureBladed. Without allowFFT, no aperture uses the FFT (whose
// round-off leaves tiny values, of the order of 1e-7 times the image values, where the blur is
// zero), not even on an image with non-finite pixels (see kernelBlur()). rowStep and rowOrigin
// are only used by eApertureSpanDisc (see boxRowBlur()): the caller zeroes the rows that it skips,
// and the other apertures would blur these zeros as any other pixel, so the caller gives them
// rowStep 1.
// Returns false if the effect was aborted.
inline bool
apertureBlur(CImg<cimgpix_t>& img,
             ApertureEnum aperture,
             const ImageFilter& image,
             double shape,
             const BladedFilter* bladed,
             double rx,
             double ry,
             const ImageEffect& effect,
             bool allowFFT = true,
             int rowStep = 1,
             int rowOrigin = 0)
{
    switch (aperture) {
    case eApertureImage:
        imageBlur(img, image, rx, ry, effect, allowFFT);
        break;
    case eApertureDisc: {
        // the edge is the ellipse of radii (rx, ry) shrunk by kDiscEdgeInset along its larger
        // axis (and by the same factor along the other one)
        const double e = (std::max)(rx, ry);
        if (e > kDiscEdgeInset) {
            const double f = (e - kDiscEdgeInset) / e;
            discBlur(img, rx * f, ry * f, effect, allowFFT);
        }
        break;
    }
    case eApertureSpanDisc:
        spanDiscBlur(img, rx, ry, effect, allowFFT, rowStep, rowOrigin);
        break;
    case eApertureGaussian:
        gaussianBlur(img, rx, ry, effect, allowFFT);
        break;
    case eApertureBlend:
        blendBlur(img, rx, ry, shape, effect, allowFFT);
        break;
    case eApertureBladed:
        if (bladed) {
            bladedBlur(img, *bladed, rx, ry, effect, allowFFT);
        }
        break;
    }

    return !effect.abort();
}

// Whether an image with these premultiplication and components has unpremultiplied colors.
inline bool
isUnpremultipliedRGBA(PreMultiplicationEnum premult,
                      int nComps)
{
    return (nComps == 4) && (premult == eImageUnPreMultiplied);
}

// The pixel of the (non-empty) rectangle bounds nearest to (x, y): outside of the Source bounds,
// the edge pixels are repeated.
inline OfxPointI
clampToBounds(int x,
              int y,
              const OfxRectI& bounds)
{
    return { (std::max)( bounds.x1, (std::min)(x, bounds.x2 - 1) ), (std::max)( bounds.y1, (std::min)(y, bounds.y2 - 1) ) };
}

// The rectangle whose edge pixels are repeated outside of the Source: its region of definition
// (the bounds of its addressable pixels may be smaller, if the host gives less than the region of
// interest), or its bounds if the region of definition is empty.
inline OfxRectI
sourceEdges(const Image& src)
{
    const OfxRectI& rod = src.getRegionOfDefinition();

    return (rod.x1 < rod.x2 && rod.y1 < rod.y2) ? rod : src.getBounds();
}

// The alpha of an unpremultiplied pixel, as SupportExt's ofxsPremult premultiplies by it and keeps
// it: an alpha <= 0 or NaN is 0, and an infinite alpha is the largest finite one, FLT_MAX, so that
// premultiply() never computes 0 * inf.
inline float
premultipliedAlpha(float a)
{
    return (std::min)( (std::max)(0.f, a), FLT_MAX ); // max(0, NaN) is 0
}

// The color v premultiplied by the alpha a of premultipliedAlpha(), as ofxsPremult: at alpha 0, a
// signed zero, as v * 0 gives for a finite v (an infinite color times 0 would be NaN).
inline float
premultiply(float v,
            float a)
{
    return (a == 0.f) ? std::copysign(0.f, v) : v * a;
}

// The Source image within rect, premultiplied (see premultiply()), with the edge pixels of edges
// repeated outside of it. The pixels that the host did not give are zero.
inline CImg<cimgpix_t>
loadPremultiplied(const Image& src,
                  const OfxRectI& rect,
                  const OfxRectI& edges)
{
    const int nComps = src.getPixelComponentCount();
    const bool unpremultiplied = isUnpremultipliedRGBA(src.getPreMultiplication(), nComps);
    CImg<cimgpix_t> img(rect.x2 - rect.x1, rect.y2 - rect.y1, 1, nComps, 0.f);

    cimg_forXY(img, x, y) {
        const OfxPointI p = clampToBounds(rect.x1 + x, rect.y1 + y, edges);
        const float* s = static_cast<const float*>( src.getPixelAddress(p.x, p.y) );
        if (s) {
            if (unpremultiplied) {
                const float a = premultipliedAlpha(s[3]);
                for (int c = 0; c < 3; ++c) {
                    img(x, y, 0, c) = premultiply(s[c], a);
                }
                img(x, y, 0, 3) = a;
            } else {
                for (int c = 0; c < nComps; ++c) {
                    img(x, y, 0, c) = s[c];
                }
            }
        }
    }

    return img;
}

// The exponent of the Gamma Correction (see kParamBloomGammaHint).
constexpr double kBloomGamma = 2.2;

// Whether the components of an image of nComps components include RGB.
inline bool
hasRGB(int nComps)
{
    return nComps >= 3;
}

// The Gamma Correction of a value v, or its inverse: v^gamma for v in (0, 1), else v.
inline float
gammaCorrect(float v,
             double gamma)
{
    return ( (v > 0.f) && (v < 1.f) ) ? static_cast<float>( std::pow(static_cast<double>(v), gamma) ) : v;
}

// How the output is mixed with the Source: Mix, the Mask input, and the channels to process.
struct OutputMix
{
    double mix;
    const Image* mask; // nullptr if the mask is not applied
    bool maskInvert;
    bool maskFringe;
    bool process[4]; // R, G, B, A

    // the weight of the effect at the pixel (x, y)
    float weight(int x,
                 int y) const
    {
        // Mix has no hard range, as the reference's knob; the render clamps it to [0, 1] (NaN gives 0), as the
        // reference's render and SupportExt's mixing functions do (MixClampEnum::eMixClamp)
        const float mixClamped = static_cast<float>( ofxsMixClamped(mix, MixClampEnum::eMixClamp) );
        if (mask) {
            const float* p = static_cast<const float*>( mask->getPixelAddress(x, y) );
            const float v = p ? clampToFloatRange(*p) : 0.f;

            // the mask (after Invert Mask and Fringe) times Mix, clamped to [0, 1] as in the reference host
            // (MaskClampEnum::eMaskClampWeight): a mask outside [0, 1] does not extrapolate the effect
            return ofxsMaskClampedWeight(v, maskInvert, maskFringe, mixClamped, MaskClampEnum::eMaskClampWeight);
        }

        return mixClamped;
    }

    // whether component c of an image of nComps components is processed
    bool processed(int c,
                   int nComps) const
    {
        return (nComps == 1) ? process[3] : process[c];
    }
};

// Mix the output pixel d (of nComps components) at (x, y) with the Source pixel s, in place.
inline void
mixPixel(float* d,
         const float* s,
         int x,
         int y,
         int nComps,
         const OutputMix& mix)
{
    const float alpha = mix.weight(x, y);
    for (int c = 0; c < nComps; ++c) {
        const float sv = s ? s[c] : 0.f;
        d[c] = mix.processed(c, nComps) ? ofxsMixValue(d[c], sv, alpha) : sv;
    }
}

// The merged pixel (x, y) of result (its premultiplied colour channels, then the coverage of the
// merged slices) divided by its coverage, into d (nComps components): where the slices cover the
// pixel only partly (where a nearer slice was cut out of a farther one), this fills its holes
// with the colours around. A pixel with no coverage (below kMinWeight) is 0.
inline void
normalizeByCoverage(const CImg<cimgpix_t>& result,
                    int x,
                    int y,
                    int nComps,
                    float* d)
{
    const float coverage = result(x, y, 0, nComps);
    const float norm = (coverage > kMinWeight) ? (1.f / coverage) : 0.f;
    for (int c = 0; c < nComps; ++c) {
        d[c] = result(x, y, 0, c) * norm;
    }
}

// The inverse of the Gamma Correction, on the RGB values of the pixel d, in place.
inline void
inverseGammaCorrect(float* d)
{
    for (int c = 0; c < 3; ++c) {
        d[c] = gammaCorrect(d[c], 1. / kBloomGamma);
    }
}

// Unpremultiply the RGBA pixel d, in place. Below kMinWeight, the alpha cannot be told from the
// FFT's round-off (which scales with the image values), and neither can the colours: dividing
// them would give arbitrary colours, so they are set to 0 (also for a real alpha below it, as a
// very bright pixel blurred over a large disc).
inline void
unpremultiplyPixel(float* d)
{
    const float a = d[3];
    for (int c = 0; c < 3; ++c) {
        d[c] = (a > kMinWeight) ? (d[c] / a) : 0.f;
    }
}

// Write the merged result (which covers the processed region procRect), divided by its coverage,
// with the inverse of the Gamma Correction, and unpremultiplied if the Source is (srcPremult), to
// dst within outRect, mixed with the Source src.
inline void
writeOutput(const CImg<cimgpix_t>& result,
            const OfxRectI& procRect,
            const OfxRectI& outRect,
            PreMultiplicationEnum srcPremult,
            bool gamma,
            const Image& src,
            const OutputMix& mix,
            Image& dst)
{
    const int nComps = result.spectrum() - 1;
    const bool unpremultiplied = isUnpremultipliedRGBA(srcPremult, nComps);
    const bool ungamma = gamma && hasRGB(nComps);

    for (int y = outRect.y1; y < outRect.y2; ++y) {
        float* d = static_cast<float*>( dst.getPixelAddress(outRect.x1, y) );
        if (!d) {
            continue;
        }
        for (int x = outRect.x1; x < outRect.x2; ++x, d += nComps) {
            normalizeByCoverage(result, x - procRect.x1, y - procRect.y1, nComps, d);
            if (ungamma) {
                inverseGammaCorrect(d);
            }
            if (unpremultiplied) {
                unpremultiplyPixel(d);
            }
            mixPixel( d, static_cast<const float*>( src.getPixelAddress(x, y) ), x, y, nComps, mix );
        }
    }
}

// The params of the Bladed filter (see BladedParams)
#define kParamBlades "blades"
#define kParamBladesLabel "Blades"
#define kParamBladesHint "The number of iris blades of the Bladed filter, which is also its number of corners: 2 gives a lens (a line at Roundness 0), 3 to 6 a triangle to a hexagon, and more blades come closer to a circle."

#define kParamRoundness "roundness"
#define kParamRoundnessLabel "Roundness"
#define kParamRoundnessHint "The rounding of the sides of the Bladed filter: 0 gives straight sides, 1 a circle; negative values curve the sides inwards, and values above 1 bulge them out of the circle (each side is the blend of the straight side and of the arc of the circle through its ends, with the weight Roundness, at any value). The sides curve inwards at most until they meet the corners along the radius: Roundness stops at -0.705 at 3 blades, at -3.11 at 5; at 2 blades, a negative Roundness gives the same lens as a positive one."

#define kParamRotation "rotation"
#define kParamRotationLabel "Rotation"
#define kParamRotationHint "The rotation of the Bladed filter, in degrees, counter-clockwise. At 0, a corner points to the right."

#define kParamInnerSize "innerSize"
#define kParamInnerSizeLabel "Inner Size"
#define kParamInnerSizeHint "Relative size of the inner polygon of the Bladed filter (1 is the outer polygon). The filter has the Inner Brightness up to the smaller of Inner Size and Inner Feather, the brightness 1 beyond the larger one, and goes linearly from one to the other in between. Above 1, the feather ends beyond the edge, which then stays between Inner Brightness and 1; below 0, Inner Size is 0."

#define kParamInnerFeather "innerFeather"
#define kParamInnerFeatherLabel "Inner Feather"
#define kParamInnerFeatherHint "The other end of the feather of the inner polygon of the Bladed filter, as a fraction of the outer polygon (see 'Inner Size'): above Inner Size, the feather goes outwards, below it, inwards; at Inner Size, there is no feather."

#define kParamInnerBrightness "innerBrightness"
#define kParamInnerBrightnessLabel "Inner Brightness"
#define kParamInnerBrightnessHint "Brightness inside the inner polygon of the Bladed filter, relative to its edge (0 is black, except where Inner Size and Inner Feather are both 1 or more, where the filter is the uniform polygon; 1 is as bright as the edge; above 1 brighter, and a negative value subtracts light). The filter is normalized by its sum, so a negative value whose filter sums to almost 0 (about -0.23 at the default Inner Size and Inner Feather) has normalized values that grow without bound, and change sign through it; at a sum of practically 0, the image is not blurred."

#define kParamCatadioptricSize "catadioptricSize"
#define kParamCatadioptricSizeLabel "Catadioptric Size"
#define kParamCatadioptricSizeHint "With Catadioptric, the radius of the central hole of the Bladed filter, as a fraction of the radius of its corners. A hole that covers the whole filter leaves the tips of its corners, half a pixel deep."

#define kParamCatadioptric "catadioptric"
#define kParamCatadioptricLabel "Catadioptric"
#define kParamCatadioptricHint "Simulate a catadioptric (mirror) lens with the Bladed filter: the filter has a round hole in its center (see 'Catadioptric Size'), which gives ring-shaped bokeh."

// Add a param to the page, if any.
inline void
addToPage(PageParamDescriptor* page,
          ParamDescriptor* param)
{
    if (page) {
        page->addChild(*param);
    }
}

// Define a boolean param.
inline BooleanParamDescriptor*
defineBoolean(ImageEffectDescriptor &desc,
              PageParamDescriptor* page,
              const char* name,
              const char* label,
              const char* hint,
              bool def)
{
    BooleanParamDescriptor* param = desc.defineBooleanParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    addToPage(page, param);

    return param;
}

// Define a double param.
inline DoubleParamDescriptor*
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor* page,
             const char* name,
             const char* label,
             const char* hint,
             double def,
             double min,
             double max,
             double displayMin,
             double displayMax)
{
    DoubleParamDescriptor* param = desc.defineDoubleParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setRange(min, max);
    param->setDisplayRange(displayMin, displayMax);
    param->setDefault(def);
    addToPage(page, param);

    return param;
}

// v within [lo, hi] (NaN gives lo)
inline double
clampTo(double v,
        double lo,
        double hi)
{
    return (v >= lo) ? (std::min)(v, hi) : lo;
}

// The params of the Bladed filter, kParamBlades to kParamCatadioptric (see BladedFilter).
struct BladedParams
{
    explicit BladedParams(ImageEffect& effect)
        : blades( effect.fetchIntParam(kParamBlades) )
        , roundness( effect.fetchDoubleParam(kParamRoundness) )
        , rotation( effect.fetchDoubleParam(kParamRotation) )
        , innerSize( effect.fetchDoubleParam(kParamInnerSize) )
        , innerFeather( effect.fetchDoubleParam(kParamInnerFeather) )
        , innerBrightness( effect.fetchDoubleParam(kParamInnerBrightness) )
        , catadioptricSize( effect.fetchDoubleParam(kParamCatadioptricSize) )
        , catadioptric( effect.fetchBooleanParam(kParamCatadioptric) )
    {
        assert(blades && roundness && rotation && innerSize && innerFeather && innerBrightness && catadioptricSize && catadioptric);
    }

    // the Bladed filter at the given time: Roundness, Inner Size, Inner Brightness and Catadioptric Size have no
    // hard range; Roundness is used at any finite value, Inner Brightness within [-1e30, 1e30], Inner Size from 0
    // on, and Catadioptric Size within [0, 1] (a non-finite value is used as in clampTo() to [0, 1], and
    // Roundness's as 0 by BladedFilter)
    BladedFilter filter(double time) const
    {
        // beyond 1e30, the edge's 1 is negligible after normalization, and 1/|Inner Brightness| (the
        // edge, see BladedFilter::value()) stays a normal float
        constexpr double kMaxInnerBrightness = 1e30;
        const double size = innerSize->getValueAtTime(time);
        const double brightness = innerBrightness->getValueAtTime(time);

        return BladedFilter( blades->getValueAtTime(time), roundness->getValueAtTime(time),
                             rotation->getValueAtTime(time), std::isfinite(size) ? (std::max)(size, 0.) : clampTo(size, 0., 1.),
                             innerFeather->getValueAtTime(time), std::isfinite(brightness) ? clampTo(brightness, -kMaxInnerBrightness, kMaxInnerBrightness) : clampTo(brightness, 0., 1.),
                             catadioptric->getValueAtTime(time), clampTo( catadioptricSize->getValueAtTime(time), 0., 1. ) );
    }

    // enable the params if the Bladed filter is used
    void setEnabled(bool bladed) const
    {
        blades->setEnabled(bladed);
        roundness->setEnabled(bladed);
        rotation->setEnabled(bladed);
        innerSize->setEnabled(bladed);
        innerFeather->setEnabled(bladed);
        innerBrightness->setEnabled(bladed);
        catadioptricSize->setEnabled( bladed && catadioptric->getValue() );
        catadioptric->setEnabled(bladed);
    }

    // the ImageEffect owns these
    IntParam* blades;
    DoubleParam* roundness;
    DoubleParam* rotation;
    DoubleParam* innerSize;
    DoubleParam* innerFeather;
    DoubleParam* innerBrightness;
    DoubleParam* catadioptricSize;
    BooleanParam* catadioptric;
};

// Define the params of the Bladed filter (see BladedParams), in this order.
inline void
defineBladedParams(ImageEffectDescriptor &desc,
                   PageParamDescriptor* page)
{
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamBlades);
        param->setLabel(kParamBladesLabel);
        param->setHint(kParamBladesHint);
        param->setRange(2, 360);
        param->setDisplayRange(2, 360);
        param->setDefault(5);
        addToPage(page, param);
    }
    defineDouble(desc, page, kParamRoundness, kParamRoundnessLabel, kParamRoundnessHint, 0.2, -DBL_MAX, DBL_MAX, -1., 1.);
    {
        DoubleParamDescriptor* param = defineDouble(desc, page, kParamRotation, kParamRotationLabel, kParamRotationHint, 0., -DBL_MAX, DBL_MAX, 0., 360.);
        param->setDoubleType(eDoubleTypeAngle);
    }
    defineDouble(desc, page, kParamInnerSize, kParamInnerSizeLabel, kParamInnerSizeHint, 0.8, -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamInnerFeather, kParamInnerFeatherLabel, kParamInnerFeatherHint, 1., 0., 1., 0., 1.);
    defineDouble(desc, page, kParamInnerBrightness, kParamInnerBrightnessLabel, kParamInnerBrightnessHint, 0.8, -DBL_MAX, DBL_MAX, 0., 1.);
    defineDouble(desc, page, kParamCatadioptricSize, kParamCatadioptricSizeLabel, kParamCatadioptricSizeHint, 0.3, -DBL_MAX, DBL_MAX, 0., 1.);
    defineBoolean(desc, page, kParamCatadioptric, kParamCatadioptricLabel, kParamCatadioptricHint, false);
}

// The params of the Image filter (see defineImageFilterParams()); the hint of Use Input Channels
// is the plug-in's.
#define kParamFilterChannel "filterChannel"
#define kParamFilterChannelLabel "Filter Channel"
#define kParamFilterChannelHint "The channel of the Filter input used as the kernel of the Image filter (unless 'Use Input Channels' is checked)."
#define kParamFilterChannelOptionR "R", "Red channel.", "r"
#define kParamFilterChannelOptionG "G", "Green channel.", "g"
#define kParamFilterChannelOptionB "B", "Blue channel.", "b"
#define kParamFilterChannelOptionA "A", "Alpha channel.", "a"
#define kParamFilterChannelOptionLuminance "Luminance", "Rec.709 luminance of the RGB channels.", "luminance"

#define kParamUseInputChannels "useInputChannels"
#define kParamUseInputChannelsLabel "Use Input Channels"

#define kParamImageFilter "imageFilter"
#define kParamImageFilterLabel "Image Filter"
#define kParamImageFilterHint "The filter that resamples the Filter image to the kernel size; when the kernel is smaller than the Filter image, the filter is widened by the ratio, so that every Filter pixel counts. The filters marked (*) have negative lobes (see 'Clamp Image Filter')."
#define kParamClampImageFilter "clampImageFilter"
#define kParamClampImageFilterLabel "Clamp Image Filter"
#define kParamClampImageFilterHint "Set the negative values of the resampled kernel to 0, which removes the ringing of the image filters that have negative lobes."

// Append the options of an Image Filter choice param (see kImageFilters), and set its default.
inline void
appendImageFilterOptions(ChoiceParamDescriptor* param)
{
    param->appendOption(kFilterImpulse);
    param->appendOption(kFilterBilinear);
    param->appendOption(kFilterCubic);
    param->appendOption(kFilterKeys);
    param->appendOption(kFilterSimon);
    param->appendOption(kFilterRifman);
    param->appendOption(kFilterMitchell);
    param->appendOption(kFilterParzen);
    param->appendOption(kFilterNotch);
    param->appendOption(kFilterLanczos4);
    param->appendOption(kFilterLanczos6);
    param->appendOption(kFilterSinc4);
    assert( param->getNOptions() == static_cast<int>( sizeof(kImageFilters) / sizeof(kImageFilters[0]) ) );
    param->setDefault(kImageFilterDefault);
}

// Define the params of the Image filter, in this order: Filter Channel, Use Input Channels (whose
// hint is useInputChannelsHint), Image Filter and Clamp Image Filter.
inline void
defineImageFilterParams(ImageEffectDescriptor &desc,
                        PageParamDescriptor* page,
                        const char* useInputChannelsHint)
{
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamFilterChannel);
        param->setLabel(kParamFilterChannelLabel);
        param->setHint(kParamFilterChannelHint);
        assert(param->getNOptions() == eCImgKernelR);
        param->appendOption(kParamFilterChannelOptionR);
        assert(param->getNOptions() == eCImgKernelG);
        param->appendOption(kParamFilterChannelOptionG);
        assert(param->getNOptions() == eCImgKernelB);
        param->appendOption(kParamFilterChannelOptionB);
        assert(param->getNOptions() == eCImgKernelA);
        param->appendOption(kParamFilterChannelOptionA);
        assert(param->getNOptions() == eCImgKernelLuminance);
        param->appendOption(kParamFilterChannelOptionLuminance);
        param->setDefault( static_cast<int>(eCImgKernelA) );
        addToPage(page, param);
    }
    defineBoolean(desc, page, kParamUseInputChannels, kParamUseInputChannelsLabel, useInputChannelsHint, false);
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamImageFilter);
        param->setLabel(kParamImageFilterLabel);
        param->setHint(kParamImageFilterHint);
        appendImageFilterOptions(param);
        addToPage(page, param);
    }
    defineBoolean(desc, page, kParamClampImageFilter, kParamClampImageFilterLabel, kParamClampImageFilterHint, false);
}

// The Image filter of effect from its Filter input filterClip, for nComps Source channels, at
// args.time: the kernel is filterChannel (and with perChannel the channels of the Source too)
// within the Filter's region of definition, resized as imageFilter (an option of
// appendImageFilterOptions()) and clamp say (see resizeImageKernel()). Empty if the Filter is not
// connected or its kernel is zero everywhere.
inline ImageFilter
fetchImageFilter(ImageEffect& effect,
                 Clip* filterClip,
                 const RenderArguments &args,
                 int nComps,
                 int filterChannel,
                 bool perChannel,
                 int imageFilter,
                 bool clamp)
{
    ImageFilter f;
    const double time = args.time;

    if ( !filterClip->isConnected() ) {
        return f;
    }
    auto_ptr<const Image> filter( filterClip->fetchImage(time) );
    if ( !filter.get() ) {
        return f;
    }
    effect.checkBadRenderScaleOrField(filter, args);
    if (filter->getPixelDepth() != eBitDepthFloat) {
        cimgThrowBitDepthUnsupported(effect);
    }
    f.nComps = nComps;
    f.perChannel = perChannel;
    f.filter = kImageFilters[ ( (imageFilter >= 0) && ( imageFilter < static_cast<int>(sizeof(kImageFilters) / sizeof(kImageFilters[0]) ) ) ) ?
                              imageFilter : kImageFilterDefault ];
    f.clamp = clamp;
    // the kernel is the Filter image within its (finite) RoD
    OfxRectD rod;
    OfxPointD formatCenter;
    cimgGetFilterRoD(effect, filterClip, time, &rod, &formatCenter);
    OfxRectI kernelRect;
    Coords::toPixelEnclosing(rod, args.renderScale, filterClip->getPixelAspectRatio(), &kernelRect);
    if ( Coords::rectIsEmpty(kernelRect) ) {
        return f;
    }
    // the Filter Channel, and with Use Input Channels the channels of the Source (pixels outside of
    // the Filter image are 0)
    f.kernels.resize(1);
    cimgExtractKernel(*filter, kernelRect, filterChannel, &f.kernels[0]);
    if (f.perChannel) {
        static const int rgba[4] = {eCImgKernelR, eCImgKernelG, eCImgKernelB, eCImgKernelA};
        for (int c = 0; c < nComps; ++c) {
            f.kernels.emplace_back();
            cimgExtractKernel(*filter, kernelRect, (nComps == 1) ? eCImgKernelA : rgba[c], &f.kernels.back());
        }
    }
    if ( !(f.kernels[0].sum() > 0.) ) {
        f.kernels.clear(); // no kernel: the Disc filter
    }

    return f;
}

} // namespace CImgAperture

#endif // CImg_CImgAperture_h
