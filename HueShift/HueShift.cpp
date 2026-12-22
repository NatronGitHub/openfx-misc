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
 * OFX HueShift plugin: scale and rotate the colors in CIE XYZ space (a single 3x3 matrix).
 */

#include <cmath>
#include <algorithm>
#include <string>
#include <vector>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsMerging.h" // MergeImages2D::mergeMadeNaN, MergeImages2D::mergeLimitDot
#include "ofxsNonFinite.h" // roundFromDouble
#include "ofxsRGBAProcessing.h"
#include "ofxsCoords.h"
#include "ofxsMatrix2D.h"
#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiPlane.h"
#include "ofxsMaskFromInput.h"
#include "ofxsInjectProcessor.h"
#ifdef OFX_EXTENSIONS_NATRON
#include "ofxNatron.h"
#endif

using namespace OFX;
using MultiPlane::ImagePlaneDesc;
using MultiPlane::getColorPlaneString;
using MultiPlane::getInjectPlaneString;
// The channel of Mask From Input.
using MaskChannel = MultiPlane::InputChannel;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "HueShiftOFX"
#define kPluginGrouping "Color"
#define kPluginDescription \
    "Shift the hue and change the saturation of an image in CIE XYZ space, with a single 3x3 matrix, " \
    "so that values outside 0..1 are transformed as well.\n" \
    "The linear RGB colors (Rec. 709 primaries, D65 white) are converted to CIE XYZ, where Y is the " \
    "luminance and X and Z carry the color. The space is first skewed so that the Input Graypoint has " \
    "X = Z = 0 (only its hue matters, not its brightness). X and Z are then multiplied by the Overall " \
    "Saturation, the component along the direction of the Color Axis in the XZ plane is multiplied by " \
    "Saturation Along Axis, the XZ plane is rotated around the Y axis by the Hue Rotation, and the whole " \
    "color is multiplied by the Brightness. Last, the Output Graypoint skews the space back, which tints " \
    "a fully desaturated image with that color, and the result is converted back to RGB.\n" \
    "With the default parameters, the image is unchanged. Hue Rotation 180 is the same as Overall " \
    "Saturation -1: the complementary colors."

#define kPluginIdentifier "net.sf.openfx.HueShift"
// History:
// version 1.0: initial version
// SupportExt #414, in this unreleased version: the (un)premult rule of the reference host
//      (PremultRuleEnum::ePremultRuleReference): the colour is multiplied back by the input alpha, black where it is
//      0 or less, processed as it is where it is 1 or more; the alpha is the input's
// #557, in this unreleased version: the weight of the mask (after Invert Mask and Fringe) times Mix is clamped to
//      [0, 1], as in the reference host: a mask outside [0, 1] does not extrapolate the effect
// in this unreleased version: opposite infinities in a pixel (or an infinity times a zero coefficient) give the
//      limit of the matrix product instead of NaN (see matrixRow())
#define kPluginVersionMajor 1 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kParamInGray "inGray"
#define kParamInGrayLabel "Input Graypoint"
#define kParamInGrayHint \
    "The neutral color, around which the saturation and the hue are changed: in CIE XYZ, the space is " \
    "skewed to bring it to X = Z = 0. Only its hue matters. A color " \
    "of luminance 0 does not skew the space."

#define kParamOutGray "outGray"
#define kParamOutGrayLabel "Output Graypoint"
#define kParamOutGrayHint \
    "The last operation skews CIE XYZ towards this color, which tints a fully " \
    "desaturated image with it. Only its hue matters. A color of luminance 0 does not skew the " \
    "space."

#define kParamSaturation "saturation"
#define kParamSaturationLabel "Overall Saturation"
#define kParamSaturationHint \
    "Factor applied to X and Z: 0 gives a grayscale image (tinted with the Output Graypoint), " \
    "and a negative value gives the complementary colors."

#define kParamColor "color"
#define kParamColorLabel "Color Axis"
#define kParamColorHint \
    "The direction, in the XZ plane, along which Saturation Along Axis changes the saturation: the X and " \
    "Z of this color in CIE XYZ space, before the skew by the Input Graypoint. Black gives no direction: " \
    "Saturation Along Axis then has no effect."

#define kParamColorSaturation "colorSaturation"
#define kParamColorSaturationLabel "Saturation Along Axis"
#define kParamColorSaturationHint \
    "The component of the color along the Color Axis, in the XZ plane, is multiplied by this value, " \
    "the component across it is unchanged."

#define kParamHueRotation "hueRotation"
#define kParamHueRotationLabel "Hue Rotation"
#define kParamHueRotationHint "The rotation of the XZ plane around the Y axis, in degrees."

#define kParamBrightness "brightness"
#define kParamBrightnessLabel "Brightness"
#define kParamBrightnessHint "The whole color is multiplied by this value."

#define kParamMaskChannelInput "maskChannelInput"
#define kParamMaskChannelInputLabel "Mask From Input"
#define kParamMaskChannelInputHint "When not None, this channel of the input (clamped to [0, 1]) is the mask, " \
    "instead of the Mask input: any layer of the input on hosts with multiple layers, else the color layer. The render fails if the input lacks that channel (A of an RGB image, B and A of an XY image, whose R and G are X and Y)."
#ifdef OFX_EXTENSIONS_NUKE
// The host has the multiplane suite V2: custom layers (Inject) and the layers of the input in Mask From Input. Unlike
// Copy, this does not need dynamic choices (HueShift has no other layer menu).
bool gIsMultiPlanarV2 = false;
#endif
// The options of Mask From Input: the fixed list without the multiplane suite V2; with it, the input's layers
// (getClipPreferences()) on hosts with dynamic choices, else the hard-coded layers, as Copy's menus.
MultiPlane::InputChannelMenu gMaskChannelMenu = MultiPlane::InputChannelMenu::eFixed;

// The mask value of a pixel: channel index of img (the Mask input, the input, or one of its layers), or 0 where
// there is no image.
template <class PIX>
float
maskValueAt(const Image* img,
            int index,
            int x,
            int y)
{
    const PIX* p = img ? (const PIX*)img->getPixelAddress(x, y) : NULL;

    return p ? (float)p[index] : 0.f;
}

// The skew of CIE XYZ space that gives the color g (in linear RGB) X = Z = 0: X -= Y X_g / Y_g,
// Z -= Y Z_g / Y_g. A color of luminance 0 gives no skew (the identity).
static Matrix3x3
grayAxisSkew(const Matrix3x3& rgbToXyz,
             const OfxRGBColourD& g,
             bool inverse)
{
    const Point3D xyz = rgbToXyz * Point3D(g.r, g.g, g.b);
    if (xyz.y == 0.) {
        return Matrix3x3(1., 0., 0., 0., 1., 0., 0., 0., 1.);
    }
    const double s = inverse ? 1. : -1.;

    return Matrix3x3(1., s * xyz.x / xyz.y, 0.,
                     0., 1., 0.,
                     0., s * xyz.z / xyz.y, 1.);
}

// The RGB to RGB matrix of HueShift, from its parameters (see kPluginDescription).
static Matrix3x3
hueShiftMatrix(const OfxRGBColourD& inGray,
               const OfxRGBColourD& outGray,
               double saturation,
               const OfxRGBColourD& color,
               double colorSaturation,
               double hueRotation,
               double brightness)
{
    // linear Rec. 709 RGB to CIE XYZ (D65): the classic sRGB matrix (IEC 61966-2-1, also in a comment of
    // Color::rgb709_to_xyz). It is kept rather than Color::rgb709_to_xyz, whose coefficients (Lindbloom's) differ
    // by up to 8e-5: the tests/nuke cases of HueShift, at a tolerance of 1e-4, were measured with these.
    const Matrix3x3 rgbToXyz(0.412453, 0.357580, 0.180423,
                             0.212671, 0.715160, 0.072169,
                             0.019334, 0.119193, 0.950227);
    Matrix3x3 xyzToRgb;
    if ( !rgbToXyz.inverse(&xyzToRgb) ) {
        assert(false); // a constant, invertible matrix
    }

    // the saturation along the axis: I + (colorSaturation - 1) d d^T in the XZ plane, d the unit
    // direction of the X and Z of the axis color (unskewed)
    double axx = 1., axz = 0., azz = 1.;
    {
        const Point3D a = rgbToXyz * Point3D(color.r, color.g, color.b);
        const double n2 = a.x * a.x + a.z * a.z;
        if (n2 > 0.) {
            const double k = (colorSaturation - 1.) / n2;
            axx += k * a.x * a.x;
            axz = k * a.x * a.z;
            azz += k * a.z * a.z;
        }
    }
    // then the rotation around Y: X' = cos X + sin Z, Z' = -sin X + cos Z
    const double t = hueRotation * OFXS_PI / 180.;
    const double c = std::cos(t);
    const double s = std::sin(t);
    // rotation * axis saturation * overall saturation * brightness (the overall saturation and the
    // brightness are scalars on the XZ plane and on everything)
    const double bs = brightness * saturation;
    const Matrix3x3 inner( bs * (c * axx + s * axz), 0., bs * (c * axz + s * azz),
                           0., brightness, 0.,
                           bs * (-s * axx + c * axz), 0., bs * (-s * axz + c * azz) );

    return xyzToRgb * grayAxisSkew(rgbToXyz, outGray, true) * inner * grayAxisSkew(rgbToXyz, inGray, false) * rgbToXyz;
} // hueShiftMatrix

class HueShiftProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _premult;
    int _premultChannel;
    bool _premultInvert;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    bool _maskFringe;
    bool _maskFromInput; // Mask From Input is a channel
    const Image* _maskFromImg; // its image (NULL: the mask is 0)
    int _maskFromIndex; // its channel
    bool _processR, _processG, _processB;
    Matrix3x3 _matrix;

public:

    HueShiftProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _premult(false)
        , _premultChannel(3)
        , _premultInvert(false)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskFringe(false)
        , _maskFromInput(false)
        , _maskFromImg(NULL)
        , _maskFromIndex(0)
        , _processR(false)
        , _processG(false)
        , _processB(false)
        , _matrix(1., 0., 0., 0., 1., 0., 0., 0., 1.)
    {
    }

    void setSrcImg(const Image *v)
    {
        _srcImg = v;
    }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    bool maskFringe)
    {
        _maskImg = v; _maskInvert = maskInvert; _maskFringe = maskFringe;
    }

    void doMasking(bool v)
    {
        _doMasking = v;
    }

    // Mask From Input: the mask is the channel index of img (the input or one of its layers, clamped to [0, 1])
    // instead of the mask image
    void setMaskFromInput(const Image* img,
                          int index,
                          bool maskInvert,
                          bool maskFringe)
    {
        _maskFromInput = true; _maskFromImg = img; _maskFromIndex = index; _maskInvert = maskInvert; _maskFringe = maskFringe;
    }

    void setValues(const Matrix3x3& matrix,
                   bool premult,
                   int premultChannel,
                   bool premultInvert,
                   double mix,
                   const OfxsProcessChannels& process)
    {
        _matrix = matrix;
        _premult = premult;
        _premultChannel = premultChannel;
        _premultInvert = premultInvert;
        _mix = mix;
        _processR = process.r;
        _processG = process.g;
        _processB = process.b;
    }
};


template <class PIX, int nComponents, int maxValue>
class HueShiftProcessor
    : public HueShiftProcessorBase
{
public:
    HueShiftProcessor(ImageEffect &instance)
        : HueShiftProcessorBase(instance)
    {
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        ofxsProcessRGB<nComponents>(*this, _processR, _processG, _processB, procWindow, rs);
    }

private:
    // Row i of the matrix applied to (r, g, b). An infinite input is kept. Only where the sum makes a NaN from values
    // that are not NaN (opposite infinities, or an infinity times a zero coefficient) is it the limit of the sum,
    // every infinite input being the same huge value (MergeLimit): opposite infinities of the same weight cancel,
    // otherwise the larger weight wins, and a zero coefficient ignores its channel. A result beyond the float range
    // is +-inf.
    static float matrixRow(const Matrix3x3& m,
                           int i,
                           double r,
                           double g,
                           double b)
    {
        double v = m(i, 0) * r + m(i, 1) * g + m(i, 2) * b;
        if ( MergeImages2D::mergeMadeNaN(v, r, g, b) ) {
            const double row[3] = { m(i, 0), m(i, 1), m(i, 2) };
            const double in[3] = { r, g, b };
            v = MergeImages2D::mergeLimitDot(row, in);
        }

        return roundFromDouble<float>(v);
    }

public:
    // called by ofxsProcessRGB()
    template<bool processR, bool processG, bool processB>
    void process(const OfxRectI& procWindow, const OfxPointD& rs)
    {
        unused(rs);
        assert(nComponents == 3 || nComponents == 4);
        assert(_dstImg);
        const Matrix3x3& m = _matrix;
        float unpPix[4] = {0.f, 0.f, 0.f, 0.f};
        float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
        for (int y = procWindow.y1; y < procWindow.y2; y++) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

            for (int x = procWindow.x1; x < procWindow.x2; x++) {
                const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
                ofxsUnPremult<PIX, nComponents, maxValue>(srcPix, unpPix, _premult, _premultChannel, _premultInvert, PremultRuleEnum::ePremultRuleReference);
                const double r = unpPix[0];
                const double g = unpPix[1];
                const double b = unpPix[2];
                tmpPix[0] = processR ? matrixRow(m, 0, r, g, b) : unpPix[0];
                tmpPix[1] = processG ? matrixRow(m, 1, r, g, b) : unpPix[1];
                tmpPix[2] = processB ? matrixRow(m, 2, r, g, b) : unpPix[2];
                tmpPix[3] = unpPix[3];
                if (_maskFromInput) {
                    // Mask From Input: the channel clamped to [0, 1] (NaN gives 0), inverted or its fringe
                    const float v = maskValueAt<PIX>(_maskFromImg, _maskFromIndex, x, y) / float(maxValue);
                    float maskValue = (std::max)( 0.f, (std::min)(v, 1.f) );
                    maskValue = _maskFringe ? ofxsMaskFringe(maskValue, _maskInvert) : (_maskInvert ? 1.f - maskValue : maskValue);
                    // Mix clamped before it is weighed by the mask, as with the Mask input (eMixClamp)
                    const float mix = ofxsMixClamped( (float)_mix, MixClampEnum::eMixClamp );
                    ofxsPremultMaskMixPix<PIX, nComponents, maxValue, false>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, false, NULL, mix * maskValue, false, dstPix, false, MaskClampEnum::eMaskClampNone, MixClampEnum::eMixClamp, PremultRuleEnum::ePremultRuleReference);
                } else {
                    ofxsPremultMaskMixPix<PIX, nComponents, maxValue, true>(tmpPix, _premult, _premultChannel, _premultInvert, x, y, srcPix, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix, _maskFringe, MaskClampEnum::eMaskClampWeight, MixClampEnum::eMixClamp, PremultRuleEnum::ePremultRuleReference);
                }
                // copy back original values from unprocessed channels (alpha is never processed)
                ofxsCopyBackUnprocessedChannels<PIX, nComponents, processR, processG, processB, false>(srcPix, dstPix);
                // increment the dst pixel
                dstPix += nComponents;
            }
        }
    } // process
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class HueShiftPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    HueShiftPlugin(OfxImageEffectHandle handle)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _maskClip(NULL)
        , _process()
        , _inGray(NULL)
        , _outGray(NULL)
        , _saturation(NULL)
        , _color(NULL)
        , _colorSaturation(NULL)
        , _hueRotation(NULL)
        , _brightness(NULL)
        , _premult(NULL)
        , _premultChannel(NULL)
        , _premultInvert(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _maskFringe(NULL)
        , _maskChannelInput(NULL)
        , _inject(NULL)
        , _premultChanged(NULL)
    {
        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA ||
                             _dstClip->getPixelComponents() == ePixelComponentAlpha) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _process = ofxsProcessFetchParams(*this);
        _inGray = fetchRGBParam(kParamInGray);
        _outGray = fetchRGBParam(kParamOutGray);
        _saturation = fetchDoubleParam(kParamSaturation);
        _color = fetchRGBParam(kParamColor);
        _colorSaturation = fetchDoubleParam(kParamColorSaturation);
        _hueRotation = fetchDoubleParam(kParamHueRotation);
        _brightness = fetchDoubleParam(kParamBrightness);
        assert(_inGray && _outGray && _saturation && _color && _colorSaturation && _hueRotation && _brightness);
        _premult = fetchBooleanParam(kParamPremult);
        _premultChannel = fetchChoiceParam(kParamPremultChannel);
        _premultInvert = fetchBooleanParam(kParamPremultInvert);
        assert(_premult && _premultChannel && _premultInvert);
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        _maskFringe = fetchBooleanParam(kParamMaskFringe);
        _maskChannelInput = fetchChoiceParam(kParamMaskChannelInput);
        assert(_mix && _maskInvert && _maskFringe && _maskChannelInput);
        if ( paramExists(kMultiPlaneParamInject) ) {
            _inject = fetchBooleanParam(kMultiPlaneParamInject);
        }
        _premultChanged = fetchBooleanParam(kParamPremultChanged);
        assert(_premultChanged);
    }

private:
    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(HueShiftProcessorBase &, const RenderArguments &args, Image* dst);

    /* render the color layer, or the mask layer (Inject) */
    void renderColor(const RenderArguments &args, Image* dst);
    template <class PIX>
    void renderInject(const RenderArguments &args, Image* dst);

#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    /* the channel of Mask From Input at time */
    MaskChannel maskChannel(double time) const;

    /* the image of the Mask From Input channel c (the input, or its layer), to be deleted by the caller; its
       render scale, field and depth are checked */
    const Image* fetchMaskChannelImage(const RenderArguments &args, const MaskChannel& c);

    /* refresh the Mask From Input menu with the input's layers (multiplane suite V2 with dynamic choices) */
    void updateMaskChannelMenu();

    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /* does Inject write the mask layer? Only with a mask */
    bool injects(double time) const
    {
        return _inject && _inject->getValueAtTime(time) &&
               ( (maskChannel(time).kind != MaskChannel::eKindNone) || ( _maskClip && _maskClip->isConnected() ) );
    }

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /* the matrix at time t */
    Matrix3x3 matrixAtTime(double time) const
    {
        OfxRGBColourD inGray, outGray, color;
        _inGray->getValueAtTime(time, inGray.r, inGray.g, inGray.b);
        _outGray->getValueAtTime(time, outGray.r, outGray.g, outGray.b);
        _color->getValueAtTime(time, color.r, color.g, color.b);

        return hueShiftMatrix( inGray, outGray, _saturation->getValueAtTime(time), color,
                               _colorSaturation->getValueAtTime(time), _hueRotation->getValueAtTime(time),
                               _brightness->getValueAtTime(time) );
    }

    /* is the matrix the identity at time t (the defaults, up to the graypoints and the axis)? */
    bool isIdentityMatrix(double time) const
    {
        OfxRGBColourD inGray, outGray;
        _inGray->getValueAtTime(time, inGray.r, inGray.g, inGray.b);
        _outGray->getValueAtTime(time, outGray.r, outGray.g, outGray.b);

        return ( inGray.r == outGray.r && inGray.g == outGray.g && inGray.b == outGray.b &&
                 _saturation->getValueAtTime(time) == 1. && _colorSaturation->getValueAtTime(time) == 1. &&
                 _hueRotation->getValueAtTime(time) == 0. && _brightness->getValueAtTime(time) == 1. );
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_maskClip;
    OfxsProcessParams _process;
    RGBParam* _inGray;
    RGBParam* _outGray;
    DoubleParam* _saturation;
    RGBParam* _color;
    DoubleParam* _colorSaturation;
    DoubleParam* _hueRotation;
    DoubleParam* _brightness;
    BooleanParam* _premult;
    ChoiceParam* _premultChannel;
    BooleanParam* _premultInvert;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    BooleanParam* _maskFringe;
    ChoiceParam* _maskChannelInput;
    BooleanParam* _inject; // NULL if the host has no custom layers
    BooleanParam* _premultChanged; // set to true the first time the user connects src
};


/* set up and run a processor */
void
HueShiftPlugin::setupAndProcess(HueShiftProcessorBase &processor,
                                const RenderArguments &args,
                                Image* dst)
{
    const double time = args.time;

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
                               _srcClip->fetchImage(time) : 0 );
    if ( src.get() ) {
# ifndef NDEBUG
        checkBadRenderScaleOrField(src, args);
# endif
        BitDepthEnum srcBitDepth      = src->getPixelDepth();
        PixelComponentEnum srcComponents = src->getPixelComponents();
        if ( (srcBitDepth != dstBitDepth) || (srcComponents != dstComponents) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    const MaskChannel maskCh = maskChannel(time);
    if (maskCh.kind == MaskChannel::eKindMissing) {
        setPersistentMessage(Message::eMessageError, "", "Non-existent channel used for mask: the input has no such channel");
        throwSuiteStatusException(kOfxStatFailed);
    }
    // the layer of Mask From Input, when it is not the color layer (the input itself)
    const bool maskFromLayer = (maskCh.kind == MaskChannel::eKindChannel) && (maskCh.plane != getColorPlaneString());
    auto_ptr<const Image> maskLayer( maskFromLayer ? fetchMaskChannelImage(args, maskCh) : 0 );
    bool doMasking = ( (maskCh.kind == MaskChannel::eKindNone) && ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    if (maskCh.kind == MaskChannel::eKindChannel) {
        // without the input (or its layer here), the mask is 0; the source is RGB or RGBA, so the RGBA index of a
        // color channel is its component index
        processor.setMaskFromInput( maskFromLayer ? maskLayer.get() : src.get(), maskCh.index,
                                    _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time) );
    } else if (doMasking) {
        checkBadRenderScaleOrField(mask, args);
        processor.doMasking(true);
        processor.setMaskImg( mask.get(), _maskInvert->getValueAtTime(time), _maskFringe->getValueAtTime(time) );
    }

    processor.setDstImg(dst);
    processor.setSrcImg( src.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    const bool premult = _premult->getValueAtTime(time);
    const int premultChannel = premult ? _premultChannel->getValueAtTime(time) : 3;
    processor.setValues( matrixAtTime(time), premult, premultChannel, _premultInvert->getValueAtTime(time),
                         _mix->getValueAtTime(time), _process.atTime(time) );
    processor.process();
} // HueShiftPlugin::setupAndProcess

// render the color layer into dst
void
HueShiftPlugin::renderColor(const RenderArguments &args,
                            Image* dst)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( kSupportsMultipleClipPARs   || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(dstComponents == ePixelComponentRGB || dstComponents == ePixelComponentRGBA);
    if (dstComponents == ePixelComponentRGBA) {
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            HueShiftProcessor<unsigned char, 4, 255> fred(*this);
            setupAndProcess(fred, args, dst);
            break;
        }
        case eBitDepthUShort: {
            HueShiftProcessor<unsigned short, 4, 65535> fred(*this);
            setupAndProcess(fred, args, dst);
            break;
        }
        case eBitDepthFloat: {
            HueShiftProcessor<float, 4, 1> fred(*this);
            setupAndProcess(fred, args, dst);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    } else {
        assert(dstComponents == ePixelComponentRGB);
        switch (dstBitDepth) {
        case eBitDepthUByte: {
            HueShiftProcessor<unsigned char, 3, 255> fred(*this);
            setupAndProcess(fred, args, dst);
            break;
        }
        case eBitDepthUShort: {
            HueShiftProcessor<unsigned short, 3, 65535> fred(*this);
            setupAndProcess(fred, args, dst);
            break;
        }
        case eBitDepthFloat: {
            HueShiftProcessor<float, 3, 1> fred(*this);
            setupAndProcess(fred, args, dst);
            break;
        }
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // HueShiftPlugin::renderColor

// the component index of channel c in img, its image: a color channel is mapped to the image's components (the alpha
// of an Alpha image is its component 0), the channel of another layer is its index; -1 if the image lacks it
static int
maskComponentIndex(const Image& img,
                   const MaskChannel& c)
{
    return (c.plane == getColorPlaneString()) ? MultiPlane::getColorChannelComponentIndex(img.getPixelComponents(), c.index) : c.index;
}

// render the mask layer (Inject) into dst
template <class PIX>
void
HueShiftPlugin::renderInject(const RenderArguments &args,
                             Image* dst)
{
    const double time = args.time;
    const MaskChannel maskCh = maskChannel(time);
    if (maskCh.kind == MaskChannel::eKindMissing) {
        setPersistentMessage(Message::eMessageError, "", "Non-existent channel used for mask: the input has no such channel");
        throwSuiteStatusException(kOfxStatFailed);
    }
    // fetchMaskChannelImage() checks its image
    const bool fromInput = (maskCh.kind == MaskChannel::eKindChannel);
    auto_ptr<const Image> mask( fromInput ? fetchMaskChannelImage(args, maskCh) :
                                ( _maskClip && _maskClip->isConnected() ) ? _maskClip->fetchImage(time) : 0 );
    if ( !fromInput && mask.get() ) {
        checkBadRenderScaleOrField(mask, args);
        if ( mask->getPixelDepth() != dst->getPixelDepth() ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }
    // the component index of the channel in its image (the Mask input is Alpha), which fetchMaskChannelImage() checked
    const int maskIndex = ( fromInput && mask.get() ) ? maskComponentIndex(*mask, maskCh) : 0;
    MultiPlane::InjectProcessor<PIX> processor( *this, mask.get(), maskIndex );
    processor.setDstImg(dst);
    processor.setRenderWindow(args.renderWindow, args.renderScale);
    processor.process();
}

// the overridden render function
void
HueShiftPlugin::render(const RenderArguments &args)
{
    // the error of a previous render: this render sets it again if it still holds
    clearPersistentMessage();
    const double time = args.time;
    std::vector<std::string> planes;
#ifdef OFX_EXTENSIONS_NUKE
    if (gIsMultiPlanarV2) {
        planes.assign( args.planes.begin(), args.planes.end() );
    }
#endif
    if ( planes.empty() ) {
        planes.push_back( getColorPlaneString() );
    }
    for (const std::string& requested : planes) {
        // the color layer is "Color" in the render arguments, kFnOfxImagePlaneColour in the plane strings
        const bool isColor = ImagePlaneDesc::isColorPlane(requested) || (requested == getColorPlaneString());
        if ( !isColor && ( (requested != getInjectPlaneString()) || !injects(time) ) ) {
            continue; // the other layers are passed through
        }
        auto_ptr<Image> dst;
#ifdef OFX_EXTENSIONS_NUKE
        if (gIsMultiPlanarV2) {
            dst.reset( _dstClip->fetchImagePlane( time, args.renderView, (isColor ? getColorPlaneString() : requested).c_str() ) );
        } else
#endif
        dst.reset( _dstClip->fetchImage(time) );
        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        if (isColor) {
            renderColor( args, dst.get() );
            continue;
        }
        checkBadRenderScaleOrField(dst, args);
        switch ( dst->getPixelDepth() ) {
        case eBitDepthUByte:
            renderInject<unsigned char>( args, dst.get() );
            break;
        case eBitDepthUShort:
            renderInject<unsigned short>( args, dst.get() );
            break;
        case eBitDepthFloat:
            renderInject<float>( args, dst.get() );
            break;
        default:
            throwSuiteStatusException(kOfxStatErrUnsupported);
        }
    }
} // HueShiftPlugin::render

#ifdef OFX_EXTENSIONS_NUKE
OfxStatus
HueShiftPlugin::getClipComponents(const ClipComponentsArguments& args,
                                  ClipComponentsSetter& clipComponents)
{
    if (!gIsMultiPlanarV2) {
        return kOfxStatReplyDefault;
    }
    // the source passes its other layers through; Inject adds the mask layer to the output
    clipComponents.addClipPlane(*_dstClip, getColorPlaneString());
    if ( _srcClip && _srcClip->isConnected() ) {
        clipComponents.addClipPlane(*_srcClip, getColorPlaneString());
        // the layer of Mask From Input
        const MaskChannel c = maskChannel(args.time);
        if ( (c.kind == MaskChannel::eKindChannel) && (c.plane != getColorPlaneString()) ) {
            clipComponents.addClipPlane(*_srcClip, c.plane);
        }
    }
    if ( injects(args.time) ) {
        clipComponents.addClipPlane(*_dstClip, getInjectPlaneString());
    }
    clipComponents.setPassThroughClip(_srcClip, args.time, args.view);

    return kOfxStatOK;
}
#endif

MaskChannel
HueShiftPlugin::maskChannel(double time) const
{
    // an input without alpha has no Mask From Input alpha (a disconnected input gives a mask of 0)
    return MultiPlane::getInputChannel(*_maskChannelInput, time, gMaskChannelMenu, _srcClip);
} // HueShiftPlugin::maskChannel

const Image*
HueShiftPlugin::fetchMaskChannelImage(const RenderArguments &args,
                                      const MaskChannel& c)
{
    assert(c.kind == MaskChannel::eKindChannel);
    if ( !_srcClip || !_srcClip->isConnected() ) {
        return NULL;
    }
    // owned here until it is checked (the checks throw)
    auto_ptr<const Image> img;
#ifdef OFX_EXTENSIONS_NUKE
    if ( gIsMultiPlanarV2 && (c.plane != getColorPlaneString()) ) {
        img.reset( _srcClip->fetchImagePlane( args.time, args.renderView, c.plane.c_str() ) );
    } else
#endif
    img.reset( _srcClip->fetchImage(args.time) );
    if ( img.get() ) {
        checkBadRenderScaleOrField(img, args);
        const int index = maskComponentIndex(*img, c);
        if ( (index < 0) || ( index >= img->getPixelComponentCount() ) || ( img->getPixelDepth() != _dstClip->getPixelDepth() ) ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    return img.release();
}

void
HueShiftPlugin::updateMaskChannelMenu()
{
    MultiPlane::updateInputChannelMenu(*_maskChannelInput, gMaskChannelMenu, _srcClip, /*inputName=*/ "the input");
}

void
HueShiftPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
#ifdef OFX_EXTENSIONS_NUKE
    // "In all contexts, except for the general context, mandated input clips cannot have their component
    // types remapped, nor can the output" (ofxClipPreferences.rst): set the Output's components only in the
    // general context. In the filter and paint contexts, the Output has the Source's components, RGB or RGBA.
    if ( gIsMultiPlanarV2 && (getContext() == eContextGeneral) ) {
        // the output also supports Alpha (for the mask layer): its color layer has the input's components
        const PixelComponentEnum comps = ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelComponents() : ePixelComponentRGBA;
        clipPreferences.setClipComponents( *_dstClip, (comps == ePixelComponentRGB) ? ePixelComponentRGB : ePixelComponentRGBA );
    }
#else
    unused(clipPreferences);
#endif
    updateMaskChannelMenu();
}

bool
HueShiftPlugin::isIdentity(const IsIdentityArguments &args,
                           Clip * &identityClip,
                           double & /*identityTime*/
                           , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    if ( injects(time) ) {
        return false; // the mask layer is written whatever the other params
    }
    const bool maskFromInput = (maskChannel(time).kind != MaskChannel::eKindNone);
    if ( (ofxsMixClamped(_mix->getValueAtTime(time), MixClampEnum::eMixClamp) == 0.) ||
         ofxsProcessChannelsNone(_process.atTime(time), 3) ||
         isIdentityMatrix(time) ||
         ( !maskFromInput && ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // HueShiftPlugin::isIdentity

void
HueShiftPlugin::changedClip(const InstanceChangedArgs &args,
                            const std::string &clipName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h):
    // connecting another input may fix it
    clearPersistentMessage();
    ofxsPremultUpdateFromSourceClip(args, clipName, _srcClip, _premult, _premultChanged);
}

void
HueShiftPlugin::changedParam(const InstanceChangedArgs &args,
                             const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        _premultChanged->setValue(true);
    }
}

mDeclarePluginFactory(HueShiftPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
HueShiftPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription kParamPremultAutoDescription);

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    desc.addSupportedContext(eContextPaint);
    desc.addSupportedBitDepth(eBitDepthUByte);
    desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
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
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif
#ifdef OFX_EXTENSIONS_NUKE
    // Inject writes a custom layer: the multiplane suite V2 only (as Copy); the other layers pass through
    gIsMultiPlanarV2 = MultiPlane::hostHasPlaneSuiteV2();
    if (gIsMultiPlanarV2) {
        gMaskChannelMenu = MultiPlane::hostHasDynamicChoices() ? MultiPlane::InputChannelMenu::eInputLayers :
                           MultiPlane::InputChannelMenu::eHardCodedLayers;
        desc.setIsMultiPlanar(true);
        desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelPassThroughNonRenderedPlanes);
    }
#endif
}

static void
defineRGB(ImageEffectDescriptor &desc,
          PageParamDescriptor *page,
          const char* name,
          const char* label,
          const char* hint,
          double r,
          double g,
          double b)
{
    RGBParamDescriptor *param = desc.defineRGBParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(r, g, b);
    param->setDisplayRange(0., 0., 0., 1., 1., 1.);
    param->setAnimates(true);
    if (page) {
        page->addChild(*param);
    }
}

static void
defineDouble(ImageEffectDescriptor &desc,
             PageParamDescriptor *page,
             const char* name,
             const char* label,
             const char* hint,
             double def,
             double displayMin,
             double displayMax)
{
    DoubleParamDescriptor *param = desc.defineDoubleParam(name);
    param->setLabel(label);
    param->setHint(hint);
    param->setDefault(def);
    param->setDisplayRange(displayMin, displayMax);
    if (page) {
        page->addChild(*param);
    }
}

void
HueShiftPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                         ContextEnum context)
{
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);

    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
    srcClip->setTemporalClipAccess(false);
    srcClip->setSupportsTiles(kSupportsTiles);
    srcClip->setIsMask(false);

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NUKE
    if (gIsMultiPlanarV2) {
        // so that the host gives the one-channel mask layer of Inject one component (Natron gives a layer the
        // supported components nearest to its channels); the color layer has the input's (getClipPreferences())
        dstClip->addSupportedComponent(ePixelComponentAlpha);
    }
#endif
    dstClip->setSupportsTiles(kSupportsTiles);

    ClipDescriptor *maskClip = (context == eContextPaint) ? desc.defineClip("Brush") : desc.defineClip("Mask");
    maskClip->addSupportedComponent(ePixelComponentAlpha);
    maskClip->setTemporalClipAccess(false);
    if (context != eContextPaint) {
        maskClip->setOptional(true);
    }
    maskClip->setSupportsTiles(kSupportsTiles);
    maskClip->setIsMask(true);

    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");

    // R, G and B (the matrix never changes alpha)
    ofxsProcessDescribeParams(desc, page, /*alpha=*/ false);
    defineRGB(desc, page, kParamInGray, kParamInGrayLabel, kParamInGrayHint, 0.25, 0.25, 0.25);
    defineRGB(desc, page, kParamOutGray, kParamOutGrayLabel, kParamOutGrayHint, 0.25, 0.25, 0.25);
    defineDouble(desc, page, kParamSaturation, kParamSaturationLabel, kParamSaturationHint, 1., 0., 4.);
    defineRGB(desc, page, kParamColor, kParamColorLabel, kParamColorHint, 1., 0., 0.);
    defineDouble(desc, page, kParamColorSaturation, kParamColorSaturationLabel, kParamColorSaturationHint, 1., 0., 4.);
    defineDouble(desc, page, kParamHueRotation, kParamHueRotationLabel, kParamHueRotationHint, 0., -180., 180.);
    defineDouble(desc, page, kParamBrightness, kParamBrightnessLabel, kParamBrightnessHint, 1., 0., 4.);

    MultiPlane::Factory::describeInContextAddInputChannelChoice(desc, page, kParamMaskChannelInput, kParamMaskChannelInputLabel,
                                                                kParamMaskChannelInputHint, /*inputName=*/ "the input",
                                                                gMaskChannelMenu);
#ifdef OFX_EXTENSIONS_NUKE
    if (gIsMultiPlanarV2) {
        MultiPlane::Factory::describeInContextAddInjectParam(desc, page, kParamMaskChannelInputLabel, /*maskFringe=*/ true);
    }
#endif
    ofxsMaskDescribeParams(desc, page, /*maskFringe=*/ true);
    ofxsPremultDescribeParams(desc, page, /*premultInvert=*/ true, PremultRuleEnum::ePremultRuleReference);
    ofxsMixDescribeParams(desc, page);

    ofxsPremultDescribeParamChanged(desc, kParamPremultChanged, page);
} // HueShiftPluginFactory::describeInContext

ImageEffect*
HueShiftPluginFactory::createInstance(OfxImageEffectHandle handle,
                                      ContextEnum /*context*/)
{
    return new HueShiftPlugin(handle);
}

static HueShiftPluginFactory p(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

OFXS_NAMESPACE_ANONYMOUS_EXIT
