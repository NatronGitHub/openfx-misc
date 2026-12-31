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
 * The lines of LensDistortion's analysis: polylines, drawn by hand or detected, of points that are straight in the
 * scene, and their text form (the hidden parameter analysisLines). No host call (tests/lensdistortion/functional).
 */

#ifndef openfx_misc_Distortion_LensLines_h
#define openfx_misc_Distortion_LensLines_h

#include <string>
#include <vector>

#include "ofxCore.h" // OfxPointD

namespace LensLines {
struct Line
{
    double time = 0.; // the frame that it was drawn on
    bool detected = false; // by Detect, else by hand
    // in canonical coordinates, in the original (distorted) image, from one end to the other
    std::vector<OfxPointD> points;
};

using Lines = std::vector<Line>; // in the order they were drawn, within a frame

enum class ParseStatus
{
    eOk,
    eDamaged, // lines is empty
    eNewerFormat, // lines is empty: the text comes from a later version, leave it untouched
};

// Numbers have at most 3 decimals in the text, times too: compare a line's time with a tolerance of 0.001
ParseStatus parse(const std::string& text, Lines* lines);

// "" for no lines. Lines without points or with a NaN or infinite number are left out
std::string format(const Lines& lines);
} // namespace LensLines

#endif // openfx_misc_Distortion_LensLines_h
