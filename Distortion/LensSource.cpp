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
 * The image that LensDistortion's analysis reads, see LensSource.h.
 */

#include "LensSource.h"

#include <algorithm>
#include <climits> // INT_MAX
#include <cmath>
#include <cstddef>
#include <memory>

#include "ofxsAnalysisScope.h" // ofxsFrameRangeToInts
#include "ofxsCoords.h"
#include "ofxsLut.h" // Rgb709ToY

using namespace OFX;

namespace LensSource {
namespace {
template <class PIX, int maxValue>
void
readLuminance(const Image& image,
              const OfxRectI& window,
              std::vector<float>* pixels)
{
    const int components = image.getPixelComponentCount();
    const Color::Rgb709ToY luminance;
    std::size_t k = 0;

    for (int y = window.y1; y < window.y2; ++y) {
        for (int x = window.x1; x < window.x2; ++x, ++k) {
            const PIX* const p = static_cast<const PIX*>( image.getPixelAddress(x, y) );
            if (!p) {
                continue; // black
            }
            const float v = (components < 3) ? static_cast<float>(p[0])
                            : luminance( static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2]) );
            // a NaN stays one: the detectors find nothing around it
            (*pixels)[k] = (maxValue > 1) ? v / maxValue : (v < 0.f) ? 0.f : std::sqrt(v);
        }
    }
}
} // namespace

OfxPointD
Luminance::sourcePosition(double x,
                          double y) const
{
    const Point3D p = toSource * Point3D(x, y, 1.);

    return {p.x / p.z, p.y / p.z};
}

std::optional<Luminance>
fetch(Clip& clip,
      double time,
      const OfxPointD& renderScale,
      const OfxRectD& format)
{
    // outside a render, an image without a region may be smaller (ofxImageEffect.h, clipGetImage)
    const OfxRectD region = clip.getRegionOfDefinition(time);
    std::unique_ptr<const Image> image( clip.fetchImage(time, region) );
#ifdef OFX_EXTENSIONS_NUKE
    if (!image) {
        // outside a render, some builds of Natron give nothing to a node whose All Planes is checked, unless the plane is named
        image.reset( clip.fetchImagePlane(time, kFnOfxImagePlaneColour, region) );
    }
#endif
    if (!image) {
        return std::nullopt;
    }
    OfxRectI window = image->getBounds();
    Matrix3x3 transform(1., 0., 0., 0., 1., 0., 0., 0., 1.);
    bool isMoved = false;
#ifdef OFX_EXTENSIONS_NUKE
    if ( !image->getTransformIsIdentity() ) { // in pixels, for the plug-in to apply
        double t[9];
        image->getTransform(t);
        transform = Matrix3x3(t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8]);
        isMoved = true;
    }
#endif
    if (!isMoved) {
        const auto inside = [](double v, int low, int high) { return static_cast<int>( std::clamp<double>(std::round(v), low, high) ); };
        window = { inside(format.x1 * renderScale.x, window.x1, window.x2), inside(format.y1 * renderScale.y, window.y1, window.y2),
                   inside(format.x2 * renderScale.x, window.x1, window.x2), inside(format.y2 * renderScale.y, window.y1, window.y2) };
    }
    if ( Coords::rectIsEmpty(window) ) {
        return std::nullopt;
    }

    Luminance result;
    result.width = window.x2 - window.x1;
    result.height = window.y2 - window.y1;
    // the scale of the action, since the image of some hosts always says 1 (README-hosts.txt)
    result.scale = renderScale.x;
    result.toSource = Matrix3x3(1. / renderScale.x, 0., 0., 0., 1. / renderScale.y, 0., 0., 0., 1.) * transform * Matrix3x3(1., 0., window.x1, 0., 1., window.y1, 0., 0., 1.);
    result.pixels.assign(static_cast<std::size_t>(result.width) * result.height, 0.f);
    switch ( image->getPixelDepth() ) {
    case eBitDepthUByte:
        readLuminance<unsigned char, 255>(*image, window, &result.pixels);
        break;
    case eBitDepthUShort:
        readLuminance<unsigned short, 65535>(*image, window, &result.pixels);
        break;
    case eBitDepthFloat:
        readLuminance<float, 1>(*image, window, &result.pixels);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrImageFormat);
    }

    return result;
}

std::vector<double>
frames(ImageEffect& effect,
       const Clip& clip,
       double time,
       int step)
{
    std::vector<double> times = {time};

    if ( (step < 1) || !getImageEffectHostDescription()->temporalClipAccess ) {
        return times;
    }
    OfxRangeD range = clip.getFrameRange();
    double first = 0., last = 0.; // an endless clip ends with the timeline
    effect.timeLineGetBounds(first, last);
    if (first < last) {
        range.max = (std::min)(range.max, last);
    }
    int firstFrame, lastFrame;
    ofxsFrameRangeToInts(range, &firstFrame, &lastFrame);
    if (lastFrame == INT_MAX) {
        return times; // endless, on a host that doesn't say where the timeline ends
    }
    for (double t = time + step; t <= lastFrame; t += step) {
        times.push_back(t);
    }

    return times;
}
} // namespace LensSource
