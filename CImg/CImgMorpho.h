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
 * The erosion and the dilation of the CImg plug-ins (CImgErode, CImgDilate, EdgeDetect's Erode) by a rectangular
 * structuring element, NaN-safe and independent of the render window (#862): each output pixel is the minimum
 * (erosion) or the maximum (dilation) over its element clipped to the buffer, and NaN if the element has a NaN.
 * CImg's erode() and dilate(), a running minimum and maximum along each line, gave a NaN result that depended on
 * where the NaN fell in the line, so on the tile, and the minimum or maximum of the whole line at the two ends of
 * a line of radius + 2 pixels. CImg.h is not changed here: it must match openfx-gmic's.
 */

#ifndef openfx_misc_CImgMorpho_h
#define openfx_misc_CImgMorpho_h

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "CImgFilter.h"

// The minimum (isMin) or the maximum of a and b, NaN if either is NaN, and -0 below +0: a total order, so that the
// result over a window does not depend on the order in which its samples are combined (CImgErodeDilateKernels.h
// has its GPU twin)
template <bool isMin, class T>
inline T
cimgMorphoOp(T a,
             T b)
{
    if ( std::isnan(a) || std::isnan(b) ) {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (a == b) { // only the signs of zeros may differ
        return (std::signbit(a) == isMin) ? a : b;
    }

    return ( (b < a) == isMin ) ? b : a;
}

// The n samples line[0], line[stride], ... become out[i] = the minimum (isMin) or maximum (cimgMorphoOp()) of
// line[max(0, i - r) ... min(n - 1, i + r)], with the van Herk/Gil-Werman algorithm: the line, extended by r copies
// of each end sample (ext[j] = line[clamp(j - r)], j < m = n + 2 r), is cut into blocks of w = 2 r + 1 samples, and
// out[i] combines the suffix of i's block (h[i]) with the prefix of the next block up to i + w - 1 (g). Two sweeps:
// h backwards, then g forwards, writing out[i] in place at j = i + w - 1, after the last read of line[i] (ext reads
// line[j - r], and j - r > i). h is a work buffer.
template <bool isMin, class T>
void
cimgMorphoLine(T* line,
               std::ptrdiff_t stride,
               int n,
               int r,
               std::vector<T>& h)
{
    r = (std::min)(r, n - 1); // a larger radius gives the same windows: the whole line
    const int w = 2 * r + 1;
    const int m = n + 2 * r;
    auto ext = [&](int j) {
                   return line[ (std::max)( 0, (std::min)(j - r, n - 1) ) * stride ];
               };
    h.resize(m);
    for (int b = ( (m - 1) / w ) * w; b >= 0; b -= w) {
        const int e = (std::min)(b + w, m) - 1; // the last block may be shorter
        h[e] = ext(e);
        for (int j = e - 1; j >= b; --j) {
            h[j] = cimgMorphoOp<isMin>(ext(j), h[j + 1]);
        }
    }
    T g = ext(0);
    for (int j = 0, k = 0; j < m; ++j, ++k) {
        if (k == w) {
            k = 0;
        }
        const T x = ext(j);
        g = (k == 0) ? x : cimgMorphoOp<isMin>(g, x);
        if (j >= w - 1) {
            line[(j - w + 1) * stride] = cimgMorphoOp<isMin>(h[j - w + 1], g);
        }
    }
}

// cimgMorphoLine() along axis (0: x, 1: y) of every line of every channel of the image, with radius r
template <bool isMin, class T>
void
cimgMorphoAxis(cimg_library::CImg<T>& cimg,
               int axis,
               int r)
{
    const int n = (axis == 0) ? cimg.width() : cimg.height();
    const int lines = (axis == 0) ? cimg.height() : cimg.width();
    const int nLines = lines * cimg.spectrum();
    assert(cimg.depth() == 1); // the CImg plug-ins' images are 2D
    if ( (r <= 0) || (n <= 1) || (nLines <= 0) || (cimg.depth() != 1) ) {
        return;
    }
    const std::ptrdiff_t stride = (axis == 0) ? 1 : cimg.width();
    const std::ptrdiff_t lineStep = (axis == 0) ? cimg.width() : 1;
#if cimg_use_openmp!=0
#pragma omp parallel if (cimg.size() > 524288)
#endif
    {
        std::vector<T> h;
#if cimg_use_openmp!=0
#pragma omp for
#endif
        for (int l = 0; l < nLines; ++l) {
            const int c = l / lines;
            const int i = l % lines;
            cimgMorphoLine<isMin>(cimg.data(0, 0, 0, c) + i * lineStep, stride, n, r, h);
        }
    }
}

// The erosion (erode: the minimum) or the dilation (the maximum) of the 2D image by a rectangular structuring
// element of (2 rx + 1) x (2 ry + 1) pixels (a radius of 0 leaves an axis as it is), separable: along x, then along y
template <class T>
void
cimgMorpho(cimg_library::CImg<T>& cimg,
           bool erode,
           int rx,
           int ry)
{
    if (erode) {
        cimgMorphoAxis<true>(cimg, 0, rx);
        cimgMorphoAxis<true>(cimg, 1, ry);
    } else {
        cimgMorphoAxis<false>(cimg, 0, rx);
        cimgMorphoAxis<false>(cimg, 1, ry);
    }
}

#endif // openfx_misc_CImgMorpho_h
