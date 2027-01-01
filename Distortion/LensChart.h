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
 * The chart detector of LensDistortion's analysis: finds a filmed checkerboard, dot chart or line grid, and gives its
 * rows, columns and diagonals, which are straight in the scene, as lines for the solver (LensSolve.h). No host call
 * (tests/lensdistortion/functional).
 */

#ifndef openfx_misc_Distortion_LensChart_h
#define openfx_misc_Distortion_LensChart_h

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include "ofxCore.h" // OfxPointD

namespace LensChart {
// One channel, not owned. Pixel (i, j), at data[j * rowStride + i], has its center at (i + 0.5, j + 0.5). Best is the
// luminance, or for a linear image its square root, so that highlights don't dominate. A NaN or infinite pixel is
// taken as 0.
struct ImageView
{
    const float* data;
    int width;
    int height;
    std::ptrdiff_t rowStride; // from a row to the next, in floats; negative if the rows are stored backwards
};

enum class Type
{
    eCheckerboard, // the points are the corners where four squares meet
    eDots, // their centers; dark on light or light on dark
    eLines, // where two thin lines cross; dark on light or light on dark
};

struct Options
{
    Type type = Type::eCheckerboard;
    double spacing = 0.; // the smallest distance between neighboring points, in pixels; 0 or less: found automatically
    double sensitivity = 0.5; // 0 to 1: higher finds weaker points
};

// A point of the chart, and its place in it. Neighbors differ by 1 in column or row, and the numbers start at 0. The
// columns go to the right and the rows upwards, or as near as the chart's rotation allows
struct ChartPoint
{
    OfxPointD position;
    int column;
    int row;
};

struct Chart
{
    std::vector<ChartPoint> points; // by row, then by column
    // The rows, the columns, and up to 8 diagonals in each direction, which an anamorphic lens needs. Each has 4 points
    // or more, from one end to the other. A point that wasn't found is left out of its lines
    std::vector<std::vector<OfxPointD>> lines;
};

// Nothing if the image shows no chart of the given type: at least 12 points, over 3 rows and 3 columns. The best image is
// the luminance, or for a linear image its square root, so that highlights don't dominate. A NaN or infinite pixel is
// taken as 0. aborted is called many times a second, in every step: when it returns true, detect() gives nothing, at once
std::optional<Chart> detect(const ImageView& image, const Options& options, const std::function<bool()>& aborted = {});
} // namespace LensChart

#endif // openfx_misc_Distortion_LensChart_h
