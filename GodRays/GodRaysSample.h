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
 * GodRays' filtering of its source through a transform, over the footprint of an output pixel, in a header so that
 * the functional test tests/godrays/functional/box_tiles.cpp checks it on the fake host of SupportExt's tests.
 */

#ifndef OFXMISC_GODRAYSSAMPLE_H
#define OFXMISC_GODRAYSSAMPLE_H

#include "ofxsImageEffect.h"
#include "ofxsMatrix2D.h"
#include "ofxsFilter.h"

// The source srcImg at the output pixel (x, y) through the inverse transform H (pixels), filtered over the pixel's
// footprint, where (tx, ty, tz) = H (x + 0.5, y + 0.5, 1) is the image of its centre, in front of the camera (tz > 0).
// Box under a perspective (H not affine, e.g. a perspective that the host concatenates from upstream) integrates the
// bounding box of the pixel's projected corners (ofxsFilterInterpolate2DBoxCorners), which the host fetches for a tile
// whose RoI holds the pixel: the footprint linearized at the centre reaches beyond the image of the pixel where the
// source is compressed, so a tile read black (or the repeated edge) near its borders instead of the source
// (https://github.com/NatronGitHub/openfx-misc/issues/643). Every other case filters that linearized footprint
// (ofxsFilterInterpolate2DSuper), which is exact for an affine H, as before.
template <class PIX, int nComponents, OFX::FilterEnum filter, bool clamp>
inline void
godRaysSampleFootprint(const OFX::Matrix3x3& H,
                       int x,
                       int y,
                       double tx,
                       double ty,
                       double tz,
                       const OFX::Image* srcImg,
                       bool blackOutside,
                       float* tmpPix)
{
    const double fx = tx / tz;
    const double fy = ty / tz;
    double J[4];
    OFX::ofxsFilterHomographyJacobian( H, OFX::Point3D(tx, ty, tz), J );
    if constexpr (filter == OFX::eFilterBox) {
        if ( OFX::ofxsFilterInterpolate2DBoxCorners<PIX, nComponents>(H, x, y, fx, fy, J, srcImg, blackOutside, tmpPix) ) {
            return;
        }
    }
    OFX::ofxsFilterInterpolate2DSuper<PIX, nComponents, filter, clamp>(fx, fy, J[0], J[1], J[2], J[3], srcImg, blackOutside, tmpPix);
}

#endif // OFXMISC_GODRAYSSAMPLE_H
