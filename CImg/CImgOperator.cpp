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

#include "CImgOperator.h"

using namespace OFX;

CImgOperatorPluginHelperBase::CImgOperatorPluginHelperBase(OfxImageEffectHandle handle,
                                                           const char* srcAClipName, //!< should be either kOfxImageEffectSimpleSourceClipName or "A" if you want this to be the default output when plugin is disabled
                                                           const char* srcBClipName,
                                                           bool supportsTiles,
                                                           bool supportsMultiResolution,
                                                           bool supportsRenderScale,
                                                           bool defaultUnpremult)
    // usesMask and supportsComponentRemapping are not used by operators
    : CImgFilterPluginHelperBase(handle, /*usesMask=*/false, /*supportsComponentRemapping=*/false, supportsTiles, supportsMultiResolution, supportsRenderScale, defaultUnpremult, /*isFilter=*/ false)
    , _srcAClip(NULL)
    , _srcBClip(NULL)
    , _srcAClipName(srcAClipName)
    , _srcBClipName(srcBClipName)
    , _ignoreMix(false)
{
    _srcAClip = fetchClip(_srcAClipName);
    assert( _srcAClip && (!_srcAClip->isConnected() || isSupportedComponents( _srcAClip->getPixelComponents() ) ) );
    _srcBClip = fetchClip(_srcBClipName);
    assert( _srcBClip && (!_srcBClip->isConnected() || isSupportedComponents( _srcBClip->getPixelComponents() ) ) );
}

void
CImgOperatorPluginHelperBase::getSrcImageData(const Image* img,
                                              Clip* clip,
                                              const RenderArguments &args,
                                              BitDepthEnum dstBitDepth,
                                              PixelComponentEnum dstPixelComponents,
                                              SrcImageData* data)
{
    if (!img) {
        data->pixelData = NULL;
        data->bounds.x1 = data->bounds.y1 = data->bounds.x2 = data->bounds.y2 = 0;
        data->rod.x1 = data->rod.y1 = data->rod.x2 = data->rod.y2 = 0;
        data->pixelComponents = clip ? clip->getPixelComponents() : ePixelComponentNone;
        data->pixelComponentCount = 0;
        data->bitDepth = clip ? clip->getPixelDepth() : eBitDepthNone;
        data->rowBytes = 0;

        return;
    }
    // the images are accessed as float with the output's component count: check the depth and
    // the components in release builds too (a mismatch would read out of bounds)
    if (img->getPixelDepth() != dstBitDepth) {
        throwBitDepthUnsupported();
    }
    if (img->getPixelComponents() != dstPixelComponents) {
        throwComponentsUnsupported();
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(img, args);
# endif
    data->pixelData = img->getPixelData();
    data->bounds = img->getBounds();
    // = img->getRegionOfDefinition(); //  Nuke's image RoDs are wrong
    if (_supportsTiles && clip) {
        Coords::toPixelEnclosing(clip->getRegionOfDefinition(args.time), args.renderScale, clip->getPixelAspectRatio(), &data->rod);
    } else {
        // In Sony Catalyst Edit, clipGetRegionOfDefinition returns the RoD in pixels instead of canonical coordinates.
        // in hosts that do not support tiles (such as Sony Catalyst Edit), the image RoD is the image Bounds anyway.
        data->rod = data->bounds;
    }
    data->pixelComponents = img->getPixelComponents();
    data->pixelComponentCount = img->getPixelComponentCount();
    data->bitDepth = img->getPixelDepth();
    data->rowBytes = img->getRowBytes();
}

void
CImgOperatorPluginHelperBase::changedClip(const InstanceChangedArgs &args,
                                          const std::string &clipName)
{
    if (_premultRule != PremultRuleEnum::ePremultRuleLegacy) {
        // ePremultRuleReference: connecting a premultiplied input no longer checks (Un)premult (setPremultRule())
        return;
    }
    if ( (clipName == _srcAClipName) &&
         _srcAClip && _srcAClip->isConnected() &&
         ( args.reason == eChangeUserEdit) ) {
        if ( _defaultUnpremult && _premultChanged && !_premultChanged->getValue() ) {
            switch ( _srcAClip->getPreMultiplication() ) {
            case eImageOpaque:
                _premult->setValue(false);
                break;
            case eImagePreMultiplied:
                _premult->setValue(true);
                break;
            case eImageUnPreMultiplied:
                _premult->setValue(false);
                break;
            }
        }
    }
    if ( (clipName == _srcBClipName) &&
         _srcBClip && _srcBClip->isConnected() &&
         _premultChanged && !_premultChanged->getValue() &&
         ( args.reason == eChangeUserEdit) ) {
        if (_defaultUnpremult) {
            switch ( _srcBClip->getPreMultiplication() ) {
            case eImageOpaque:
                _premult->setValue(false);
                break;
            case eImagePreMultiplied:
                _premult->setValue(true);
                break;
            case eImageUnPreMultiplied:
                _premult->setValue(false);
                break;
            }
        }
    }
}

PageParamDescriptor*
CImgOperatorPluginHelperBase::describeInContextBegin(ImageEffectDescriptor &desc,
                                                     ContextEnum /*context*/,
                                                     const char* srcAClipName,
                                                     const char* srcAClipHint,
                                                     const char* srcBClipName,
                                                     const char* srcBClipHint,
                                                     bool supportsRGBA,
                                                     bool supportsRGB,
                                                     bool supportsXY,
                                                     bool supportsAlpha,
                                                     bool supportsTiles)
{
    ClipDescriptor *srcBClip = desc.defineClip(srcBClipName);

    if (srcBClipHint) {
        srcBClip->setHint(srcBClipHint);
    }
    ClipDescriptor *srcAClip = desc.defineClip(srcAClipName);
    if (srcAClipHint) {
        srcAClip->setHint(srcAClipHint);
    }
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);

    if (supportsRGBA) {
        srcAClip->addSupportedComponent(ePixelComponentRGBA);
        srcBClip->addSupportedComponent(ePixelComponentRGBA);
        dstClip->addSupportedComponent(ePixelComponentRGBA);
    }
    if (supportsRGB) {
        srcAClip->addSupportedComponent(ePixelComponentRGB);
        srcBClip->addSupportedComponent(ePixelComponentRGB);
        dstClip->addSupportedComponent(ePixelComponentRGB);
    }
#ifdef OFX_EXTENSIONS_NATRON
    if (supportsXY) {
        srcAClip->addSupportedComponent(ePixelComponentXY);
        srcBClip->addSupportedComponent(ePixelComponentXY);
        dstClip->addSupportedComponent(ePixelComponentXY);
    }
#endif
    if (supportsAlpha) {
        srcAClip->addSupportedComponent(ePixelComponentAlpha);
        srcBClip->addSupportedComponent(ePixelComponentAlpha);
        dstClip->addSupportedComponent(ePixelComponentAlpha);
    }
    srcAClip->setTemporalClipAccess(false);
    srcBClip->setTemporalClipAccess(false);
    dstClip->setSupportsTiles(supportsTiles);
    srcAClip->setSupportsTiles(supportsTiles);
    srcBClip->setSupportsTiles(supportsTiles);
    srcAClip->setIsMask(false);
    srcBClip->setIsMask(false);

    // create the params
    PageParamDescriptor *page = desc.definePageParam("Controls");

    return page;
}
