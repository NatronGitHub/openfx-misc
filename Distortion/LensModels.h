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
 * The lens models of LensDistortion as its analysis solves them: the parameters of each, which ones the lines tell
 * (LensAnalysis.md, section 5, "What is solved for each model"), and the model with given values. No host call
 * (tests/lensdistortion/functional).
 */

#ifndef openfx_misc_Distortion_LensModels_h
#define openfx_misc_Distortion_LensModels_h

#include <cstddef>
#include <memory>
#include <vector>

#include "ofxCore.h" // OfxRectD

#include "DistortionModel.h"
#include "LensSolve.h"

namespace LensModels {
enum class Model
{
    eSpherical, // the default model, by the type of its lens
    eAnamorphic,
    ePFBarrel,
    e3DEClassic,
    e3DEAnamorphic6,
    e3DEFishEye8,
    e3DEStandard,
    e3DEAnamorphic4,
    ePanoTools,
};

// A parameter of LensDistortion that a model reads, or one of the two values of a 2D parameter
struct Parameter
{
    const char* name;
    int dimension; // 0, or 1 for the second value of a 2D parameter
    const char* label; // for the user, with the axis for a 2D parameter
    double defaultValue;
    double scale; // for LensSolve::Coefficient::scale, see problem(); 0 if it isn't solved
    int stage; // LensSolve::Coefficient::stage
    bool center; // a coordinate of the distortion center
};

// All the parameters that a model reads. Below, values has one value for each, in this order
const std::vector<Parameter>& parameters(Model model);

// The indices of the parameters that are solved, in the order of LensSolve::Solution::values
std::vector<std::size_t> solved(Model model, bool solveCenter);

// The model on format, in pixels at a render scale of 1, with the pixel aspect ratio par (PFBarrel and the 3DE models
// don't use it)
std::unique_ptr<OFX::DistortionModel>
newModel(Model model, const OfxRectD& format, double par, const std::vector<double>& values);

// The problem to solve, from these values
LensSolve::Problem
problem(Model model, const OfxRectD& format, double par, const std::vector<double>& values, bool solveCenter);
} // namespace LensModels

#endif // openfx_misc_Distortion_LensModels_h
