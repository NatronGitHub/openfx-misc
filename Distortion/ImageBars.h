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
 * The bars around a picture, which LensDistortion's analysis leaves out: those of a letterbox or a pillarbox, on one side
 * or more, or a border. Their sides are straight in the distorted image, and aren't in the scene (LensAnalysis.md,
 * section 9.1).
 */

#ifndef openfx_misc_Distortion_ImageBars_h
#define openfx_misc_Distortion_ImageBars_h

#include <functional>

#include "EdgeDetector.h"
#include "ImageView.h"

namespace ImageBars {
// A part of an image
struct Picture
{
    ImageView view;
    int x, y; // its corner in the image
};

// The edges that are strong enough, for values that cover this range (1 for a luminance) and a sensitivity from 0 to 1,
// which finds weaker ones
EdgeDetector::Options edgeOptions(double range, double sensitivity);

// The image without its bars, which are plain, of any brightness, perhaps noisy, and have a straight side. Each side of the
// image is cut twice at most, by 40 % at most in all. A plain area of the picture that ends at a level edge looks the same, and is
// cut too. A sensitivity above 0.5 also finds fainter bars. aborted is called every few rows: when it returns true, as it
// must from then on, what is given doesn't matter
Picture withoutBars(const ImageView& image, double range, double sensitivity, const std::function<bool()>& aborted = {});
} // namespace ImageBars

#endif // openfx_misc_Distortion_ImageBars_h
