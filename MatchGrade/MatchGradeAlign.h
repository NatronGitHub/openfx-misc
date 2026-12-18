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
 * Align Target to Source (MatchGrade.md, section 10 and the appendix "The alignment, step by
 * step"): the estimate of a scale per axis and a translation between the Source and the Target, by
 * Fourier-Mellin and phase correlation on rank-transformed luma, a robust Gauss-Newton refinement
 * and a confidence check. Independent of OpenFX.
 */

#ifndef openfx_misc_MatchGradeAlign_h
#define openfx_misc_MatchGradeAlign_h

#include <functional>
#include <string>
#include <vector>

namespace MatchGrade {

// An image for the estimate: 3 floats per pixel, rows from the bottom, with the pixel coordinates
// of its data window's lower-left corner.
struct AlignImage
{
    int width = 0;
    int height = 0;
    int x1 = 0;
    int y1 = 0;
    std::vector<float> rgb;
};

struct AlignResult
{
    bool ok = false;     // every test passed: s and t may be applied
    double s[2] = {1., 1.};
    double t[2] = {0., 0.}; // in pixels: the Target pixel at p shows the Source at s p + t
    std::string reason;  // the failed tests, joined by "; " (empty when ok)
    // the measures of the confidence check (section 10's table), for the tests
    double zncc = 0., cond = 0., sigmaPx = 0., psr = 0., znccAlt = -1., rotationDeg = 0., overlap = 0.;
    int crop[4] = {0, 0, 0, 0}; // x1, y1, x2, y2 in Source pixels (step 12)
};

// The estimate (section 10). sourceFormat: x1, y1, x2, y2 of the Source's format in pixels.
// cancel is called between stages with the fraction of the estimate done (0 to 1); when it returns
// true, the estimate stops and returns ok false and reason "cancelled".
AlignResult alignImages(const AlignImage& source, const AlignImage& target, const int sourceFormat[4],
                        const std::function<bool(double)>& cancel);

// The content box of step 2, at full resolution: box = x1, y1, x2, y2 relative to the image's
// lower-left corner, the box of the analysis level d times d (d from step 1, with maxDim the
// largest width or height of the two images). false for an image without detail.
bool alignContentBox(const AlignImage& image, int maxDim, int box[4]);

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeAlign_h
