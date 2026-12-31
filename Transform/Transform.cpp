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
 * OFX Transform & DirBlur plugins.
 */

#include <cmath>
#include <iostream>

#include "ofxsTransform3x3.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsTransformInteract.h"
#include "ofxsCoords.h"
#include "ofxsThreadSuite.h"
#include "ofxsGPU.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "TransformOFX"
#define kPluginMaskedName "TransformMaskedOFX"
#define kPluginGrouping "Transform"
#define kPluginDescription "Translate / Rotate / Scale a 2D image.\n" \
    "Outside its region of definition, the input is black and transparent: with Black outside checked (the default), the filter blends the edge of the image with black; uncheck it to repeat the edge pixels, and (in version 2) check Extend Edges to also fill the source's area with them.\n" \
    "In version 2, Clamp sets the negative output values to 0 and keeps the values above 0 (see its hint for Downscale Filtering Rows); in version 1, it limits the output to the range of the nearby source values.\n" \
    "This plugin concatenates transforms. On a host that concatenates transforms without their edge handling, Extend Edges is lost where this plugin is concatenated."

#define kPluginMaskedDescription "Translate / Rotate / Scale a 2D image, with optional masking.\n" \
    "With Black outside unchecked, the edge pixels are repeated, and (in version 2) Extend Edges also fills the source's area with them.\n" \
    "In version 2, the transformed image is weighted by the mask times Mix, clamped to [0, 1]: a mask above 1 or below 0 counts as 1 or 0 at Mix 1, and a Mix above 1 multiplies the mask. Version 1 weights it by the mask times Mix clamped to [0, 1], without clamping the product.\n" \
    "In version 2, Clamp sets the negative output values to 0 and keeps the values above 0 (see its hint for Downscale Filtering Rows); in version 1, it limits the output to the range of the nearby source values.\n" \
    "This plugin concatenates transforms upstream."
#define kPluginIdentifier "net.sf.openfx.TransformPlugin"
#define kPluginMaskedIdentifier "net.sf.openfx.TransformMaskedPlugin"
#define kPluginDirBlurName "DirBlur (Transform)OFX"
#define kPluginDirBlurGrouping "Filter"
#define kPluginDirBlurDescription "Apply directional blur to an image.\n" \
    "The output is a weighted average of the image along the path from no transform to the transform given by the parameters, scaled by Amount (from its opposite to it when Centered is checked; Fading sets the weights), so the blur follows that transform:\n" \
    "- zoom blur: set Scale (e.g. 1.1) around Center;\n" \
    "- radial (spin) blur: set Rotate around Center;\n" \
    "- linear blur: set Translate.\n" \
    "This is version 1 of DirBlur, obsolete: version 2 blurs along a direction, towards a centre or around it, with blur type, length and angle controls.\n" \
    "This plugin concatenates transforms upstream."
#define kPluginDirBlurIdentifier "net.sf.openfx.DirBlur"
// History (Transform, TransformMasked, DirBlur):
// version 1.0: initial version
// version 1.1: a transform matrix whose inverse overflows (huge entries, e.g. a concatenated source transform) is reported as not invertible (SupportExt #229)
// SupportExt#179, in the current minor versions: with the Box
//              filter, the thin band just outside the source image is black (Black Outside) or the
//              edge colour, not about 4x the edge value (garbage).
// SupportExt#273 (fixed by SupportExt#286), also in the current minor versions: with Black Outside
//              off, a partial render (a tile) outside the image repeats the image edge, as the full
//              frame does, instead of being black.
// SupportExt#280 and #285 (fixed by SupportExt#291), in every version, released ones too: the negligible
//              entries of the linear part of the inverse transform are set to 0, so that a rotation by 90,
//              180 or 270 degrees is exactly axis-aligned (its translation kept the rounding of sin and
//              cos until SupportExt#302, below). A sample that fell exactly on a pixel edge (Impulse, Box) or on
//              the source edge (any filter) may take the other pixel, and the bounding box may change by one
//              pixel row or column. With Black Outside off, the edge strip that a tile outside the image reads
//              is 2 pixels wide in x too (the output is unchanged).
// SupportExt#302 (#296), in every version, released ones too: a rotation by a multiple of 90 degrees is
//              exact, translation included (the sine and cosine are exactly 0 and +-1). At an exact tie (a
//              sample on a pixel edge or on the source edge), the output may take the other pixel, e.g. a
//              180-degree rotation at scale 1/4 about the frame centre with Impulse, and the bounding box may
//              lose a row or column of rounding. Every other angle renders as before.
// SupportExt#183-#185, #205 and #207, also in the current minor versions:
//              - TransformMasked, and DirBlur at Motion Blur 0: with Mix < 1 and no mask, the region of definition
//                includes the source, which the output blends with (it was clipped to the
//                transformed region), and the source under the output is fetched (SupportExt#185);
//              - all three: directional blur with Motion Blur 0 renders the full transform, not
//                0.999 of it (SupportExt#184);
//              - TransformMasked, DirBlur: the Mask checkbox works on hosts where the mask always
//                looks connected (DaVinci Resolve, SupportExt#183);
//              - Transform, TransformMasked: the Shutter can be up to 1000 frames and the custom
//                shutter offset +-1000 (they were limited to 2 and +-1, SupportExt#205; part of
//                openfx-misc#273), and a longer, infinite or NaN shutter gives an infinite region
//                of definition (SupportExt#207).
// #66, also in the current minor versions: on hosts that ignore normalised defaults (OFX 1.1 hosts
//              such as VEGAS, and DaVinci Resolve), the default center is the project centre, not the
//              bottom left corner. In existing projects on those hosts, an untouched center moves to
//              the image centre, which changes the output.
// #271, in the current minor versions: a Fringe checkbox on the mask of TransformMasked and DirBlur (off by default) applies the
//      effect only at the edge of the mask
// #271, in the current minor versions: R, G, B and A checkboxes on TransformMasked (all checked by
//      default) choose the channels to transform; the others are the source's, untransformed
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV1 1 // the minor version of the obsolete version 1 of Transform and TransformMasked
#define kPluginVersionMajorClamp 2 // the first major of Transform and TransformMasked with the new Clamp and mask weight
#define kPluginDirBlurVersionMajor 1 // DirBlur 1, obsolete: DirBlur 2 is DirBlur/DirBlur.cpp
#define kPluginDirBlurVersionMinor 1
// 2.0 (Transform, TransformMasked): Downscale Filtering defaults to Exact, and the Extend Edges checkbox, both
//      described below, are in version 2 only; everything else listed for 1.1 is in 2.0 too. Version 1 (1.1,
//      obsolete) keeps the defaults of Natron 2.5.0, so that its projects render as before (the parameter did
//      not exist then, and a host restores only the non-default values of a saved project): Downscale Filtering
//      defaults to Supersampling, and there is no Extend Edges.
// 2.0 (Transform, TransformMasked): the Extend Edges checkbox (after Downscale Filtering, off by default, so projects
//      render as before): with Black Outside off, the region of definition also covers the source's, filled by
//      repeating the edge pixels (issue #534, SupportExt#346). The transform is concatenated with its edge
//      handling on a host that folds it, Natron#2518 (#539, SupportExt#356); a concatenated Extend Edges is
//      lost on other hosts.
//      Extend Edges renders as Black Outside off does, over the wider region: the filters clamp their taps to
//      the source's edge, so beyond each edge its edge pixels repeat and beyond each corner a wedge takes the
//      corner pixel's colour (SupportExt#380).
// 2.1 (TransformMasked): where a mask is applied, the transformed image is weighted by the mask times Mix, clamped
//      to [0, 1], at every Mix (#573, SupportExt#369): a mask above 1 or below 0 no longer extrapolates the
//      transform, and a Mix above 1 multiplies the mask. Without a mask, Mix is clamped to [0, 1], as in version 1.
//      Version 1 keeps the weights of Natron 2.5.0: the mask, unclamped, times Mix clamped to [0, 1].
// 2.1 (Transform, TransformMasked): Clamp sets the negative output values to 0 and keeps the values above 0, the
//      overshoot of the sharp filters above 1 included, and the Deringing checkbox (after Clamp, off by default)
//      limits that ringing to the range of the nearby source values, one filtering pass at a time (#571,
//      SupportExt#371). At the identity, the source passes through, whatever the filter (Clamp still sets its negative
//      values to 0). Version 1 keeps the Clamp of Natron 2.5.0, to the range of the nearby source values, and has
//      no Deringing.
// 1.1 (Transform, TransformMasked, DirBlur): the Lanczos4, Lanczos6 and Sinc4 filters (appended options) and the
//      Downscale Filtering choice (after Black Outside): Exact, Rows, Rows (compat), Feline, Supersampling and None
//      (issue #270, SupportExt#280, SupportExt#332, SupportExt#349, SupportExt#457).
//      Exact is the default in Transform 2 and TransformMasked 2 (a fix for aliasing: scaling down filters the
//      image; it is exact for scales and for rotations with a uniform scale, and slightly soft for shears and
//      for anisotropic scales after a rotation, which Feline filters along the directions they stretch and
//      shrink the image, SupportExt#292), so their output changes where they scale down.
//      It is Supersampling by default in version 1 and in DirBlur, whose output is unchanged.
// 1.1 (DirBlur): a draft render that concatenates the blur uses its Amount (the identity at Amount 0), not the
//      full transform (SupportExt#364); renders that are not concatenated are unchanged.
// 1.1 (Transform, TransformMasked, DirBlur): with Black Outside, where the image is scaled down, Downscale
//      Filtering Supersampling, Exact and Feline fade its edges (the output pixels just outside the source keep
//      their footprint; the outer half of each edge was lost) and the region of definition grows by the filter's
//      reach (SupportExt#387).
// 1.1 and 2.1 (Transform, TransformMasked, DirBlur): with the Box filter, when the host concatenates an upstream
//      perspective, each output pixel integrates the source over the box of its four corners projected into the
//      source, not over its footprint linearized at its centre, so a tiled render equals the whole render
//      (SupportExt#397). Renders that are not concatenated with a perspective are unchanged.

#define kParamSrcClipChanged "srcClipChanged"


////////////////////////////////////////////////////////////////////////////////
// The GPU APIs of a version of Transform and TransformMasked: those of SupportExt's Transform3x3 GPU render for the
// current major, none for the older ones. Its describe declares them (ofxsGPUDescribe()) and its instances get
// them (Transform3x3Plugin's constructor)
GPUApiSet
transformGPUApis(unsigned int majorVersion)
{
    return (majorVersion >= kPluginVersionMajor) ? Transform3x3GPUApis() : GPUApiSet();
}

/** @brief The plugin that does our work */
class TransformPlugin
    : public Transform3x3Plugin
{
public:
    /** @brief ctor */
    // gpuApis: the GPU APIs of the plug-in version (Transform3x3Plugin's constructor); maskClamp and mixClamp: the
    // weight of the transformed image where a mask is applied, and what a Mix outside [0, 1] does (ofxsMaskMix.h), by
    // the plug-in's version
    TransformPlugin(OfxImageEffectHandle handle,
                    bool masked,
                    bool isDirBlur,
                    const GPUApiSet& gpuApis,
                    MaskClampEnum maskClamp = MaskClampEnum::eMaskClampNone,
                    MixClampEnum mixClamp = MixClampEnum::eMixClamp)
        : Transform3x3Plugin(handle, masked,
                             isDirBlur ? eTransform3x3ParamsTypeDirBlur : eTransform3x3ParamsTypeMotionBlur, gpuApis)
        , _translate(NULL)
        , _rotate(NULL)
        , _scale(NULL)
        , _scaleUniform(NULL)
        , _skewX(NULL)
        , _skewY(NULL)
        , _skewOrder(NULL)
        , _transformAmount(NULL)
        , _center(NULL)
        , _interactive(NULL)
        , _srcClipChanged(NULL)
    {
        setMaskClamp(maskClamp);
        setMixClamp(mixClamp);
        // NON-GENERIC
        if (isDirBlur) {
            _dirBlurAmount = fetchDoubleParam(kParamTransform3x3DirBlurAmount);
            _dirBlurCentered = fetchBooleanParam(kParamTransform3x3DirBlurCentered);
            _dirBlurFading = fetchDoubleParam(kParamTransform3x3DirBlurFading);
        }

        _translate = fetchDouble2DParam(kParamTransformTranslateOld);
        _rotate = fetchDoubleParam(kParamTransformRotateOld);
        _scale = fetchDouble2DParam(kParamTransformScaleOld);
        _scaleUniform = fetchBooleanParam(kParamTransformScaleUniformOld);
        _skewX = fetchDoubleParam(kParamTransformSkewXOld);
        _skewY = fetchDoubleParam(kParamTransformSkewYOld);
        _skewOrder = fetchChoiceParam(kParamTransformSkewOrderOld);
        if (!isDirBlur) {
            _transformAmount = fetchDoubleParam(kParamTransformAmount);
        }
        _center = fetchDouble2DParam(kParamTransformCenterOld);
        _centerChanged = fetchBooleanParam(kParamTransformCenterChanged);
        _interactive = fetchBooleanParam(kParamTransformInteractiveOld);
        assert(_translate && _rotate && _scale && _scaleUniform && _skewX && _skewY && _skewOrder && _center && _interactive);
        _srcClipChanged = fetchBooleanParam(kParamSrcClipChanged);
        assert(_srcClipChanged);
        // On Natron, hide the uniform parameter if it is false and not animated,
        // since uniform scaling is easy through Natron's GUI.
        // The parameter is kept for backward compatibility.
        // Fixes https://github.com/MrKepzie/Natron/issues/1204
        if ( getImageEffectHostDescription()->isNatron &&
             !_scaleUniform->getValue() &&
             ( _scaleUniform->getNumKeys() == 0) ) {
            _scaleUniform->setIsSecretAndDisabled(true);
        }
        // last, since setValue() may call changedParam(), which would set Center Changed: keep its value
        ofxsTransformDenormaliseDefaults(*this, /*oldParams=*/true, _centerChanged);
    }

private:
    virtual bool isIdentity(double time) OVERRIDE FINAL;
    virtual bool getInverseTransformCanonical(double time, int view, double amount, bool invert, Matrix3x3* invtransform) const OVERRIDE FINAL;

    void resetCenter(double time);

    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief called when a clip has just been changed in some way (a rewire maybe) */
    virtual void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL;

    // NON-GENERIC
    Double2DParam* _translate;
    DoubleParam* _rotate;
    Double2DParam* _scale;
    BooleanParam* _scaleUniform;
    DoubleParam* _skewX;
    DoubleParam* _skewY;
    ChoiceParam* _skewOrder;
    DoubleParam* _transformAmount;
    Double2DParam* _center;
    BooleanParam* _centerChanged;
    BooleanParam* _interactive;
    BooleanParam* _srcClipChanged; // set to true the first time the user connects src
};

// overridden is identity
bool
TransformPlugin::isIdentity(double time)
{
    // NON-GENERIC
    if (_paramsType != eTransform3x3ParamsTypeDirBlur) {
        double amount = _transformAmount->getValueAtTime(time);
        if (amount == 0.) {
            return true;
        }
    }

    OfxPointD scaleParam = { 1., 1. };

    if (_scale) {
        _scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
    }
    bool scaleUniform = false;
    if (_scaleUniform) {
        _scaleUniform->getValueAtTime(time, scaleUniform);
    }
    OfxPointD scale = { 1., 1. };
    ofxsTransformGetScale(scaleParam, scaleUniform, &scale);
    OfxPointD translate = { 0., 0. };
    if (_translate) {
        _translate->getValueAtTime(time, translate.x, translate.y);
    }
    double rotate = 0.;
    if (_rotate) {
        _rotate->getValueAtTime(time, rotate);
    }
    double skewX = 0.;
    if (_skewX) {
        _skewX->getValueAtTime(time, skewX);
    }
    double skewY = 0.;
    if (_skewY) {
        _skewY->getValueAtTime(time, skewY);
    }

    if ( (scale.x == 1.) && (scale.y == 1.) && (translate.x == 0.) && (translate.y == 0.) && (rotate == 0.) && (skewX == 0.) && (skewY == 0.) ) {
        return true;
    }

    return false;
}

bool
TransformPlugin::getInverseTransformCanonical(double time,
                                              int /*view*/,
                                              double amount,
                                              bool invert,
                                              Matrix3x3* invtransform) const
{
    // NON-GENERIC
    OfxPointD center = { 0., 0. };

    if (_center) {
        _center->getValueAtTime(time, center.x, center.y);
    }
    OfxPointD translate = { 0., 0. };
    if (_translate) {
        _translate->getValueAtTime(time, translate.x, translate.y);
    }
    OfxPointD scaleParam = { 1., 1. };
    if (_scale) {
        _scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
    }
    bool scaleUniform = false;
    if (_scaleUniform) {
        scaleUniform = _scaleUniform->getValueAtTime(time);
    }
    double rotate = 0.;
    if (_rotate) {
        rotate = _rotate->getValueAtTime(time);
    }
    double skewX = 0.;
    if (_skewX) {
        skewX = _skewX->getValueAtTime(time);
    }
    double skewY = 0.;
    if (_skewY) {
        skewY = _skewY->getValueAtTime(time);
    }
    int skewOrder = 0;
    if (_skewOrder) {
        skewOrder = _skewOrder->getValueAtTime(time);
    }
    if (_transformAmount) {
        amount *= _transformAmount->getValueAtTime(time);
    }

    OfxPointD scale = { 1., 1. };
    ofxsTransformGetScale(scaleParam, scaleUniform, &scale);

    if (amount != 1.) {
        translate.x *= amount;
        translate.y *= amount;
        if (scale.x <= 0. || amount <= 0.) {
            // linear interpolation
            scale.x = 1. + (scale.x - 1.) * amount;
        } else {
            // geometric interpolation
            scale.x = std::pow(scale.x, amount);
        }
        if (scale.y <= 0 || amount <= 0.) {
            // linear interpolation
            scale.y = 1. + (scale.y - 1.) * amount;
        } else {
            // geometric interpolation
            scale.y = std::pow(scale.y, amount);
        }
        rotate *= amount;
        skewX *= amount;
        skewY *= amount;
    }

    double rot = ofxsToRadians(rotate);
    if (!invert) {
        *invtransform = ofxsMatInverseTransformCanonical(translate.x, translate.y, scale.x, scale.y, skewX, skewY, (bool)skewOrder, rot, center.x, center.y);
    } else {
        *invtransform = ofxsMatTransformCanonical(translate.x, translate.y, scale.x, scale.y, skewX, skewY, (bool)skewOrder, rot, center.x, center.y);
    }

    return true;
} // TransformPlugin::getInverseTransformCanonical

void
TransformPlugin::resetCenter(double time)
{
    if (!_srcClip || !_srcClip->isConnected()) {
        return;
    }
    OfxRectD rod = _srcClip->getRegionOfDefinition(time);
    if ( (rod.x1 <= kOfxFlagInfiniteMin) || (kOfxFlagInfiniteMax <= rod.x2) ||
         ( rod.y1 <= kOfxFlagInfiniteMin) || ( kOfxFlagInfiniteMax <= rod.y2) ) {
        return;
    }
    if ( Coords::rectIsEmpty(rod) ) {
        // default to project window
        OfxPointD offset = getProjectOffset();
        OfxPointD size = getProjectSize();
        rod.x1 = offset.x;
        rod.x2 = offset.x + size.x;
        rod.y1 = offset.y;
        rod.y2 = offset.y + size.y;
    }
    double currentRotation = 0.;
    if (_rotate) {
        _rotate->getValueAtTime(time, currentRotation);
    }
    double rot = ofxsToRadians(currentRotation);
    double skewX = 0.;
    double skewY = 0.;
    int skewOrder = 0;
    if (_skewX) {
        _skewX->getValueAtTime(time, skewX);
    }
    if (_skewY) {
        _skewY->getValueAtTime(time, skewY);
    }
    if (_skewOrder) {
        _skewOrder->getValueAtTime(time, skewOrder);
    }

    OfxPointD scaleParam = { 1., 1. };
    if (_scale) {
        _scale->getValueAtTime(time, scaleParam.x, scaleParam.y);
    }
    bool scaleUniform = true;
    if (_scaleUniform) {
        _scaleUniform->getValueAtTime(time, scaleUniform);
    }

    OfxPointD scale = { 1., 1. };
    ofxsTransformGetScale(scaleParam, scaleUniform, &scale);

    OfxPointD translate = {0., 0. };
    if (_translate) {
        _translate->getValueAtTime(time, translate.x, translate.y);
    }
    OfxPointD center = {0., 0. };
    if (_center) {
        _center->getValueAtTime(time, center.x, center.y);
    }

    Matrix3x3 Rinv = ( ofxsMatRotation(-rot) *
                       ofxsMatSkewXY(skewX, skewY, skewOrder) *
                       ofxsMatScale(scale.x, scale.y) );
    OfxPointD newCenter;
    newCenter.x = (rod.x1 + rod.x2) / 2;
    newCenter.y = (rod.y1 + rod.y2) / 2;
    if (newCenter.x != center.x || newCenter.y != center.y) {
        bool editBlockNecessary = false;
        OfxPointD newTranslate = {0., 0.};
        if (_translate) {
            double dxrot = newCenter.x - center.x;
            double dyrot = newCenter.y - center.y;
            Point3D dRot;
            dRot.x = dxrot;
            dRot.y = dyrot;
            dRot.z = 1;
            dRot = Rinv * dRot;
            if (dRot.z != 0) {
                dRot.x /= dRot.z;
                dRot.y /= dRot.z;
            }
            double dx = dRot.x;
            double dy = dRot.y;
            newTranslate.x = translate.x + dx - dxrot;
            newTranslate.y = translate.y + dy - dyrot;
            if (newTranslate.x != translate.x || newTranslate.y != translate.y) {
                editBlockNecessary = true;
            }
        }
        EditBlock eb(*this, "resetCenter", editBlockNecessary);
        if (_center) {
            _center->setValue(newCenter.x, newCenter.y);
        }
        if (_translate) {
            _translate->setValue(newTranslate.x, newTranslate.y);
        }
    }
} // TransformPlugin::resetCenter

void
TransformPlugin::changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName)
{
    if (paramName == kParamTransformResetCenterOld) {
        resetCenter(args.time);
        // Only set if necessary
        if (_centerChanged->getValue()) {
            _centerChanged->setValue(false);
        }
    } else if ( (paramName == kParamTransformTranslateOld) ||
                ( paramName == kParamTransformRotateOld) ||
                ( paramName == kParamTransformScaleOld) ||
                ( paramName == kParamTransformScaleUniformOld) ||
                ( paramName == kParamTransformSkewXOld) ||
                ( paramName == kParamTransformSkewYOld) ||
                ( paramName == kParamTransformSkewOrderOld) ||
                ( paramName == kParamTransformCenterOld) ) {
        if ( (paramName == kParamTransformCenterOld) &&
             ( (args.reason == eChangeUserEdit) || (args.reason == eChangePluginEdit) ) ) {
            // Only set if necessary
            if (!_centerChanged->getValue()) {
                _centerChanged->setValue(true);
            }
        }
        changedTransform(args);
    } else if ( (paramName == kParamPremult) && (args.reason == eChangeUserEdit) ) {
        // Only set if necessary
        if (!_srcClipChanged->getValue()) {
            _srcClipChanged->setValue(true);
        }
    } else {
        Transform3x3Plugin::changedParam(args, paramName);
    }
}

void
TransformPlugin::changedClip(const InstanceChangedArgs &args,
                             const std::string &clipName)
{
    Transform3x3Plugin::changedClip(args, clipName); // the GPU decision reads the output clip
    if ( (clipName == kOfxImageEffectSimpleSourceClipName) &&
         _srcClip && _srcClip->isConnected() &&
         !_centerChanged->getValue() &&
         ( args.reason == eChangeUserEdit) ) {
        resetCenter(args.time);
    }
}

mDeclarePluginFactoryVersioned(TransformPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});
static
void
TransformPluginDescribeInContext(ImageEffectDescriptor &desc,
                                 ContextEnum /*context*/,
                                 PageParamDescriptor *page)
{
    // NON-GENERIC PARAMETERS
    //
    ofxsTransformDescribeParams(desc, page, NULL, /*isOpen=*/ true, /*oldParams=*/ true, /*hasAmount=*/ true, /*noTranslate=*/ false);
}

// The filtering options of Transform and TransformMasked: in version 2, Downscale Filtering Exact by default, Extend
// Edges (issues #270, #534), and Clamp as the reference host's, with Deringing (#571); version 1 keeps the defaults
// and the Clamp of Natron 2.5.0
static
Transform3x3DescribeOptions
TransformPluginDescribeOptions(unsigned int majorVersion,
                               bool maskFringe)
{
    Transform3x3DescribeOptions options;
    options.filtering = eTransform3x3FilteringSincPrefilter;
    options.downscaleDefault = (majorVersion >= 2) ? eFilterDownscaleExact : eFilterDownscaleSupersampling;
    options.maskFringe = maskFringe;
    options.extendEdges = majorVersion >= 2;
    options.filterClamp = ofxsFilterClampFromMajor(majorVersion, kPluginVersionMajorClamp);
    // the masked plug-in's Mix (none without a mask): its hard range follows the instance's mixClamp (0 and up with
    // eMixClampWeight, where a Mix above 1 multiplies the mask; else 0..1)
    options.mixClamp = ofxsMixClampFromMajor(majorVersion, kPluginVersionMajorClamp);

    return options;
}

template<unsigned int majorVersion>
void
TransformPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);

    Transform3x3Describe(desc, false);
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    // the current major renders on the GPU, unless the parameters need the CPU
    ofxsGPUDescribe( desc, transformGPUApis(majorVersion) );

    ofxsSetOverlayInteractDescriptorV2(desc, new TransformOverlayDescriptorOldParamsV2);
}

template<unsigned int majorVersion>
void
TransformPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                        ContextEnum context)
{
    // make some pages and to things in
    PageParamDescriptor *page = Transform3x3DescribeInContextBegin(desc, context, false);

    TransformPluginDescribeInContext(desc, context, page);

    Transform3x3DescribeInContextEnd(desc, context, page, false, Transform3x3Plugin::eTransform3x3ParamsTypeMotionBlur, TransformPluginDescribeOptions(majorVersion, /*maskFringe=*/ false));

    ofxsPremultDescribeParamChanged(desc, kParamSrcClipChanged, page);
}

template<unsigned int majorVersion>
ImageEffect*
TransformPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                     ContextEnum /*context*/)
{
    return new TransformPlugin(handle, false, false, transformGPUApis(majorVersion));
}

mDeclarePluginFactoryVersioned(TransformMaskedPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});
template<unsigned int majorVersion>
void
TransformMaskedPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginMaskedName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginMaskedDescription);

    Transform3x3Describe(desc, true);
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }
    // the current major renders on the GPU, unless the parameters need the CPU
    ofxsGPUDescribe( desc, transformGPUApis(majorVersion) );

    ofxsSetOverlayInteractDescriptorV2(desc, new TransformOverlayDescriptorOldParamsV2);
}

template<unsigned int majorVersion>
void
TransformMaskedPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                              ContextEnum context)
{
    // make some pages and to things in
    PageParamDescriptor *page = Transform3x3DescribeInContextBegin(desc, context, true);

    // the channels to transform (the others are the source's)
    ofxsProcessDescribeParams(desc, page);

    TransformPluginDescribeInContext(desc, context, page);

    Transform3x3DescribeInContextEnd(desc, context, page, true, Transform3x3Plugin::eTransform3x3ParamsTypeMotionBlur, TransformPluginDescribeOptions(majorVersion, /*maskFringe=*/ true));

    ofxsPremultDescribeParamChanged(desc, kParamSrcClipChanged, page);
}

template<unsigned int majorVersion>
ImageEffect*
TransformMaskedPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                           ContextEnum /*context*/)
{
    // version 2 weights the transformed image by the mask times Mix, clamped to [0, 1], at every Mix (#573); version 1
    // keeps the weights of Natron 2.5.0 (the raw mask times Mix, Mix clamped to [0, 1])
    return new TransformPlugin(handle, true, false, transformGPUApis(majorVersion),
                               ofxsMaskClampFromMajor(majorVersion, kPluginVersionMajorClamp),
                               ofxsMixClampFromMajor(majorVersion, kPluginVersionMajorClamp));
}

mDeclarePluginFactory(DirBlurPluginFactory, {ofxsThreadSuiteCheck();}, {});
void
DirBlurPluginFactory::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginDirBlurName);
    desc.setPluginGrouping(kPluginDirBlurGrouping);
    desc.setPluginDescription(kPluginDirBlurDescription);

    Transform3x3Describe(desc, true);
    // DirBlur 2 (DirBlur/DirBlur.cpp) replaces it; this major stays for the saved projects
    desc.setIsObsolete(true);

    ofxsSetOverlayInteractDescriptorV2(desc, new TransformOverlayDescriptorOldParamsV2);
}

void
DirBlurPluginFactory::describeInContext(ImageEffectDescriptor &desc,
                                        ContextEnum context)
{
    // make some pages and to things in
    PageParamDescriptor *page = Transform3x3DescribeInContextBegin(desc, context, true);

    TransformPluginDescribeInContext(desc, context, page);

    Transform3x3DescribeOptions options;
    options.filtering = eTransform3x3FilteringSincPrefilter;
    options.downscaleDefault = eFilterDownscaleSupersampling; // DirBlur 1.0 is released (issue #270)
    options.maskFringe = true;
    Transform3x3DescribeInContextEnd(desc, context, page, true, Transform3x3Plugin::eTransform3x3ParamsTypeDirBlur, options);

    ofxsPremultDescribeParamChanged(desc, kParamSrcClipChanged, page);
}

ImageEffect*
DirBlurPluginFactory::createInstance(OfxImageEffectHandle handle,
                                     ContextEnum /*context*/)
{
    return new TransformPlugin(handle, true, true, GPUApiSet()); // declares no GPU API (describe)
}

// Each major version needs its own factory class: FactoryMainEntryHelper stores
// the plugin UID in a static shared by all objects of the same class.
static TransformPluginFactory<kPluginVersionMajor> p1(kPluginIdentifier, kPluginVersionMinor);
static TransformMaskedPluginFactory<kPluginVersionMajor> p2(kPluginMaskedIdentifier, kPluginVersionMinor);
static TransformPluginFactory<1> p1v1(kPluginIdentifier, kPluginVersionMinorV1);
static TransformMaskedPluginFactory<1> p2v1(kPluginMaskedIdentifier, kPluginVersionMinorV1);
static DirBlurPluginFactory p3(kPluginDirBlurIdentifier, kPluginDirBlurVersionMajor, kPluginDirBlurVersionMinor);
mRegisterPluginFactoryInstance(p1)
mRegisterPluginFactoryInstance(p2)
mRegisterPluginFactoryInstance(p1v1)
mRegisterPluginFactoryInstance(p2v1)
mRegisterPluginFactoryInstance(p3)

OFXS_NAMESPACE_ANONYMOUS_EXIT
