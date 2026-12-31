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
 * The image that the detectors of LensDistortion's analysis read (LensChart.h, EdgeDetector.h, LensFindLines.h).
 */

#ifndef openfx_misc_Distortion_ImageView_h
#define openfx_misc_Distortion_ImageView_h

#include <cstddef>

// One channel, not owned. Pixel (i, j), at data[j * rowStride + i], covers i to i + 1 and j to j + 1, so that its center
// is at (i + 0.5, j + 0.5), as in OFX
struct ImageView
{
    const float* data;
    int width;
    int height;
    std::ptrdiff_t rowStride; // from a row to the next, in floats; negative if the rows are stored backwards
};

#endif // openfx_misc_Distortion_ImageView_h
