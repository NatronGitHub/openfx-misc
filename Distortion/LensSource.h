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
 * The image that LensDistortion's analysis reads to find lines: the luminance of the Source at a frame (LensAnalysis.md,
 * "The image").
 */

#ifndef openfx_misc_Distortion_LensSource_h
#define openfx_misc_Distortion_LensSource_h

#include <optional>
#include <vector>

#include "ofxsImageEffect.h"
#include "ofxsMatrix2D.h"

namespace LensSource {
// One channel, rows from the bottom up. The center of pixel (i, j), at pixels[j * width + i], is at (i + 0.5, j + 0.5).
// Of a float image, which is most often linear, it has the square root, so that highlights don't dominate
struct Luminance
{
    std::vector<float> pixels;
    int width = 0;
    int height = 0;
    OFX::Matrix3x3 toSource; // from a position in it to pixels of the source at a render scale of 1
    double scale = 1.; // its render scale

    OfxPointD sourcePosition(double x, double y) const;
};

// The part of the clip at time that is in format, in pixels at a render scale of 1. renderScale is that of the action.
// None if there is no image there
std::optional<Luminance> fetch(OFX::Clip& clip, double time, const OfxPointD& renderScale, const OfxRectD& format);

// time, then every step frames after it up to the last frame of the clip, or of the timeline if that comes first. Only
// time for a step of 0, and on a host without access to the other frames
std::vector<double> frames(OFX::ImageEffect& effect, const OFX::Clip& clip, double time, int step);
} // namespace LensSource

#endif // openfx_misc_Distortion_LensSource_h
