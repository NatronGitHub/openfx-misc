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
 * OFX Crop plugin.
 */

#include <cmath>
#include <cfloat> // DBL_MAX
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsRectangleInteract.h"
#include "ofxsMacros.h"
#include "ofxsGenerator.h"
#include "ofxsFormatResolution.h"
#include "ofxsThreadSuite.h"
#include "ofxsCurves.h"
#include "ofxsParamHelpers.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "CropOFX"
#define kPluginGrouping "Transform"
#define kPluginDescription "Removes everything outside the defined rectangle and optionally adds black edges so everything outside is black.\n" \
    "If the 'Extent' parameter is set to 'Format', and 'Reformat' is checked, the output pixel aspect ratio is also set to this of the format.\n" \
    "This plugin does not concatenate transforms."
#define kPluginIdentifier "net.sf.openfx.CropPlugin"
// History:
// version 1.0: initial version
// version 1.1: with Softness and without Black Outside, the edge pixels whose centre is outside the crop
//              rectangle (fractional edges, render scale < 1, PAR != 1) are black: the fade factor is clamped
//              to [0,1] (it was 2t^2 > 0 for the negative t there) (#298)
// version 2.0: the Softness falloff is a smoothstep over [-0.5, Softness + 0.5] pixels from each edge, the four
//              edges multiplied; Black Outside is on by default (#298). Version 1 is kept, obsolete, for old projects.
// versions 1.1 and 2.0: an Extent value that is not an option (a corrupt project) fails the render with an error (#506)
// versions 1.1 and 2.0 (not in Natron 2.5.0, changed in place): no Frame Range, a bug: Crop gives no time domain, and
//     its Frame Range did nothing (openfx-supportext#425). In a Natron 2.5.0 project that set it, the saved value is
//     ignored and the render is the same.
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1

// version 2: the smoothstep Softness, and Black Outside on by default
static constexpr unsigned kVersionSmoothstepSoftness = 2;

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamReformat "reformat"
#define kParamReformatLabel "Reformat"
#define kParamReformatHint "Translates the bottom left corner of the crop rectangle to be in (0,0)."
#define kParamReformatHintExtraNatron " This sets the output format only if 'Format' or 'Project' is selected as the output Extend. In order to actually change the format of this image stream for other Extent choices, feed the output of this node to a either a NoOp node which sets the proper format, or a Reformat node with the same extent and with 'Resize Type' set to None and 'Center' unchecked. The reason is that the Crop size may be animated, but the output format can not be animated."
#define kParamReformatDefault false

#define kParamIntersect "intersect"
#define kParamIntersectLabel "Intersect"
#define kParamIntersectHint "Intersects the crop rectangle with the input region of definition instead of extending it."

#define kParamBlackOutside "blackOutside"
#define kParamBlackOutsideLabel "Black Outside"
#define kParamBlackOutsideHint "Add a one-pixel black and transparent border to the region of definition, so that the image is black everywhere outside the crop rectangle."

#define kParamSoftness "softness"
#define kParamSoftnessLabel "Softness"
#define kParamSoftnessHint "Size of the fade to black around edges to apply, in canonical coordinates (pixels at render scale 1, times the pixel aspect ratio in x). The fade is inside the rectangle: along each axis, the image is multiplied by smoothstep((d + p/2) / (Softness + p)), where d is the distance from the pixel centre to the nearest edge and p the size of a pixel (so the fade starts half a pixel outside the edge); in the corners, the two factors are multiplied."
#define kParamSoftnessHintV1 "Size of the fade to black around edges to apply, in canonical coordinates. At a distance d < Softness inside the nearest edge, the image is multiplied by 2t^2 for t = d / Softness < 1/2, 1 - 2(1-t)^2 above; in the corners, the two factors are multiplied."
#define kParamBlackOutsideDefault true // version 2: on by default (#298)
#define kParamBlackOutsideDefaultV1 false

// The softness falloff of each major version
enum SoftnessFalloffEnum
{
    eSoftnessFalloffQuadratic = 0, // version 1: two parabolas over [0, softness]
    eSoftnessFalloffSmoothstep,    // version 2: smoothstep over [-p/2, softness + p/2]
};

// The fade factor at the distance d (canonical, inside the rectangle if positive) from the nearest edge, for a
// softness > 0 and a pixel of size pixelSize (canonical, at render scale 1) along that axis.
static inline
double
softnessFactor(SoftnessFalloffEnum falloff,
               double d,
               double softness,
               double pixelSize)
{
    if (falloff == eSoftnessFalloffSmoothstep) {
        return ofxsCurve( OfxsCurveEnum::eSmooth, (d + 0.5 * pixelSize) / (softness + pixelSize) );
    }
    // version 1, clamped to [0,1] (the pixels whose centre is outside the rectangle are black)
    if (d <= 0.) {
        return 0.;
    }
    if (d >= softness) {
        return 1.;
    }

    return ofxsCurveInUnit(OfxsCurveEnum::eQuadratic, d / softness);
}

class CropProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    OfxRectD _cropRectFull;
    OfxPointI _translation;
    bool _blackOutside;
    double _softness;
    SoftnessFalloffEnum _falloff;
    double _par;
    OfxRectI _cropRectFullPixel;

public:
    CropProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _blackOutside(false)
        , _softness(0.)
        , _falloff(eSoftnessFalloffSmoothstep)
        , _par(1.)
    {
        _cropRectFull.x1 = _cropRectFull.y1 = _cropRectFull.x2 = _cropRectFull.y2 = 0.;
        _cropRectFullPixel.x1 = _cropRectFullPixel.y1 = _cropRectFullPixel.x2 = _cropRectFullPixel.y2 = 0;
        _translation.x = _translation.y = 0;
    }

    /** @brief set the src image */
    void setSrcImg(const Image *v)
    {
        _srcImg = v;
    }

    void setValues(const OfxRectD& cropRectFull, // without intersection
                   const OfxPointD& renderScale,
                   double par,
                   bool blackOutside,
                   bool reformat,
                   double softness,
                   SoftnessFalloffEnum falloff)
    {
        _cropRectFull = cropRectFull;
        _blackOutside = blackOutside;
        _softness = (std::max)(0., softness); // the hard minimum, for hosts that don't enforce it
        _falloff = falloff;
        _par = par;
        Coords::toPixelNearest(cropRectFull, renderScale, par, &_cropRectFullPixel);
        if (reformat) {
            _translation.x = -_cropRectFullPixel.x1;
            _translation.y = -_cropRectFullPixel.y1;
        } else {
            _translation.x = 0;
            _translation.y = 0;
        }
    }
};


template <class PIX, int nComponents, int maxValue>
class CropProcessor
    : public CropProcessorBase
{
public:
    CropProcessor(ImageEffect &instance)
        : CropProcessorBase(instance)
    {
    }

private:
    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        //assert(filter == _filter);
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            bool yblack = _blackOutside && ( y == (_cropRectFullPixel.y1 + _translation.y) || y == (_cropRectFullPixel.y2 - 1 + _translation.y) );

            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                bool xblack = _blackOutside && ( x == (_cropRectFullPixel.x1 + _translation.x) || x == (_cropRectFullPixel.x2 - 1 + _translation.x) );
                // treat the black case separately. Version 2: the black pixels are those outside the rectangle
                // (below), not its edge pixels
                if ( ( (xblack || yblack) && (_falloff != eSoftnessFalloffSmoothstep) ) || !_srcImg ) {
                    for (int k = 0; k < nComponents; ++k) {
                        dstPix[k] =  PIX();
                    }
                } else {
                    OfxPointI p_pixel;
                    OfxPointD p;
                    p_pixel.x = x - _translation.x;
                    p_pixel.y = y - _translation.y;
                    Coords::toCanonical(p_pixel, rs, _dstImg->getPixelAspectRatio(), &p);
                    double dx = (std::min)(p.x - _cropRectFull.x1, _cropRectFull.x2 - p.x);
                    double dy = (std::min)(p.y - _cropRectFull.y1, _cropRectFull.y2 - p.y);

                    // with the smoothstep softness, the fade starts half a pixel outside the rectangle
                    const bool fadeOutside = (_falloff == eSoftnessFalloffSmoothstep) && (_softness > 0);
                    const double outsideX = fadeOutside ? -0.5 * _par : 0.;
                    const double outsideY = fadeOutside ? -0.5 : 0.;
                    if ( _blackOutside && ( (dx <= outsideX) || (dy <= outsideY) ) ) {
                        // outside of the rectangle
                        for (int k = 0; k < nComponents; ++k) {
                            dstPix[k] =  PIX();
                        }
                    } else {
                        const PIX *srcPix = (const PIX*)_srcImg->getPixelAddressNearest(p_pixel.x, p_pixel.y);
                        //if (!srcPix) {
                        //    for (int k = 0; k < nComponents; ++k) {
                        //        dstPix[k] =  PIX();
                        //    }
                        //} else
                        // beyond this distance from the edges, the factor is 1 (smoothstep: half a pixel more)
                        const double insideX = _softness + ( (_falloff == eSoftnessFalloffSmoothstep) ? 0.5 * _par : 0. );
                        const double insideY = _softness + ( (_falloff == eSoftnessFalloffSmoothstep) ? 0.5 : 0. );
                        if ( (_softness == 0) || ( (dx >= insideX) && (dy >= insideY) ) ) {
                            // inside of the rectangle
                            for (int k = 0; k < nComponents; ++k) {
                                dstPix[k] =  srcPix[k];
                            }
                        } else {
                            double tx, ty;
                            if (_falloff == eSoftnessFalloffSmoothstep) {
                                // version 2: the factors of the four edges multiply, as in the reference host (a
                                // Softness larger than half the rectangle overlaps the ramps of opposite edges;
                                // elsewhere the far edge gives 1)
                                tx = softnessFactor(_falloff, p.x - _cropRectFull.x1, _softness, _par) *
                                     softnessFactor(_falloff, _cropRectFull.x2 - p.x, _softness, _par);
                                ty = softnessFactor(_falloff, p.y - _cropRectFull.y1, _softness, 1.) *
                                     softnessFactor(_falloff, _cropRectFull.y2 - p.y, _softness, 1.);
                            } else {
                                tx = softnessFactor(_falloff, dx, _softness, _par); // a pixel is PAR wide in canonical x
                                ty = softnessFactor(_falloff, dy, _softness, 1.);
                            }
                            double t = tx * ty;
                            if (t >= 1) {
                                for (int k = 0; k < nComponents; ++k) {
                                    dstPix[k] =  srcPix[k];
                                }
                            } else {
                                //if (_plinear) {
                                //    // it seems to be the way Nuke does it... I could understand t*t, but why t*t*t?
                                //    t = t*t*t;
                                //}
                                for (int k = 0; k < nComponents; ++k) {
                                    dstPix[k] =  PIX(srcPix[k] * t);
                                }
                            }
                        }
                    }
                }
            }
        }
    } // multiThreadProcessImages
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class CropPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    CropPlugin(OfxImageEffectHandle handle,
               SoftnessFalloffEnum falloff)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _extent(NULL)
        , _format(NULL)
        , _formatSize(NULL)
        , _formatPar(NULL)
        , _btmLeft(NULL)
        , _size(NULL)
        , _interactive(NULL)
        , _hiDPI(NULL)
        , _recenter(NULL)
        , _falloff(falloff)
        , _softness(NULL)
        , _reformat(NULL)
        , _intersect(NULL)
        , _blackOutside(NULL)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentAlpha ||
                             _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentAlpha ||
                               _srcClip->getPixelComponents() == ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );

        _rectangleInteractEnable = fetchBooleanParam(kParamRectangleInteractEnable);
        _extent = fetchChoiceParam(kParamGeneratorExtent);
        _format = fetchChoiceParam(kParamGeneratorFormat);
        _formatSize = fetchInt2DParam(kParamGeneratorSize);
        _formatPar = fetchDoubleParam(kParamGeneratorPAR);
        _btmLeft = fetchDouble2DParam(kParamRectangleInteractBtmLeft);
        _size = fetchDouble2DParam(kParamRectangleInteractSize);
        _recenter = fetchPushButtonParam(kParamGeneratorCenter);
        _interactive = fetchBooleanParam(kParamRectangleInteractInteractive);
        if ( paramExists(kParamHiDPI) ) {
            _hiDPI = fetchBooleanParam(kParamHiDPI);
            assert(_hiDPI);
        }
        _softness = fetchDoubleParam(kParamSoftness);
        _reformat = fetchBooleanParam(kParamReformat);
        _intersect = fetchBooleanParam(kParamIntersect);
        _blackOutside = fetchBooleanParam(kParamBlackOutside);

        assert(_rectangleInteractEnable && _btmLeft && _size && _softness && _reformat && _intersect && _blackOutside);

        // finally
        syncPrivateData();
    }

private:
    // override the roi call
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        updateParamsVisibility();
    }

    template <int nComponents>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(CropProcessorBase &, const RenderArguments &args);

    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    void getCropRectangle(OfxTime time,
                          const OfxPointD& renderScale,
                          bool useIntersect,
                          bool forceIntersect,
                          bool useBlackOutside,
                          bool useReformat,
                          OfxRectD* cropRect,
                          double* par) const;

    // the Format, in canonical coordinates
    OfxRectD getFormatCanonical() const;

    void updateParamsVisibility();

    Clip* getSrcClip() const
    {
        return _srcClip;
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    BooleanParam* _rectangleInteractEnable;
    ChoiceParam* _extent;
    ChoiceParam* _format;
    Int2DParam* _formatSize;
    DoubleParam* _formatPar;
    Double2DParam* _btmLeft;
    Double2DParam* _size;
    BooleanParam* _interactive;
    BooleanParam* _hiDPI;
    PushButtonParam *_recenter;
    const SoftnessFalloffEnum _falloff; // from the major version
    DoubleParam* _softness;
    BooleanParam* _reformat;
    BooleanParam* _intersect;
    BooleanParam* _blackOutside;
};

OfxRectD
CropPlugin::getFormatCanonical() const
{
    int w, h;
    _formatSize->getValue(w, h);
    // the range of the hidden format PAR is [0,DBL_MAX]: 0 gives the default PAR, as the generators do
    const OfxRectI pixelFormat = {0, 0, w, h};

    return Coords::formatToCanonical( pixelFormat, _formatPar->getValue() );
}

void
CropPlugin::getCropRectangle(OfxTime time,
                             const OfxPointD& renderScale,
                             bool useIntersect,
                             bool forceIntersect,
                             bool useBlackOutside,
                             bool useReformat,
                             OfxRectD* cropRect,
                             double* pixelAspectRatio) const
{
    bool intersect = false;

    if (useIntersect) {
        if (!forceIntersect) {
            intersect = _intersect->getValueAtTime(time);
        } else {
            intersect = true;
        }
    }

    bool blackOutside = false;
    if (useBlackOutside) {
        blackOutside = _blackOutside->getValueAtTime(time);
    }

    bool reformat = false;
    if (useReformat) {
        reformat = _reformat->getValueAtTime(time);
    }

    OfxRectD rod;
    // Crop does not support multiple clip PARs, and does not set the output PAR (it copies the source
    // pixels): the pixels are those of the output
    const double par = Coords::parOrOne( _dstClip->getPixelAspectRatio() );

    // below: see GeneratorPlugin::getRegionOfDefinition. A value that is not an option (a corrupt project, a
    // buggy host) is the default, Size: casting it would be undefined, and it left the rectangle uninitialised;
    // the render fails on it (#506)
    GeneratorExtentEnum extent = ofxsChoiceToEnum(_extent->getValue(), eGeneratorExtentDefault).value_or(eGeneratorExtentSize);

    switch (extent) {
    case eGeneratorExtentFormat:
        rod = getFormatCanonical();
        break;
    case eGeneratorExtentSize: {
        _size->getValueAtTime(time, rod.x2, rod.y2);
        _btmLeft->getValueAtTime(time, rod.x1, rod.y1);
        rod.x2 += rod.x1;
        rod.y2 += rod.y1;
        break;
    }
    case eGeneratorExtentProject: {
        OfxPointD siz = getProjectSize();
        OfxPointD off = getProjectOffset();
        rod.x1 = off.x;
        rod.x2 = off.x + siz.x;
        rod.y1 = off.y;
        rod.y2 = off.y + siz.y;
        break;
    }
    case eGeneratorExtentDefault: {
        if ( _srcClip->isConnected() ) {
            rod = _srcClip->getRegionOfDefinition(time);
        } else {
            OfxPointD siz = getProjectSize();
            OfxPointD off = getProjectOffset();
            rod.x1 = off.x;
            rod.x2 = off.x + siz.x;
            rod.y1 = off.y;
            rod.y2 = off.y + siz.y;
        }
        break;
    }
    }

    // origin of the full crop rectangle, which is moved to (0,0) by reformat (see CropProcessorBase::setValues)
    const double originX = rod.x1;
    const double originY = rod.y1;
    if (intersect && _srcClip) {
        // intersect before reformat: srcRoD is in source coordinates
        const OfxRectD& srcRoD = _srcClip->getRegionOfDefinition(time);
        Coords::rectIntersection(rod, srcRoD, &rod);
    }
    if (reformat) {
        rod.x1 -= originX;
        rod.x2 -= originX;
        rod.y1 -= originY;
        rod.y2 -= originY;
    }

    if (blackOutside) {
        OfxRectI rodPixel;
        Coords::toPixelEnclosing(rod, renderScale, par, &rodPixel);
        rodPixel.x1 -= 1;
        rodPixel.y1 -= 1;
        rodPixel.x2 += 1;
        rodPixel.y2 += 1;
        Coords::toCanonical(rodPixel, renderScale, par, &rod);
    }

    if (cropRect) {
        *cropRect = rod;
    }
    if (pixelAspectRatio) {
        *pixelAspectRatio = par;
    }
} // CropPlugin::getCropRectangle

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
CropPlugin::setupAndProcess(CropProcessorBase &processor,
                            const RenderArguments &args)
{
    const double time = args.time;

    // not an option (see getCropRectangle): fail, rather than render another extent (#506)
    ofxsRenderFailsUnless(*this, ofxsChoiceToEnum(_extent->getValue(), eGeneratorExtentDefault).has_value(), "Unknown extent");

    auto_ptr<Image> dst( _dstClip->fetchImage(args.time) );

    if ( !dst.get() ) {
        throwSuiteStatusException(kOfxStatFailed);
    }
    BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        throwSuiteStatusException(kOfxStatFailed);
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
    auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ?
                                    _srcClip->fetchImage(args.time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum dstBitDepth       = dst->getPixelDepth();
        PixelComponentEnum dstComponents  = dst->getPixelComponents();
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
    }

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcImg( src.get() );

    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    bool reformat = _reformat->getValueAtTime(args.time);
    bool blackOutside = _blackOutside->getValueAtTime(args.time);
    OfxRectD cropRectFullCanonical;
    double par;
    getCropRectangle(time, args.renderScale, /*useIntersect=*/ false, /*forceIntersect=*/ false, /*useBlackOutside=*/ false, /*useReformat=*/ false, &cropRectFullCanonical, &par);
    double softness = _softness->getValueAtTime(args.time);
    // no need to softness *= args.renderScale.x; since softness is computed on canonical coords

    processor.setValues(cropRectFullCanonical, args.renderScale, par, blackOutside, reformat, softness, _falloff);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // CropPlugin::setupAndProcess

// override the roi call
// Required if the plugin requires a region from the inputs which is different from the rendered region of the output.
// (this is the case here)
void
CropPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                 RegionOfInterestSetter &rois)
{
    OfxRectD cropRect;

    getCropRectangle(args.time, args.renderScale, /*useIntersect=*/ true, /*forceIntersect=*/ true, /*useBlackOutside=*/ false, /*useReformat=*/ false, &cropRect, NULL);

    OfxRectD roi = args.regionOfInterest;
    bool reformat = _reformat->getValueAtTime(args.time);
    if (reformat) {
        // translate, because cropRect will be rendered at (0,0) in this case
        // Remember: this is the region of INTEREST: the region from the input
        // used to render the region args.regionOfInterest
        // The translation is given by the full (non-intersected) crop rectangle, as in render.
        OfxRectD cropRectFull;
        getCropRectangle(args.time, args.renderScale, /*useIntersect=*/ false, /*forceIntersect=*/ false, /*useBlackOutside=*/ false, /*useReformat=*/ false, &cropRectFull, NULL);
        roi.x1 += cropRectFull.x1;
        roi.y1 += cropRectFull.y1;
        roi.x2 += cropRectFull.x1;
        roi.y2 += cropRectFull.y1;
    }

    // intersect the crop rectangle with args.regionOfInterest
    Coords::rectIntersection(cropRect, roi, &cropRect);
    rois.setRegionOfInterest(*_srcClip, cropRect);
}

bool
CropPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                  OfxRectD &rod)
{
    getCropRectangle(args.time, args.renderScale, /*useIntersect=*/ true, /*forceIntersect=*/ false, /*useBlackOutside=*/ true, /*useReformat=*/ true, &rod, NULL);

    return true;
}

// the internal render function
template <int nComponents>
void
CropPlugin::renderInternal(const RenderArguments &args,
                           BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte: {
        CropProcessor<unsigned char, nComponents, 255> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthUShort: {
        CropProcessor<unsigned short, nComponents, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        CropProcessor<float, nComponents, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
CropPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(dstComponents == ePixelComponentRGBA || dstComponents == ePixelComponentRGB || dstComponents == ePixelComponentXY || dstComponents == ePixelComponentAlpha);
    if (dstComponents == ePixelComponentRGBA) {
        renderInternal<4>(args, dstBitDepth);
    } else if (dstComponents == ePixelComponentRGB) {
        renderInternal<3>(args, dstBitDepth);
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        renderInternal<2>(args, dstBitDepth);
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        renderInternal<1>(args, dstBitDepth);
    }
}

void
CropPlugin::updateParamsVisibility()
{
    const int extent = _extent->getValue(); // not cast: a value that is not an option is none of them
    bool hasFormat = (extent == eGeneratorExtentFormat);
    bool hasSize = (extent == eGeneratorExtentSize);

    _format->setIsSecretAndDisabled(!hasFormat);
    _size->setIsSecretAndDisabled(!hasSize);
    _recenter->setIsSecretAndDisabled(!hasSize);
    _btmLeft->setIsSecretAndDisabled(!hasSize);
    _interactive->setIsSecretAndDisabled(!hasSize);
    if (_hiDPI) {
        _hiDPI->setIsSecretAndDisabled(!hasSize);
    }
}

void
CropPlugin::changedParam(const InstanceChangedArgs &args,
                         const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    const double time = args.time;

    if (paramName == kParamReformat) {
        bool reformat;
        _reformat->getValueAtTime(args.time, reformat);
        _rectangleInteractEnable->setValue(!reformat);
        if (args.reason == eChangeUserEdit) {
            _blackOutside->setValue(!reformat); // disable black outside when reformat is checked and vice-versa
        }
    } else if ( (paramName == kParamGeneratorExtent) && (args.reason == eChangeUserEdit) ) {
        updateParamsVisibility();
    } else if (paramName == kParamGeneratorFormat) {
        //the host does not handle the format itself, do it ourselves; a Format value that is not one of its
        //options (a corrupt project, a buggy host or a script, #506) leaves the size and PAR as they are
        setFormatSizeAndPar(_format->getValue(), *_formatSize, *_formatPar);
    } else if (paramName == kParamGeneratorCenter) {
        Clip* srcClip = getSrcClip();
        OfxRectD srcRoD;
        if ( srcClip && srcClip->isConnected() ) {
            srcRoD = srcClip->getRegionOfDefinition(args.time);
        } else {
            OfxPointD siz = getProjectSize();
            OfxPointD off = getProjectOffset();
            srcRoD.x1 = off.x;
            srcRoD.x2 = off.x + siz.x;
            srcRoD.y1 = off.y;
            srcRoD.y2 = off.y + siz.y;
        }
        OfxPointD center;
        center.x = (srcRoD.x2 + srcRoD.x1) / 2.;
        center.y = (srcRoD.y2 + srcRoD.y1) / 2.;

        OfxRectD rectangle;
        _size->getValueAtTime(time, rectangle.x2, rectangle.y2);
        _btmLeft->getValueAtTime(time, rectangle.x1, rectangle.y1);
        rectangle.x2 += rectangle.x1;
        rectangle.y2 += rectangle.y1;

        OfxRectD newRectangle;
        newRectangle.x1 = center.x - (rectangle.x2 - rectangle.x1) / 2.;
        newRectangle.y1 = center.y - (rectangle.y2 - rectangle.y1) / 2.;
        newRectangle.x2 = newRectangle.x1 + (rectangle.x2 - rectangle.x1);
        newRectangle.y2 = newRectangle.y1 + (rectangle.y2 - rectangle.y1);

        _size->setValue(newRectangle.x2 - newRectangle.x1, newRectangle.y2 - newRectangle.y1);
        _btmLeft->setValue(newRectangle.x1, newRectangle.y1);
    }
} // CropPlugin::changedParam

void
CropPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
#ifdef OFX_EXTENSIONS_NATRON
    // Crop does not support multiple clip PARs, so it may not set the output PAR ("If the plugin sets this
    // to 0, then the host will transparently map all of an effect's input and output clips to a single
    // pixel aspect ratio", ofxClipPreferences.rst): the Format or the project keeps its canonical size, in
    // pixels of the PAR of Source (or of the project, without Source)
    if ( _reformat->getValue() ) {
        const int extent = _extent->getValue(); // not cast: a value that is not an option is none of them
        OfxRectD rod = {0., 0., 0., 0.};
        if (extent == eGeneratorExtentFormat) {
            //specific output format
            rod = getFormatCanonical();
        } else if (extent == eGeneratorExtentProject) {
            OfxPointD siz = getProjectSize();
            OfxPointD off = getProjectOffset();
            rod.x1 = off.x;
            rod.x2 = off.x + siz.x;
            rod.y1 = off.y;
            rod.y2 = off.y + siz.y;
        }
        if ( !Coords::rectIsEmpty(rod) ) {
            const double par = Coords::parOrOne( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : getProjectPixelAspectRatio() );
            const OfxPointD rsOne = {1., 1.};
            OfxRectI pixelFormat;
            Coords::toPixelNearest(rod, rsOne, par, &pixelFormat);
            clipPreferences.setOutputFormat(pixelFormat);
        }
    }
#else
    unused(clipPreferences);
#endif
}

class CropInteract
    : public RectangleInteract
{
public:

    CropInteract(OfxInteractHandle handle,
                 ImageEffect* effect)
        : RectangleInteract(handle, effect)
        , _reformat(NULL)
        , _isReformated(false)
    {
        _reformat = effect->fetchBooleanParam(kParamReformat);
        addParamToSlaveTo(_reformat);
        assert(_reformat);
    }

private:

    virtual OfxPointD getBtmLeft(OfxTime time) const OVERRIDE FINAL
    {
        OfxPointD btmLeft;
        bool reformat;

        _reformat->getValueAtTime(time, reformat);
        if (!reformat) {
            btmLeft = RectangleInteract::getBtmLeft(time);
        } else {
            btmLeft.x = btmLeft.y = 0.;
        }

        return btmLeft;
    }

    virtual void aboutToCheckInteractivity(OfxTime time) OVERRIDE FINAL
    {
        updateReformated(time);
    }

    virtual bool allowTopLeftInteraction() const OVERRIDE FINAL { return !_isReformated; }

    virtual bool allowBtmRightInteraction() const OVERRIDE FINAL { return !_isReformated; }

    virtual bool allowBtmLeftInteraction() const OVERRIDE FINAL { return !_isReformated; }

    virtual bool allowBtmMidInteraction() const OVERRIDE FINAL { return !_isReformated; }

    virtual bool allowMidLeftInteraction() const OVERRIDE FINAL { return !_isReformated; }

    virtual bool allowCenterInteraction() const OVERRIDE FINAL { return !_isReformated; }

    void updateReformated(OfxTime time)
    {
        _reformat->getValueAtTime(time, _isReformated);
    }

private:
    BooleanParam* _reformat;
    bool _isReformated; //< @see aboutToCheckInteractivity
};

class CropOverlayDescriptor
    : public DefaultEffectOverlayDescriptorV2<CropOverlayDescriptor, CropInteract>
{
};


mDeclarePluginFactoryVersioned(CropPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CropPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // version 1 (Natron 2.5 and earlier) is kept for old projects
    desc.setIsObsolete(majorVersion < kPluginVersionMajor);
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextFilter);

    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);


    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(true);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);

    desc.setSupportsTiles(kSupportsTiles);

    // in order to support multiresolution, render() must take into account the pixelaspectratio and the renderscale
    // and scale the transform appropriately.
    // All other functions are usually in canonical coordinates.
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    ofxsSetOverlayInteractDescriptorV2(desc, new CropOverlayDescriptor);
#ifdef OFX_EXTENSIONS_NUKE
    // ask the host to render all planes
    desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelRenderAllRequestedPlanes);
#endif
#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

template<unsigned int majorVersion>
ImageEffect*
CropPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                ContextEnum /*context*/)
{
    return new CropPlugin(handle, (majorVersion >= kVersionSmoothstepSoftness) ? eSoftnessFalloffSmoothstep : eSoftnessFalloffQuadratic);
}

template<unsigned int majorVersion>
void
CropPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                   ContextEnum /*context*/)
{
    // Source clip only in the filter context
    // create the mandated source clip
    // always declare the source clip first, because some hosts may consider
    // it as the default input clip (e.g. Nuke)
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NATRON
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
    dstClip->setSupportsTiles(kSupportsTiles);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // rectangleInteractEnable
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamRectangleInteractEnable);
        param->setIsSecretAndDisabled(true);
        param->setDefault(!kParamReformatDefault);
        if (page) {
            page->addChild(*param);
        }
    }
    // Crop gives no time domain: no Frame Range or From Source (all versions; version 1's Frame Range did nothing)
    generatorDescribeFormat(page, desc, eGeneratorExtentSize, /*reformat=*/ false);
    generatorDescribeArea(page, desc);
    generatorDescribeEnd(page, desc);

    // softness
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamSoftness);
        param->setLabel(kParamSoftnessLabel);
        param->setDefault(0);
        param->setRange(0., DBL_MAX);
        param->setDisplayRange(0., 100.);
        param->setIncrement(1.);
        param->setHint( (majorVersion >= kVersionSmoothstepSoftness) ? kParamSoftnessHint : kParamSoftnessHintV1 );
        if (page) {
            page->addChild(*param);
        }
    }

    // reformat
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamReformat);
        param->setLabel(kParamReformatLabel);
        param->setHint( std::string(kParamReformatHint) + (getImageEffectHostDescription()->isNatron ? kParamReformatHintExtraNatron : "") );
        param->setDefault(kParamReformatDefault);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        desc.addClipPreferencesSlaveParam(*param);
        if (page) {
            page->addChild(*param);
        }
    }

    // intersect
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamIntersect);
        param->setLabel(kParamIntersectLabel);
        param->setHint(kParamIntersectHint);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        param->setDefault(false);
        param->setAnimates(true);
        if (page) {
            page->addChild(*param);
        }
    }

    // blackOutside
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamBlackOutside);
        param->setLabel(kParamBlackOutsideLabel);
        param->setDefault( (majorVersion >= kVersionSmoothstepSoftness) ? kParamBlackOutsideDefault : kParamBlackOutsideDefaultV1 );
        param->setAnimates(true);
        param->setHint(kParamBlackOutsideHint);
        if (page) {
            page->addChild(*param);
        }
    }
} // CropPluginFactory::describeInContext

static CropPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)
static CropPluginFactory<1> p_v1(kPluginIdentifier, kPluginVersionMinorV1);
mRegisterPluginFactoryInstance(p_v1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
