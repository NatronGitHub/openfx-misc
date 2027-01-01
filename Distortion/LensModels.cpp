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
 * The lens models of LensDistortion's analysis (LensModels.h).
 */

#include "LensModels.h"

#include <algorithm>
#include <cassert>
#include <cmath>

#include "ofxsMacros.h"

namespace LensModels {
namespace {
using OFX::DistortionModel;

// The ranges of the coefficients on real lenses, for the weak pull to the defaults (LensSolve::Coefficient::scale)
constexpr double kRadialScale = 1.; // the first radial terms
constexpr double kHigherScale = 0.3; // the terms of degrees 4 to 8 of the 3DE models
// The terms that differ between x and y, and the decentering U and V: horizontal and vertical lines alone hardly tell
// the first from the radial terms, and a larger range would let the noise of the points decide
constexpr double kAsymmetryScale = 0.1;
constexpr double kCenterScale = 0.2; // in half-widths

// The first parameters of the 3DE models are those of the camera
constexpr std::size_t kFovLeft = 0, kFovBottom = 1, kFovRight = 2, kFovTop = 3;
constexpr std::size_t kFocalLength = 4, kFilmbackWidth = 6, kFilmbackHeight = 7, kOffsetX = 8, kOffsetY = 9;
constexpr std::size_t kCameraParameters = 11;

// name, dimension, label, default, scale, stage, center
const std::vector<Parameter> kSpherical = {
    {"k1", 0, "K1", 0., kRadialScale, 0, false},
    {"k2", 0, "K2", 0., kRadialScale, 1, false},
    {"center", 0, "Center x", 0., kCenterScale, 2, true},
    {"center", 1, "Center y", 0., kCenterScale, 2, true},
};

const std::vector<Parameter> kAnamorphic = {
    {"k1", 0, "K1", 0., kRadialScale, 0, false},
    {"k2", 0, "K2", 0., kRadialScale, 1, false},
    {"asymmetricDistortion", 0, "Asymmetric x", 0., kAsymmetryScale, 1, false},
    {"asymmetricDistortion", 1, "Asymmetric y", 0., kAsymmetryScale, 1, false},
    {"center", 0, "Center x", 0., kCenterScale, 2, true},
    {"center", 1, "Center y", 0., kCenterScale, 2, true},
    {"anamorphicSqueeze", 0, "Squeeze", 1., 0., 0, false},
    {"anamorphicTwist", 0, "Twist", 0., 0., 0, false},
    {"anamorphicScale", 0, "Scale x", 1., 0., 0, false},
    {"anamorphicScale", 1, "Scale y", 1., 0., 0, false},
};

const std::vector<Parameter> kPFBarrel = {
    {"pfC3", 0, "C3", 0., kRadialScale, 0, false},
    {"pfC5", 0, "C5", 0., kRadialScale, 1, false},
    {"pfP", 0, "Center x", 0.5, kCenterScale, 2, true},
    {"pfP", 1, "Center y", 0.5, kCenterScale, 2, true},
    {"pfSqueeze", 0, "Squeeze", 1., 0., 0, false},
};

const std::vector<Parameter> kClassic = {
    {"tde4_field_of_view_xa_unit", 0, "fov left", 0., 0., 0, false},
    {"tde4_field_of_view_ya_unit", 0, "fov bottom", 0., 0., 0, false},
    {"tde4_field_of_view_xb_unit", 0, "fov right", 1., 0., 0, false},
    {"tde4_field_of_view_yb_unit", 0, "fov top", 1., 0., 0, false},
    {"tde4_focal_length_cm", 0, "focal length", 1., 0., 0, false},
    {"tde4_custom_focus_distance_cm", 0, "focus distance", 100., 0., 0, false},
    {"tde4_filmback_width_cm", 0, "filmback width", 0.8, 0., 0, false},
    {"tde4_filmback_height_cm", 0, "filmback height", 0.6, 0., 0, false},
    {"tde4_lens_center_offset_x_cm", 0, "lens center offset x", 0., kCenterScale, 2, true},
    {"tde4_lens_center_offset_y_cm", 0, "lens center offset y", 0., kCenterScale, 2, true},
    {"tde4_pixel_aspect", 0, "pixel aspect", 1., 0., 0, false},
    {"tde4_Distortion", 0, "Distortion", 0., kRadialScale, 0, false},
    {"tde4_Curvature_X", 0, "Curvature X", 0., kAsymmetryScale, 1, false},
    {"tde4_Curvature_Y", 0, "Curvature Y", 0., kAsymmetryScale, 1, false},
    {"tde4_Quartic_Distortion", 0, "Quartic Distortion", 0., kHigherScale, 1, false},
    {"tde4_Anamorphic_Squeeze", 0, "Anamorphic Squeeze", 1., 0., 0, false},
};

const std::vector<Parameter> kAnamorphic6 = {
    {"tde4_field_of_view_xa_unit", 0, "fov left", 0., 0., 0, false},
    {"tde4_field_of_view_ya_unit", 0, "fov bottom", 0., 0., 0, false},
    {"tde4_field_of_view_xb_unit", 0, "fov right", 1., 0., 0, false},
    {"tde4_field_of_view_yb_unit", 0, "fov top", 1., 0., 0, false},
    {"tde4_focal_length_cm", 0, "focal length", 1., 0., 0, false},
    {"tde4_custom_focus_distance_cm", 0, "focus distance", 100., 0., 0, false},
    {"tde4_filmback_width_cm", 0, "filmback width", 0.8, 0., 0, false},
    {"tde4_filmback_height_cm", 0, "filmback height", 0.6, 0., 0, false},
    {"tde4_lens_center_offset_x_cm", 0, "lens center offset x", 0., kCenterScale, 2, true},
    {"tde4_lens_center_offset_y_cm", 0, "lens center offset y", 0., kCenterScale, 2, true},
    {"tde4_pixel_aspect", 0, "pixel aspect", 1., 0., 0, false},
    {"tde4_Cx02_Degree_2", 0, "Cx02", 0., kRadialScale, 0, false},
    {"tde4_Cy02_Degree_2", 0, "Cy02", 0., kRadialScale, 0, false},
    {"tde4_Cx22_Degree_2", 0, "Cx22", 0., kAsymmetryScale, 1, false},
    {"tde4_Cy22_Degree_2", 0, "Cy22", 0., kAsymmetryScale, 1, false},
    {"tde4_Cx04_Degree_4", 0, "Cx04", 0., kHigherScale, 1, false},
    {"tde4_Cy04_Degree_4", 0, "Cy04", 0., kHigherScale, 1, false},
    {"tde4_Cx24_Degree_4", 0, "Cx24", 0., kHigherScale, 1, false},
    {"tde4_Cy24_Degree_4", 0, "Cy24", 0., kHigherScale, 1, false},
    {"tde4_Cx44_Degree_4", 0, "Cx44", 0., kHigherScale, 1, false},
    {"tde4_Cy44_Degree_4", 0, "Cy44", 0., kHigherScale, 1, false},
    {"tde4_Cx06_Degree_6", 0, "Cx06", 0., kHigherScale, 1, false},
    {"tde4_Cy06_Degree_6", 0, "Cy06", 0., kHigherScale, 1, false},
    {"tde4_Cx26_Degree_6", 0, "Cx26", 0., kHigherScale, 1, false},
    {"tde4_Cy26_Degree_6", 0, "Cy26", 0., kHigherScale, 1, false},
    {"tde4_Cx46_Degree_6", 0, "Cx46", 0., kHigherScale, 1, false},
    {"tde4_Cy46_Degree_6", 0, "Cy46", 0., kHigherScale, 1, false},
    {"tde4_Cx66_Degree_6", 0, "Cx66", 0., kHigherScale, 1, false},
    {"tde4_Cy66_Degree_6", 0, "Cy66", 0., kHigherScale, 1, false},
};

// The offset is in the first stage: the projection bends the lines, around the center, even when all the coefficients
// are 0, and with a wrong center the first coefficient would make up for it, up to a fold
const std::vector<Parameter> kFishEye8 = {
    {"tde4_field_of_view_xa_unit", 0, "fov left", 0., 0., 0, false},
    {"tde4_field_of_view_ya_unit", 0, "fov bottom", 0., 0., 0, false},
    {"tde4_field_of_view_xb_unit", 0, "fov right", 1., 0., 0, false},
    {"tde4_field_of_view_yb_unit", 0, "fov top", 1., 0., 0, false},
    {"tde4_focal_length_cm", 0, "focal length", 1., 0., 0, false},
    {"tde4_custom_focus_distance_cm", 0, "focus distance", 100., 0., 0, false},
    {"tde4_filmback_width_cm", 0, "filmback width", 0.8, 0., 0, false},
    {"tde4_filmback_height_cm", 0, "filmback height", 0.6, 0., 0, false},
    {"tde4_lens_center_offset_x_cm", 0, "lens center offset x", 0., kCenterScale, 0, true},
    {"tde4_lens_center_offset_y_cm", 0, "lens center offset y", 0., kCenterScale, 0, true},
    {"tde4_pixel_aspect", 0, "pixel aspect", 1., 0., 0, false},
    {"tde4_Distortion_Degree_2", 0, "Distortion - Degree 2", 0., kRadialScale, 0, false},
    {"tde4_Quartic_Distortion_Degree_4", 0, "Quartic Distortion - Degree 4", 0., kHigherScale, 1, false},
    {"tde4_Degree_6", 0, "Degree 6", 0., kHigherScale, 1, false},
    {"tde4_Degree_8", 0, "Degree 8", 0., kHigherScale, 1, false},
};

const std::vector<Parameter> kStandard = {
    {"tde4_field_of_view_xa_unit", 0, "fov left", 0., 0., 0, false},
    {"tde4_field_of_view_ya_unit", 0, "fov bottom", 0., 0., 0, false},
    {"tde4_field_of_view_xb_unit", 0, "fov right", 1., 0., 0, false},
    {"tde4_field_of_view_yb_unit", 0, "fov top", 1., 0., 0, false},
    {"tde4_focal_length_cm", 0, "focal length", 1., 0., 0, false},
    {"tde4_custom_focus_distance_cm", 0, "focus distance", 100., 0., 0, false},
    {"tde4_filmback_width_cm", 0, "filmback width", 0.8, 0., 0, false},
    {"tde4_filmback_height_cm", 0, "filmback height", 0.6, 0., 0, false},
    {"tde4_lens_center_offset_x_cm", 0, "lens center offset x", 0., 0., 0, false},
    {"tde4_lens_center_offset_y_cm", 0, "lens center offset y", 0., 0., 0, false},
    {"tde4_pixel_aspect", 0, "pixel aspect", 1., 0., 0, false},
    {"tde4_Distortion_Degree_2", 0, "Distortion - Degree 2", 0., kRadialScale, 0, false},
    {"tde4_U_Degree_2", 0, "U - Degree 2", 0., kAsymmetryScale, 2, false},
    {"tde4_V_Degree_2", 0, "V - Degree 2", 0., kAsymmetryScale, 2, false},
    {"tde4_Quartic_Distortion_Degree_4", 0, "Quartic Distortion - Degree 4", 0., kHigherScale, 1, false},
    {"tde4_U_Degree_4", 0, "U - Degree 4", 0., kAsymmetryScale, 2, false},
    {"tde4_V_Degree_4", 0, "V - Degree 4", 0., kAsymmetryScale, 2, false},
    {"tde4_Phi_Cylindric_Direction", 0, "Phi - Cylindric Direction", 0., 0., 0, false},
    {"tde4_B_Cylindric_Bending", 0, "B - Cylindric Bending", 0., 0., 0, false},
};

const std::vector<Parameter> kAnamorphic4 = {
    {"tde4_field_of_view_xa_unit", 0, "fov left", 0., 0., 0, false},
    {"tde4_field_of_view_ya_unit", 0, "fov bottom", 0., 0., 0, false},
    {"tde4_field_of_view_xb_unit", 0, "fov right", 1., 0., 0, false},
    {"tde4_field_of_view_yb_unit", 0, "fov top", 1., 0., 0, false},
    {"tde4_focal_length_cm", 0, "focal length", 1., 0., 0, false},
    {"tde4_custom_focus_distance_cm", 0, "focus distance", 100., 0., 0, false},
    {"tde4_filmback_width_cm", 0, "filmback width", 0.8, 0., 0, false},
    {"tde4_filmback_height_cm", 0, "filmback height", 0.6, 0., 0, false},
    {"tde4_lens_center_offset_x_cm", 0, "lens center offset x", 0., kCenterScale, 2, true},
    {"tde4_lens_center_offset_y_cm", 0, "lens center offset y", 0., kCenterScale, 2, true},
    {"tde4_pixel_aspect", 0, "pixel aspect", 1., 0., 0, false},
    {"tde4_Cx02_Degree_2", 0, "Cx02", 0., kRadialScale, 0, false},
    {"tde4_Cy02_Degree_2", 0, "Cy02", 0., kRadialScale, 0, false},
    {"tde4_Cx22_Degree_2", 0, "Cx22", 0., kAsymmetryScale, 1, false},
    {"tde4_Cy22_Degree_2", 0, "Cy22", 0., kAsymmetryScale, 1, false},
    {"tde4_Cx04_Degree_4", 0, "Cx04", 0., kHigherScale, 1, false},
    {"tde4_Cy04_Degree_4", 0, "Cy04", 0., kHigherScale, 1, false},
    {"tde4_Cx24_Degree_4", 0, "Cx24", 0., kHigherScale, 1, false},
    {"tde4_Cy24_Degree_4", 0, "Cy24", 0., kHigherScale, 1, false},
    {"tde4_Cx44_Degree_4", 0, "Cx44", 0., kHigherScale, 1, false},
    {"tde4_Cy44_Degree_4", 0, "Cy44", 0., kHigherScale, 1, false},
    {"tde4_Lens_Rotation", 0, "Lens Rotation", 0., 0., 0, false},
    {"tde4_Squeeze_X", 0, "Squeeze-X", 1., 0., 0, false},
    {"tde4_Squeeze_Y", 0, "Squeeze-Y", 1., 0., 0, false},
};

// a, b and c are in the first stage together: b alone folds the image of a strong barrel distortion, which a prevents
const std::vector<Parameter> kPanoTools = {
    {"pt_a", 0, "a", 0., kRadialScale, 0, false},
    {"pt_b", 0, "b", 0., kRadialScale, 0, false},
    {"pt_c", 0, "c", 0., kRadialScale, 0, false},
    {"pt_d", 0, "d", 0., kCenterScale, 2, true},
    {"pt_e", 0, "e", 0., kCenterScale, 2, true},
    {"pt_g", 0, "g", 0., 0., 0, false},
    {"pt_t", 0, "t", 0., 0., 0, false},
};

// Half the larger side of the format, in the unit of the parameter of a coordinate of the center
double
centerUnit(Model model,
           const OfxRectD& format,
           const std::vector<double>& values,
           bool isX)
{
    const double w = format.x2 - format.x1;
    const double h = format.y2 - format.y1;
    const double pixels = (std::max)(w, h) / 2.;

    switch (model) {
    case Model::eSpherical:
    case Model::eAnamorphic:
        return 1.;
    case Model::ePFBarrel: // a fraction of the format
        return pixels / (isX ? w : h);
    case Model::ePanoTools:
        return pixels;
    default: { // the 3DE models: centimeters on the filmback, whose image is the field of view, a part of the format
        const double fov = isX ? values[kFovRight] - values[kFovLeft] : values[kFovTop] - values[kFovBottom];
        const double unit = pixels / (isX ? w : h) * std::fabs(values[isX ? kFilmbackWidth : kFilmbackHeight] / fov);

        return (std::isfinite(unit) && unit > 0.) ? unit : 1.; // else the camera is meaningless
    }
    }
}

// The polynomial of the fisheye model applies to the radius of the plain image, after the fisheye projection, which can
// be much larger than 1: the largest one on the format, and at least 1. The model clamps it to 5.
double
fisheyeRadius(const std::vector<double>& c)
{
    constexpr double kLargest = 5.;
    const double w = c[kFilmbackWidth], h = c[kFilmbackHeight];
    const double diagonal = std::hypot(w, h) / 2.;
    const double focal = c[kFocalLength] / diagonal;
    double radius = 1.;

    for (double fx : {0., 1.}) {
        for (double fy : {0., 1.}) {
            const double x = ( (fx - c[kFovLeft]) / (c[kFovRight] - c[kFovLeft]) - 0.5 ) * w - c[kOffsetX];
            const double y = ( (fy - c[kFovBottom]) / (c[kFovTop] - c[kFovBottom]) - 0.5 ) * h - c[kOffsetY];
            const double sine = std::hypot(x, y) / diagonal / (2. * focal);
            const double angle = 2. * std::asin( (std::min)(1., sine) );
            // written so that a NaN, from a meaningless camera, gives 5
            const bool plain = angle < OFXS_PI / 2. && focal * std::tan(angle) < kLargest;
            radius = (std::max)(radius, plain ? focal * std::tan(angle) : kLargest);
        }
    }

    return radius;
}
} // namespace

const std::vector<Parameter>&
parameters(Model model)
{
    switch (model) {
    case Model::eAnamorphic:
        return kAnamorphic;
    case Model::ePFBarrel:
        return kPFBarrel;
    case Model::e3DEClassic:
        return kClassic;
    case Model::e3DEAnamorphic6:
        return kAnamorphic6;
    case Model::e3DEFishEye8:
        return kFishEye8;
    case Model::e3DEStandard:
        return kStandard;
    case Model::e3DEAnamorphic4:
        return kAnamorphic4;
    case Model::ePanoTools:
        return kPanoTools;
    case Model::eSpherical:
    default:
        return kSpherical;
    }
}

std::vector<std::size_t>
solved(Model model,
       bool solveCenter)
{
    const std::vector<Parameter>& all = parameters(model);
    std::vector<std::size_t> indices;

    for (std::size_t i = 0; i < all.size(); ++i) {
        if ( (all[i].scale > 0.) && (solveCenter || !all[i].center) ) {
            indices.push_back(i);
        }
    }

    return indices;
}

std::unique_ptr<DistortionModel>
newModel(Model model,
         const OfxRectD& format,
         double par,
         const std::vector<double>& values)
{
    assert( values.size() == parameters(model).size() );
    constexpr OfxPointD kFullScale = {1., 1.};
    const std::vector<double>& c = values;
    const double* const v = values.data() + kCameraParameters; // the parameters of a 3DE model after its camera

    switch (model) {
    case Model::ePFBarrel:
        return std::unique_ptr<DistortionModel>( new OFX::DistortionModelPFBarrel(
            format, kFullScale, c[0], c[1], c[2], c[3], c[4]) );
    case Model::e3DEClassic: // its constructor takes the squeeze second
        return std::unique_ptr<DistortionModel>( new OFX::DistortionModel3DEClassic(
            format, kFullScale, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10],
            v[0], v[4], v[1], v[2], v[3]) );
    case Model::e3DEAnamorphic6:
        return std::unique_ptr<DistortionModel>( new OFX::DistortionModel3DEAnamorphic6(
            format, kFullScale, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10],
            v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9],
            v[10], v[11], v[12], v[13], v[14], v[15], v[16], v[17]) );
    case Model::e3DEFishEye8:
        return std::unique_ptr<DistortionModel>( new OFX::DistortionModel3DEFishEye8(
            format, kFullScale, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10],
            v[0], v[1], v[2], v[3]) );
    case Model::e3DEStandard:
        return std::unique_ptr<DistortionModel>( new OFX::DistortionModel3DEStandard(
            format, kFullScale, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10],
            v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]) );
    case Model::e3DEAnamorphic4:
        return std::unique_ptr<DistortionModel>( new OFX::DistortionModel3DEAnamorphic4(
            format, kFullScale, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10],
            v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9],
            v[10], v[11], v[12]) );
    case Model::ePanoTools:
        return std::unique_ptr<DistortionModel>( new OFX::DistortionModelPanoTools(
            format, kFullScale, par, c[0], c[1], c[2], c[3], c[4], c[5], c[6]) );
    case Model::eSpherical:
    case Model::eAnamorphic:
    default: {
        OFX::DistortionModelNukeParams p;
        p.k1 = c[0];
        p.k2 = c[1];
        if (model == Model::eAnamorphic) {
            p.ax = c[2];
            p.ay = c[3];
            p.cx = c[4];
            p.cy = c[5];
            // the preconditions of the model, as in the render
            p.squeeze = (std::max)(0.001, c[6]);
            p.twist = c[7];
            p.scaleX = (std::max)(0.001, c[8]);
            p.scaleY = (std::max)(0.001, c[9]);
        } else {
            p.cx = c[2];
            p.cy = c[3];
        }

        return std::unique_ptr<DistortionModel>( new OFX::DistortionModelNuke(format, par, p) );
    }
    }
}

LensSolve::Problem
problem(Model model,
        const OfxRectD& format,
        double par,
        const std::vector<double>& values,
        bool solveCenter)
{
    LensSolve::Problem problem;
    const std::vector<std::size_t> indices = solved(model, solveCenter);
    const std::vector<Parameter>& all = parameters(model);
    // What Solve doesn't change. The scales depend on nothing else, so that solving again gives practically the same
    // answer
    std::vector<double> known = values;
    double power = 1.; // of the radius, for the degrees 2, 4, 6 and 8 of the fisheye model, which follow each other
    bool isX = true; // for the coordinates of the center, which follow each other

    for (std::size_t i : indices) {
        known[i] = all[i].defaultValue;
    }
    problem.format = format;
    for (std::size_t i : indices) {
        LensSolve::Coefficient c;
        c.start = values[i];
        c.defaultValue = all[i].defaultValue;
        c.scale = all[i].scale;
        c.stage = all[i].stage;
        if (all[i].center) {
            c.scale *= centerUnit(model, format, known, isX);
            isX = !isX;
        } else if (model == Model::e3DEFishEye8) {
            const double radius = fisheyeRadius(known);
            power *= radius * radius;
            c.scale /= power;
        }
        problem.coefficients.push_back(c);
    }
    problem.model = [model, format, par, values, indices](const std::vector<double>& coefficients) {
        std::vector<double> v = values;
        for (std::size_t k = 0; k < indices.size(); ++k) {
            v[indices[k]] = coefficients[k];
        }

        return newModel(model, format, par, v);
    };

    return problem;
}
} // namespace LensModels
