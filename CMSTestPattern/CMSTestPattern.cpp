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
 * OFX CMSTestPattern plugin: the colour cube that GenerateLUT reads back.
 */

#include <cmath>
#include <climits> // INT_MAX
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"

#include "CMSTestPattern.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "CMSTestPatternOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Generate the colours of a 3D LUT cube, to be run through colour corrections and read back by GenerateLUT, " \
    "which writes the LUT file of those corrections.\n\n" \
    "The pattern has one patch of 7 x 7 pixels per colour of an n x n x n cube, n being the RGB 3D LUT Cube " \
    "Size: the colours (r, g, b) / (n - 1) for r, g and b from 0 to n - 1, red varying fastest, then green, " \
    "then blue. The patches are laid out in rows from the bottom left, ceil(sqrt(n^3)) patches per row, in " \
    "a 640 x 480 format; the image is larger than the format for cube sizes of 17 and more.\n\n" \
    "Only the patches' colours matter: do not transform, crop or filter the pattern before GenerateLUT, and " \
    "use only colour corrections that treat each pixel on its own. The pattern can also be written to a " \
    "file, graded in another application, and read back into GenerateLUT."
#define kPluginIdentifier "net.sf.openfx.CMSTestPattern"
// History:
// version 1.0: initial version
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs true // so that it may set the PAR of its output (it has no input)
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamCubeSize "cubeSize"
#define kParamCubeSizeLabel "RGB 3D LUT Cube Size"
#define kParamCubeSizeHint \
    "The number of values along each axis of the cube. A larger cube holds more colours, and makes a more " \
    "accurate LUT for corrections that are not linear; sizes above 128 are seldom needed. At most 444, but GenerateLUT (and OCIO, " \
    "which reads the LUT files) takes at most 129."

// the format of the pattern, in pixels
#define kFormatWidth 640
#define kFormatHeight 480

class CMSTestPatternProcessorBase
    : public ImageProcessor
{
protected:
    int _n; // the cube size
    long long _columns; // the patches per row

public:
    CMSTestPatternProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _n(0)
        , _columns(0)
    {
    }

    void setValues(int n)
    {
        _n = n;
        _columns = CMSTestPattern::layout(n).columns;
    }
};

template <class PIX, int nComponents, int maxValue>
class CMSTestPatternProcessor
    : public CMSTestPatternProcessorBase
{
public:
    CMSTestPatternProcessor(ImageEffect &instance)
        : CMSTestPatternProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        assert(_dstImg);
        const long long entries = (long long)_n * _n * _n;
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }
            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            // the pixel of the pattern (at render scale 1) under the centre of this one
            const long long py = (long long)std::floor( (y + 0.5) / rs.y );
            const long long row = (py >= 0) ? py / CMSTestPattern::kPatch : -1;
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                const long long px = (long long)std::floor( (x + 0.5) / rs.x );
                const long long column = (px >= 0) ? px / CMSTestPattern::kPatch : -1;
                float rgb[3] = {0.f, 0.f, 0.f};
                if ( (row >= 0) && (column >= 0) && (column < _columns) ) {
                    const long long i = row * _columns + column;
                    if (i < entries) {
                        rgb[0] = CMSTestPattern::cubeValue( (int)(i % _n), _n );
                        rgb[1] = CMSTestPattern::cubeValue( (int)( (i / _n) % _n ), _n );
                        rgb[2] = CMSTestPattern::cubeValue( (int)( i / ( (long long)_n * _n ) ), _n );
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    const float v = (c < 3) ? rgb[c] : 1.f; // an opaque alpha, if the host asks for one
                    dstPix[c] = (maxValue == 1) ? (PIX)v : (PIX)(v * maxValue + 0.5f);
                }
            }
        }
    }
};

////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class CMSTestPatternPlugin
    : public ImageEffect
{
public:
    CMSTestPatternPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _cubeSize(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _cubeSize = fetchIntParam(kParamCubeSize);
        assert(_cubeSize);
    }

private:
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    void setupAndProcess(CMSTestPatternProcessorBase &, const RenderArguments &args);

    // the cube size at time, within [0, kMaxCubeSize] (for the hosts that ignore the hard range)
    int cubeSize(double time) const
    {
        return (std::min)( (std::max)(_cubeSize->getValueAtTime(time), 0), CMSTestPattern::kMaxCubeSize );
    }

private:
    Clip *_dstClip;
    IntParam* _cubeSize;
};

bool
CMSTestPatternPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                            OfxRectD &rod)
{
    const CMSTestPattern::Layout l = CMSTestPattern::layout( cubeSize(args.time) );

    // the patches, in pixels at render scale 1 (empty for a cube size of 0)
    const double par = _dstClip->getPixelAspectRatio();
    rod.x1 = rod.y1 = 0.;
    rod.x2 = (double)(l.columns * CMSTestPattern::kPatch) * par;
    rod.y2 = (double)(l.rows * CMSTestPattern::kPatch);

    return true;
}

void
CMSTestPatternPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // the pattern is opaque (the host chooses the output components of a generator: RGB, or RGBA with an
    // alpha of 1), with square pixels where the host lets us set them
    clipPreferences.setOutputPremultiplication(eImageOpaque);
    clipPreferences.setOutputFrameVarying(false);
    if (getImageEffectHostDescription()->supportsMultipleClipPARs) {
        clipPreferences.setPixelAspectRatio(*_dstClip, 1.);
    }
#ifdef OFX_EXTENSIONS_NATRON
    OfxRectI format = {0, 0, kFormatWidth, kFormatHeight};
    clipPreferences.setOutputFormat(format);
#endif
}

void
CMSTestPatternPlugin::setupAndProcess(CMSTestPatternProcessorBase &processor,
                                      const RenderArguments &args)
{
    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    if ( ( dst->getPixelDepth() != _dstClip->getPixelDepth() ) ||
         ( dst->getPixelComponents() != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    // the pattern is in pixels at render scale 1, whatever the pixel aspect ratio
    processor.setDstImg( dst.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.setValues( cubeSize(args.time) );
    processor.process();
}

template <int nComponents>
void
CMSTestPatternPlugin::renderInternal(const RenderArguments &args,
                                     BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        CMSTestPatternProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        CMSTestPatternProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        CMSTestPatternProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

void
CMSTestPatternPlugin::render(const RenderArguments &args)
{
    BitDepthEnum dstBitDepth = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents = _dstClip->getPixelComponents();

    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else {
        assert(dstComponents == ePixelComponentRGB);
        renderInternal<3>(args, dstBitDepth);
    }
}

mDeclarePluginFactory(CMSTestPatternPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
CMSTestPatternPluginFactory::describe(ImageEffectDescriptor &desc)
{
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextGenerator);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
CMSTestPatternPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                               ContextEnum /*context*/)
{
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGB);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(kSupportsTiles);

    PageParamDescriptor *page = desc.definePageParam("Controls");
    {
        IntParamDescriptor* param = desc.defineIntParam(kParamCubeSize);
        param->setLabel(kParamCubeSizeLabel);
        param->setHint(kParamCubeSizeHint);
        param->setDefault(32);
        // larger sizes make images of more than 65536 pixels on a side
        param->setRange(0, CMSTestPattern::kMaxCubeSize);
        param->setDisplayRange(0, 32);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
}

ImageEffect*
CMSTestPatternPluginFactory::createInstance(OfxImageEffectHandle handle,
                                            ContextEnum /*context*/)
{
    return new CMSTestPatternPlugin(handle);
}

static CMSTestPatternPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
