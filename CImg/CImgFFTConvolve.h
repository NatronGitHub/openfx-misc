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

//
//  CImgFFTConvolve.h
//
//  Helpers for the plugins that convolve an image by a kernel given by a "Filter" input image,
//  using the FFT: ConvolveCImg, DefocusCImg and ZDefocusCImg (custom aperture).
//

#ifndef Misc_CImgFFTConvolve_h
#define Misc_CImgFFTConvolve_h

#include <algorithm> // max
#include <cfloat> // FLT_MAX, DBL_MAX
#include <cmath> // abs
#include <vector>

#include "CImgFilter.h" // CImg.h, cimgpix_t

// -Dcimg_use_pocketfft (CMakeLists.txt): CImg >= 4.0.8 then includes
// pocketfft_hdronly.h (include guard POCKETFFT_HDRONLY_H), unless cimg_use_fftw3 is also defined
// (FFTW wins). An older CImg.h (e.g. a stale 4.0.7 one) would silently use CImg's own
// power-of-two FFT: fail instead.
#if defined(cimg_use_pocketfft) && !defined(cimg_use_fftw3) && !defined(POCKETFFT_HDRONLY_H)
#error "CImg.h does not support cimg_use_pocketfft (CImg < 4.0.8?): delete CImg/CImg.h, configure again"
#endif

#if defined(cimg_use_fftw3) && !defined(cimg_use_fftw3_singlethread)
#include <mutex> // std::call_once
#include <fftw3.h>
#endif

// To be called by the load action (the factory's load()) of the plug-ins that use the FFT:
// ConvolveCImg, DefocusCImg, ZDefocusCImg, and ExpressionCImg (the math parser's fft()).
// With FFT=fftw3 (opt-in): FFTW is usually a shared library (Natron's SDK, MacPorts) with a single
// global planner (MinGW builds link it statically: each binary has its own), which other plug-ins
// of the host process use too, e.g. openfx-gmic's GMIC.ofx, whose CImg plans under another mutex
// than ours (cimg::mutex(12) of our cimg_library namespace). fftw_make_planner_thread_safe() (FFTW
// >= 3.3.5, in libfftw3_threads; checked by CMakeLists.txt) makes FFTW
// serialize the creation and destruction of plans process-wide, for all its users. Done once per
// load of the binary (std::call_once), at load, before any render, as in openfx-gmic
// (NatronGitHub/openfx-gmic#93). fftw_init_threads() was already called by CImg's static
// FFTW3_static: calling it again does nothing. CImg keeps its own mutex. CImg 4.1.0 never calls
// fftw_cleanup_threads() (4.0.8 called it in ~FFTW3_static(), at unload: at dlclose, FFTW's
// detached workers were still exiting through the unmapped code, GreycLab/CImg#500). FFTW's idle
// workers and planner are kept until the process exits, which is also safer for the other users of
// a shared FFTW, since the cleanup didn't take the planner lock. With a static FFTW, or a libfftw3
// unloaded with the plug-in, the idle workers stay blocked in the unmapped code and a reload starts
// a fresh FFTW: a small leak per unload.
inline void
cimgFFTLoad()
{
#if defined(cimg_use_fftw3) && !defined(cimg_use_fftw3_singlethread)
    static std::once_flag once;
    std::call_once(once, [] {
        fftw_init_threads();
        fftw_make_planner_thread_safe();
    });
#endif
}

// The in-place 2D FFT of the complex image (re, im): CImg<cimgpix_t>::FFT(re, im, inverse), with
// one OpenMP thread. FFTW, and pocketfft except on Windows, have their own threads, and CImg's
// FFT() only adds OpenMP loops that convert the image to and from the library's buffer: these
// cost more than they save, and the OpenMP threads that they start keep spinning for a while
// after each loop, by default (GCC's libgomp), against the FFT's threads. On a slice-based defocus
// (many FFTs of strips), that made renders with 8 OpenMP threads slower than with 1, on an 8-thread
// x86-64 host with 2 threads per core. Where the FFT has no threads of its own (pocketfft on
// Windows, and CImg's pow2 FFT), it runs on one thread.
static inline void
cimgFFT(cimg_library::CImg<cimgpix_t>& re,
        cimg_library::CImg<cimgpix_t>& im,
        bool inverse)
{
#if defined(cimg_use_openmp) && (cimg_use_openmp != 0)
    // the OpenMP thread count of the calling thread (the nthreads-var ICV of the current task:
    // the host's other render threads keep theirs), restored on exit (FFT() may throw)
    struct OneThread
    {
        const int threads = omp_get_max_threads();
        OneThread() { omp_set_num_threads(1); }
        ~OneThread() { omp_set_num_threads(threads); }
        OneThread(const OneThread&) = delete;
        OneThread& operator=(const OneThread&) = delete;
    } oneThread;
#endif
    cimg_library::CImg<cimgpix_t>::FFT(re, im, inverse);
}

// kernel channels that can be extracted from a Filter pixel
enum CImgKernelChannelEnum
{
    eCImgKernelR = 0,
    eCImgKernelG,
    eCImgKernelB,
    eCImgKernelA,
    eCImgKernelLuminance,
    eCImgKernelCount
};

// Value of the given kernel channel in a Filter pixel with fnc components.
// A single-channel (alpha) Filter gives the same value for all channels.
static inline float
cimgKernelValue(const float* pix,
                int fnc,
                int key)
{
    if (fnc == 1) {
        return pix[0];
    }
    switch (key) {
    case eCImgKernelR:
        return pix[0];
    case eCImgKernelG:
        return pix[1];
    case eCImgKernelB:
        return (fnc >= 3) ? pix[2] : 0.f;
    case eCImgKernelA:
        return (fnc >= 4) ? pix[3] : 0.f;
    case eCImgKernelLuminance:
    default:
        if (fnc >= 3) {
            return 0.2126f * pix[0] + 0.7152f * pix[1] + 0.0722f * pix[2];
        }

        return pix[0];
    }
}

// Extract the given kernel channel of the Filter image within rect (pixel coordinates).
// Pixels outside of the Filter image bounds are zero.
static inline void
cimgExtractKernel(const OFX::Image& filter,
                  const OfxRectI& rect,
                  int key,
                  cimg_library::CImg<cimgpix_t>* kernel)
{
    const int fnc = filter.getPixelComponentCount();

    kernel->assign(rect.x2 - rect.x1, rect.y2 - rect.y1, 1, 1, 0);
    for (int y = rect.y1; y < rect.y2; ++y) {
        for (int x = rect.x1; x < rect.x2; ++x) {
            const float *pix = (const float*)filter.getPixelAddress(x, y);
            if (pix) {
                (*kernel)(x - rect.x1, y - rect.y1) = cimgKernelValue(pix, fnc, key);
            }
        }
    }
}

// Region of definition of the Filter clip (canonical coordinates), and the center of its format.
// The format is the project window if the host does not support formats.
// An infinite RoD (e.g. from a Constant generator) is clamped to the format, so that the kernel is finite.
static inline void
cimgGetFilterRoD(const OFX::ImageEffect& effect,
                 OFX::Clip* filterClip,
                 double time,
                 OfxRectD* rod,
                 OfxPointD* formatCenter)
{
    *rod = filterClip->getRegionOfDefinition(time);
    const double par = filterClip->getPixelAspectRatio();
    OfxRectD formatRect;
    bool gotFormat = false;
#ifdef OFX_EXTENSIONS_NATRON
    OfxRectI format;
    filterClip->getFormat(format);
    if ( !OFX::Coords::rectIsEmpty(format) ) {
        // the format is in pixel coordinates at render scale 1
        const OfxPointD rs1 = {1., 1.};
        OFX::Coords::toCanonical(format, rs1, par, &formatRect);
        gotFormat = true;
    }
#endif
    if (!gotFormat) {
        OfxPointD offset = effect.getProjectOffset();
        OfxPointD size = effect.getProjectSize();
        formatRect.x1 = offset.x;
        formatRect.x2 = offset.x + size.x;
        formatRect.y1 = offset.y;
        formatRect.y2 = offset.y + size.y;
    }
    formatCenter->x = (formatRect.x1 + formatRect.x2) * 0.5;
    formatCenter->y = (formatRect.y1 + formatRect.y2) * 0.5;
    if ( OFX::Coords::rectIsInfinite(*rod) ) {
        if ( !OFX::Coords::rectIntersection(*rod, formatRect, rod) ) {
            rod->x1 = rod->y1 = rod->x2 = rod->y2 = 0.;
        }
    }
}

// The size of the FFT that holds a linear convolution of size n (the image size plus the kernel
// size minus one): any size >= n gives the exact linear convolution, since the zero padding
// prevents the circular wrap-around.
// With FFTW (cimg_use_fftw3) or pocketfft (cimg_use_pocketfft), which handle any size, this is
// the smallest 5-smooth number (2^a 3^b 5^c) >= n: these sizes are fast, while a size with a large
// prime factor is several times slower. CImg's own FFT only handles powers of two (it throws
// "non 2^N dimension" otherwise), which may need up to twice as many samples along each axis
// (e.g. 4096 for 2049).
static inline unsigned int
cimgFFTSize(unsigned int n)
{
#if defined(cimg_use_fftw3) || defined(cimg_use_pocketfft)
    if (n <= 1) {
        return 1;
    }
    unsigned int best = (unsigned int)cimg_library::cimg::nearest_pow2(n); // a 2-smooth upper bound
    for (unsigned long long p5 = 1; p5 < best; p5 *= 5) {
        for (unsigned long long p35 = p5; p35 < best; p35 *= 3) {
            // the smallest p35 * 2^a >= n
            unsigned long long m = p35;
            while (m < n) {
                m *= 2;
            }
            if (m < best) {
                best = (unsigned int)m;
            }
        }
    }

    return best;
#else

    return (unsigned int)cimg_library::cimg::nearest_pow2(n);
#endif
}

// Convolve the channels chans of img (in place) by kernel * scale, using the FFT.
// (mx, my) is the offset of the first kernel pixel w.r.t. the kernel origin (the pixel that does
// not shift the image). Pixels outside of img are zero: the FFT is computed on the zero-padded
// image (see cimgFFTSize()), which gives the exact linear convolution.
// A non-finite pixel (NaN or +-inf) only reaches the output pixels whose kernel weight for it is
// not zero, as with a direct convolution: the FFT would spread it over the whole image, since
// every output pixel is a sum over all the frequencies. So would a finite pixel large enough for a
// frequency to overflow the float range (two pixels at FLT_MAX make the mean frequency inf). The
// two channels of a pair are the real and imaginary parts of one complex FFT, so a frequency is at
// most the sum of the absolute values of both channels, and its product by the kernel's that sum
// times the sum of the |kernel| weights: every pixel above FLT_MAX / (2 * FFT area * max(1, sum
// of the |kernel| weights)) is left out. These pixels are zero in the FFT, and their products by
// the kernel are then added over their footprints, which costs a kernel area per pixel. Without
// them, the result is the plain FFT one.
// Returns false if the effect was aborted (img is then partially processed).
static inline bool
cimgConvolveFFT(cimg_library::CImg<cimgpix_t>& img,
                const std::vector<int>& chans,
                const cimg_library::CImg<cimgpix_t>& kernel,
                double scale,
                int mx,
                int my,
                const OFX::ImageEffect& effect)
{
    const int w = img.width();
    const int h = img.height();
    const int kw = kernel.width();
    const int kh = kernel.height();
    // FFT size: large enough to hold the linear convolution
    const unsigned int fw = cimgFFTSize( (unsigned int)(w + kw - 1) );
    const unsigned int fh = cimgFFTSize( (unsigned int)(h + kh - 1) );

    // FFT of the kernel, placed at the origin
    cimg_library::CImg<cimgpix_t> kre(fw, fh, 1, 1, 0), kim(fw, fh, 1, 1, 0);
    kre.draw_image(0, 0, kernel);
    if (scale != 1.) {
        // a plain loop: CImg's operator*= is an OpenMP loop (see cimgFFT())
        const cimgpix_t s = (cimgpix_t)scale;
        cimg_for(kre, p, cimgpix_t) {
            *p *= s;
        }
    }
    cimgFFT(kre, kim, false);
    if ( effect.abort() ) {
        return false;
    }

    // process the channels two by two (as real and imaginary parts:
    // since the kernel is real, the convolution of a complex signal is the complex combination
    // of the convolutions of its real and imaginary parts)
    cimg_library::CImg<cimgpix_t> sre, sim;
    // the pixels of the two channels that the FFT can't take (see above), at (x, y): v0, v1 is the
    // value of each channel there if the FFT can't take it, else 0
    struct Unsafe
    {
        int x, y;
        cimgpix_t v0, v1;
    };
    std::vector<Unsafe> unsafe;
    double kernelSum = 0.; // the sum of the |kernel| weights, as used
    cimg_for(kernel, p, cimgpix_t) {
        kernelSum += std::abs(*p * (cimgpix_t)scale);
    }
    // a kernel that is not finite makes every frequency non-finite anyway: only leave out the
    // non-finite pixels then
    const double bound = (kernelSum <= DBL_MAX) ? FLT_MAX / ( 2. * fw * fh * (std::max)(1., kernelSum) ) : FLT_MAX;
    const auto fftSafe = [bound](cimgpix_t v) { return std::abs( (double)v ) <= bound; };
    for (std::size_t i = 0; i < chans.size(); i += 2) {
        const int c0 = chans[i];
        const int c1 = (i + 1 < chans.size()) ? chans[i + 1] : -1;
        sre.assign(fw, fh, 1, 1, 0);
        sim.assign(fw, fh, 1, 1, 0);
        sre.draw_image( 0, 0, img.get_shared_channel(c0) );
        if (c1 >= 0) {
            sim.draw_image( 0, 0, img.get_shared_channel(c1) );
        }
        unsafe.clear();
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const cimgpix_t v0 = sre(x, y);
                const cimgpix_t v1 = sim(x, y);
                if ( !fftSafe(v0) || !fftSafe(v1) ) {
                    unsafe.push_back( { x, y, fftSafe(v0) ? 0 : v0, fftSafe(v1) ? 0 : v1 } );
                    sre(x, y) = fftSafe(v0) ? v0 : 0;
                    sim(x, y) = fftSafe(v1) ? v1 : 0;
                }
            }
        }
        cimgFFT(sre, sim, false);
        if ( effect.abort() ) {
            return false;
        }
        // complex multiplication
        {
            cimgpix_t *pr = sre.data();
            cimgpix_t *pi = sim.data();
            const cimgpix_t *qr = kre.data();
            const cimgpix_t *qi = kim.data();
            for (std::size_t n = (std::size_t)fw * fh; n; --n, ++pr, ++pi, ++qr, ++qi) {
                const cimgpix_t a = *pr, b = *pi;
                *pr = a * *qr - b * *qi;
                *pi = a * *qi + b * *qr;
            }
        }
        cimgFFT(sre, sim, true);
        if ( effect.abort() ) {
            return false;
        }
        // out(i) = L(i - m), where L is the linear convolution of the image with the
        // kernel placed at the origin.
        for (int y = 0; y < h; ++y) {
            const int ly = y - my;
            const bool yin = (0 <= ly && ly < (int)fh);
            cimgpix_t *d0 = img.data(0, y, 0, c0);
            cimgpix_t *d1 = (c1 >= 0) ? img.data(0, y, 0, c1) : NULL;
            for (int x = 0; x < w; ++x) {
                const int lx = x - mx;
                if ( yin && (0 <= lx) && ( lx < (int)fw) ) {
                    d0[x] = sre(lx, ly);
                    if (d1) {
                        d1[x] = sim(lx, ly);
                    }
                } else {
                    d0[x] = 0;
                    if (d1) {
                        d1[x] = 0;
                    }
                }
            }
        }
        // the pixels that the FFT left out, over their footprint: the image pixels x = p.x + mx + kx
        for (std::size_t n = 0; n < unsafe.size(); ++n) {
            if ( (n % 256 == 0) && effect.abort() ) {
                return false;
            }
            const Unsafe& p = unsafe[n];
            for (int ky = 0; ky < kh; ++ky) {
                const int y = p.y + my + ky;
                if ( (y < 0) || (y >= h) ) {
                    continue;
                }
                for (int kx = 0; kx < kw; ++kx) {
                    const int x = p.x + mx + kx;
                    const cimgpix_t k = kernel(kx, ky) * (cimgpix_t)scale;
                    if ( (x < 0) || (x >= w) || (k == 0) ) {
                        continue;
                    }
                    if (p.v0 != 0) {
                        img(x, y, 0, c0) += k * p.v0;
                    }
                    if ( (c1 >= 0) && (p.v1 != 0) ) {
                        img(x, y, 0, c1) += k * p.v1;
                    }
                }
            }
        }
    }

    return true;
} // cimgConvolveFFT

#endif // Misc_CImgFFTConvolve_h
