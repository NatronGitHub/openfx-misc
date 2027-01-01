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
 * OFX Distortion plugins.
 */

/* TODO:
 - optionally expand/contract RoD in LensDistortion,
    see PFBarrelCommon::calculateOutputRect (sample 10 points on each side of image rect)
 */
/*
   Although the indications from nuke/fnOfxExtensions.h were followed, and the
   kFnOfxImageEffectActionGetTransform action was implemented in the Support
   library, that action is never called by the Nuke host, so it cannot be tested.
   The code is left here for reference or for further extension.

   There is also an open question about how the last plugin in a transform chain
   may get the concatenated transform from upstream, the untransformed source image,
   concatenate its own transform and apply the resulting transform in its render
   action. Should the host be doing this instead?
 */
// This node concatenates transforms upstream.

#include <cmath>
#include <cfloat> // DBL_MAX
#include <cstdlib> // atoi
#include <cstdio> // fopen
#include <iostream>
#include <sstream>
#include <set>
#include <map>
#include <array>
#include <cstdint>
#include <mutex>
#include <vector>
#include <algorithm>
#include <limits>
#include <memory>
#include <optional>

#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#endif
#include <OpenGL/gl.h>
#else
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <GL/gl.h>
#endif

#include "ofxsImageEffect.h"
#include "ofxsProcessing.H"
#include "ofxsCoords.h"
#include "ofxsParamHelpers.h"
#include "ofxsMaskMix.h"
#include "ofxsRGBAProcessing.h"
#include "ofxsFilter.h"
#include "ofxsMatrix2D.h"
#include "ofxsCopier.h"
#include "ofxsMacros.h"
#include "ofxsMultiPlane.h"
#include "ofxsGenerator.h"
#include "ofxsFormatResolution.h"
#include "ofxsTime.h"

#include "DistortionModel.h"
#include "LensAnalysis.h"
#include "GridWarpRender.h"

using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginIDistortName "IDistortOFX"
#define kPluginIDistortGrouping "Transform"
#define kPluginIDistortDescription \
    "Distort an image, based on a displacement map.\n" \
    "The U and V channels give the offset in pixels in the destination image to the pixel where the color is taken. " \
    "For example, if at pixel (45,12) the UV value is (-1.5,3.2), then the color at this pixel is taken from (43.5,15.2) in the source image. " \
    "The U offset is in square pixels: it is divided by the pixel aspect ratio to give a number of pixels along x. " \
    "An optional Blur Channel adds blur. The Alpha Channel from UV is only used when the UV values are premultiplied (Premultiplied). " \
    "This plugin concatenates transforms upstream, so that if the nodes upstream output a 3x3 transform " \
    "(e.g. Transform, CornerPin, Dot, NoOp, Switch), the original image is sampled only once.\n" \
    "In version 3, the Impulse filter takes the pixel that contains the sample position, and the Box " \
    "filter averages the area that the output pixel covers in the source (with a blur, the blurred area).\n" \
    "Version 2 (obsolete, kept for old projects) multiplies the output by the Alpha Channel from UV, and takes U in pixels along x."

#define kPluginIDistortIdentifier "net.sf.openfx.IDistort"

#define kPluginSTMapName "STMapOFX"
#define kPluginSTMapGrouping "Transform"
#define kPluginSTMapDescription \
    "Move pixels around an image, based on a UVmap.\n" \
    "The U and V channels give, for each pixel in the destination image, the normalized position of the pixel where the color is taken. " \
    "U = V = 0 maps to the input's bottom-left corner, and U = V = 1 to its top-right one. " \
    "To make an identity UV map, use LensDistortion with Output Mode set to STMap: it gives the map over the format of the image " \
    "connected to its Source, or over the project format if Source is not connected. SeExprSimple (one of the openfx-io plug-ins) " \
    "with no input connected and the R, G, B and A expressions u, v, 0 and 1 also gives it over the project format. The map " \
    "samples the pixel centres, and STMap through it gives back a Source that has the format of the map; a Source of another " \
    "size comes out resampled to that format. " \
    "An optional Blur Channel adds blur. The Alpha Channel from UV is only used when the UV values are premultiplied (Premultiplied). " \
    "This plugin concatenates transforms upstream, so that if the nodes upstream output a 3x3 transform " \
    "(e.g. Transform, CornerPin, Dot, NoOp, Switch), the original image is sampled only once.\n" \
    "In version 3, the Impulse filter takes the pixel that contains the sample position, and the Box " \
    "filter averages the area that the output pixel covers in the source (with a blur, the blurred area).\n" \
    "Version 2 (obsolete, kept for old projects) multiplies the output by the Alpha Channel from UV, and has Black Outside on by default (version 3 repeats the edge pixels outside the source by default)."

#define kPluginSTMapIdentifier "net.sf.openfx.STMap"

#define kPluginLensDistortionName "LensDistortionOFX"
#define kPluginLensDistortionGrouping "Transform"
#define kPluginLensDistortionDescription \
    "Add or remove lens distortion, or produce an STMap that can be used to apply that transform.\n" \
    "The region of definition of the transformed image is computed from the region of definition of the Source input. If the input is defined outside of the project format, this may result in a very large region. A Crop effect may be inserted before LensDistortion to avoid this. If the input region of definition is inside the format, the Crop To Format parameter may be used to avoid expanding it.\n" \
    "LensDistortion can directly apply distortion/undistortion, but if the distortion parameters are not animated, the most efficient way to use LensDistortion and avoid repeated distortion function calculations is the following:\n" \
    "- If the footage size is not the same as the project size, insert a FrameHold plugin between the footage to distort or undistort and the Source input of LensDistortion. This connection is only used to get the size of the input footage.\n" \
    "- Set Output Mode to \"STMap\" in LensDistortion.\n" \
    "- feed the LensDistortion output into the UV input of STMap, and feed the footage into the Source input of STMap.\n" \
    "\n" \
    "With extreme parameters (beyond a fold of the model), the model has no inverse at some output pixels: no source position maps to them, and LensDistortion gives transparent black there (versions 2 to 4 give the last estimate of the inverse).\n" \
    "This plugin concatenates transforms upstream."

// version 5
#define kPluginLensDistortionDescriptionAnalysis \
    "\n\n" \
    "The Analysis page finds the distortion of a lens from straight things in the image. Choose the Add Line tool, click three points or more along each of several things that are straight in the scene, such as the edges of a building, near the edges of the image too, and press Solve: it finds the coefficients of the chosen Model, such as K1, K2 and Center. The lines are drawn on the original image, or on the corrected one when Direction is Undistort. Find Lines finds such lines by itself on a shot with long straight edges, and Detect makes them from a filmed chart. Snap to Edge moves the points of drawn lines to the nearest edge."

#define kPluginLensDistortionIdentifier "net.sf.openfx.LensDistortion"

/* LensDistortion TODO:
   - cache the STmap for a set of input parameter and input image size
   - compute the inverse map and undistort
   - implement other distortion models (PFBarrel, OpenCV)
 */

// History:
// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 2.1: no NaN or infinite output: a source transform that sends a pixel to infinity gives
//              transparent black (it used to sample at an infinite position), NaN audit;
//              a transform matrix whose inverse overflows (huge entries, e.g. a concatenated source transform) is reported as not invertible (SupportExt #229);
//              (#583, also in IDistort and STMap 3.0, LensDistortion 5.0 and 2.1 to 4.1) with Box, a NaN or infinite
//              UV or blur renders as with the other filters (black, or the edge pixel without Black Outside): its
//              footprint integral read outside the source (NaN), or got an infinite box (blur)
// SupportExt#179, in the current minor versions (not released yet, so no further bump): with the Box
//              filter, the thin band just outside the source image is black (Black Outside) or the
//              edge colour, not about 4x the edge value (garbage).
// (#236, in the current minor version, not released yet) on hosts that ignore normalised defaults
//              (e.g. DaVinci Resolve), the default rectangle is the project's, not (1,1) pixels
// (#303, in version 2.1, not released yet) the Blur Channel and Blur Scale parameters (no blur by default:
//              the blur, in pixels along x, is added to the sampled footprint); with a transform concatenated
//              from upstream (e.g. Transform, CornerPin), the filter footprint is the one of the UV map composed
//              with the inverse transform (it was the transform's alone, so the UV map's own minification was
//              ignored); the UV RoI is one pixel larger than the render window (the UV derivatives read the
//              neighbouring pixels), so that tiles match the full render
// version 3.0 (#303): the output is no longer multiplied by the Alpha Channel from UV (it is only used by
//              Unpremult UV); IDistort's U displacement is in square pixels, divided by the pixel aspect
//              ratio to give x pixels (it was in x pixels); the blur is in square pixels, and a separable
//              kernel (the filter's kernel, stretched to the footprint plus the blur) instead of an addition
//              to the footprint, except with the Box filter, which still adds the blur to its footprint, and
//              takes the area mean (a summed-area table), with edge repeat when Black Outside is off. Version
//              2.1 (obsolete) keeps the version-2 behaviour, so old projects render as before without an
//              upstream transform.
//              (#352, in version 3.0, not released yet) the UV derivatives are central differences,
//              one-sided on the first and last columns and rows (the reference's are forward differences,
//              half a pixel off, with a derivative of 0 on the last column and row and a du/dY of 0 on the
//              first row: not copied), and the separable blur's kernel width along x is
//              the length of (|dx/dX| + blur, dx/dY), at least 1 pixel (it was
//              max(1, |dx/dX| + |dx/dY|) + blur), likewise along y (the reference gives the longer row its
//              length and the other axis the footprint's area divided by it, widths that swap where the rows
//              have the same length: not copied), and the kernel is evaluated at that exact
//              width (the reference rounds its scale, 1/width, to a multiple of 1/64 for widths up to 64/3
//              pixels, so its blur width jumps by up to a third; wider, its renders match kernels 32 and 64 pixels
//              wide, none between, #581: not copied).
//              (#302, in version 3.0, not released yet) without a blur, where the UV map minifies (its
//              footprint is wider than one pixel), the filter's kernel is stretched over the footprint (the
//              separable kernel above with no blur; Box: the area mean), instead of supersampling, which
//              aliased more on fine detail. Elsewhere, and with Impulse, the filter's ordinary interpolation.
//              (#475, in versions 3.0 and 5.0 and the obsolete 2.1 and 4.1, not released yet) a Filter value
//              outside the filter list (a corrupt project, a buggy host) fails the render with the error
//              "Unknown filter" (it left the output unwritten, supportext#306)
//              (#467, in version 3.0, not released yet) Impulse, with or without a blur, takes the pixel that
//              contains the position plus a tie-break for float UV maps aimed at pixel edges (1e-4 pixel, or
//              the position times FLT_EPSILON)
//              (the tests/nuke reference takes the pixel at the position plus 0.01 pixel, which shifts the
//              image visibly near pixel edges: not copied). Box stays the mean over
//              the footprint (the reference renders Box as Cubic without a blur), and the sample positions and
//              the kernel arguments stay exact (the reference rounds them to 1/64 steps, up to about 0.0014 on
//              ramps), as is the kernel width: neither is copied.
//              (#271, in version 3.0 and the obsolete 2.1, not released yet) Unpremult UV is labelled
//              Premultiplied and comes after the mask params, as the reference's premultiplied knob; the
//              shared (Un)premult checkbox, which did nothing, is secret. Rendered pixels are unchanged.
//              (in version 3.0, not released yet) STMap: Black Outside is off by default (on in the obsolete
//              2.1): the edge pixels repeat outside the source, as in the tests/nuke reference renders, also
//              at a U or V of exactly 0 or 1 (black outside took half or a quarter of the edge pixel there).
//              (in version 3.0, not released yet) with Premultiplied, a neighbouring UV pixel whose alpha is 0
//              has no UV: the UV derivative is one-sided there, from the other neighbour, or 0 if neither has
//              a UV (its UV of 0 gave a footprint as large as the UV value, a blurred edge of an object over a
//              transparent background). Version 2.1 is unchanged.
// LensDistortion 5.0, IDistort and STMap 3.0: an Output Mode, Direction, Extent or U/V Wrap Mode value that is not
//              an option (a corrupt project) fails the render with an error (#506)
// (#539, in every version, no bump) on a host that folds the edge handling of transforms (Natron#2518), the Black
//              Outside or Extend Edges of the transforms concatenated from upstream replaces Black Outside (Extend
//              Edges: the edge pixels repeat, as with Black Outside off); there, the RoD of LensDistortion always
//              has the 1-pixel margin of Black Outside, which the folded value fills. Other hosts render as before.
// (SupportExt#387, in IDistort and STMap 3.0 and 2.1, LensDistortion 5.0 and 4.1, 3.1 and 2.1, not released yet) with
//              Black Outside, where the map scales the image down, the supersampling keeps the samples just
//              outside the source edge, so the edges are antialiased instead of losing their outer half.
// (#603, in IDistort and STMap 3.0 and 2.1, not released yet) with the multiplane suites, a UV channel of a layer
//              other than the color layer is read (it was the constant 1, or 0 for Blur: the layer was fetched
//              by its name, not its OFX plane string).
// (SupportExt#465, in IDistort and STMap 3.0 and 2.1, not released yet) with the multiplane suites, a UV channel set
//              to the R channel (Color.R) of an Alpha-only UV input reads its alpha in version 2, as in Natron 2.5.0,
//              so that its projects render as before, and 0 in version 3, since the input has no red; G and B are 0
//              and A is the alpha in both. LensDistortion has no UV input and is unchanged.
// IDistort and STMap 3.1, LensDistortion 5.1 (the current majors are not released yet, so this is fixed in place; the
//              obsolete versions are unchanged): Clamp sets the negative output values to 0 (before the mask and
//              Mix; not the U and V of LensDistortion's STMap output mode) and keeps the values above 0, the
//              overshoot of the sharp filters above 1 included, as in Transform 2, and the Deringing checkbox (after
//              Clamp, off by default) limits that ringing to the range of the nearby source values
//              (ofxsFilterClampFromMajor, #571). With Clamp, a zero distortion of LensDistortion is no identity: its
//              source passes through, whatever the filter, with its negative values set to 0 (Mix 0, no channel and
//              a mask outside the window still are identities). The obsolete versions keep the Clamp of Natron
//              2.5.0, to the range of the nearby source values, and have no Deringing.
// IDistort and STMap 3.1, LensDistortion 5.1 (fixed in place, #557): the weight of the mask (after Invert Mask) times
//              Mix is clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer extrapolates the
//              distortion. The obsolete versions render as before.
// IDistort and STMap 3.1, 2.1 (not released yet, so this is fixed in place): a blur is at most twice the source's size,
//              so that the blurred kernel reaches the same cap as a minified footprint (twice the size plus one pixel);
//              it was at most the source's size, so a larger blur rendered as that size (#581).
#define kPluginVersionMajor 3 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionMinorV2 1 // the minor version of the obsolete version 2 (IDistort and STMap)
// the first IDistort and STMap version with the new Clamp and Deringing (FilterClampEnum::eFilterClampNegative)
constexpr int kPluginVersionMajorClamp = 3;
// the first IDistort and STMap version with the version-3 behaviour (UVBehaviourEnum)
constexpr int kPluginVersionUVSquarePixels = 3;
// the first IDistort and STMap version where Color.R of an Alpha-only UV input is 0 (version 2: its alpha,
// SupportExt#465)
constexpr int kPluginVersionAlphaOnlyRedIs0 = 3;

// version 1.0: initial version
// version 2.0: use kNatronOfxParamProcess* parameters
// version 3.0: use format instead of rod as the default for distortion domain
// version 4.0: add the CropToFormat parameter
// version 4.1 (and 2.1, 3.1): no NaN or infinite output (NaN audit): degenerate model parameters (a zero
//              squeeze, filmback, pixel aspect, fov or format size, PanoTools/Nuke radial factors that vanish,
//              3DE Standard cylindric bending b <= -1, 3DE Fisheye focal length 0) are clamped away from
//              the singularity, see DistortionModel.cpp; the u and v of the STMap output mode are 0 for a
//              format less than one pixel wide or high (they were 0/0); a format PAR of 0 is taken as 1;
//              plus the IDistort/STMap 2.1 fix; the RoD (3.1, 4.1) and the RoI (2.1, 3.1, 4.1), the bounding box
//              of distorted sample points that can be 1e12 pixels away or more for strong or degenerate
//              parameters (e.g. Nuke k1=-1), are clamped to the infinite region (kOfxFlagInfiniteMin/Max);
//              the RoD (3.1, 4.1) no longer uses the sample points where the numerical inverse (Newton)
//              did not converge, which could be 1e12 pixels away even for ordinary parameters (e.g. Nuke
//              k1=0.1 k2=0.02); convergence is checked with a more robust solver (the render's is unchanged);
//              if a sample point does not converge, the RoD contains the format and the source RoD (a mirrored
//              copy of the source may be visible there), and the image boundary found by casting rays with
//              the closed-form map, up to the source RoD or a fold of the model (#189). Rendered pixels are
//              unchanged; the RoD samples each source edge about every 32 pixels (10 to 60 intervals, it was
//              10, and the old samples are kept), so that the RoD may be slightly larger where every sample
//              converges;
//              2.1, 3.1 and 4.1: 3DE Anamorphic 4 with zero coefficients is a pass-through for Squeeze 1 (it was for Squeeze 0) (issue #326)
//              2.1, 3.1 and 4.1: a degenerate model that maps the image to a line (e.g. a 3DE Anamorphic 4
//              Squeeze-X of 0) no longer aborts debug builds in the RoI and RoD actions (issue #336); the
//              release builds and the rendered pixels are unchanged
//              2.1, 3.1 and 4.1, and 5.0: a Model value that is not an option (a corrupt project) fails the render
//              with an error, instead of dereferencing a NULL model (#499)
// version 5.0 (#302): Direction defaults to Undistort, as in the tests/nuke reference (version 4.1, obsolete,
//              keeps Distort). The Nuke model matches the tests/nuke reference (its K1 and K2 are the
//              reference's first and second radial denominator coefficients); new Twist and Scale
//              parameters of the Nuke model (anamorphic lens), with defaults that keep the output.
//              Undistort is transparent black where the model has no inverse (its solver does not converge,
//              or finds a root on a mirrored or rotated branch of the model, #600), and so is Distort with
//              PanoTools, whose undistort is solved (#600). Where the model (or an upstream transform)
//              minifies, the source footprint of the output pixel comes from the model, and the filter's
//              kernel is stretched over it (a separable kernel, as in IDistort and STMap 3 without a blur;
//              Box: the mean over the footprint; Impulse: still a point sample).
//              (#271, in versions 5.0 and the obsolete 2.1, 3.1 and 4.1, not released yet) the (Un)premult
//              checkbox, which did nothing, is secret (no minor bump: rendered pixels are unchanged).
//              Squeeze, Twist and Scale range over 0.1..10, -180..180 and 0.1..100, as in the tests/nuke
//              reference (a value set outside them, by a script, renders as it is, as in the reference; version
//              4.1 keeps an unbounded Squeeze).
//              A Lens parameter of the Nuke model, Spherical by default, before Squeeze: with Spherical,
//              Squeeze, Twist, Scale and Asymmetric have no effect (as in the tests/nuke reference; version 4.1
//              has no Lens, and applies them).
// versions 2.1, 3.1, 4.1 and 5.0: in the general context, the time domain is the frame range of the connected Source
//              (optional there; the Mask never counts), the spec's rule applied to the connected non-mask inputs; a
//              host that follows the OFX spec made it infinite; with no Source connected, the host decides
//              (Natron#3010)
//              (#881, version 5.1, not released yet) an Analysis page: the user draws lines in the viewer over things that are
//              straight in the scene, or Detect and Find Lines find them in the Source, and Solve finds the coefficients
//              of the chosen model from them (LensAnalysis.h). The renders are unchanged: they read the coefficients
// versions 5.1, 4.1, 3.1 and 2.1 (not released yet, so this is fixed in place; 4.0 and before had the bug): PFBarrel and
//              the 3DE models place their center relative to the bottom left corner of Format, as the other models
//              and as their definitions. They took (0, 0) for that corner, so a format that starts elsewhere (e.g.
//              the area of the plate in a render with overscan, given with Size) got another distortion. A format that
//              starts at (0, 0) renders as before.
#define kPluginVersionLensDistortionMajor 5 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionLensDistortionMinor 1 // Increment this when you have fixed a bug or made it faster.
#define kPluginVersionLensDistortionMinorV4 1 // the minor version of the obsolete versions 2, 3 and 4
// LensDistortion 5: Direction defaults to Undistort, the output is transparent black where the model has no
// inverse, and the filter is stretched where the model minifies (LensBehaviour::eV5)
constexpr int kPluginVersionLensDistortion5 = 5;
// the first LensDistortion version with the new Clamp and Deringing (FilterClampEnum::eFilterClampNegative)
constexpr int kPluginVersionLensDistortionMajorClamp = 5;
// the first IDistort and STMap version, and the first LensDistortion version, whose mask weight (mask x Mix) is
// clamped to [0, 1] (#557)
constexpr unsigned kVersionMaskClamp = 3;
constexpr unsigned kVersionLensDistortionMaskClamp = 5;

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe


enum DistortionPluginEnum
{
    eDistortionPluginSTMap,
    eDistortionPluginIDistort,
    eDistortionPluginLensDistortion,
    eDistortionPluginGridWarp, // GridWarp.cpp, through gridWarpRender(): its own plug-in, which shares the sampler
};

// kOfxImageEffectPropSupportsMultipleClipPARs. STMap sets the output PAR to that of UV (whose pixel grid
// is the output's) and reads Source in its own pixels (U and V are normalized), so Source may have
// another PAR. IDistort reads Source and UV at the output pixels, and LensDistortion maps the output
// pixels to Source pixels: both need a single PAR.
constexpr bool
pluginSupportsMultipleClipPARs(DistortionPluginEnum plugin)
{
    return plugin == eDistortionPluginSTMap;
}

#ifdef OFX_EXTENSIONS_NATRON
#define kParamProcessR kNatronOfxParamProcessR
#define kParamProcessRLabel kNatronOfxParamProcessRLabel, kNatronOfxParamProcessRHint
#define kParamProcessG kNatronOfxParamProcessG
#define kParamProcessGLabel kNatronOfxParamProcessGLabel, kNatronOfxParamProcessGHint
#define kParamProcessB kNatronOfxParamProcessB
#define kParamProcessBLabel kNatronOfxParamProcessBLabel, kNatronOfxParamProcessBHint
#define kParamProcessA kNatronOfxParamProcessA
#define kParamProcessALabel kNatronOfxParamProcessALabel, kNatronOfxParamProcessAHint
#else
#define kParamProcessR      "processR"
#define kParamProcessRLabel "R", "Process red channel."
#define kParamProcessG      "processG"
#define kParamProcessGLabel "G", "Process green channel."
#define kParamProcessB      "processB"
#define kParamProcessBLabel "B", "Process blue channel."
#define kParamProcessA      "processA"
#define kParamProcessALabel "A", "Process alpha channel."
#endif

#define kParamChannelU "channelU"
#define kParamChannelULabel "U Channel", "Input U channel from UV."

#define kParamChannelUChoice kParamChannelU "Choice"

#define kParamChannelV "channelV"
#define kParamChannelVLabel "V Channel", "Input V channel from UV."

#define kParamChannelVChoice kParamChannelV "Choice"

#define kParamChannelA "channelA"
#define kParamChannelALabel "Alpha Channel", "Input Alpha channel from UV. If \"Premultiplied\" is checked, the UV (and blur) values are divided by alpha, and the output is transparent black where alpha is 0. Version 2 (obsolete) also multiplies the output by this value."

#define kParamChannelAChoice kParamChannelA "Choice"

#define kParamChannelUnpremultUV "unpremultUV"
// the param name is kept for saved projects; its label and place are those of the premultiplied
// control of the same-named reference nodes (after the mask params, before the filter)
#define kParamChannelUnpremultUVLabel "Premultiplied", "Check it when the UV and Blur Channel values come multiplied by the Alpha Channel from UV (e.g. a renderer's UV pass): this plug-in then divides them by that alpha before use (where it is not zero), and the output is transparent black where it is zero. UV values that look small where the alpha is small are a sign of premultiplied UV."

#define kParamChannelBlur "channelBlur"
#define kParamChannelBlurLabel "Blur Channel", "Input blur channel from UV. Its values, multiplied by Blur Scale, enlarge the area of the source image sampled for each output pixel, which blurs or diffuses the distorted image. They are in square pixels (as tall as a pixel). The filter's kernel is stretched to that size (the Box filter averages that area, and the Impulse filter does not blur). If \"Premultiplied\" is checked, they are divided by alpha, like UV. Where their product with Blur Scale is negative or zero, there is no blur, and a product larger than twice the source image's size is taken as twice its size. A channel that the UV input does not have (e.g. A of an RGB input) is 0. 0 (the default): no blur. Version 2 (obsolete) takes them in pixels along x and adds them to the sampled area, which the filters other than Box supersample by steps (3x3, 9x9... samples)."

#define kParamBlurScale "blurScale"
#define kParamBlurScaleLabel "Blur Scale", "The values of the Blur Channel are multiplied by this. Where the product is positive, it is the blur size in pixels; where it is negative or zero, the pixel is not blurred (so a negative Blur Scale blurs the pixels whose Blur Channel is negative)."

#define kClipUV "UV"

#ifdef OFX_EXTENSIONS_NATRON
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentXY || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#else
#define OFX_COMPONENTS_OK(c) ((c)== ePixelComponentAlpha || (c) == ePixelComponentRGB || (c) == ePixelComponentRGBA)
#endif


enum InputChannelEnum
{
    eInputChannelR = 0,
    eInputChannelG,
    eInputChannelB,
    eInputChannelA,
    eInputChannel0,
    eInputChannel1,
};

#define kParamWrapU "wrapU"
#define kParamWrapULabel "U Wrap Mode", "Wrap mode for U coordinate."

#define kParamWrapV "wrapV"
#define kParamWrapVLabel "V Wrap Mode", "Wrap mode for V coordinate."

#define kParamWrapOptionClamp "Clamp", "Texture edges are black (if blackOutside is checked) or stretched indefinitely.", "clamp"
#define kParamWrapOptionRepeat "Repeat", "Texture is repeated.", "repeat"
#define kParamWrapOptionMirror "Mirror", "Texture is mirrored alternatively.", "mirror"

enum WrapEnum
{
    eWrapClamp = 0,
    eWrapRepeat,
    eWrapMirror,
};


#define kParamUVOffset "uvOffset"
#define kParamUVOffsetLabel "UV Offset", "Offset to subtract from the U and V channel (useful if these were stored in a file that cannot handle negative numbers)"

#define kParamUVScale "uvScale"
#define kParamUVScaleLabel "UV Scale", "Scale factor to apply to the U and V channel after subtracting the offset (useful if these were stored in a file that can only store integer values)"

#define kParamFormat kParamGeneratorExtent
#define kParamFormatLabel "Format", "Reference format for lens distortion. The coefficients are relative to its size and to its center. With Default, it is the format of the image connected to Source, so the same coefficients give another distortion on a render with overscan that has a larger format: for such a render, choose Size, and give the area of the original image in it."

#define kParamDistortionModel "model"
#define kParamDistortionModelLabel "Model", "Choice of the distortion model, i.e. the function that goes from distorted to undistorted image coordinates."
#define kParamDistortionModelOptionNuke "Nuke", "The model used in Nuke's LensDistortion plugin.", "nuke"
#define kParamDistortionModelOptionPFBarrel "PFBarrel", "The PFBarrel model used in PFTrack by PixelFarm.", "pfbarrel"
#define kParamDistortionModelOption3DEClassic "3DE Classic", "Degree-2 anamorphic and degree-4 radial mixed model, used in 3DEqualizer by Science-D-Visions. Works, but it is recommended to use 3DE4 Radial Standard Degree 4 or 3DE4 Anamorphic Standard Degree 4 instead.", "3declassic"
#define kParamDistortionModelOption3DEAnamorphic6 "3DE4 Anamorphic Degree 6", "Degree-6 anamorphic model, used in 3DEqualizer by Science-D-Visions.", "3deanamorphic6"
#define kParamDistortionModelOption3DEFishEye8 "3DE4 Radial Fisheye Degree 8", "Radial lens distortion model with equisolid-angle fisheye projection, used in 3DEqualizer by Science-D-Visions.", "3defisheye8"
#define kParamDistortionModelOption3DEStandard "3DE4 Radial Standard Degree 4", "Radial lens distortion model, a.k.a. radial decentered cylindric degree 4, which compensates for decentered lenses (and beam splitter artefacts in stereo rigs), used in 3DEqualizer by Science-D-Visions.", "3deradial4"
#define kParamDistortionModelOption3DEAnamorphic4 "3DE4 Anamorphic Standard Degree 4", "Degree-4 anamorphic model with anamorphic lens rotation, which handles 'human-touched' mounted anamorphic lenses, used in 3DEqualizer by Science-D-Visions.", "3deanamorphic4"
#define kParamDistortionModelOptionPanoTools "PanoTools", "The model used in PanoTools, PTGui, PTAssembler, Hugin. See http://wiki.panotools.org/Lens_correction_model", "panotools"

/*
   Possible distortion models:
   (see also <http://michaelkarp.net/distortion.htm>)

   From Oblique <https://github.com/madesjardins/Obq_Shaders/wiki/Obq_LensDistortion>
   PFBarrel: PFTrack's distortion model.
   Nuke: Nuke's distortion model.
   3DE Classic LD Model: Degree-2 anamorphic and degree-4 radial mixed model
 Science-D-Visions LDPK (3DEqualizer). see <http://www.3dequalizer.com/user_daten/tech_docs/pdf/ldpk.pdf>
   3DE4 Anamorphic, Degree 6:
   3DE4 Radial - Fisheye, Degree 8:
   3DE4 Radial - Standard, Degree 4: A deprecated model.
   3DE4 Radial - Decentered Cylindric, Degree 4:
   3DE4 Anamorphic Rotate Squeeze, Degree 4:

   From RV4 <http://www.tweaksoftware.com/static/documentation/rv/rv-4.0.17/html/rv_reference.html#RVLensWarp>
   “brown”, “opencv”, “pfbarrel”, “adobe”, “3de4_anamorphic_degree_6”

   Panorama Tools/PtGUI/Hugin/Card3D:
   http://wiki.panotools.org/Lens_correction_model
   http://www.ptgui.com/ptguihelp/main_lens.htm
   http://www.nukepedia.com/written-tutorials/the-lens-distortion-model-in-the-card-node-explained/
   https://web.archive.org/web/20010409044720/http://www.fh-furtwangen.de/~dersch/barrel/barrel.html

   OpenCV / Matlab Camera Calibration Toolbox:
   - https://docs.opencv.org/trunk/d9/d0c/group__calib3d.html
     intrinsic parameters are (fx, fy, cx, cy). fx,fy are the focal lengths expressed in pixel units. (cx,cy) is a principal point that is usually at the image center. These depend on the image resolution.
     distortion coefficients are a vector (k1,k2,p1,p2[,k3[,k4,k5,k6[,s1,s2,s3,s4[,τx,τy]]]]) of 4, 5, 8, 12 or 14 elements. These are independent of image resolution.

   OpenCV 3 Fisheye / Matlab Camera Calibration Toolbox Fisheye / Kannala-Brandt:
   - A Generic Camera Model and Calibration Method for Conventional, Wide-Angle, and Fish-Eye Lenses <http://www.ee.oulu.fi/~jkannala/publications/tpami2006.pdf>
     The "undocumented" fisheye model contained in the calibration toolbox follows the equidistance projection model described by equation (3) in this very nice paper. The distortion model follows equation (6), to the exception that k1=1 (otherwise indistinguishable from f).
   - https://docs.opencv.org/trunk/db/d58/group__calib3d__fisheye.html
     intrinsic parameters are (fx, fy, cx, cy). fx,fy are the focal lengths expressed in pixel units. (cx,cy) is a principal point that is usually at the image center. These depend on the image resolution.
     distortion coefficients are (k1,k2,k3,k4): θd=θ(1+k1θ^2+k2θ^4+k3θ^6+k4θ^8) (θ is the angle of the incoming ray)
    The distorted point coordinates are [x'; y'] where
      x′=(θd/r)a, y′=(θd/r)b (r = sqrt((x/z)^2+(y/z)^2)
    Finally, conversion into pixel coordinates: The final pixel coordinates vector [u; v] where:
      u=fx(x′+αy′)+cx, v=fyy′+cy
   - https://stackoverflow.com/questions/31089265/what-are-the-main-references-to-the-fish-eye-camera-model-in-opencv3-0-0dev
 */

enum DistortionModelEnum
{
    eDistortionModelNuke,
    eDistortionModelPFBarrel,
    eDistortionModel3DEClassic,
    eDistortionModel3DEAnamorphic6,
    eDistortionModel3DEFishEye8,
    eDistortionModel3DEStandard,
    eDistortionModel3DEAnamorphic4,
    eDistortionModelPanoTools,
};


#define kParamDistortionDirection "direction"
#define kParamDistortionDirectionLabel "Direction", "Should the output correspond to applying or to removing distortion."
#define kParamDistortionDirectionOptionDistort "Distort", "The output corresponds to applying distortion."
#define kParamDistortionDirectionOptionUndistort "Undistort", "The output corresponds to removing distortion."

enum DirectionEnum {
    eDirectionDistort,
    eDirectionUndistort,
};

// How LensDistortion renders (the other plug-ins ignore it)
enum class LensBehaviour {
    // versions 2 to 4: Undistort gives the solver's last iterate where the model has no inverse, and the
    // filter always samples one source pixel (its ordinary interpolation)
    eV4,
    // version 5: transparent black where the model has no inverse, and where the model (or an
    // upstream transform) minifies, the filter covers the source footprint of the output pixel
    eV5,
};

#define kParamDistortionOutputMode "outputMode"
#define kParamDistortionOutputModeLabel "Output Mode", "Choice of the output, which may be either a distorted/undistorted image, or a distortion/undistortion STMap."
#define kParamDistortionOutputModeOptionImage "Image", "The output is the distorted/undistorted Source."
#define kParamDistortionOutputModeOptionSTMap "STMap", "The output is a distortion/undistortion STMap. It is recommended to insert a FrameHold node at the Source input so that the STMap is computed only once if the parameters are not animated."

enum OutputModeEnum {
    eOutputModeImage,
    eOutputModeSTMap,
};

#define kParamK1 "k1"
#define kParamK1Label "K1", "First radial distortion coefficient, k1 in xu = xd / (1 + k1*r^2 + k2*r^4) (without Squeeze and Asymmetric), where xd and xu are the distorted and undistorted positions relative to the distortion center, and r is the distance from xd to the distortion center, in units of half the largest format dimension."

#define kParamK2 "k2"
#define kParamK2Label "K2", "Second radial distortion coefficient, k2 in xu = xd / (1 + k1*r^2 + k2*r^4) (see K1)."

#if 0
#define kParamK3 "k3"
#define kParamK3Label "K3", "Third radial distortion coefficient (coefficient for r^6)."

#define kParamP1 "p1"
#define kParamP1Label "P1", "First tangential distortion coefficient."

#define kParamP2 "p2"
#define kParamP2Label "P2", "Second tangential distortion coefficient."
#endif

#define kParamCenter "center"
#define kParamCenterLabel "Center", "Offset of the distortion center from the image center."

#define kParamLens "lens"
#define kParamLensLabel "Lens", "The type of lens (version 5 and later): with Spherical, Squeeze, Twist, Scale and Asymmetric have no effect."
#define kParamLensOptionSpherical "Spherical", "A spherical lens: the distortion is radial (K1, K2, Center).", "spherical"
#define kParamLensOptionAnamorphic "Anamorphic", "An anamorphic lens: Squeeze, Twist, Scale and Asymmetric apply too.", "anamorphic"
enum LensTypeEnum
{
    eLensTypeSpherical = 0,
    eLensTypeAnamorphic,
};

#define kParamSqueeze "anamorphicSqueeze"
#define kParamSqueezeLabel "Squeeze", "Anamorphic squeeze (only for anamorphic lens). From 0.1 to 10 in version 5 and later."

#define kParamTwist "anamorphicTwist"
#define kParamTwistLabel "Twist", "Anamorphic twist, in degrees: the rotation of the axes of Squeeze, Asymmetric and Scale (only for anamorphic lens; version 5 and later). From -180 to 180."

#define kParamAnamorphicScale "anamorphicScale"
#define kParamAnamorphicScaleLabel "Scale", "Anamorphic scale of the undistorted positions, along the axes of Twist, about the distortion center (only for anamorphic lens; version 5 and later). From 0.1 to 100 (at least 0.001 when set outside)."
// version 5: the ranges of Squeeze, Twist and Scale, those of the tests/nuke reference
constexpr double kLensSqueezeMin = 0.1;
constexpr double kLensSqueezeMax = 10.;
constexpr double kLensTwistMax = 180.;
constexpr double kLensScaleMin = 0.1;
constexpr double kLensScaleMax = 100.;

#define kParamAsymmetric "asymmetricDistortion"
#define kParamAsymmetricLabel "Asymmetric", "Asymmetric distortion (only for anamorphic lens)."

#define kParamPFFile "pfFile"
#define kParamPFFileLabel "File", "The location of the PFBarrel .pfb file to use. Keyframes are set if present in the file."

#define kParamPFFileReload "pfReload"
#define kParamPFFileReloadLabel "Reload", "Click to reload the PFBarrel file"

#define kParamPFC3 "pfC3"
#define kParamPFC3Label "C3", "PFBarrel: Low order radial distortion coefficient."

#define kParamPFC5 "pfC5"
#define kParamPFC5Label "C5", "PFBarrel: Low order radial distortion coefficient."

#define kParamPFSqueeze "pfSqueeze"
#define kParamPFSqueezeLabel "Squeeze", "PFBarrel: Anamorphic squeeze (only for anamorphic lens)."

#define kParamPFP "pfP"
#define kParamPFPLabel "Center", "PFBarrel: The distortion center of the lens (specified as a factor rather than a pixel value)"

// 3D Equalizer 4

//Double_knob(callback,&_xa_fov_unit,DD::Image::IRange(0.0,1.0),"field_of_view_xa_unit","fov left [unit coord]");
#define kParam3DE4_xa_fov_unit "tde4_field_of_view_xa_unit"
#define kParam3DE4_xa_fov_unitLabel "fov left [unit coord]", "3DE4: Field of view."

//Double_knob(callback,&_ya_fov_unit,DD::Image::IRange(0.0,1.0),"field_of_view_ya_unit","fov bottom [unit coord]");
#define kParam3DE4_ya_fov_unit "tde4_field_of_view_ya_unit"
#define kParam3DE4_ya_fov_unitLabel "fov bottom [unit coord]", "3DE4: Field of view."

//Double_knob(callback,&_xb_fov_unit,DD::Image::IRange(0.0,1.0),"field_of_view_xb_unit","fov right [unit coord]");
#define kParam3DE4_xb_fov_unit "tde4_field_of_view_xb_unit"
#define kParam3DE4_xb_fov_unitLabel "fov right [unit coord]", "3DE4: Field of view."

//Double_knob(callback,&_yb_fov_unit,DD::Image::IRange(0.0,1.0),"field_of_view_yb_unit","fov top [unit coord]");
#define kParam3DE4_yb_fov_unit "tde4_field_of_view_yb_unit"
#define kParam3DE4_yb_fov_unitLabel "fov top [unit coord]", "3DE4: Field of view."

// First the seven built-in parameters, in this order.

//fl_cm: Double_knob(callback,&_values_double[i_par_double++],DD::Image::IRange(0.5,50.0),"tde4_focal_length_cm","tde4 focal length [cm]");
#define kParam3DE4_focal_length_cm "tde4_focal_length_cm"
#define kParam3DE4_focal_length_cmLabel "tde4 focal length [cm]", "3DE4: Focal length."

//fd_cm: Double_knob(callback,&_values_double[i_par_double++],DD::Image::IRange(10.0,1000.0),"tde4_custom_focus_distance_cm","tde4 focus distance [cm]");
#define kParam3DE4_custom_focus_distance_cm "tde4_custom_focus_distance_cm"
#define kParam3DE4_custom_focus_distance_cmLabel "tde4 focus distance [cm]", "3DE4: Focus distance."

//w_fb_cm: Double_knob(callback,&_values_double[i_par_double++],DD::Image::IRange(.1,10.0),"tde4_filmback_width_cm","tde4 filmback width [cm]");
#define kParam3DE4_filmback_width_cm "tde4_filmback_width_cm"
#define kParam3DE4_filmback_width_cmLabel "tde4 filmback width [cm]", "3DE4: Filmback width."

//h_fb_cm: Double_knob(callback,&_values_double[i_par_double++],DD::Image::IRange(.1,10.0),"tde4_filmback_height_cm","tde4 filmback height [cm]");
#define kParam3DE4_filmback_height_cm "tde4_filmback_height_cm"
#define kParam3DE4_filmback_height_cmLabel "tde4 filmback height [cm]", "3DE4: Filmback height."

//x_lco_cm: Double_knob(callback,&_values_double[i_par_double++],DD::Image::IRange(-5.0,5.0),"tde4_lens_center_offset_x_cm","tde4 lens center offset x [cm]");
#define kParam3DE4_lens_center_offset_x_cm "tde4_lens_center_offset_x_cm"
#define kParam3DE4_lens_center_offset_x_cmLabel "tde4 lens center offset x [cm]", "3DE4: Lens center horizontal offset."

//y_lco_cm: Double_knob(callback,&_values_double[i_par_double++],DD::Image::IRange(-5.0,5.0),"tde4_lens_center_offset_y_cm","tde4 lens center offset y [cm]");
#define kParam3DE4_lens_center_offset_y_cm "tde4_lens_center_offset_y_cm"
#define kParam3DE4_lens_center_offset_y_cmLabel "tde4 lens center offset y [cm]", "3DE4: Lens center vertical offset."

//pa: Double_knob(callback,&_values_double[i_par_double++],DD::Image::IRange(0.25,4.0),"tde4_pixel_aspect","tde4 pixel aspect");
#define kParam3DE4_pixel_aspect "tde4_pixel_aspect"
#define kParam3DE4_pixel_aspectLabel "tde4 pixel aspect", "3DE4: Pixel aspect ratio."


// 3DE_Classic_LD_Model
//"Distortion", -0.5 .. 0.5
#define kParam3DEDistortion "tde4_Distortion"
#define kParam3DEDistortionLabel "Distortion", "3DE Classic: Distortion."
//"Anamorphic Squeeze", 0.25 ... 4.
#define kParam3DEAnamorphicSqueeze "tde4_Anamorphic_Squeeze"
#define kParam3DEAnamorphicSqueezeLabel "Anamorphic Squeeze", "3DE Classic: Anamorphic Squeeze."

//"Curvature X", -0.5 .. 0.5
#define kParam3DECurvatureX "tde4_Curvature_X"
#define kParam3DECurvatureXLabel "Curvature X", "3DE Classic: Curvature X."

//"Curvature Y", -0.5 .. 0.5
#define kParam3DECurvatureY "tde4_Curvature_Y"
#define kParam3DECurvatureYLabel "Curvature Y", "3DE Classic: Curvature Y."

//"Quartic Distortion" -0.5 .. 0.5
#define kParam3DEQuarticDistortion "tde4_Quartic_Distortion"
#define kParam3DEQuarticDistortionLabel "Quartic Distortion", "3DE Classic: Quartic Distortion."

// 3DE4_Radial_Standard_Degree_4
#define kParam3DEDistortionDegree2 "tde4_Distortion_Degree_2"
#define kParam3DEDistortionDegree2Label "Distortion - Degree 2", "3DE Standard and Fisheye: Distortion."
#define kParam3DEUDegree2 "tde4_U_Degree_2"
#define kParam3DEUDegree2Label "U - Degree 2", "3DE Standard: U - Degree 2."
#define kParam3DEVDegree2 "tde4_V_Degree_2"
#define kParam3DEVDegree2Label "V - Degree 2", "3DE Standard: V - Degree 2."
#define kParam3DEQuarticDistortionDegree4 "tde4_Quartic_Distortion_Degree_4"
#define kParam3DEQuarticDistortionDegree4Label "Quartic Distortion - Degree 4", "3DE Standard and Fisheye: Quartic Distortion - Degree 4."
#define kParam3DEUDegree4 "tde4_U_Degree_4"
#define kParam3DEUDegree4Label "U - Degree 4", "3DE Standard: U - Degree 4."
#define kParam3DEVDegree4 "tde4_V_Degree_4"
#define kParam3DEVDegree4Label "V - Degree 4", "3DE Standard: V - Degree 4."
#define kParam3DEPhiCylindricDirection "tde4_Phi_Cylindric_Direction"
#define kParam3DEPhiCylindricDirectionLabel "Phi - Cylindric Direction", "3DE Standard: Phi - Cylindric Direction."
#define kParam3DEBCylindricBending "tde4_B_Cylindric_Bending"
#define kParam3DEBCylindricBendingLabel "B - Cylindric Bending", "3DE Standard: B - Cylindric Bending."

// 3DE4_Anamorphic_Standard_Degree_4
#define kParam3DECx02Degree2 "tde4_Cx02_Degree_2"
#define kParam3DECx02Degree2Label "Cx02 - Degree 2", "3DE Anamorphic 4 and 6: Cx02 - Degree 2."
#define kParam3DECy02Degree2 "tde4_Cy02_Degree_2"
#define kParam3DECy02Degree2Label "Cy02 - Degree 2", "3DE Anamorphic 4 and 6: Cy02 - Degree 2."
#define kParam3DECx22Degree2 "tde4_Cx22_Degree_2"
#define kParam3DECx22Degree2Label "Cx22 - Degree 2", "3DE Anamorphic 4 and 6: Cx22 - Degree 2."
#define kParam3DECy22Degree2 "tde4_Cy22_Degree_2"
#define kParam3DECy22Degree2Label "Cy22 - Degree 2", "3DE Anamorphic 4 and 6: Cy22 - Degree 2."
#define kParam3DECx04Degree4 "tde4_Cx04_Degree_4"
#define kParam3DECx04Degree4Label "Cx04 - Degree 4", "3DE Anamorphic 4 and 6: Cx04 - Degree 4."
#define kParam3DECy04Degree4 "tde4_Cy04_Degree_4"
#define kParam3DECy04Degree4Label "Cy04 - Degree 4", "3DE Anamorphic 4 and 6: Cy04 - Degree 4."
#define kParam3DECx24Degree4 "tde4_Cx24_Degree_4"
#define kParam3DECx24Degree4Label "Cx24 - Degree 4", "3DE Anamorphic 4 and 6: Cx24 - Degree 4."
#define kParam3DECy24Degree4 "tde4_Cy24_Degree_4"
#define kParam3DECy24Degree4Label "Cy24 - Degree 4", "3DE Anamorphic 4 and 6: Cy24 - Degree 4."
#define kParam3DECx44Degree4 "tde4_Cx44_Degree_4"
#define kParam3DECx44Degree4Label "Cx44 - Degree 4", "3DE Anamorphic 4 and 6: Cx44 - Degree 4."
#define kParam3DECy44Degree4 "tde4_Cy44_Degree_4"
#define kParam3DECy44Degree4Label "Cy44 - Degree 4", "3DE Anamorphic 4 and 6: Cy44 - Degree 4."
#define kParam3DELensRotation "tde4_Lens_Rotation"
#define kParam3DELensRotationLabel "Lens Rotation 4", "3DE Anamorphic 4: Lens Rotation 4."
#define kParam3DESqueezeX "tde4_Squeeze_X"
#define kParam3DESqueezeXLabel "Squeeze-X", "3DE Anamorphic 4: Squeeze-X."
#define kParam3DESqueezeY "tde4_Squeeze_Y"
#define kParam3DESqueezeYLabel "Squeeze-Y", "3DE Anamorphic 4: Squeeze-Y."

// 3DE4_Anamorphic_Degree_6
#define kParam3DECx06Degree6 "tde4_Cx06_Degree_6"
#define kParam3DECx06Degree6Label "Cx06 - Degree 6", "3DE Anamorphic 6: Cx06 - Degree 6."
#define kParam3DECy06Degree6 "tde4_Cy06_Degree_6"
#define kParam3DECy06Degree6Label "Cy06 - Degree 6", "3DE Anamorphic 6: Cy06 - Degree 6."
#define kParam3DECx26Degree6 "tde4_Cx26_Degree_6"
#define kParam3DECx26Degree6Label "Cx26 - Degree 6", "3DE Anamorphic 6: Cx26 - Degree 6."
#define kParam3DECy26Degree6 "tde4_Cy26_Degree_6"
#define kParam3DECy26Degree6Label "Cy26 - Degree 6", "3DE Anamorphic 6: Cy26 - Degree 6."
#define kParam3DECx46Degree6 "tde4_Cx46_Degree_6"
#define kParam3DECx46Degree6Label "Cx46 - Degree 6", "3DE Anamorphic 6: Cx46 - Degree 6."
#define kParam3DECy46Degree6 "tde4_Cy46_Degree_6"
#define kParam3DECy46Degree6Label "Cy46 - Degree 6", "3DE Anamorphic 6: Cy46 - Degree 6."
#define kParam3DECx66Degree6 "tde4_Cx66_Degree_6"
#define kParam3DECx66Degree6Label "Cx66 - Degree 6", "3DE Anamorphic 6: Cx66 - Degree 6."
#define kParam3DECy66Degree6 "tde4_Cy66_Degree_6"
#define kParam3DECy66Degree6Label "Cy66 - Degree 6", "3DE Anamorphic 6: Cy66 - Degree 6."

// 3DE4_Radial_Fisheye_Degree_8
#define kParam3DEDegree6 "tde4_Degree_6"
#define kParam3DEDegree6Label "Degree 6", "3DE Fisheye: Degree 6."
#define kParam3DEDegree8 "tde4_Degree_8"
#define kParam3DEDegree8Label "Degree 8", "3DE Fisheye: Degree 8."

// PanoTools
#define kParamPanoToolsA "pt_a"
#define kParamPanoToolsALabel "a", "PanoTools: Radial lens distortion 3rd degree coefficient a."
#define kParamPanoToolsB "pt_b"
#define kParamPanoToolsBLabel "b", "PanoTools: Radial lens distortion 2nd degree coefficient b."
#define kParamPanoToolsC "pt_c"
#define kParamPanoToolsCLabel "c", "PanoTools: Radial lens distortion 1st degree coefficient c."
#define kParamPanoToolsD "pt_d"
#define kParamPanoToolsDLabel "d", "PanoTools: Horizontal lens shift (in pixels)."
#define kParamPanoToolsE "pt_e"
#define kParamPanoToolsELabel "e", "PanoTools: Vertical lens shift (in pixels)."
#define kParamPanoToolsG "pt_g"
#define kParamPanoToolsGLabel "g", "PanoTools: Vertical lens shear (in pixels). Use to remove slight misalignment of the line scanner relative to the film transport."
#define kParamPanoToolsT "pt_t"
#define kParamPanoToolsTLabel "t", "PanoTools: Horizontal lens shear (in pixels)."

#define kParamCropToFormat "cropToFormat"
#define kParamCropToFormatLabel "Crop To Format"
#define kParamCropToFormatHint "If the source is inside the format and the effect extends it outside of the format, crop it to avoid unnecessary calculations. To avoid unwanted crops, only the borders that were inside of the format in the source clip will be cropped."

#define kParamUseRoD "useRoD"
#define kParamUseRoDLabel "Use Source RoD"
#define kParamUseRoDHint "Use the region of definition of the source as the source format."

static bool gHostIsNatron = false;
static bool gHostSupportsFormat = false;

// PFBarrel file reader

// Copyright (C) 2011 The Pixel Farm Ltd
// The class that implements compositor-neutral functionality

class PFBarrelCommon
{

public:

    class FileReader
    {

    public:

        FileReader(const std::string &filename);
        ~FileReader();

        std::string readRawLine(void);
        std::string readLine(void);
        double readDouble(void);
        int readInt(void);

        FILE *f_;
        std::string error_;

        int version_;
        int orig_w_, orig_h_;
        double orig_pa_;
        int undist_w_, undist_h_;
        int model_;
        double squeeze_;
        int nkeys_;
        std::vector<int> frame_;
        std::vector<double> c3_;
        std::vector<double> c5_;
        std::vector<double> xp_;
        std::vector<double> yp_;
    };
};

PFBarrelCommon::FileReader::FileReader(const std::string &filename)
{
    std::string ln;

    version_= -1;
    error_= "";
    orig_w_= -1;
    orig_h_= -1;
    orig_pa_ = 1.;
    undist_w_= -1;
    undist_h_= -1;
    model_= -1;
    squeeze_= -1;
    nkeys_= 0;

    f_= std::fopen(filename.c_str(), "r");

    if (!f_) {
        error_= "Failed to open file";
        return;
    }

    ln= readRawLine();
    if (ln=="#PFBarrel 2011 v1") {
        version_= 1;
    } else if (ln=="#PFBarrel 2011 v2") {
        version_= 2;
    } else {
        error_= "Bad header: " + ln;
        return;
    }

    orig_w_= readInt(); if (error_!="") return;
    orig_h_= readInt(); if (error_!="") return;

    if (version_==2) {
        orig_pa_= readDouble(); if (error_!="") return;
    } else {
        orig_pa_= 1.0;
    }

    undist_w_= readInt(); if (error_!="") return;
    undist_h_= readInt(); if (error_!="") return;

    ln= readLine(); if (error_!="") return;

    if (ln=="Low Order") {
        model_= 0;
    } else if (ln=="High Order") {
        model_= 1;
    } else {
        error_= "Bad model";
        return;
    }

    squeeze_= readDouble(); if (error_!="") return;
    nkeys_= readInt(); if (error_!="") return;

    for (int i=0; i<nkeys_; i++) {
        frame_.push_back(readInt()); if (error_!="") return;
        c3_.push_back(readDouble()); if (error_!="") return;

        double c5= readDouble(); if (error_!="") return;
        if (model_==0)
            c5_.push_back(0.0);
        else
            c5_.push_back(c5);

        xp_.push_back(readDouble()); if (error_!="") return;
        yp_.push_back(readDouble()); if (error_!="") return;
    }
}



PFBarrelCommon::FileReader::~FileReader()
{
    if (f_) {
        std::fclose(f_);
        f_ = NULL;
    }
}



std::string PFBarrelCommon::FileReader::readLine(void)
{
    std::string rv;
    while (error_=="" && (rv=="" || rv[0]=='#')) {
        rv= readRawLine();
    }

    return rv;
}



double PFBarrelCommon::FileReader::readDouble(void)
{
    return std::atof(readLine().c_str());
}



int PFBarrelCommon::FileReader::readInt(void)
{
    return std::atoi(readLine().c_str());
}



std::string PFBarrelCommon::FileReader::readRawLine(void)
{
    std::string rv;

    char buf[512];
    buf[sizeof(buf) - 1] = 0;

    char* s = std::fgets(buf, sizeof(buf) - 1, f_);
    if (s != NULL) {
        rv= s;
        // trim \r and \n from the end of line
        while (!rv.empty() && (rv[rv.size() - 1] == '\r' || rv[rv.size() - 1] == '\n'))
            rv.erase(rv.size() - 1);
    } else {
        error_= "Parse error";
    }
    return rv;
}


static bool gIsMultiPlaneV1;
static bool gIsMultiPlaneV2;

// the channels read from the UV clip by IDistort and STMap: indices of _uvChannels and _planeChannels
enum UVChannelEnum
{
    eUVChannelU = 0,
    eUVChannelV,
    eUVChannelAlpha,
    eUVChannelBlur,
    eUVChannelCount
};

// What IDistort and STMap do with the UV input, selected by the instance's major version.
enum UVBehaviourEnum
{
    // version 2 (obsolete): the output is multiplied by the UV alpha, IDistort's U is in pixels along x, and
    // the blur is added to the sampled footprint
    eUVBehaviourV2,
    // version 3: the UV alpha is only used by Premultiplied (unpremultUV), U and the blur are in square pixels, and the
    // blur is a separable kernel
    eUVBehaviourV3,
};

struct InputPlaneChannel
{
    Image* img;
    int channelIndex;
    bool fillZero;

    InputPlaneChannel() : img(NULL), channelIndex(-1), fillZero(true) {}
};

class DistortionProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_srcImg;
    const Image *_maskImg;
    bool _processR;
    bool _processG;
    bool _processB;
    bool _processA;
    bool _transformIsIdentity;
    Matrix3x3 _srcTransformInverse;
    OfxRectD _format;
    std::vector<InputPlaneChannel> _planeChannels; // U, V, Alpha and Blur (IDistort and STMap)
    bool _unpremultUV;
    UVBehaviourEnum _uvBehaviour;
    // multiply the Blur channel, to give pixels at the render scale along x and y (version 3: square
    // pixels, so the x scale is divided by the pixel aspect ratio; version 2: both are the x scale)
    double _blurScaleX;
    double _blurScaleY;
    double _sourceSize; // the size of the source RoD, in source pixels (sourceSizePixels)
    double _uOffset;
    double _vOffset;
    double _uScale;
    double _uPar; // U is divided by it: the source PAR in IDistort 3 (U in square pixels), else 1
    double _vScale;
    WrapEnum _uWrap;
    WrapEnum _vWrap;
    OfxPointD _renderScale;
    const DistortionModel* _distortionModel;
    LensBehaviour _lensBehaviour;
    DirectionEnum _direction;
    OutputModeEnum _outputMode;
    bool _blackOutside;
    bool _doMasking;
    double _mix;
    bool _maskInvert;
    MaskClampEnum _maskClamp; // clamp the weight of the mask to [0, 1] (ofxsMaskClampedWeight)
    bool _clipNegative; // eFilterClampNegative's Clamp: the output image is set to 0 where negative
    // a zero distortion with eFilterClampNegative's Clamp: the source passes through (setPassThrough)
    bool _passThrough;
    const GridWarpRenderArgs* _gridWarp = nullptr; // GridWarp: everything its render needs (gridWarpRender)

public:

    DistortionProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _srcImg(NULL)
        , _maskImg(NULL)
        , _processR(true)
        , _processG(true)
        , _processB(true)
        , _processA(false)
        , _transformIsIdentity(true)
        , _srcTransformInverse()
        , _planeChannels()
        , _unpremultUV(true)
        , _uvBehaviour(eUVBehaviourV3)
        , _blurScaleX(1.)
        , _blurScaleY(1.)
        , _sourceSize(1.)
        , _uOffset(0.)
        , _vOffset(0.)
        , _uScale(1.)
        , _uPar(1.)
        , _vScale(1.)
        , _uWrap(eWrapClamp)
        , _vWrap(eWrapClamp)
        , _distortionModel(NULL)
        , _lensBehaviour(LensBehaviour::eV4)
        , _direction(eDirectionDistort)
        , _outputMode(eOutputModeImage)
        , _blackOutside(false)
        , _doMasking(false)
        , _mix(1.)
        , _maskInvert(false)
        , _maskClamp(MaskClampEnum::eMaskClampNone)
        , _clipNegative(false)
        , _passThrough(false)
    {
        _renderScale.x = _renderScale.y = 1.;
        _format.x1 = _format.y1 = 0.;
        _format.x2 = _format.y2 = 1.;
    }

    void setSrcImgs(const Image *src) {_srcImg = src; }

    void setMaskImg(const Image *v,
                    bool maskInvert,
                    MaskClampEnum maskClamp) { _maskImg = v; _maskInvert = maskInvert; _maskClamp = maskClamp; }

    void doMasking(bool v) {_doMasking = v; }

    void setLensBehaviour(LensBehaviour lensBehaviour) { _lensBehaviour = lensBehaviour; }

    void setClipNegative(bool clipNegative) { _clipNegative = clipNegative; }

    void setPassThrough(bool passThrough) { _passThrough = passThrough; }

    void setGridWarp(const GridWarpRenderArgs* gridWarp) { _gridWarp = gridWarp; }

    void setValues(bool processR,
                   bool processG,
                   bool processB,
                   bool processA,
                   bool transformIsIdentity,
                   const Matrix3x3 &srcTransformInverse,
                   const OfxRectD& format,
                   const std::vector<InputPlaneChannel>& planeChannels,
                   bool unpremultUV,
                   UVBehaviourEnum uvBehaviour,
                   double blurScaleX,
                   double blurScaleY,
                   double sourceSize,
                   double uOffset,
                   double vOffset,
                   double uScale,
                   double uPar,
                   double vScale,
                   WrapEnum uWrap,
                   WrapEnum vWrap,
                   const OfxPointD& renderScale,
                   const DistortionModel* distortionModel,
                   DirectionEnum direction,
                   OutputModeEnum outputMode,
                   bool blackOutside,
                   double mix)
    {
        _processR = processR;
        _processG = processG;
        _processB = processB;
        _processA = processA;
        _transformIsIdentity = transformIsIdentity;
        _srcTransformInverse = srcTransformInverse;
        _format = format;
        _planeChannels = planeChannels;
        _unpremultUV = unpremultUV;
        _uvBehaviour = uvBehaviour;
        _blurScaleX = blurScaleX;
        _blurScaleY = blurScaleY;
        _sourceSize = sourceSize;
        _uOffset = uOffset;
        _vOffset = vOffset;
        _uScale = uScale;
        _uPar = uPar;
        _vScale = vScale;
        _uWrap = uWrap;
        _vWrap = vWrap;
        _renderScale = renderScale;
        _distortionModel = distortionModel;
        _direction = direction;
        _outputMode = outputMode;
        _blackOutside = blackOutside;
        _mix = mix;
    }

private:
};




// the most taps along each axis of the separable blur: beyond that, the kernel is sampled every
// stride pixels (a coarser, much cheaper, approximation for blurs of more than about 30 pixels)
constexpr int kSeparableBlurMaxTaps = 64;
// a separable kernel at most this much wider than one pixel is one pixel wide: the map magnifies there. It absorbs
// the float rounding of an identity map's derivatives (a width of 1.0000001) with a wide margin, and is small
// enough that a map that minifies by more than 1/127 (0.8 %) is filtered. The tests/nuke tolerances of IDistort and
// STMap were measured with it.
constexpr double kMagnifiedWidthTolerance = 1. / 127.;
// sample positions beyond this many pixels from the origin are outside any image (and the int conversions
// below must not overflow)
constexpr double kSeparableBlurMaxPosition = 1e9;
// IDistort and STMap 3: Impulse takes the pixel that contains the sample position plus a tie-break for float UV
// maps, along x and y. A map aimed at pixel edges (u = x / w) can give u * w = x - 3e-5 at w = 1000 after the float
// rounding (half an ulp of a float u in [0.5, 1) is 3e-8, and the ulp of a float is at most FLT_EPSILON times its
// value), and floor() would take the pixel before the edge. The tie-break is the position times FLT_EPSILON, which
// covers that rounding at any width (1e-3 pixel at x = 8192), and at least this many pixels near 0; it moves no
// sample visibly
constexpr double kNearestPixelOffset = 1e-4;

// the position s plus the Impulse tie-break (kNearestPixelOffset)
inline double
nearestPixelTieBreak(double s)
{
    return s + (std::max)( kNearestPixelOffset, std::abs(s) * FLT_EPSILON );
}

// the radius of a filter's kernel, at scale 1, for the stretched kernels and their RoI margin: SupportExt's
// (ofxsFilterRadius: 1 for Bilinear and Cubic, 2 for the bicubic filters, Lanczos4 and Sinc4, 3 for Lanczos6), and
// 1 for Box, the mean over the footprint's bounding box (boxBlurSample), whose half-width is at most 1/sqrt(2) of the
// footprint's width (ofxsFilterRadius gives 0 for it)
static double
filterKernelRadius(FilterEnum filter)
{
    return (filter == eFilterBox) ? 1. : static_cast<double>( ofxsFilterRadius(filter) );
}

// A summed-area table of the source image, for version 3 with a blur: the exact integral of the image
// (piecewise constant over each pixel) over any rectangle, in O(1). It gives the mean of each cell of the
// strided separable blur (so that a wide blur does not alias) and the Box filter's area mean for any blur
// size. It covers the whole source image, and is built (single-threaded, one pass over the source) the
// first time a render call needs it: see LazySummedAreaTable. Memory: 8 bytes per component per pixel,
// plus, only if the image has non-finite pixels, 3 counts per component per pixel (NaN, +inf, -inf).
// Non-finite pixels are 0 in the sums and counted per component, so that an area that holds one gives NaN
// or an infinity for that component, in O(1), and does not spoil the other areas or components.
class SummedAreaTable
{
public:
    using Sums = std::array<double, 4>;

    // S(i, j): the sum of the pixels of bounds.x1 + [0, i) x bounds.y1 + [0, j), for each component
    template <class PIX, int nComponents>
    void build(const Image &img)
    {
        _bounds = img.getBounds();
        _n = nComponents;
        _w = (std::max)(0, _bounds.x2 - _bounds.x1);
        _h = (std::max)(0, _bounds.y2 - _bounds.y1);
        const std::size_t corners = static_cast<std::size_t>(_w + 1) * static_cast<std::size_t>(_h + 1);
        _s.assign(corners * _n, 0.);
        _counts.clear();
        bool anyNonFinite = false;
        Sums row;
        for (int j = 0; j < _h; ++j) {
            row.fill(0.);
            for (int i = 0; i < _w; ++i) {
                const PIX *p = static_cast<const PIX *>( img.getPixelAddress(_bounds.x1 + i, _bounds.y1 + j) );
                for (int c = 0; c < _n; ++c) {
                    const double v = p ? static_cast<double>(p[c]) : 0.;
                    if ( OFX::IsNaN(v) || OFX::IsInfinite(v) ) {
                        anyNonFinite = true; // counted below
                    } else {
                        row[c] += v;
                    }
                    corner(i + 1, j + 1)[c] = corner(i + 1, j)[c] + row[c];
                }
            }
        }
        if (anyNonFinite) {
            buildCounts<PIX>(img);
        }
    }

    bool empty() const { return _s.empty() || (_w == 0) || (_h == 0); }

    // the integral over [x1, x2] x [y1, y2] (pixel coordinates) for each component: the parts outside the
    // image count as 0 (blackOutside) or as the nearest edge pixel (edge repeat). A component whose area
    // holds a NaN, or both infinities, is NaN; one that holds an infinity is that infinity.
    Sums integrate(double x1,
                   double y1,
                   double x2,
                   double y2,
                   bool blackOutside) const
    {
        Sums r = {0., 0., 0., 0.};
        std::array<Counts, 4> counts = {};
        const Segments sx = segments(x1, x2, _bounds.x1, _bounds.x2, blackOutside);
        const Segments sy = segments(y1, y2, _bounds.y1, _bounds.y2, blackOutside);
        for (int a = 0; a < sx.n; ++a) {
            for (int b = 0; b < sy.n; ++b) {
                const Segment &u = sx.s[a];
                const Segment &v = sy.s[b];
                const double scale = u.scale * v.scale;
                const Sums box = boxSums(u.lo, v.lo, u.hi, v.hi);
                for (int c = 0; c < _n; ++c) {
                    r[c] += scale * box[c];
                }
                if ( !_counts.empty() ) {
                    addCounts(u.lo, v.lo, u.hi, v.hi, &counts);
                }
            }
        }
        if ( !_counts.empty() ) {
            const double inf = std::numeric_limits<double>::infinity();
            for (int c = 0; c < _n; ++c) {
                const Counts &k = counts[c];
                if ( (k[0] > 0) || ( (k[1] > 0) && (k[2] > 0) ) ) {
                    r[c] = std::numeric_limits<double>::quiet_NaN();
                } else if (k[1] > 0) {
                    r[c] = inf;
                } else if (k[2] > 0) {
                    r[c] = -inf;
                }
            }
        }

        return r;
    }

    // true if the image has non-finite pixels: integrate then counts them, cornerGrid does not
    bool hasNonFinite() const { return !_counts.empty(); }

    // The integral over [x1, xs[p]] x [y1, ys[q]] (from the image's lower-left corner), into grid[q * xs.size() + p],
    // extended beyond the image as integrate does: the parts outside count as 0 (blackOutside), or as the nearest
    // edge pixel. A rectangle whose corners are grid points then costs four reads of the grid: the integral over
    // [xs[p0], xs[p1]] x [ys[q0], ys[q1]] is grid(p1, q1) - grid(p0, q1) - grid(p1, q0) + grid(p0, q0), integrate's
    // sum within rounding. For an image without non-finite pixels.
    template <int nComponents>
    void cornerGrid(const std::vector<double> &xs,
                    const std::vector<double> &ys,
                    bool blackOutside,
                    std::vector<Sums> *grid) const
    {
        assert( !empty() && !hasNonFinite() && (nComponents == _n) );
        grid->resize( xs.size() * ys.size() );
        std::size_t k = 0;
        for (double y : ys) {
            const double fy = y - _bounds.y1;
            for (double x : xs) {
                const double fx = x - _bounds.x1;
                // at(x, y), or its extension
                (*grid)[k++] = blackOutside ? interpolate<nComponents>( clampTo(fx, _w), clampTo(fy, _h) )
                                            : interpolate<nComponents>(fx, fy);
            }
        }
    }

private:
    using Counts = std::array<std::int64_t, 3>; // NaN, +inf, -inf

    // a part of an interval, in the image: [lo, hi], weighted by scale (an edge pixel stands for the part
    // of the interval outside the image)
    struct Segment
    {
        double lo;
        double hi;
        double scale;
    };
    struct Segments
    {
        Segment s[3];
        int n = 0;
    };

    static Segments segments(double a,
                             double b,
                             int lo,
                             int hi,
                             bool blackOutside)
    {
        Segments r;
        const double ca = (std::max)(a, static_cast<double>(lo));
        const double cb = (std::min)(b, static_cast<double>(hi));
        if (cb > ca) {
            r.s[r.n++] = Segment{ca, cb, 1.};
        }
        if (!blackOutside) {
            // edge repeat: the part below lo is the first pixel, the part above hi the last one
            const double below = (std::min)(b, static_cast<double>(lo)) - a;
            if (below > 0.) {
                r.s[r.n++] = Segment{static_cast<double>(lo), static_cast<double>(lo) + 1., below};
            }
            const double above = b - (std::max)(a, static_cast<double>(hi));
            if (above > 0.) {
                r.s[r.n++] = Segment{static_cast<double>(hi) - 1., static_cast<double>(hi), above};
            }
        }

        return r;
    }

    template <class PIX>
    void buildCounts(const Image &img)
    {
        const std::size_t corners = static_cast<std::size_t>(_w + 1) * static_cast<std::size_t>(_h + 1);
        _counts.assign(corners * _n * 3, 0);
        std::vector<std::int32_t> row(_n * 3);
        for (int j = 0; j < _h; ++j) {
            std::fill(row.begin(), row.end(), 0);
            for (int i = 0; i < _w; ++i) {
                const PIX *p = static_cast<const PIX *>( img.getPixelAddress(_bounds.x1 + i, _bounds.y1 + j) );
                for (int c = 0; c < _n; ++c) {
                    const double v = p ? static_cast<double>(p[c]) : 0.;
                    if ( OFX::IsNaN(v) ) {
                        ++row[c * 3];
                    } else if ( OFX::IsInfinite(v) ) {
                        ++row[c * 3 + ( (v > 0.) ? 1 : 2 )];
                    }
                    for (int k = 0; k < 3; ++k) {
                        count(i + 1, j + 1)[c * 3 + k] = count(i + 1, j)[c * 3 + k] + row[c * 3 + k];
                    }
                }
            }
        }
    }

    double *corner(int i, int j) { return &_s[ ( static_cast<std::size_t>(j) * (_w + 1) + i ) * _n ]; }
    const double *corner(int i, int j) const { return &_s[ ( static_cast<std::size_t>(j) * (_w + 1) + i ) * _n ]; }
    std::int32_t *count(int i, int j) { return &_counts[ ( static_cast<std::size_t>(j) * (_w + 1) + i ) * _n * 3 ]; }
    const std::int32_t *count(int i, int j) const { return &_counts[ ( static_cast<std::size_t>(j) * (_w + 1) + i ) * _n * 3 ]; }

    // the integral over [x1, X] x [y1, Y], for all components: S interpolated bilinearly, exact for a
    // piecewise constant image
    Sums at(double X,
            double Y) const
    {
        const double fx = clampTo(X - _bounds.x1, _w);
        const double fy = clampTo(Y - _bounds.y1, _h);
        // the components of the image (build): XY sources have 2
        switch (_n) {
        case 1:
            return interpolate<1>(fx, fy);
        case 2:
            return interpolate<2>(fx, fy);
        case 3:
            return interpolate<3>(fx, fy);
        case 4:
            return interpolate<4>(fx, fy);
        default:
            assert(false);

            return Sums{0., 0., 0., 0.};
        }
    }

    // f clamped to [0, n]
    static double clampTo(double f,
                          int n)
    {
        return (std::max)( 0., (std::min)( f, static_cast<double>(n) ) );
    }

    // S at (fx, fy) from the lower-left corner of the image, in pixels, for an image of nComponents: interpolated
    // bilinearly between the corners around it, and extrapolated from the first or last interval outside [0, _w] x
    // [0, _h] (a signed integral below the lower-left corner), which is the integral of the edge pixels repeated
    // outside the image, as integrate takes them without blackOutside. A point on a pixel corner, such as the
    // cells' corners with an odd stride, reads one corner, on a pixel edge two.
    template <int nComponents>
    Sums interpolate(double fx,
                     double fy) const
    {
        // the corner below (fx, fy), up to (_w, _h); the last interval beyond them
        const auto below = [](double f, int n) {
            const int i = (f > 0.) ? (std::min)(static_cast<int>(f), n) : 0;

            return (f > n) ? (n - 1) : i;
        };
        const int i = below(fx, _w);
        const int j = below(fy, _h);
        const double ax = fx - i;
        const double ay = fy - j;
        const double *s00 = corner(i, j);
        Sums r = {0., 0., 0., 0.};
        if ( (ax == 0.) && (ay == 0.) ) {
            for (int c = 0; c < nComponents; ++c) {
                r[c] = s00[c];
            }
        } else if (ay == 0.) {
            const double *s10 = corner(i + 1, j);
            for (int c = 0; c < nComponents; ++c) {
                r[c] = s00[c] + ax * (s10[c] - s00[c]);
            }
        } else if (ax == 0.) {
            const double *s01 = corner(i, j + 1);
            for (int c = 0; c < nComponents; ++c) {
                r[c] = s00[c] + ay * (s01[c] - s00[c]);
            }
        } else {
            const double *s10 = corner(i + 1, j);
            const double *s01 = corner(i, j + 1);
            const double *s11 = corner(i + 1, j + 1);
            for (int c = 0; c < nComponents; ++c) {
                r[c] = s00[c] + ax * (s10[c] - s00[c]) + ay * (s01[c] - s00[c]) + ax * ay * (s11[c] - s10[c] - s01[c] + s00[c]);
            }
        }

        return r;
    }

    Sums boxSums(double x1,
                 double y1,
                 double x2,
                 double y2) const
    {
        const Sums a = at(x2, y2);
        const Sums b = at(x1, y2);
        const Sums c = at(x2, y1);
        const Sums d = at(x1, y1);
        Sums r = {0., 0., 0., 0.};
        for (int k = 0; k < _n; ++k) {
            r[k] = a[k] - b[k] - c[k] + d[k];
        }

        return r;
    }

    // adds the non-finite pixels that [x1, x2] x [y1, y2] overlaps, per component
    void addCounts(double x1,
                   double y1,
                   double x2,
                   double y2,
                   std::array<Counts, 4> *counts) const
    {
        const int i1 = (std::max)(0, (std::min)(_w, static_cast<int>( std::floor(x1 - _bounds.x1) ) ) );
        const int i2 = (std::max)(0, (std::min)(_w, static_cast<int>( std::ceil(x2 - _bounds.x1) ) ) );
        const int j1 = (std::max)(0, (std::min)(_h, static_cast<int>( std::floor(y1 - _bounds.y1) ) ) );
        const int j2 = (std::max)(0, (std::min)(_h, static_cast<int>( std::ceil(y2 - _bounds.y1) ) ) );
        const std::int32_t *a = count(i2, j2);
        const std::int32_t *b = count(i1, j2);
        const std::int32_t *c = count(i2, j1);
        const std::int32_t *d = count(i1, j1);
        for (int k = 0; k < _n; ++k) {
            for (int t = 0; t < 3; ++t) {
                const int q = k * 3 + t;
                (*counts)[k][t] += static_cast<std::int64_t>(a[q]) - b[q] - c[q] + d[q];
            }
        }
    }

    OfxRectI _bounds = {0, 0, 0, 0};
    int _n = 0;
    int _w = 0;
    int _h = 0;
    std::vector<double> _s;
    std::vector<std::int32_t> _counts; // empty if the image has no non-finite pixel
};

// The summed-area table of a render call's source image, built the first time that a pixel needs it
// (a strided separable blur, or the Box filter with a blur), from any of the rendering threads (CP.110).
template <class PIX, int nComponents>
class LazySummedAreaTable
{
public:
    // the image of the table: set once, before rendering (DistortionProcessor::preProcess)
    void bind(const Image *img) { _img = img; }

    // the table of the bound image (built on the first call; empty if there is no image)
    const SummedAreaTable& get()
    {
        std::call_once(_once, [this]() {
            if (_img) {
                _sat.build<PIX, nComponents>(*_img);
            }
        });

        return _sat;
    }

private:
    const Image *_img = nullptr;
    std::once_flag _once;
    SummedAreaTable _sat;
};

// the mean of the source over [x1, x2] x [y1, y2] (see SummedAreaTable::integrate)
static SummedAreaTable::Sums
areaMean(const SummedAreaTable &sat,
         int nComponents,
         double x1,
         double y1,
         double x2,
         double y2,
         bool blackOutside)
{
    SummedAreaTable::Sums r = sat.integrate(x1, y1, x2, y2, blackOutside);
    const double area = (x2 - x1) * (y2 - y1);
    for (int c = 0; c < nComponents; ++c) {
        r[c] /= area;
    }

    return r;
}

// The "filter" and "clamp" template parameters allow filter-specific optimization
// by the compiler, using the same generic code for all filters.
struct Jacobian;
struct DistortionSourcePosition;
struct SeparableWeights;
template <class PIX>
struct DistortionUVPixels;

template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
class DistortionProcessor
    : public DistortionProcessorBase
{
public:
    DistortionProcessor(ImageEffect &instance)
        : DistortionProcessorBase(instance)
    {
    }

private:


    static inline double wrap(double x,
                              WrapEnum wrap)
    {
        switch (wrap) {
        default:
        case eWrapClamp:

            return x;
        case eWrapRepeat:

            return x - std::floor(x);
        case eWrapMirror: {
            double x2 = x / 2 - std::floor(x / 2);

            return (x2 <= 0.5) ? (2 * x2) : (2 - 2 * x2);
        }
        }
    }

    const PIX * getPix(unsigned channel,
                       int x,
                       int y) const
    {
        return (const PIX *)  (_planeChannels[channel].img ? _planeChannels[channel].img->getPixelAddress(x, y) : 0);
    }

    double getVal(unsigned channel,
                  const PIX* p,
                  const PIX* pp) const
    {
        if (!_planeChannels[channel].img) {
            return _planeChannels[channel].fillZero ? 0. : 1.;
        }
        if (!p) {
            return pp ? pp[_planeChannels[channel].channelIndex] : 0.;
        }

        return p[_planeChannels[channel].channelIndex];
    }

    void unpremult(double a,
                   double *u,
                   double *v) const
    {
        if ( _unpremultUV && (a != 0.) ) {
            *u /= a;
            *v /= a;
        }
    }

    void preProcess() OVERRIDE FINAL
    {
        _sat.bind(_srcImg); // before the rendering threads
        _sat2.bind( _gridWarp ? _gridWarp->sampled[1] : nullptr );
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL;

    // the stages of multiThreadProcessImages
    OfxRectI formatPixels() const;
    void readUVPixels(int x, int y, DistortionUVPixels<PIX>* px) const;
    void uvDerivatives(const DistortionUVPixels<PIX>& px, double u, double v, double* ux, double* uy, double* vx,
                       double* vy) const;
    void uvSourcePosition(int x, int y, DistortionSourcePosition* p) const;
    void lensSourcePosition(int x, int y, DistortionSourcePosition* p) const;
    bool toOriginalSource(double* sx, double* sy, Jacobian* J, Jacobian* M, Jacobian* JH) const;
    void sampleSource(DistortionSourcePosition p, const Image* srcImg, LazySummedAreaTable<PIX, nComponents>& sat,
                      double maxWidth, SeparableWeights& blurWeightsX, SeparableWeights& blurWeightsY,
                      std::vector<SummedAreaTable::Sums>& satGrid, float tmpPix[4]);
    void writePixel(float tmpPix[4], int x, int y, PIX* dstPix) const;
    void gridWarpPixel(int x, int y, const double maxWidth[2], SeparableWeights& blurWeightsX,
                       SeparableWeights& blurWeightsY, std::vector<SummedAreaTable::Sums>& satGrid, PIX* dstPix);

    // version 3: the summed-area table of the source, built by the first pixel that needs it
    LazySummedAreaTable<PIX, nComponents> _sat;
    // GridWarp's morph: the table of its second sampled image (the Destination input)
    LazySummedAreaTable<PIX, nComponents> _sat2;
};

// The derivatives of the source position (x, y) over the output position (X, Y): its columns (xx, yx)
// and (xy, yy) are the source footprints of the output pixel's sides along X and Y.
struct Jacobian
{
    double xx, xy; // dx/dX, dx/dY
    double yx, yy; // dy/dX, dy/dY
};

// the Jacobian of a composition: a(b(X)), where a is the Jacobian of a and b the one of b
static Jacobian
composeJacobians(const Jacobian &a,
                 const Jacobian &b)
{
    const Jacobian j = {
        a.xx * b.xx + a.xy * b.yx, a.xx * b.xy + a.xy * b.yy,
        a.yx * b.xx + a.yy * b.yx, a.yx * b.xy + a.yy * b.yy
    };

    return j;
}

// a footprint of one source pixel along each axis (no derivatives)
constexpr Jacobian kIdentityJacobian = {1., 0., 0., 1.};

// true if v is neither NaN nor infinite (OFX::IsNaN and OFX::IsInfinite, which no compiler option folds away)
static inline bool
isFinite(double v)
{
    return !OFX::IsNaN(v) && !OFX::IsInfinite(v);
}

// true if every entry of the footprint J is finite
static inline bool
isFinite(const Jacobian &J)
{
    return isFinite(J.xx) && isFinite(J.xy) && isFinite(J.yx) && isFinite(J.yy);
}

// The map undistort (if undistortMap) or distort of the model is on the image's branch at (x, y): both eigenvalues
// of its Jacobian J have a positive real part (det(J) > 0 and trace(J) > 0), by forward differences of the step of
// the Newton solvers (DistortionModel.cpp), where (gx, gy) is its value at (x, y). A root of the numerical inverse
// of that map where they do not is on another branch of the model, not on the one that the image continues:
// mirrored beyond a fold or a pole (det(J) <= 0), or rotated by 180 degrees, where both the radial and the
// tangential scale are negative (det(J) > 0, trace(J) < 0; e.g. PanoTools beyond r = 11^(1/3) with a = -0.1).
// On the image's branch, J is close to a positive multiple of the identity near the centre, and its real eigenvalues
// reach 0 (det(J) = 0, a fold) before they can turn negative. The twist and the lens rotation conjugate J, which
// keeps its eigenvalues; for a radial model, whose J is symmetric, a positive diagonal squeeze keeps both signs.
static bool
lensMapOnImageBranch(const DistortionModel &model,
                     bool undistortMap,
                     double x,
                     double y,
                     double gx,
                     double gy)
{
    const double h = 1e-3;
    double gx10, gy10, gx01, gy01;
    if (undistortMap) {
        model.undistort(x + h, y, &gx10, &gy10);
        model.undistort(x, y + h, &gx01, &gy01);
    } else {
        model.distort(x + h, y, &gx10, &gy10);
        model.distort(x, y + h, &gx01, &gy01);
    }
    const double det = (gx10 - gx) * (gy01 - gy) - (gx01 - gx) * (gy10 - gy);
    const double trace = (gx10 - gx) + (gy01 - gy);

    return det > 0. && trace > 0.; // false for NaN
}

// The footprint in the source of the output pixel (x, y) of LensDistortion: the Jacobian of the
// output-to-source map, by forward differences over one pixel.
// Precondition: (sx, sy) is the source position of the pixel's center, i.e. the image of (x + 0.5, y + 0.5)
// by that map (undistort for Distort, distort for Undistort), in pixels at the render scale.
// The two sides of the model are not equally cheap: one is given in closed form, the other is solved
// (distortIsNumerical(), undistortIsNumerical()). So the footprint is defined differently depending on
// which side the output-to-source map is:
// - closed form: its forward differences over one output pixel, at (x + 1.5, y + 0.5) and (x + 0.5, y + 1.5);
// - solved: the inverse of the forward differences of the closed-form side (source-to-output) over one
//   source pixel, at (sx + 1, sy) and (sx, sy + 1), from (x + 0.5, y + 0.5), so that no more inverse is
//   solved per pixel. Where that matrix is singular, the footprint is one pixel.
// If both sides are solved, both differences are solved; a solve that does not converge, or a result that
// is not finite, gives a footprint of one pixel.
static Jacobian
lensFootprint(const DistortionModel &model,
              DirectionEnum direction,
              int x,
              int y,
              double sx,
              double sy)
{
    auto finiteOrIdentity = [](const Jacobian &j) { return isFinite(j) ? j : kIdentityJacobian; };
    const bool distort = (direction == eDirectionDistort); // the output-to-source map is undistort
    // the output-to-source map and its inverse, with whether the solve (if any) converged
    auto toSource = [&](double px, double py, double *qx, double *qy) {
        return distort ? model.undistortConverged(px, py, qx, qy) : model.distortConverged(px, py, qx, qy);
    };
    auto toOutput = [&](double qx, double qy, double *px, double *py) {
        return distort ? model.distortConverged(qx, qy, px, py) : model.undistortConverged(qx, qy, px, py);
    };
    const bool toSourceIsNumerical = distort ? model.undistortIsNumerical() : model.distortIsNumerical();
    const bool toOutputIsNumerical = distort ? model.distortIsNumerical() : model.undistortIsNumerical();
    if (!toSourceIsNumerical || toOutputIsNumerical) {
        double x1, y1, x2, y2;
        if ( !toSource(x + 1.5, y + 0.5, &x1, &y1) || !toSource(x + 0.5, y + 1.5, &x2, &y2) ) {
            return kIdentityJacobian;
        }

        return finiteOrIdentity( {x1 - sx, x2 - sx, y1 - sy, y2 - sy} );
    }
    // closed form: always converged. The base is computed too (not assumed to be the pixel center), in
    // case the solve that gave (sx, sy) did not converge.
    double x0, y0, x1, y1, x2, y2;
    (void)toOutput(sx, sy, &x0, &y0);
    (void)toOutput(sx + 1., sy, &x1, &y1);
    (void)toOutput(sx, sy + 1., &x2, &y2);
    // the output position over the source one
    const Jacobian d = {x1 - x0, x2 - x0, y1 - y0, y2 - y0};
    const double det = d.xx * d.yy - d.xy * d.yx;
    // singular, or NaN: one pixel (tested before dividing: -ffinite-math-only may drop the checks after it)
    if ( !(std::abs(det) > 0.) ) {
        return kIdentityJacobian;
    }

    return finiteOrIdentity( {d.yy / det, -d.xy / det, -d.yx / det, d.xx / det} );
}

// Add blur (in source pixels) to the size of the source area sampled for an output pixel: blurX is added to
// the length of the footprint's side along x, blurY to the one along y (version 2: the same blur, in
// pixels along x; version 3 with the Box filter: the blur in square pixels). A side of zero length becomes
// that long, along the source x or y axis. The blurs are clamped to [0, maxBlur] (a NaN blur is 0, and maxBlur is
// separableMaxBlur's): a huge or infinite blur (e.g. unpremultiplied by a tiny alpha) would give an infinite or NaN
// footprint.
static Jacobian
addBlurToFootprint(const Jacobian &j,
                   double blurX,
                   double blurY,
                   double maxBlur)
{
    blurX = (blurX > 0.) ? (std::min)(blurX, maxBlur) : 0.; // also for a NaN blur
    blurY = (blurY > 0.) ? (std::min)(blurY, maxBlur) : 0.;
    if ( (blurX == 0.) && (blurY == 0.) ) {
        return j;
    }
    Jacobian r = j;
    const double nx = std::sqrt(j.xx * j.xx + j.yx * j.yx);
    if (nx > 0.) {
        const double k = (nx + blurX) / nx;
        r.xx *= k;
        r.yx *= k;
    } else {
        r.xx = blurX;
        r.yx = 0.;
    }
    const double ny = std::sqrt(j.xy * j.xy + j.yy * j.yy);
    if (ny > 0.) {
        const double k = (ny + blurY) / ny;
        r.xy *= k;
        r.yy *= k;
    } else {
        r.xy = 0.;
        r.yy = blurY;
    }

    return r;
}

// The separable blur of IDistort and STMap version 3 (the Blur Channel). The output pixel is the
// source filtered by a separable kernel: the filter's continuous kernel, stretched to wx source pixels
// along x and wy along y (the extent of the footprint, at least 1 pixel, plus the blur), and normalized.
// With a width of 1 pixel it is the filter's ordinary interpolation, so the output is continuous as the
// blur goes to 0.

// the largest source size, in pixels (for an infinite source RoD)
constexpr double kMaxSourcePixels = 1e5;

// The size of the source RoD, in pixels at the render scale (at least 1, and finite for an infinite RoD), which
// bounds the kernels (separableMaxWidth) and the blurs (separableMaxBlur). PAR: the source's (the blur is applied
// in source pixels).
static double
sourceSizePixels(const OfxRectD &srcRod,
                 const OfxPointD &renderScale,
                 double par)
{
    const double w = (srcRod.x2 - srcRod.x1) * renderScale.x / par;
    const double h = (srcRod.y2 - srcRod.y1) * renderScale.y;

    return (std::min)( (std::max)( 1., (std::max)(w, h) ), kMaxSourcePixels );
}

// the widest separable kernel, in pixels, for a source of size sourceSize (sourceSizePixels). Its cost does not
// depend on the width (at most kSeparableBlurMaxTaps taps or cells per axis); this keeps the width finite (an
// infinite or NaN footprint) and bounds LensDistortion 5's RoI margin. A wider kernel would still change the output
// (more of the repeated edge, or of the black outside).
static double
separableMaxWidth(double sourceSize)
{
    return 2 * sourceSize + 1;
}

// the largest blur of IDistort and STMap, in pixels, for a source of size sourceSize (sourceSizePixels): an unminified
// footprint (one pixel) plus this blur is the widest separable kernel, so that the blurred kernel reaches the same cap
// as a minified footprint
static double
separableMaxBlur(double sourceSize)
{
    return separableMaxWidth(sourceSize) - 1.;
}

// a cell of the strided separable blur along one axis: [lo, hi) in pixels, and its weight
struct CellSpan
{
    double lo;
    double hi;
    double weight;
    // the indices of lo and hi in SeparableWeights::edges (separableAxisEdges)
    int loEdge = 0;
    int hiEdge = 0;
};

// The weights of the separable blur along one axis: pixel first + n * stride has weight weights[n]
// (cells: the cells read with a stride, reused from pixel to pixel).
struct SeparableWeights
{
    int first = 0;
    int stride = 1;
    std::vector<double> weights;
    std::vector<CellSpan> cells;
    std::vector<double> edges; // the distinct ends of the cells, increasing (separableAxisEdges)
};

// The kernel width of the separable filter along one axis without a blur (the footprint where the map
// minifies), in source pixels: the length of the footprint's row, hypot(own, shear) (e.g. hypot(dx/dX, dx/dY)),
// at least 1 pixel (a magnified footprint is not stretched), and at most maxWidth. With a Blur Channel, see
// separableBlurWidths.
static double
separableKernelWidth(double own,
                     double shear,
                     double maxWidth)
{
    return (std::min)( (std::max)( 1., std::hypot(own, shear) ), maxWidth );
}

// true if the separable kernel of width w >= 1 (in pixels) counts as one pixel wide (kMagnifiedWidthTolerance)
static bool
separableWidthIsOnePixel(double w)
{
    return w <= 1. + kMagnifiedWidthTolerance;
}

// The kernel widths of the separable blur, in source pixels, for the footprint J and the blur (bx, by) in
// source pixels, each in [1, maxWidth]. The blur lengthens the footprint along its own axes: the blurred
// footprint B is J with |B.xx| = |J.xx| + bx and |B.yy| = |J.yy| + by. Each axis gets the length of its row of B
// (hypot(B.xx, B.xy) along x, hypot(B.yy, B.yx) along y), as without a blur (separableKernelWidth): the widths
// are continuous in J (the tests/nuke reference gives the longer row its length and the other axis the area
// of B divided by it, so its widths swap where the two rows have the same length: not copied).
static void
separableBlurWidths(const Jacobian &J,
                    double bx,
                    double by,
                    double maxWidth,
                    double *wx,
                    double *wy)
{
    const double bxx = (J.xx < 0.) ? (J.xx - bx) : (J.xx + bx);
    const double byy = (J.yy < 0.) ? (J.yy - by) : (J.yy + by);
    // at least 1 pixel (a NaN gives 1), at most maxWidth
    *wx = separableKernelWidth(bxx, J.xy, maxWidth);
    *wy = separableKernelWidth(byy, J.yx, maxWidth);
}

// the weights for a sample at c (pixel i covers [i, i+1), its center is i + 0.5) and a kernel width
// w >= 1 (in pixels), normalized; the kernel is evaluated at (i + 0.5 - c) / w
static void
separableWeights(FilterEnum filter,
                 double c,
                 double w,
                 SeparableWeights *sw)
{
    // the kernel is evaluated at the exact width and argument (the tests/nuke reference's renders match kernels
    // 64/m pixels wide for a whole m, none between 32 and 64, and arguments in 1/64 steps of the kernel's unit
    // width: precision limits that are not copied)
    // the kernel's support, in pixels: the pixel centers strictly inside it have a non-zero weight
    const double radius = filterKernelRadius(filter) * w;
    const int i0 = static_cast<int>( std::floor(c - 0.5 - radius) ) + 1;
    const int i1 = static_cast<int>( std::ceil(c - 0.5 + radius) ) - 1;
    const int n = (std::max)(1, i1 - i0 + 1);
    sw->stride = (n + kSeparableBlurMaxTaps - 1) / kSeparableBlurMaxTaps;
    // with a stride, center the taps in the support
    sw->first = i0 + ( (n - 1) % sw->stride ) / 2;
    sw->weights.clear();
    double sum = 0.;
    for (int i = sw->first; i <= i1; i += sw->stride) {
        const double k = ofxsFilterKernel( filter, (i + 0.5 - c) / w );
        sw->weights.push_back(k);
        sum += k;
    }
    if ( sw->weights.empty() || (sum == 0.) ) {
        // cannot happen for w >= 1 (the nearest pixel center is within 0.5 pixel), but be safe: the
        // pixel that contains c
        sw->first = static_cast<int>( std::floor(c) );
        sw->stride = 1;
        sw->weights.assign(1, 1.);

        return;
    }
    for (double &k : sw->weights) {
        k /= sum;
    }
}

struct SeparableEdgeSide
{
    double positive = 0.;
    double negative = 0.;
    bool anyPositive = false;
    bool anyNegative = false;
    bool anyZero = false;

    void add(double w)
    {
        if (w > 0.) {
            positive += w;
            anyPositive = true;
        } else if (w < 0.) {
            negative += w;
            anyNegative = true;
        } else {
            anyZero = true;
        }
    }

    void push(double lo, double hi, std::vector<CellSpan> *spans) const
    {
        if (anyPositive) {
            spans->push_back( CellSpan{lo, hi, positive} );
        }
        if (anyNegative) {
            spans->push_back( CellSpan{lo, hi, negative} );
        }
        if (anyZero) {
            spans->push_back( CellSpan{lo, hi, 0.} );
        }
    }
};

// The cells (spans and weights) of the taps of sw along one axis of an image covering [lo, hi), into sw.cells. The cells
// entirely outside the image all read the same thing: black (blackOutside: dropped, they add 0; *blackRead is then
// set), or the edge (merged into cells just outside, with their summed weights), so that a kernel much wider than the
// image reads few cells. The positive, the negative and the zero weights of a side are merged apart, so that the
// result is the per-cell sum, also for a non-finite edge (+inf times weights of both signs, or 0, is NaN).
static void
separableAxisCells(SeparableWeights &sw,
                   int lo,
                   int hi,
                   bool blackOutside,
                   bool *blackReadOut)
{
    bool &blackRead = *blackReadOut;
        std::vector<CellSpan> *spans = &sw.cells;
        spans->clear();
        SeparableEdgeSide below;
        SeparableEdgeSide above;
        for (std::size_t n = 0; n < sw.weights.size(); ++n) {
            const int t = sw.first + static_cast<int>(n) * sw.stride;
            // the cell of the tap: stride pixels wide, centred on the tap's pixel center
            const double ca = t + 0.5 - 0.5 * sw.stride;
            const double cb = ca + sw.stride;
            if ( (cb <= lo) || (ca >= hi) ) {
                if (blackOutside) {
                    blackRead = true;
                } else if (cb <= lo) {
                    below.add(sw.weights[n]);
                } else {
                    above.add(sw.weights[n]);
                }
                continue;
            }
            spans->push_back( CellSpan{ca, cb, sw.weights[n]} );
            blackRead = blackRead || ( blackOutside && ( (ca < lo) || (cb > hi) ) );
        }
        below.push(lo - 1., static_cast<double>(lo), spans); // the edge, repeated
        above.push(static_cast<double>(hi), hi + 1., spans);
}

// The distinct ends of the cells of sw, increasing, into sw.edges, and the indices of each cell's ends in it: the
// n cells of a kernel along an axis are contiguous, so they have n + 1 ends (the merged edge cells add at most
// 4), and the n x m cells of a sample need about (n + 1) x (m + 1) table reads at their corners, not 4 n m
static void
separableAxisEdges(SeparableWeights &sw)
{
    std::vector<double> &edges = sw.edges;
    edges.clear();
    for (const CellSpan &cell : sw.cells) {
        edges.push_back(cell.lo);
        edges.push_back(cell.hi);
    }
    std::sort( edges.begin(), edges.end() );
    edges.erase( std::unique( edges.begin(), edges.end() ), edges.end() );
    auto index = [&edges](double e) {
        return static_cast<int>( std::lower_bound(edges.begin(), edges.end(), e) - edges.begin() );
    };
    for (CellSpan &cell : sw.cells) {
        cell.loEdge = index(cell.lo);
        cell.hiEdge = index(cell.hi);
    }
}

// The range of the finite values read by separableBlurSample, per component, for clamp
struct SeparableRange
{
    double lo[4] = {0., 0., 0., 0.};
    double hi[4] = {0., 0., 0., 0.};
    bool any[4] = {false, false, false, false};

    void extend(const double *v,
                int nComponents)
    {
        for (int c = 0; c < nComponents; ++c) {
            if ( OFX::IsNaN(v[c]) || OFX::IsInfinite(v[c]) ) {
                continue;
            }
            lo[c] = any[c] ? (std::min)(lo[c], v[c]) : v[c];
            hi[c] = any[c] ? (std::max)(hi[c], v[c]) : v[c];
            any[c] = true;
        }
    }
};

// the separable blur of the source at (sx, sy), with kernel widths (wx, wy) >= 1: transparent black
// outside the source (blackOutside), or the nearest edge pixel. With a stride (a wide kernel), each tap is
// the mean of its stride x stride cell, centred on the tap's pixel center (where its weight is taken), from
// the summed-area table (built, the first time, if a stride is needed), so that a wide blur does not
// alias; the table is read once per corner of the cells (into satGrid), not four times per cell. With
// clamp, a finite result is clamped to the range of the finite values read (taps or cell means, and 0 for
// the black outside): this differs from the other filters, which clamp to their central
// neighbours. A non-finite value read gives a non-finite result (NaN, or an infinity), as without clamp,
// whatever the order of the reads.
template <class PIX, int nComponents, bool clamp>
static void
separableBlurSample(const Image *srcImg,
                    LazySummedAreaTable<PIX, nComponents> &lazySat,
                    bool blackOutside,
                    FilterEnum filter,
                    double sx,
                    double sy,
                    double wx,
                    double wy,
                    SeparableWeights &wxs,
                    SeparableWeights &wys,
                    std::vector<SummedAreaTable::Sums> &satGrid,
                    float *tmpPix)
{
    std::fill(tmpPix, tmpPix + nComponents, 0.f);
    // far outside (or NaN): transparent black, and no int overflow below
    if ( !srcImg || !srcImg->getPixelData() ||
         !(std::abs(sx) < kSeparableBlurMaxPosition) || !(std::abs(sy) < kSeparableBlurMaxPosition) ) {
        return;
    }
    const OfxRectI &b = srcImg->getBounds();
    if ( (b.x2 <= b.x1) || (b.y2 <= b.y1) ) {
        return;
    }
    separableWeights(filter, sx, wx, &wxs);
    separableWeights(filter, sy, wy, &wys);
    // a stride (a kernel wider than kSeparableBlurMaxTaps pixels) always reads cells, from the table
    const bool cells = (wxs.stride > 1) || (wys.stride > 1);
    const SummedAreaTable *sat = cells ? &lazySat.get() : nullptr;
    assert( !cells || !sat->empty() );
    double acc[4] = {0., 0., 0., 0.};
    SeparableRange range; // the range of the finite values read, for clamp
    auto extend = [&](const double *v) {
        range.extend(v, nComponents);
    };
    const double zero[4] = {0., 0., 0., 0.};
    if (cells) {
        // the cells along each axis (separableAxisCells)
        bool blackRead = false;
        separableAxisCells(wxs, b.x1, b.x2, blackOutside, &blackRead);
        separableAxisCells(wys, b.y1, b.y2, blackOutside, &blackRead);
        const std::vector<CellSpan> &xs = wxs.cells;
        const std::vector<CellSpan> &ys = wys.cells;
        if (clamp && blackRead) {
            extend(zero);
        }
        // the table at the corners of the cells: the cell sums from four grid reads each (the non-finite pixels,
        // which the table counts, go through integrate)
        const bool grid = !sat->hasNonFinite();
        if (grid) {
            separableAxisEdges(wxs);
            separableAxisEdges(wys);
            sat->cornerGrid<nComponents>(wxs.edges, wys.edges, blackOutside, &satGrid);
        }
        const std::size_t gridWidth = wxs.edges.size();
        auto cellMean = [&](const CellSpan &cx, const CellSpan &cy) {
            if (!grid) {
                return areaMean(*sat, nComponents, cx.lo, cy.lo, cx.hi, cy.hi, blackOutside);
            }
            // as SummedAreaTable::boxSums, then areaMean
            const SummedAreaTable::Sums &a = satGrid[cy.hiEdge * gridWidth + cx.hiEdge];
            const SummedAreaTable::Sums &b = satGrid[cy.hiEdge * gridWidth + cx.loEdge];
            const SummedAreaTable::Sums &c = satGrid[cy.loEdge * gridWidth + cx.hiEdge];
            const SummedAreaTable::Sums &d = satGrid[cy.loEdge * gridWidth + cx.loEdge];
            const double area = (cx.hi - cx.lo) * (cy.hi - cy.lo);
            SummedAreaTable::Sums m = {0., 0., 0., 0.};
            for (int k = 0; k < nComponents; ++k) {
                m[k] = (a[k] - b[k] - c[k] + d[k]) / area;
            }

            return m;
        };
        for (const CellSpan &cy : ys) {
            for (const CellSpan &cx : xs) {
                const SummedAreaTable::Sums m = cellMean(cx, cy);
                if (clamp) {
                    extend( m.data() );
                }
                const double wgt = cx.weight * cy.weight;
                for (int c = 0; c < nComponents; ++c) {
                    acc[c] += wgt * m[c];
                }
            }
        }
    } else {
        for (std::size_t j = 0; j < wys.weights.size(); ++j) {
            const int ty = wys.first + static_cast<int>(j) * wys.stride;
            for (std::size_t i = 0; i < wxs.weights.size(); ++i) {
                const int tx = wxs.first + static_cast<int>(i) * wxs.stride;
                const double wgt = wxs.weights[i] * wys.weights[j];
                double v[4] = {0., 0., 0., 0.};
                int x = tx;
                int y = ty;
                const bool outside = (x < b.x1) || (x >= b.x2) || (y < b.y1) || (y >= b.y2);
                if (outside && blackOutside) {
                    if (clamp) {
                        extend(zero); // the black outside is read too
                    }
                    continue;
                }
                x = (std::max)( b.x1, (std::min)(x, b.x2 - 1) );
                y = (std::max)( b.y1, (std::min)(y, b.y2 - 1) );
                const PIX *p = static_cast<const PIX *>( srcImg->getPixelAddress(x, y) );
                if (!p) {
                    continue;
                }
                for (int c = 0; c < nComponents; ++c) {
                    v[c] = p[c];
                }
                if (clamp) {
                    extend(v);
                }
                for (int c = 0; c < nComponents; ++c) {
                    acc[c] += wgt * v[c];
                }
            }
        }
    }
    for (int c = 0; c < nComponents; ++c) {
        double v = acc[c];
        // a non-finite sum stays non-finite (a NaN is not hidden by the comparisons of the clamp)
        if ( clamp && range.any[c] && !OFX::IsNaN(v) && !OFX::IsInfinite(v) ) {
            v = (std::max)( range.lo[c], (std::min)(v, range.hi[c]) );
        }
        tmpPix[c] = static_cast<float>(v);
    }
}

// the version-3 Box filter with a blur: the mean of the source over the bounding box of the footprint J
// (as ofxsFilterInterpolate2DSuper's Box), from the summed-area table, in O(1) for any blur. Outside the
// image: black (blackOutside), else the nearest edge pixel (edge repeat, as ofxsFilterIntegrate2d).
template <class PIX, int nComponents>
static void
boxBlurSample(LazySummedAreaTable<PIX, nComponents> &lazySat,
              bool blackOutside,
              double sx,
              double sy,
              const Jacobian &J,
              float *tmpPix)
{
    std::fill(tmpPix, tmpPix + nComponents, 0.f);
    const double hx = 0.5 * ( std::abs(J.xx) + std::abs(J.xy) );
    const double hy = 0.5 * ( std::abs(J.yx) + std::abs(J.yy) );
    if ( !(hx > 0.) || !(hy > 0.) ||
         !(std::abs(sx) < kSeparableBlurMaxPosition) || !(std::abs(sy) < kSeparableBlurMaxPosition) ) {
        return;
    }
    const SummedAreaTable &sat = lazySat.get();
    if ( sat.empty() ) {
        return;
    }
    const SummedAreaTable::Sums m = areaMean(sat, nComponents, sx - hx, sy - hy, sx + hx, sy + hy, blackOutside);
    for (int c = 0; c < nComponents; ++c) {
        tmpPix[c] = static_cast<float>(m[c]);
    }
}

// The source position of an output pixel and its footprint there, before the upstream (concatenated) transform:
// the first stage of DistortionProcessor::multiThreadProcessImages (uvSourcePosition, lensSourcePosition)
struct DistortionSourcePosition
{
    double sx = 0., sy = 0.; // the source position, in pixels at the render scale
    Jacobian S = kIdentityJacobian; // its derivatives over the output position (unused by Impulse)
    double a = 1.; // the UV alpha (IDistort and STMap)
    double blur = 0.; // the Blur Channel, in full-scale (square, in version 3) pixels (IDistort and STMap)
    bool noInverse = false; // LensDistortion 5: no source position (the model has no inverse there)
    bool modelFootprint = false; // LensDistortion 5: the footprint from the model, M (stretches the filter)
    Jacobian M = kIdentityJacobian;
};

// The UV pixels around an output pixel (IDistort and STMap): at the pixel (c) and at its next (xn, yn) and previous
// (xp, yp) neighbours along x and y, for U, V and the UV alpha (null where there is no pixel)
template <class PIX>
struct DistortionUVPixels
{
    const PIX *u, *u_xn, *u_xp, *u_yn, *u_yp;
    const PIX *v, *v_xn, *v_xp, *v_yn, *v_yp;
    const PIX *a, *a_xn, *a_xp, *a_yn, *a_yp;
};

// The pixels of the source format (the ones it covers entirely): STMap maps the UV range [0, 1] to it
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
OfxRectI
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::formatPixels() const
{
    const OfxRectI r = { int(std::ceil(_format.x1)), int(std::ceil(_format.y1)),
                         int(std::floor(_format.x2)), int(std::floor(_format.y2)) };

    return r;
}

// Reads the UV pixels around (x, y); a channel that comes from the same image as another shares its pixels
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::readUVPixels(int x,
                                                                                    int y,
                                                                                    DistortionUVPixels<PIX>* px) const
{
    px->u    = getPix(eUVChannelU, x, y  );
    px->u_xn = getPix(eUVChannelU, x + 1, y  );
    px->u_xp = getPix(eUVChannelU, x - 1, y  );
    px->u_yn = getPix(eUVChannelU, x, y + 1);
    px->u_yp = getPix(eUVChannelU, x, y - 1);
    if (_planeChannels[eUVChannelV].img == _planeChannels[eUVChannelU].img) {
        px->v    = px->u;
        px->v_xn = px->u_xn;
        px->v_xp = px->u_xp;
        px->v_yn = px->u_yn;
        px->v_yp = px->u_yp;
    } else {
        px->v =    getPix(eUVChannelV, x, y  );
        px->v_xn = getPix(eUVChannelV, x + 1, y  );
        px->v_xp = getPix(eUVChannelV, x - 1, y  );
        px->v_yn = getPix(eUVChannelV, x, y + 1);
        px->v_yp = getPix(eUVChannelV, x, y - 1);
    }
    if (_planeChannels[eUVChannelAlpha].img == _planeChannels[eUVChannelU].img) {
        px->a = px->u;
        px->a_xn = px->u_xn;
        px->a_xp = px->u_xp;
        px->a_yn = px->u_yn;
        px->a_yp = px->u_yp;
    } else if (_planeChannels[eUVChannelAlpha].img == _planeChannels[eUVChannelV].img) {
        px->a = px->v;
        px->a_xn = px->v_xn;
        px->a_xp = px->v_xp;
        px->a_yn = px->v_yn;
        px->a_yp = px->v_yp;
    } else {
        px->a =    getPix(eUVChannelAlpha, x, y  );
        px->a_xn = getPix(eUVChannelAlpha, x + 1, y  );
        px->a_xp = getPix(eUVChannelAlpha, x - 1, y  );
        px->a_yn = getPix(eUVChannelAlpha, x, y + 1);
        px->a_yp = getPix(eUVChannelAlpha, x, y - 1);
    }
}

// The derivatives of the UV (u, v at the pixel, unpremultiplied) over the output position, from the UV of the
// neighbours, before the UV scale and offset.
// Version 3: central differences, one-sided where a neighbour has no UV (beyond the edge of the UV image, or, with
// Premultiplied, a UV alpha of 0: its UV of 0 would give a footprint as large as the UV value at the edge of an
// object over a transparent background), and 0 where neither has one.
// Version 2: central differences (a missing neighbour is the pixel itself).
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::uvDerivatives(const DistortionUVPixels<PIX>& px,
                                                                                     double u,
                                                                                     double v,
                                                                                     double* ux,
                                                                                     double* uy,
                                                                                     double* vx,
                                                                                     double* vy) const
{
    if (_uvBehaviour == eUVBehaviourV3) {
        // the UV of a neighbour, if it has one
        struct NeighbourUV
        {
            bool ok;
            double u, v;
        };
        auto neighbour = [&](const PIX* pU, const PIX* pV, const PIX* pA) {
            NeighbourUV n = { true, getVal(eUVChannelU, pU, px.u), getVal(eUVChannelV, pV, px.v) };
            // no pixel there (beyond the UV image) in the U or V image, when it is connected
            n.ok = ( !_planeChannels[eUVChannelU].img || pU ) && ( !_planeChannels[eUVChannelV].img || pV );
            if (_unpremultUV) {
                const double na = getVal(eUVChannelAlpha, pA, px.a);
                n.ok = n.ok && (!_planeChannels[eUVChannelAlpha].img || pA) && (na != 0.);
                unpremult(na, &n.u, &n.v);
            }

            return n;
        };
        // the derivative of c from its next (n) and previous (p) neighbours
        auto derivative = [](double c, bool okn, double n, bool okp, double p) {
            return (okn && okp) ? (n - p) / 2. : okn ? (n - c) : okp ? (c - p) : 0.;
        };
        const NeighbourUV xn = neighbour(px.u_xn, px.v_xn, px.a_xn);
        const NeighbourUV xp = neighbour(px.u_xp, px.v_xp, px.a_xp);
        const NeighbourUV yn = neighbour(px.u_yn, px.v_yn, px.a_yn);
        const NeighbourUV yp = neighbour(px.u_yp, px.v_yp, px.a_yp);
        *ux = derivative(u, xn.ok, xn.u, xp.ok, xp.u);
        *vx = derivative(v, xn.ok, xn.v, xp.ok, xp.v);
        *uy = derivative(u, yn.ok, yn.u, yp.ok, yp.u);
        *vy = derivative(v, yn.ok, yn.v, yp.ok, yp.v);
    } else {
        double u_xn = getVal(eUVChannelU, px.u_xn, px.u);
        double u_yn = getVal(eUVChannelU, px.u_yn, px.u);
        double v_xn = getVal(eUVChannelV, px.v_xn, px.v);
        double v_yn = getVal(eUVChannelV, px.v_yn, px.v);
        double u_xp = getVal(eUVChannelU, px.u_xp, px.u);
        double u_yp = getVal(eUVChannelU, px.u_yp, px.u);
        double v_xp = getVal(eUVChannelV, px.v_xp, px.v);
        double v_yp = getVal(eUVChannelV, px.v_yp, px.v);
        if (_unpremultUV) {
            unpremult(getVal(eUVChannelAlpha, px.a_xn, px.a), &u_xn, &v_xn);
            unpremult(getVal(eUVChannelAlpha, px.a_yn, px.a), &u_yn, &v_yn);
            unpremult(getVal(eUVChannelAlpha, px.a_xp, px.a), &u_xp, &v_xp);
            unpremult(getVal(eUVChannelAlpha, px.a_yp, px.a), &u_yp, &v_yp);
        }
        *ux = (u_xn - u_xp) / 2.;
        *vx = (v_xn - v_xp) / 2.;
        *uy = (u_yn - u_yp) / 2.;
        *vy = (v_yn - v_yp) / 2.;
    }
}

// IDistort and STMap: the source position of the output pixel (x, y) from its UV (scaled and offset, unpremultiplied
// with Premultiplied), and its derivatives from the UV of the neighbours (computed before STMap's wrap).
// STMap maps the UV range [0, 1] to the source format; IDistort adds the UV, in pixels, to the pixel's center (U in
// square pixels in version 3, divided by the PAR, _uPar).
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::uvSourcePosition(int x,
                                                                                        int y,
                                                                                        DistortionSourcePosition* p) const
{
    DistortionUVPixels<PIX> px;
    readUVPixels(x, y, &px);
    double u = getVal(eUVChannelU, px.u, nullptr);
    double v = getVal(eUVChannelV, px.v, nullptr);
    p->a = getVal(eUVChannelAlpha, px.a, nullptr);
    unpremult(p->a, &u, &v);
    if (filter != eFilterImpulse) {
        // in full-scale (square, in version 3) pixels: scaled in sampleSource
        p->blur = getVal(eUVChannelBlur, getPix(eUVChannelBlur, x, y), nullptr);
        if ( _unpremultUV && (p->a != 0.) ) {
            p->blur /= p->a;
        }
    }
    double ux, uy, vx, vy;
    uvDerivatives(px, u, v, &ux, &uy, &vx, &vy);
    u = (u - _uOffset) * _uScale; // IDistort 3: in square pixels, divided by _uPar below
    ux *= _uScale / _uPar;
    uy *= _uScale / _uPar;
    v = (v - _vOffset) * _vScale;
    vx *= _vScale;
    vy *= _vScale;
    if (plugin == eDistortionPluginSTMap) {
        const OfxRectI f = formatPixels();
        // wrap u and v
        u = wrap(u, _uWrap);
        v = wrap(v, _vWrap);
        p->sx = f.x1 + u * (f.x2 - f.x1);
        p->sy = f.y1 + v * (f.y2 - f.y1);         // 0,0 corresponds to the lower left corner of the first pixel
        // scale gradients by (srcx2 - srcx1)
        if (filter != eFilterImpulse) {
            p->S.xx = ux * (f.x2 - f.x1);
            p->S.xy = uy * (f.x2 - f.x1);
            p->S.yx = vx * (f.y2 - f.y1);
            p->S.yy = vy * (f.y2 - f.y1);
        }
    } else {
        assert(plugin == eDistortionPluginIDistort);
        // 0,0 corresponds to the lower left corner of the first pixel, so we have to add 0.5
        // (x,y) = (0,0) and (u,v) = (0,0) means to pick color at (0.5,0.5)
        // IDistort 3: U in square pixels, divided by the PAR (_uPar is 1 in version 2, where
        // this is x + u + 0.5)
        p->sx = x + u / _uPar + 0.5;
        p->sy = y + v + 0.5;
        if (filter != eFilterImpulse) {
            p->S.xx = 1 + ux;
            p->S.xy = uy;
            p->S.yx = vx;
            p->S.yy = 1 + vy;
        }
    }
}

// LensDistortion: the source position of the output pixel (x, y) from the model (undistort for Distort, distort for
// Undistort; they take pixel coordinates, not divided by the render scale). S stays one source pixel: the filter's
// ordinary interpolation; version 5 samples with the model's footprint M instead (lensFootprint), where it minifies.
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::lensSourcePosition(int x,
                                                                                          int y,
                                                                                          DistortionSourcePosition* p) const
{
    assert(_distortionModel);
    const DistortionModel& model = *_distortionModel;
    const bool distort = (_direction == eDirectionDistort); // the output-to-source map is undistort
    if (_lensBehaviour == LensBehaviour::eV5) {
        // version 5: transparent black where the model has no inverse at this output pixel: where the
        // output-to-source map is solved (distort for Undistort with most models, undistort for Distort with
        // PanoTools) and its solver does not converge, or converges to a root on a mirrored or rotated branch of
        // the model, where the closed-form map is not on the image's branch (lensMapOnImageBranch(): det > 0 and
        // trace > 0; e.g. Nuke K1 0.5, K2 -0.02, beyond the pole of its radial factor). No source position maps
        // to this output pixel there, so there is nothing to sample. This only happens with extreme parameters
        // (beyond a fold or a pole of the model, e.g. a strong K2, or a Scale of 0.5 with a Twist, near the
        // corners). The branch test is the one that the RoD of the other direction makes where it solves the same
        // map (lensDistortionRoDEdges()).
        p->noInverse = distort ? !model.undistortConverged(x + 0.5, y + 0.5, &p->sx, &p->sy) :
                                 !model.distortConverged(x + 0.5, y + 0.5, &p->sx, &p->sy);
        if ( !p->noInverse && (distort ? model.undistortIsNumerical() : model.distortIsNumerical()) ) {
            // the closed-form map, the inverse of the solved one, at the root
            double cx, cy;
            if (distort) {
                model.distort(p->sx, p->sy, &cx, &cy);
            } else {
                model.undistort(p->sx, p->sy, &cx, &cy);
            }
            p->noInverse = !lensMapOnImageBranch(model, /*undistortMap=*/ !distort, p->sx, p->sy, cx, cy);
        }
    } else if (distort) {
        model.undistort(x + 0.5, y + 0.5, &p->sx, &p->sy);
    } else {
        model.distort(x + 0.5, y + 0.5, &p->sx, &p->sy);
    }
    // version 5: the footprint from the model (Impulse is a point sample by definition)
    p->modelFootprint = (_lensBehaviour == LensBehaviour::eV5) && !p->noInverse &&
                        (_outputMode != eOutputModeSTMap) && (filter != eFilterImpulse);
    if (p->modelFootprint) {
        p->M = lensFootprint(*_distortionModel, _direction, x, y, p->sx, p->sy);
    }
}

// The source position (*sx, *sy) through the inverse of the upstream (concatenated) transform, into the original
// source, and the footprints J and M with it (*JH: the Jacobian of that inverse). Returns false where the position
// goes to infinity (nothing to sample).
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
bool
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::toOriginalSource(double* sx,
                                                                                        double* sy,
                                                                                        Jacobian* J,
                                                                                        Jacobian* M,
                                                                                        Jacobian* JH) const
{
    const Matrix3x3 & H = _srcTransformInverse;
    double transformedx = H(0,0) * *sx + H(0,1) * *sy + H(0,2);
    double transformedy = H(1,0) * *sx + H(1,1) * *sy + H(1,2);
    double transformedz = H(2,0) * *sx + H(2,1) * *sy + H(2,2);
    // z * z (the Jacobian below) underflows for |z| < 1.5e-154: such a point is at infinity
    // too (a z of that magnitude never occurs with a non-degenerate transform)
    if (std::abs(transformedz) < 1e-150) {
        // no infinite sentinel: it would be fed to the filter (floor, int conversion, inf - inf)
        return false;
    }
    *sx = transformedx / transformedz;
    *sy = transformedy / transformedz;
    if (filter != eFilterImpulse) {
        // the footprint in the original source: the Jacobian of the inverse upstream
        // transform, times the footprint in the transformed source
        const double z2 = transformedz * transformedz;
        JH->xx = (H(0,0) * transformedz - transformedx * H(2,0)) / z2;
        JH->xy = (H(0,1) * transformedz - transformedx * H(2,1)) / z2;
        JH->yx = (H(1,0) * transformedz - transformedy * H(2,0)) / z2;
        JH->yy = (H(1,1) * transformedz - transformedy * H(2,1)) / z2;
        *J = composeJacobians(*JH, *J);
        // LensDistortion 5: the footprint in the original source, so that a minifying
        // upstream transform also stretches the filter
        *M = composeJacobians(*JH, *M);
    }

    return true;
}

// The output of the pixel whose source position is p, before the mask and the mix: the source filtered over the
// footprint (or, with the STMap Output Mode, the UV of the position). The footprint of the output pixel in the
// source, before the upstream transform, is in the pixels of the image that this effect sees (the transformed
// source). Version 2 adds the blur to it; version 3 blurs with the separable kernel (not with Box, which integrates
// the footprint, there the blur is also added to it). Without a blur, the footprint stretches the filter where it is
// wider than one pixel (where the map minifies): the model's (LensDistortion 5), or the UV derivatives' (IDistort
// and STMap 3). Impulse stays a point sample.
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::sampleSource(DistortionSourcePosition p,
                                                                                    const Image* srcImg,
                                                                                    LazySummedAreaTable<PIX, nComponents>& sat,
                                                                                    double maxWidth,
                                                                                    SeparableWeights& blurWeightsX,
                                                                                    SeparableWeights& blurWeightsY,
                                                                                    std::vector<SummedAreaTable::Sums>& satGrid,
                                                                                    float tmpPix[4])
{
    double sx = p.sx, sy = p.sy;
    Jacobian M = p.M;
    const double maxBlur = separableMaxBlur(_sourceSize);
    Jacobian J = kIdentityJacobian;
    Jacobian JH = kIdentityJacobian; // the Jacobian of the inverse upstream transform
    // the blur along x and y, in pixels at the render scale, in [0, maxBlur]: the blur value times Blur Scale,
    // where that product is positive (a negative Blur Scale blurs the pixels whose blur value is negative, as
    // the reference does); a negative product is no blur, NaN too (the reference also renders products from
    // -2 to 0 unblurred, but below -2 renders as a blur of -2 minus the product: a documented difference, not
    // copied)
    const double bx = (p.blur * _blurScaleX > 0.) ? (std::min)(p.blur * _blurScaleX, maxBlur) : 0.;
    const double by = (p.blur * _blurScaleY > 0.) ? (std::min)(p.blur * _blurScaleY, maxBlur) : 0.;
    const bool blurred = (bx > 0.) || (by > 0.);
    const bool v3 = (_uvBehaviour == eUVBehaviourV3);
    const bool separableBlur = v3 && blurred && (filter != eFilterImpulse) && (filter != eFilterBox);
    const bool boxBlur = v3 && blurred && (filter == eFilterBox) && srcImg;
    if (filter != eFilterImpulse) {
        J = separableBlur ? p.S : addBlurToFootprint(p.S, bx, by, maxBlur);
    }
    bool atInfinity = p.noInverse; // the source position is at infinity (or none): nothing to sample
    if (!_transformIsIdentity) {
        atInfinity = !toOriginalSource(&sx, &sy, &J, &M, &JH) || atInfinity;
    }
    const bool uvPlugin = (plugin == eDistortionPluginSTMap || plugin == eDistortionPluginIDistort);
    const bool uvFootprint = v3 && !blurred && (filter != eFilterImpulse) && uvPlugin;
    const Jacobian &F = p.modelFootprint ? M : J;
    // the widths of the separable kernel (in source pixels): the blurred footprint (IDistort and
    // STMap 3 with a blur), or the unblurred footprint above
    double wx = 1., wy = 1.;
    if (separableBlur) {
        separableBlurWidths(J, std::abs(JH.xx) * bx + std::abs(JH.xy) * by,
                            std::abs(JH.yx) * bx + std::abs(JH.yy) * by, maxWidth, &wx, &wy);
    } else if (p.modelFootprint || uvFootprint) {
        wx = separableKernelWidth(F.xx, F.xy, maxWidth);
        wy = separableKernelWidth(F.yy, F.yx, maxWidth);
    }
    const bool stretched = (p.modelFootprint || uvFootprint) && !separableBlur && ( (wx > 1.) || (wy > 1.) ) && srcImg;
    // IDistort and STMap 3 without a blur, with a kernel filter or Box (#467): the map magnifies when the
    // kernel widths are at most one pixel, within kMagnifiedWidthTolerance (a footprint up to 1 + 1/127
    // pixels wide, e.g. 1.0000001 from the float rounding of an identity map). Where it
    // magnifies, the filter interpolates at the sample position; where it minifies, the filter's
    // kernel is stretched over the footprint, as the Blur Channel's. Box takes the mean over the
    // footprint in both cases, as with a blur.
    const bool uvMagnified = uvFootprint && separableWidthIsOnePixel(wx) && separableWidthIsOnePixel(wy);
    if ( v3 && uvPlugin && (filter == eFilterImpulse) ) {
        // Impulse takes the pixel that contains the position plus a tie-break for float UV maps
        // aimed at pixel edges (#467, nearestPixelTieBreak): a sample less than 1e-4 pixel (or the
        // position times FLT_EPSILON) before a pixel edge takes the next pixel
        sx = nearestPixelTieBreak(sx);
        sy = nearestPixelTieBreak(sy);
    }
    if ( (_uvBehaviour == eUVBehaviourV3) && _unpremultUV && (p.a == 0.) && uvPlugin ) {
        // premultiplied UV with a zero alpha: no UV (version 2 multiplies by the alpha, which also
        // gives transparent black)
        std::fill(tmpPix, tmpPix + 4, 0.f);
    } else if (atInfinity) {
        // transparent black, as Transform3x3 gives for z == 0 (Transform3x3 also gives black for z < 0,
        // behind the camera, which this code does not test). Also u = v = 0, with a transparent STMap alpha.
        std::fill(tmpPix, tmpPix + 4, 0.f);
    } else if (_outputMode == eOutputModeSTMap) {
        // 0,0 corresponds to the lower left corner of the first pixel. The format may be less
        // than one pixel wide or high (srcx2 == srcx1): then u (or v) is 0.
        const OfxRectI f = formatPixels();
        tmpPix[0] = (f.x2 != f.x1) ? (sx - f.x1) / (f.x2 - f.x1) : 0.; // u
        tmpPix[1] = (f.y2 != f.y1) ? (sy - f.y1) / (f.y2 - f.y1) : 0.; // v
        tmpPix[2] = 1.; // a
        tmpPix[3] = 1.; // be opaque
    } else {
        if ( (filter == eFilterImpulse) ||
             ( (filter == eFilterBox) && !( isFinite(sx) && isFinite(sy) && isFinite(J) && isFinite(F) ) ) ) {
            // Box with a NaN or infinite position or footprint (a NaN or infinite UV or blur): the per-pixel
            // interpolation, which is NaN-safe (black, or the edge pixel without Black Outside), as with the
            // other filters. ofxsFilterInterpolate2DSuper's Box would integrate a NaN area and read out of
            // bounds, and boxBlurSample would give the summed-area table an infinite box.
            ofxsFilterInterpolate2D<PIX, nComponents, filter, clamp>(sx, sy, srcImg, _blackOutside, tmpPix);
        } else if ( uvMagnified && (filter != eFilterBox) ) {
            // (Box goes on to the footprint mean, as version 2 and Transform do: ofxsFilterInterpolate2DSuper
            // for a footprint of at most one pixel, boxBlurSample beyond; ofxsFilterInterpolate2D's Box is
            // the nearest pixel)
            ofxsFilterInterpolate2D<PIX, nComponents, filter, clamp>(sx, sy, srcImg, _blackOutside, tmpPix);
        } else if ( boxBlur || (stretched && (filter == eFilterBox)) ) {
            boxBlurSample<PIX, nComponents>(sat, _blackOutside, sx, sy, boxBlur ? J : F, tmpPix);
        } else if (separableBlur || stretched) {
            // with a clamping filter, the separable kernel clamps to the range of all its taps (the
            // ordinary interpolation: of its neighbours), so the output may change slightly where
            // the footprint becomes wider than one pixel
            separableBlurSample<PIX, nComponents, clamp>(srcImg, sat, _blackOutside, filter, sx, sy,
                                                         wx, wy, blurWeightsX, blurWeightsY, satGrid, tmpPix);
        } else {
            ofxsFilterInterpolate2DSuper<PIX, nComponents, filter, clamp>(sx, sy, J.xx, J.xy, J.yx, J.yy, srcImg, _blackOutside, tmpPix);
        }
        if (_uvBehaviour == eUVBehaviourV2) {
            // version 2 multiplies the output by the UV alpha
            for (unsigned c = 0; c < nComponents; ++c) {
                tmpPix[c] *= p.a;
            }
        }
    }
}

// The output pixel at (x, y): tmpPix masked and mixed with the source, the unprocessed channels being the source's
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::writePixel(float tmpPix[4],
                                                                                  int x,
                                                                                  int y,
                                                                                  PIX* dstPix) const
{
    // the new versions' Clamp (eFilterClampNegative), on the image only: the U and V of the STMap output mode keep
    // their sign
    if ( _clipNegative && (_outputMode == eOutputModeImage) ) {
        ofxsFilterClipNegative(tmpPix, nComponents);
    }
    ofxsMaskMix<PIX, nComponents, maxValue, true>(tmpPix, x, y, _srcImg, _doMasking, _maskImg, (float)_mix, _maskInvert, dstPix,
                                                  /*maskFringe=*/ false, _maskClamp);
    // copy back original values from unprocessed channels
    if (nComponents == 1) {
        if (!_processA) {
            const PIX *srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
            dstPix[0] = srcPix ? srcPix[0] : PIX();
        }
    } else if ( (nComponents == 3) || (nComponents == 4) ) {
        const PIX *srcPix = 0;
        if ( !_processR || !_processG || !_processB || ( !_processA && (nComponents == 4) ) ) {
            srcPix = (const PIX *)  (_srcImg ? _srcImg->getPixelAddress(x, y) : 0);
        }
        if (!_processR) {
            dstPix[0] = srcPix ? srcPix[0] : PIX();
        }
        if (!_processG) {
            dstPix[1] = srcPix ? srcPix[1] : PIX();
        }
        if (!_processB) {
            dstPix[2] = srcPix ? srcPix[2] : PIX();
        }
        if ( !_processA && (nComponents == 4) ) {
            dstPix[3] = srcPix ? srcPix[3] : PIX();
        }
    }
}

// GridWarp's output pixel at (x, y) (GridWarpRender.h): where a destination triangle covers it, each sampled image
// filtered at the pixel's source position in it, with the triangle's Jacobian as the footprint (as LensDistortion 5's
// model footprint: the kernel is stretched where the warp minifies), and the two dissolved by the morph's Mix; else the
// background. Then Clamp, Background Mix (towards the background), and the mask, which dissolves the result with the
// unwarped Source; the unprocessed channels are the Source's.
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::gridWarpPixel(int x,
                                                                                     int y,
                                                                                     const double maxWidth[2],
                                                                                     SeparableWeights& blurWeightsX,
                                                                                     SeparableWeights& blurWeightsY,
                                                                                     std::vector<SummedAreaTable::Sums>& satGrid,
                                                                                     PIX* dstPix)
{
    const GridWarpRenderArgs& g = *_gridWarp;
    auto pixelOf = [x, y](const Image* img) {
        return img ? static_cast<const PIX*>( img->getPixelAddress(x, y) ) : nullptr;
    };
    float bg[4] = {0.f, 0.f, 0.f, 0.f};
    if ( const PIX* b = pixelOf(g.background) ) {
        for (int c = 0; c < nComponents; ++c) {
            bg[c] = static_cast<float>(b[c]);
        }
    }
    float out[4] = {0.f, 0.f, 0.f, 0.f};
    const int32_t t = g.map->triangleAt(x, y);
    if (t < 0) {
        std::copy(bg, bg + 4, out);
    } else {
        // with a morph, the images of a weight of 0 are not sampled (their infinite or NaN values don't leak in)
        const bool sample[2] = { !g.morph || (g.morphMix != 1.), g.morph && (g.morphMix != 0.) };
        float tmp[2][4] = { {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f} };
        for (int i = 0; i < 2; ++i) {
            if (!sample[i] || !g.sampled[i]) {
                continue; // not sampled, or a disconnected input: transparent black
            }
            const GridWarpMesh::Affine& m = g.map->toSource[i][t];
            DistortionSourcePosition p;
            const double X = x + 0.5, Y = y + 0.5;
            p.sx = m.a * X + m.b * Y + m.c;
            p.sy = m.d * X + m.e * Y + m.f;
            // the footprint of the triangle (Impulse is a point sample)
            p.modelFootprint = (filter != eFilterImpulse);
            p.M = {m.a, m.b, m.d, m.e};
            sampleSource(p, g.sampled[i], (i == 0) ? _sat : _sat2, maxWidth[i], blurWeightsX, blurWeightsY, satGrid, tmp[i]);
        }
        for (int c = 0; c < nComponents; ++c) {
            out[c] = (sample[0] && sample[1]) ? static_cast<float>( (1. - g.morphMix) * tmp[0][c] + g.morphMix * tmp[1][c] ) :
                     sample[0] ? tmp[0][c] : tmp[1][c];
        }
    }
    if (_clipNegative) {
        ofxsFilterClipNegative(out, nComponents);
    }
    if (g.backgroundMix == 1.) {
        std::copy(bg, bg + 4, out); // the background alone (an infinite warped value doesn't make NaN)
    } else if (g.backgroundMix != 0.) {
        for (int c = 0; c < nComponents; ++c) {
            out[c] = static_cast<float>( out[c] + g.backgroundMix * (bg[c] - out[c]) );
        }
    }
    // the mask: m x the result + (1 - m) x the unwarped Source, with Invert and Fringe (a NaN mask is 0, a missing
    // image or pixel 0)
    const PIX* srcPix = pixelOf(g.srcImg);
    float weight = 1.f;
    if (g.doMasking) {
        const PIX* maskPix = pixelOf(g.maskImg);
        const float m = maskPix ? clampToFloatRange(maskPix[g.maskComponent] / float(maxValue)) : 0.f;
        weight = ofxsMaskClampedWeight(OFX::IsNaN(m) ? 0.f : m, g.maskInvert, g.maskFringe, 1.f, MaskClampEnum::eMaskClampWeight);
    }
    detail::ofxsMixPixByWeight<PIX, nComponents, maxValue>(out, srcPix, weight, dstPix);
    // the unprocessed channels are the Source's
    const bool process[4] = { (nComponents == 1) ? g.processA : g.processR, g.processG, g.processB, g.processA };
    for (int c = 0; c < nComponents; ++c) {
        if (!process[c]) {
            dstPix[c] = srcPix ? srcPix[c] : PIX();
        }
    }
} // gridWarpPixel

// Each output pixel, in three stages: its source position and footprint (uvSourcePosition or lensSourcePosition),
// the source filtered there (sampleSource), and the output (writePixel)
template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin, FilterEnum filter, bool clamp>
void
DistortionProcessor<PIX, nComponents, maxValue, plugin, filter, clamp>::multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs)
{
    unused(rs);
    assert(nComponents == 1 || nComponents == 3 || nComponents == 4);
    assert(_dstImg);
    assert(!(plugin == eDistortionPluginSTMap || plugin == eDistortionPluginIDistort) || _planeChannels.size() == eUVChannelCount);

    const double maxWidth = separableMaxWidth(_sourceSize); // the widest separable kernel
    float tmpPix[4] = {0.f, 0.f, 0.f, 0.f};
    SeparableWeights blurWeightsX, blurWeightsY; // reused by the separable blur
    std::vector<SummedAreaTable::Sums> satGrid; // reused by the separable blur's cells
    for (int y = procWindow.y1; y < procWindow.y2; y++) {
        if ( _effect.abort() ) {
            break;
        }

        PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);

        if (plugin == eDistortionPluginGridWarp) {
            const double maxWidths[2] = { separableMaxWidth(_gridWarp->sourceSize[0]), separableMaxWidth(_gridWarp->sourceSize[1]) };
            for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
                gridWarpPixel(x, y, maxWidths, blurWeightsX, blurWeightsY, satGrid, dstPix);
            }
            continue;
        }
        for (int x = procWindow.x1; x < procWindow.x2; x++, dstPix += nComponents) {
            if (_passThrough) {
                // the source pixel, whatever the filter (the edge pixel outside the source without Black Outside)
                const OfxRectI b = _srcImg ? _srcImg->getBounds() : OfxRectI{0, 0, 0, 0};
                const PIX* srcPix = nullptr;
                if ( (b.x1 < b.x2) && (b.y1 < b.y2) ) {
                    const int sx = _blackOutside ? x : (std::max)( b.x1, (std::min)(x, b.x2 - 1) );
                    const int sy = _blackOutside ? y : (std::max)( b.y1, (std::min)(y, b.y2 - 1) );
                    if ( (b.x1 <= sx) && (sx < b.x2) && (b.y1 <= sy) && (sy < b.y2) ) {
                        srcPix = static_cast<const PIX*>( _srcImg->getPixelAddress(sx, sy) );
                    }
                }
                for (int c = 0; c < nComponents; ++c) {
                    tmpPix[c] = srcPix ? static_cast<float>(srcPix[c]) : 0.f;
                }
                writePixel(tmpPix, x, y, dstPix);
                continue;
            }
            DistortionSourcePosition p;
            if (plugin == eDistortionPluginLensDistortion) {
                lensSourcePosition(x, y, &p);
            } else {
                uvSourcePosition(x, y, &p);
            }
            sampleSource(p, _srcImg, _sat, maxWidth, blurWeightsX, blurWeightsY, satGrid, tmpPix);
            writePixel(tmpPix, x, y, dstPix);
        }
    }
} // multiThreadProcessImages


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class InputImagesHolder_RAII;
struct Distortion3DEParams;

class DistortionPlugin
    : public MultiPlane::MultiPlaneEffect
    , public LensAnalysisEffect
{
public:
    /** @brief ctor */
    DistortionPlugin(OfxImageEffectHandle handle,
                     int majorVersion,
                     DistortionPluginEnum plugin)
        : MultiPlane::MultiPlaneEffect(handle)
        , _majorVersion(majorVersion)
        , _maskClamp( ofxsMaskClampFromMajor(majorVersion, (plugin == eDistortionPluginLensDistortion) ?
                                             kVersionLensDistortionMaskClamp : kVersionMaskClamp) )
        , _dstClip(NULL)
        , _srcClip(NULL)
        , _uvClip(NULL)
        , _maskClip(NULL)
        , _processR(NULL)
        , _processG(NULL)
        , _processB(NULL)
        , _processA(NULL)
        , _uvChannels()
        , _unpremultUV(NULL)
        , _blurScale(nullptr)
        , _uvOffset(NULL)
        , _uvScale(NULL)
        , _uWrap(NULL)
        , _vWrap(NULL)
        , _extent(NULL)
        , _format(NULL)
        , _formatSize(NULL)
        , _formatPar(NULL)
        , _btmLeft(NULL)
        , _size(NULL)
        , _recenter(NULL)
        , _distortionModel(NULL)
        , _direction(NULL)
        , _outputMode(NULL)
        , _k1(NULL)
        , _k2(NULL)
        , _center(NULL)
        , _lens(nullptr)
        , _squeeze(nullptr)
        , _twist(nullptr)
        , _anamorphicScale(nullptr)
        , _asymmetric(nullptr)
        , _pfFile(NULL)
        , _pfReload(NULL)
        , _pfC3(NULL)
        , _pfC5(NULL)
        , _pfSqueeze(NULL)
        , _pfP(NULL)
        , _xa_fov_unit(NULL)
        , _ya_fov_unit(NULL)
        , _xb_fov_unit(NULL)
        , _yb_fov_unit(NULL)
        , _fl_cm(NULL)
        , _fd_cm(NULL)
        , _w_fb_cm(NULL)
        , _h_fb_cm(NULL)
        , _x_lco_cm(NULL)
        , _y_lco_cm(NULL)
        , _pa(NULL)
        , _ld(NULL)
        , _sq(NULL)
        , _cx(NULL)
        , _cy(NULL)
        , _qu(NULL)
        , _c2(NULL)
        , _u1(NULL)
        , _v1(NULL)
        , _c4(NULL)
        , _u3(NULL)
        , _v3(NULL)
        , _phi(NULL)
        , _b(NULL)
        , _cx02(NULL)
        , _cy02(NULL)
        , _cx22(NULL)
        , _cy22(NULL)
        , _cx04(NULL)
        , _cy04(NULL)
        , _cx24(NULL)
        , _cy24(NULL)
        , _cx44(NULL)
        , _cy44(NULL)
        , _a4phi(NULL)
        , _a4sqx(NULL)
        , _a4sqy(NULL)
        , _cx06(NULL)
        , _cy06(NULL)
        , _cx26(NULL)
        , _cy26(NULL)
        , _cx46(NULL)
        , _cy46(NULL)
        , _cx66(NULL)
        , _cy66(NULL)
        , _c6(NULL)
        , _c8(NULL)
        , _pta(NULL)
        , _ptb(NULL)
        , _ptc(NULL)
        , _ptd(NULL)
        , _pte(NULL)
        , _ptg(NULL)
        , _ptt(NULL)
        , _filter(NULL)
        , _clamp(NULL)
        , _deringing(NULL)
        , _blackOutside(NULL)
        , _cropToFormat(NULL)
        , _useRoD(NULL)
        , _mix(NULL)
        , _maskApply(NULL)
        , _maskInvert(NULL)
        , _plugin(plugin)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGB ||
                             _dstClip->getPixelComponents() == ePixelComponentRGBA ||
                             _dstClip->getPixelComponents() == ePixelComponentAlpha) );
        _srcClip = getContext() == eContextGenerator ? NULL : fetchClip(kOfxImageEffectSimpleSourceClipName);
        assert( (!_srcClip && getContext() == eContextGenerator) ||
                ( _srcClip && (!_srcClip->isConnected() || _srcClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _srcClip->getPixelComponents() == ePixelComponentRGBA ||
                               _srcClip->getPixelComponents() == ePixelComponentAlpha) ) );
        if ( (_plugin == eDistortionPluginIDistort) || (_plugin == eDistortionPluginSTMap) ) {
            _uvClip = fetchClip(kClipUV);
            assert( _uvClip && (!_uvClip->isConnected() || _uvClip->getPixelComponents() == ePixelComponentRGB || _uvClip->getPixelComponents() == ePixelComponentRGBA || _uvClip->getPixelComponents() == ePixelComponentAlpha) );
        }
        _maskClip = fetchClip(getContext() == eContextPaint ? "Brush" : "Mask");
        assert(!_maskClip || !_maskClip->isConnected() || _maskClip->getPixelComponents() == ePixelComponentAlpha);
        _processR = fetchBooleanParam(kParamProcessR);
        _processG = fetchBooleanParam(kParamProcessG);
        _processB = fetchBooleanParam(kParamProcessB);
        _processA = fetchBooleanParam(kParamProcessA);
        assert(_processR && _processG && _processB && _processA);
        if ( (plugin == eDistortionPluginIDistort) || (plugin == eDistortionPluginSTMap) ) {
            setAlphaOnlyRedIsAlpha(_majorVersion < kPluginVersionAlphaOnlyRedIs0);
            _uvChannels[eUVChannelU] = fetchChoiceParam(kParamChannelU);
            _uvChannels[eUVChannelV] = fetchChoiceParam(kParamChannelV);
            _uvChannels[eUVChannelAlpha] = fetchChoiceParam(kParamChannelA);
            _uvChannels[eUVChannelBlur] = fetchChoiceParam(kParamChannelBlur);
            if (gIsMultiPlaneV1 || gIsMultiPlaneV2) {
                // each menu keeps its selected option when the input loses that layer (keepMissingOption): the
                // render then fails, rather than reading the option that the host selects in its place (Natron
                // 2.6 selects the menu's default)
                {
                    FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                    args.dependsClips.push_back(_uvClip);
                    fetchDynamicMultiplaneChoiceParameter(kParamChannelU, args);
                }
                {
                    FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                    args.dependsClips.push_back(_uvClip);
                    fetchDynamicMultiplaneChoiceParameter(kParamChannelV, args);
                }
                {
                    FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                    args.dependsClips.push_back(_uvClip);
                    fetchDynamicMultiplaneChoiceParameter(kParamChannelA, args);
                }
                {
                    FetchChoiceParamOptions args = FetchChoiceParamOptions::createFetchChoiceParamOptionsForInputChannel(/*keepMissingOption=*/ true);
                    args.dependsClips.push_back(_uvClip);
                    fetchDynamicMultiplaneChoiceParameter(kParamChannelBlur, args);
                }
        
                onAllParametersFetched();
            }
            _unpremultUV = fetchBooleanParam(kParamChannelUnpremultUV);
            _blurScale = fetchDoubleParam(kParamBlurScale);
            _uvOffset = fetchDouble2DParam(kParamUVOffset);
            _uvScale = fetchDouble2DParam(kParamUVScale);
            assert(_uvChannels[eUVChannelU] && _uvChannels[eUVChannelV] && _uvChannels[eUVChannelAlpha] && _uvChannels[eUVChannelBlur] && _unpremultUV &&
                   _blurScale && _uvOffset && _uvScale);
            if (plugin == eDistortionPluginSTMap) {
                _uWrap = fetchChoiceParam(kParamWrapU);
                _vWrap = fetchChoiceParam(kParamWrapV);
                assert(_uWrap && _vWrap);
            }
        } else {
            std::fill(_uvChannels, _uvChannels + eUVChannelCount, nullptr);
        }

        /* if (gIsMultiPlane) {
             _outputLayer = fetchChoiceParam(kParamOutputChannels);
             _outputLayerStr = fetchStringParam(kParamOutputChannelsChoice);
             assert(_outputLayer && _outputLayerStr);
           }*/
        if (_plugin == eDistortionPluginLensDistortion) {
            _extent = fetchChoiceParam(kParamGeneratorExtent);
            _format = fetchChoiceParam(kParamGeneratorFormat);
            _formatSize = fetchInt2DParam(kParamGeneratorSize);
            _formatPar= fetchDoubleParam(kParamGeneratorPAR);
            _btmLeft = fetchDouble2DParam(kParamRectangleInteractBtmLeft);
            _size = fetchDouble2DParam(kParamRectangleInteractSize);
            _recenter = fetchPushButtonParam(kParamGeneratorCenter);

            _distortionModel = fetchChoiceParam(kParamDistortionModel);
            _direction = fetchChoiceParam(kParamDistortionDirection);
            _outputMode = fetchChoiceParam(kParamDistortionOutputMode);

            // Nuke
            _k1 = fetchDoubleParam(kParamK1);
            _k2 = fetchDoubleParam(kParamK2);
            _center = fetchDouble2DParam(kParamCenter);
            _squeeze = fetchDoubleParam(kParamSqueeze);
            _asymmetric = fetchDouble2DParam(kParamAsymmetric);
            assert(_k1 && _k2 && _center && _squeeze && _asymmetric);
            if ( paramExists(kParamLens) ) {
                _lens = fetchChoiceParam(kParamLens);
                assert(_lens);
            }
            if ( paramExists(kParamTwist) ) {
                _twist = fetchDoubleParam(kParamTwist);
                _anamorphicScale = fetchDouble2DParam(kParamAnamorphicScale);
                assert(_twist && _anamorphicScale);
            }

            // PFBarrel
            _pfFile = fetchStringParam(kParamPFFile);
            if ( paramExists(kParamPFFileReload) ) {
                _pfReload = fetchPushButtonParam(kParamPFFileReload);
            }
            _pfC3 = fetchDoubleParam(kParamPFC3);
            _pfC5 = fetchDoubleParam(kParamPFC5);
            _pfSqueeze = fetchDoubleParam(kParamPFSqueeze);
            _pfP = fetchDouble2DParam(kParamPFP);

            // 3DEqualizer
            _xa_fov_unit = fetchDoubleParam(kParam3DE4_xa_fov_unit);
            _ya_fov_unit = fetchDoubleParam(kParam3DE4_ya_fov_unit);
            _xb_fov_unit = fetchDoubleParam(kParam3DE4_xb_fov_unit);
            _yb_fov_unit = fetchDoubleParam(kParam3DE4_yb_fov_unit);
            _fl_cm = fetchDoubleParam(kParam3DE4_focal_length_cm);
            _fd_cm = fetchDoubleParam(kParam3DE4_custom_focus_distance_cm);
            _w_fb_cm = fetchDoubleParam(kParam3DE4_filmback_width_cm);
            _h_fb_cm = fetchDoubleParam(kParam3DE4_filmback_height_cm);
            _x_lco_cm = fetchDoubleParam(kParam3DE4_lens_center_offset_x_cm);
            _y_lco_cm = fetchDoubleParam(kParam3DE4_lens_center_offset_y_cm);
            _pa = fetchDoubleParam(kParam3DE4_pixel_aspect);

            // 3DEclassic
            _ld = fetchDoubleParam(kParam3DEDistortion);
            _sq = fetchDoubleParam(kParam3DEAnamorphicSqueeze);
            _cx = fetchDoubleParam(kParam3DECurvatureX);
            _cy = fetchDoubleParam(kParam3DECurvatureY);
            _qu = fetchDoubleParam(kParam3DEQuarticDistortion);

            // 3DEStandard
            _c2 = fetchDoubleParam(kParam3DEDistortionDegree2);
            _u1 = fetchDoubleParam(kParam3DEUDegree2);
            _v1 = fetchDoubleParam(kParam3DEVDegree2);
            _c4 = fetchDoubleParam(kParam3DEQuarticDistortionDegree4);
            _u3 = fetchDoubleParam(kParam3DEUDegree4);
            _v3 = fetchDoubleParam(kParam3DEVDegree4);
            _phi = fetchDoubleParam(kParam3DEPhiCylindricDirection);
            _b = fetchDoubleParam(kParam3DEBCylindricBending);

            // 3DEAnamorphic4
            _cx02 = fetchDoubleParam(kParam3DECx02Degree2);
            _cy02 = fetchDoubleParam(kParam3DECy02Degree2);
            _cx22 = fetchDoubleParam(kParam3DECx22Degree2);
            _cy22 = fetchDoubleParam(kParam3DECy22Degree2);
            _cx04 = fetchDoubleParam(kParam3DECx04Degree4);
            _cy04 = fetchDoubleParam(kParam3DECy04Degree4);
            _cx24 = fetchDoubleParam(kParam3DECx24Degree4);
            _cy24 = fetchDoubleParam(kParam3DECy24Degree4);
            _cx44 = fetchDoubleParam(kParam3DECx44Degree4);
            _cy44 = fetchDoubleParam(kParam3DECy44Degree4);
            _a4phi = fetchDoubleParam(kParam3DELensRotation);
            _a4sqx = fetchDoubleParam(kParam3DESqueezeX);
            _a4sqy = fetchDoubleParam(kParam3DESqueezeY);

            // 3DEAnamorphic6
            _cx06 = fetchDoubleParam(kParam3DECx06Degree6);
            _cy06 = fetchDoubleParam(kParam3DECy06Degree6);
            _cx26 = fetchDoubleParam(kParam3DECx26Degree6);
            _cy26 = fetchDoubleParam(kParam3DECy26Degree6);
            _cx46 = fetchDoubleParam(kParam3DECx46Degree6);
            _cy46 = fetchDoubleParam(kParam3DECy46Degree6);
            _cx66 = fetchDoubleParam(kParam3DECx66Degree6);
            _cy66 = fetchDoubleParam(kParam3DECy66Degree6);

            // 3DEFishEye8
            _c6 = fetchDoubleParam(kParam3DEDegree6);
            _c8 = fetchDoubleParam(kParam3DEDegree8);

            // PanoTools
            _pta = fetchDoubleParam(kParamPanoToolsA);
            _ptb = fetchDoubleParam(kParamPanoToolsB);
            _ptc = fetchDoubleParam(kParamPanoToolsC);
            _ptd = fetchDoubleParam(kParamPanoToolsD);
            _pte = fetchDoubleParam(kParamPanoToolsE);
            _ptg = fetchDoubleParam(kParamPanoToolsG);
            _ptt = fetchDoubleParam(kParamPanoToolsT);
            assert(_pta && _ptb && _ptc && _ptd && _pte && _ptg && _ptt);

            if (_majorVersion >= kPluginVersionLensDistortion5) {
                _analysis = std::make_unique<LensAnalysis>(*this, *this);
            }
        }
        _filter = fetchChoiceParam(kParamFilterType);
        _clamp = fetchBooleanParam(kParamFilterClamp);
        if ( paramExists(kParamFilterDeringing) ) {
            // the new versions (eFilterClampNegative, FilterClampEnum)
            _deringing = fetchBooleanParam(kParamFilterDeringing);
        }
        _blackOutside = fetchBooleanParam(kParamFilterBlackOutside);
        assert(_filter && _clamp && _blackOutside);
        if ( paramExists(kParamCropToFormat) ) {
            _cropToFormat = fetchBooleanParam(kParamCropToFormat);
            assert(_cropToFormat);
        } else {
            assert( !paramExists(kParamCropToFormat) );
        }
        if ( paramExists(kParamUseRoD) ) {
            _useRoD = fetchBooleanParam(kParamUseRoD);
            assert(_useRoD);
        } else {
            assert( !paramExists(kParamUseRoD) );
        }
        _mix = fetchDoubleParam(kParamMix);
        _maskApply = ( ofxsMaskIsAlwaysConnected( OFX::getImageEffectHostDescription() ) && paramExists(kParamMaskApply) ) ? fetchBooleanParam(kParamMaskApply) : 0;
        _maskInvert = fetchBooleanParam(kParamMaskInvert);
        assert(_mix && _maskInvert);


        // finally
        syncPrivateData();
        // Hosts that ignore normalised defaults (e.g. Resolve) give the normalised values as is: convert
        // the ones that still equal their default (#236, see ofxsParamHelpers.h). Last, since
        // setValue() may call changedParam().
        if (_plugin == eDistortionPluginLensDistortion) {
            // the size only if the position is untouched too: (1,1) may be a deliberate one-pixel rectangle
            if ( ofxsDenormaliseUntouchedDefault(*this, *_btmLeft, /*isPosition=*/true) ) {
                ofxsDenormaliseUntouchedDefault(*this, *_size, /*isPosition=*/false);
            }
        }
    }


private:
    // override the roi call
    OfxRectD getLensDistortionRoI(const RegionsOfInterestArguments &args);
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;
    bool getLensDistortionRoD(const RegionOfDefinitionArguments &args, OfxRectD &rod);
    void cropLensDistortionRoD(double time, const OfxPointD& renderScale, const OfxRectD& rodPixel,
                               const OfxRectD& srcRodPixel, OfxRectD* rod);
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /* the union of the connected inputs' frame ranges, in the general context */
    virtual bool getTimeDomain(OfxRangeD &range) OVERRIDE FINAL;
#ifdef OFX_EXTENSIONS_NUKE
    virtual OfxStatus getClipComponents(const ClipComponentsArguments& args, ClipComponentsSetter& clipComponents) OVERRIDE FINAL;
#endif

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /* internal render function */
    template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin>
    void renderInternalForBitDepth(const RenderArguments &args);

    template <int nComponents, DistortionPluginEnum plugin>
    void renderInternal(const RenderArguments &args, BitDepthEnum dstBitDepth);

    /* set up and run a processor */
    void setupAndProcess(DistortionProcessorBase &, const RenderArguments &args);
    void fetchUVPlanes(const RenderArguments &args, InputImagesHolder_RAII* imagesHolder,
                       std::vector<InputPlaneChannel>* planeChannels);
    void fetchUVChannels(const RenderArguments &args, InputImagesHolder_RAII* imagesHolder,
                         std::vector<InputPlaneChannel>* planeChannels);
    bool getBlackOutside(double time, const Image* src) const;
    OfxRectD getRenderFormat(double time, const OfxPointD& renderScale);

    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    bool lensModelIsIdentity(double time) const;
    FilterClampEnum clampMode() const;
    bool clipsNegative(double time) const;
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;

    /** @brief called when a param has just had its value changed */
    void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    void changedClip(const InstanceChangedArgs &args, const std::string &clipName) OVERRIDE FINAL
    {
        MultiPlaneEffect::changedClip(args, clipName);
        if (_analysis) {
            _analysis->updateEnabled(); // Detect, Find Lines and Snap to Edge need a Source
        }
    }

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        updateVisibility();
    }

    void updateVisibility();

    // LensAnalysisEffect: what the analysis of version 5 needs
    LensAnalysis* getLensAnalysis() const OVERRIDE FINAL { return _analysis.get(); }
    LensModels::Model getLensModel() const OVERRIDE FINAL;
    OfxRectD getLensFormat(double time, double* par) OVERRIDE FINAL;
    bool isLensUndistorted(double time) const OVERRIDE FINAL;
    Clip* getLensSource() const OVERRIDE FINAL { return ( _srcClip && _srcClip->isConnected() ) ? _srcClip : nullptr; }

    Distortion3DEParams get3DEParams(double time) const;
    DistortionModel* newModelNuke(const OfxRectD& format, const OfxPointD& renderScale, double time);
    DistortionModel* newModelPFBarrel(const OfxRectD& format, const OfxPointD& renderScale, double time);
    DistortionModel* newModel3DEClassic(const OfxRectD& format, const OfxPointD& renderScale, double time);
    DistortionModel* newModel3DEAnamorphic6(const OfxRectD& format, const OfxPointD& renderScale, double time);
    DistortionModel* newModel3DEFishEye8(const OfxRectD& format, const OfxPointD& renderScale, double time);
    DistortionModel* newModel3DEStandard(const OfxRectD& format, const OfxPointD& renderScale, double time);
    DistortionModel* newModel3DEAnamorphic4(const OfxRectD& format, const OfxPointD& renderScale, double time);
    DistortionModel* newModelPanoTools(const OfxRectD& format, const OfxPointD& renderScale, double time);

    DistortionModel* getDistortionModel(const OfxRectD& format, const OfxPointD& renderScale, double time);

    bool getLensDistortionFormat(double time, const OfxPointD& renderScale, OfxRectD *format, double *par);

    void getInputClipFormat(Clip *clip,
                            const double time,
                            double* par,
                            OfxRectD* rect) const;

    void getInputClipFormatI(Clip *clip,
                             const double time,
                             double* par,
                             OfxRectI* rect) const;

private:
    int _majorVersion;
    const MaskClampEnum _maskClamp; // the mask clamp of this major version (IDistort and STMap 3, LensDistortion 5)

    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_srcClip;
    Clip *_uvClip;
    Clip *_maskClip;
    BooleanParam* _processR;
    BooleanParam* _processG;
    BooleanParam* _processB;
    BooleanParam* _processA;
    ChoiceParam* _uvChannels[eUVChannelCount]; // indexed by UVChannelEnum
    BooleanParam* _unpremultUV;
    DoubleParam* _blurScale;
    Double2DParam *_uvOffset;
    Double2DParam *_uvScale;
    ChoiceParam* _uWrap;
    ChoiceParam* _vWrap;

    ///////////////////
    // LensDistortion

    // format params
    ChoiceParam* _extent;
    ChoiceParam* _format;
    Int2DParam* _formatSize;
    DoubleParam* _formatPar;
    Double2DParam* _btmLeft;
    Double2DParam* _size;
    PushButtonParam *_recenter;

    ChoiceParam* _distortionModel;
    ChoiceParam* _direction;
    ChoiceParam* _outputMode;

    // Nuke
    DoubleParam* _k1;
    DoubleParam* _k2;
    Double2DParam* _center;
    ChoiceParam* _lens; // version 5 and later, else nullptr
    DoubleParam* _squeeze;
    DoubleParam* _twist; // version 5 and later, else nullptr
    Double2DParam* _anamorphicScale; // version 5 and later, else nullptr
    Double2DParam* _asymmetric;

    // PFBarrel
    StringParam* _pfFile;
    PushButtonParam* _pfReload;
    DoubleParam* _pfC3;
    DoubleParam* _pfC5;
    DoubleParam* _pfSqueeze;
    Double2DParam* _pfP;

    // 3DEqualizer
    // fov parameters
    DoubleParam* _xa_fov_unit;
    DoubleParam* _ya_fov_unit;
    DoubleParam* _xb_fov_unit;
    DoubleParam* _yb_fov_unit;
    // seven builtin parameters
    DoubleParam* _fl_cm;
    DoubleParam* _fd_cm;
    DoubleParam* _w_fb_cm;
    DoubleParam* _h_fb_cm;
    DoubleParam* _x_lco_cm;
    DoubleParam* _y_lco_cm;
    DoubleParam* _pa;
    // 3DEClassic model
    DoubleParam* _ld;
    DoubleParam* _sq;
    DoubleParam* _cx;
    DoubleParam* _cy;
    DoubleParam* _qu;
    // 3DEStandard model
    DoubleParam* _c2;
    DoubleParam* _u1;
    DoubleParam* _v1;
    DoubleParam* _c4;
    DoubleParam* _u3;
    DoubleParam* _v3;
    DoubleParam* _phi;
    DoubleParam* _b;
    // 3DEAnamorphic4 model
    DoubleParam* _cx02;
    DoubleParam* _cy02;
    DoubleParam* _cx22;
    DoubleParam* _cy22;
    DoubleParam* _cx04;
    DoubleParam* _cy04;
    DoubleParam* _cx24;
    DoubleParam* _cy24;
    DoubleParam* _cx44;
    DoubleParam* _cy44;
    DoubleParam* _a4phi;
    DoubleParam* _a4sqx;
    DoubleParam* _a4sqy;

    // 3DEAnamorphic6 model
    DoubleParam* _cx06;
    DoubleParam* _cy06;
    DoubleParam* _cx26;
    DoubleParam* _cy26;
    DoubleParam* _cx46;
    DoubleParam* _cy46;
    DoubleParam* _cx66;
    DoubleParam* _cy66;

    // 3DEFishEye8 model
    DoubleParam* _c6;
    DoubleParam* _c8;

    // PanoTools model
    DoubleParam* _pta;
    DoubleParam* _ptb;
    DoubleParam* _ptc;
    DoubleParam* _ptd;
    DoubleParam* _pte;
    DoubleParam* _ptg;
    DoubleParam* _ptt;

    ChoiceParam* _filter;
    BooleanParam* _clamp;
    // NULL in the obsolete versions (eFilterClampSourceRange); its presence selects eFilterClampNegative
    BooleanParam* _deringing;
    BooleanParam* _blackOutside;
    BooleanParam* _cropToFormat;
    BooleanParam* _useRoD;
    DoubleParam* _mix;
    BooleanParam* _maskApply;
    BooleanParam* _maskInvert;
    DistortionPluginEnum _plugin;
    std::unique_ptr<LensAnalysis> _analysis; // LensDistortion 5, else null
};


void
DistortionPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    //We have to do this because the processing code does not support varying components for uvClip and srcClip
    PixelComponentEnum dstPixelComps = getDefaultOutputClipComponents();

    if (_srcClip) {
        clipPreferences.setClipComponents(*_srcClip, dstPixelComps);
    }
    if (getContext() == eContextGeneral) {
        // "all input clips may be remapped, as can the output clip" (ofxClipPreferences.rst): the Output
        // does not depend on the host's default (the UV channel selectors below are inputs only)
        clipPreferences.setClipComponents(*_dstClip, dstPixelComps);
    }
    if (gIsMultiPlaneV2 && _uvClip) {
        MultiPlaneEffect::getClipPreferences(clipPreferences);
    }
    if (_plugin == eDistortionPluginLensDistortion) {
        OfxRectD format;
        double par;
        OfxPointD rs1 = {1., 1.};

        // we pass 0 as time, since anyway the input RoD is never used, thanks to the test on the return value
        bool setFormat = getLensDistortionFormat(0, rs1, &format, &par);
        if (setFormat) {
            OfxRectI formatI;
            // round to nearest
            formatI.x1 = std::floor(format.x1 + 0.5);
            formatI.y1 = std::floor(format.y1 + 0.5);
            formatI.x2 = std::floor(format.x2 + 0.5);
            formatI.y2 = std::floor(format.y2 + 0.5);
            // in pixels of the output PAR, which the host chooses (getLensDistortionFormat())
            clipPreferences.setOutputFormat(formatI);
        }
    } else if ( _plugin == eDistortionPluginSTMap && _uvClip && _uvClip->isConnected() ) {
        double par;
        OfxRectI uvFormat;
        getInputClipFormatI(_uvClip, 0., &par, &uvFormat);
        clipPreferences.setOutputFormat(uvFormat);
        // the output has the pixels of UV. Only if the host supports multiple clip PARs: "If a host
        // indicates that it can support multiple pixel aspect ratios, then it will allow the plugin to
        // explicitly set the output clip's aspect ratio" (ofxImageEffect.h); otherwise all the clips
        // have the same PAR
        if (getImageEffectHostDescription()->supportsMultipleClipPARs) {
            clipPreferences.setPixelAspectRatio(*_dstClip, par);
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */


class InputImagesHolder_RAII
{
    std::vector<Image*> images;

public:

    InputImagesHolder_RAII()
        : images()
    {
    }

    void appendImage(Image* img)
    {
        images.push_back(img);
    }

    ~InputImagesHolder_RAII()
    {
        for (std::size_t i = 0; i < images.size(); ++i) {
            delete images[i];
        }
    }

    // owns the images: not copyable (C.21)
    InputImagesHolder_RAII(const InputImagesHolder_RAII&) = delete;
    InputImagesHolder_RAII& operator=(const InputImagesHolder_RAII&) = delete;
};


////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from
static
int
getChannelIndex(InputChannelEnum e,
                PixelComponentEnum comps)
{
    int retval;

    switch (e) {
    case eInputChannelR: {
        if (
#ifdef OFX_EXTENSIONS_NATRON
            comps == ePixelComponentXY ||
#endif
            comps == ePixelComponentRGB || comps == ePixelComponentRGBA) {
            retval = 0;
        } else {
            retval = -1;
        }
        break;
    }
    case eInputChannelG: {
        if (
#ifdef OFX_EXTENSIONS_NATRON
            comps == ePixelComponentXY ||
#endif
            comps == ePixelComponentRGB || comps == ePixelComponentRGBA) {
            retval = 1;
        } else {
            retval = -1;
        }
        break;
    }
    case eInputChannelB: {
        if ( ( comps == ePixelComponentRGB) || ( comps == ePixelComponentRGBA) ) {
            retval = 2;
        } else {
            retval = -1;
        }
        break;
    }
    case eInputChannelA: {
        if (comps == ePixelComponentAlpha) {
            return 0;
        } else if (comps == ePixelComponentRGBA) {
            retval = 3;
        } else {
            retval = -1;
        }
        break;
    }
    case eInputChannel0:
    case eInputChannel1:
    default: {
        retval = -1;
        break;
    }
    } // switch

    return retval;
} // getChannelIndex

// renderScale should be:
// 1,1 when calling from getRoD
// rs when calling from getRoI
// The parameters that the 3DE models share: the field of view (the unit square's corners), the focal length, the focus
// distance, the filmback, the lens center offset and the pixel aspect, as the 3DE4 Lens Distortion Plugin Kit takes them
struct Distortion3DEParams
{
    double xa_fov_unit, ya_fov_unit, xb_fov_unit, yb_fov_unit;
    double fl_cm, fd_cm;
    double w_fb_cm, h_fb_cm;
    double x_lco_cm, y_lco_cm;
    double pa;
};

Distortion3DEParams
DistortionPlugin::get3DEParams(double time) const
{
    Distortion3DEParams c;
    c.xa_fov_unit = _xa_fov_unit->getValueAtTime(time);
    c.ya_fov_unit = _ya_fov_unit->getValueAtTime(time);
    c.xb_fov_unit = _xb_fov_unit->getValueAtTime(time);
    c.yb_fov_unit = _yb_fov_unit->getValueAtTime(time);
    c.fl_cm = _fl_cm->getValueAtTime(time);
    c.fd_cm = _fd_cm->getValueAtTime(time);
    c.w_fb_cm = _w_fb_cm->getValueAtTime(time);
    c.h_fb_cm = _h_fb_cm->getValueAtTime(time);
    c.x_lco_cm = _x_lco_cm->getValueAtTime(time);
    c.y_lco_cm = _y_lco_cm->getValueAtTime(time);
    c.pa = _pa->getValueAtTime(time);

    return c;
}

// LensDistortion: the radial (K1, K2) model with a squeeze, an asymmetric distortion and, from version 4, a twist and
// an anamorphic scale about the center, on format (pixels) at time
DistortionModel*
DistortionPlugin::newModelNuke(const OfxRectD& format,
                               const OfxPointD& renderScale,
                               double time)
{
    unused(renderScale); // (the model is in pixels at the render scale through format)
    double par = 1.;
    if (_srcClip) {
        par = _srcClip->getPixelAspectRatio();
    }
    DistortionModelNukeParams params;
    params.k1 = _k1->getValueAtTime(time);
    params.k2 = _k2->getValueAtTime(time);
    _center->getValueAtTime(time, params.cx, params.cy);
    // the model's preconditions: squeeze and scale at least 0.001 (the tests/nuke reference takes a
    // scale of 0 or less as 0, a degenerate map)
    params.squeeze = (std::max)(0.001, _squeeze->getValueAtTime(time));
    _asymmetric->getValueAtTime(time, params.ax, params.ay);
    if (_twist) {
        params.twist = _twist->getValueAtTime(time);
        _anamorphicScale->getValueAtTime(time, params.scaleX, params.scaleY);
        params.scaleX = (std::max)(0.001, params.scaleX);
        params.scaleY = (std::max)(0.001, params.scaleY);
    }
    // version 5: a spherical lens has no squeeze, twist, anamorphic scale or asymmetric distortion (a value that
    // is not an option, from a corrupt project, is Anamorphic: every param applies, as in version 4)
    if ( _lens && (_lens->getValueAtTime(time) == (int)eLensTypeSpherical) ) {
        params.squeeze = 1.;
        params.ax = params.ay = 0.;
        params.twist = 0.;
        params.scaleX = params.scaleY = 1.;
    }
    return new DistortionModelNuke(format, par, params);
}

// LensDistortion: the PFBarrel model (cubic and quintic radial terms C3 and C5 about the point P, with a squeeze), on format (pixels) at time
DistortionModel*
DistortionPlugin::newModelPFBarrel(const OfxRectD& format,
                                   const OfxPointD& renderScale,
                                   double time)
{
    //double par = 1.;
    //if (_srcClip) {
    //    par = _srcClip->getPixelAspectRatio();
    //}
    double c3 = _pfC3->getValueAtTime(time);
    double c5 = _pfC5->getValueAtTime(time);
    double xp, yp;
    _pfP->getValueAtTime(time, xp, yp);
    double squeeze = _pfSqueeze->getValueAtTime(time);
    return new DistortionModelPFBarrel(format,
                                       renderScale,
                                       //par,
                                       c3,
                                       c5,
                                       xp,
                                       yp,
                                       squeeze);
}

// LensDistortion: the 3DE Classic model (distortion, anamorphic squeeze, curvature and quartic distortion), on format (pixels) at time
DistortionModel*
DistortionPlugin::newModel3DEClassic(const OfxRectD& format,
                                     const OfxPointD& renderScale,
                                     double time)
{
    const Distortion3DEParams c = get3DEParams(time);
    double ld = _ld->getValueAtTime(time);
    double sq = _sq->getValueAtTime(time);
    double cx = _cx->getValueAtTime(time);
    double cy = _cy->getValueAtTime(time);
    double qu = _qu->getValueAtTime(time);
    return new DistortionModel3DEClassic(format,
                                         renderScale,
                                         c.xa_fov_unit,
                                         c.ya_fov_unit,
                                         c.xb_fov_unit,
                                         c.yb_fov_unit,
                                         c.fl_cm,
                                         c.fd_cm,
                                         c.w_fb_cm,
                                         c.h_fb_cm,
                                         c.x_lco_cm,
                                         c.y_lco_cm,
                                         c.pa,
                                         ld,
                                         sq,
                                         cx,
                                         cy,
                                         qu);
}

// LensDistortion: the 3DE Anamorphic degree 6 model, on format (pixels) at time
DistortionModel*
DistortionPlugin::newModel3DEAnamorphic6(const OfxRectD& format,
                                         const OfxPointD& renderScale,
                                         double time)
{
    const Distortion3DEParams c = get3DEParams(time);
    double cx02 = _cx02->getValueAtTime(time);
    double cy02 = _cy02->getValueAtTime(time);
    double cx22 = _cx22->getValueAtTime(time);
    double cy22 = _cy22->getValueAtTime(time);
    double cx04 = _cx04->getValueAtTime(time);
    double cy04 = _cy04->getValueAtTime(time);
    double cx24 = _cx24->getValueAtTime(time);
    double cy24 = _cy24->getValueAtTime(time);
    double cx44 = _cx44->getValueAtTime(time);
    double cy44 = _cy44->getValueAtTime(time);
    double cx06 = _cx06->getValueAtTime(time);
    double cy06 = _cy06->getValueAtTime(time);
    double cx26 = _cx26->getValueAtTime(time);
    double cy26 = _cy26->getValueAtTime(time);
    double cx46 = _cx46->getValueAtTime(time);
    double cy46 = _cy46->getValueAtTime(time);
    double cx66 = _cx66->getValueAtTime(time);
    double cy66 = _cy66->getValueAtTime(time);
    return new DistortionModel3DEAnamorphic6(format,
                                             renderScale,
                                             c.xa_fov_unit,
                                             c.ya_fov_unit,
                                             c.xb_fov_unit,
                                             c.yb_fov_unit,
                                             c.fl_cm,
                                             c.fd_cm,
                                             c.w_fb_cm,
                                             c.h_fb_cm,
                                             c.x_lco_cm,
                                             c.y_lco_cm,
                                             c.pa,
                                             cx02,
                                             cy02,
                                             cx22,
                                             cy22,
                                             cx04,
                                             cy04,
                                             cx24,
                                             cy24,
                                             cx44,
                                             cy44,
                                             cx06,
                                             cy06,
                                             cx26,
                                             cy26,
                                             cx46,
                                             cy46,
                                             cx66,
                                             cy66);
}

// LensDistortion: the 3DE Radial Fisheye degree 8 model, on format (pixels) at time
DistortionModel*
DistortionPlugin::newModel3DEFishEye8(const OfxRectD& format,
                                      const OfxPointD& renderScale,
                                      double time)
{
    const Distortion3DEParams c = get3DEParams(time);
    double c2 = _c2->getValueAtTime(time);
    double c4 = _c4->getValueAtTime(time);
    double c6 = _c6->getValueAtTime(time);
    double c8 = _c8->getValueAtTime(time);
    return new DistortionModel3DEFishEye8(format,
                                          renderScale,
                                          c.xa_fov_unit,
                                          c.ya_fov_unit,
                                          c.xb_fov_unit,
                                          c.yb_fov_unit,
                                          c.fl_cm,
                                          c.fd_cm,
                                          c.w_fb_cm,
                                          c.h_fb_cm,
                                          c.x_lco_cm,
                                          c.y_lco_cm,
                                          c.pa,
                                          c2,
                                          c4,
                                          c6,
                                          c8);
}

// LensDistortion: the 3DE Radial Standard degree 4 model, on format (pixels) at time
DistortionModel*
DistortionPlugin::newModel3DEStandard(const OfxRectD& format,
                                      const OfxPointD& renderScale,
                                      double time)
{
    const Distortion3DEParams c = get3DEParams(time);
    double c2 = _c2->getValueAtTime(time);
    double u1 = _u1->getValueAtTime(time);
    double v1 = _v1->getValueAtTime(time);
    double c4 = _c4->getValueAtTime(time);
    double u3 = _u3->getValueAtTime(time);
    double v3 = _v3->getValueAtTime(time);
    double phi = _phi->getValueAtTime(time);
    double b = _b->getValueAtTime(time);
    return new DistortionModel3DEStandard(format,
                                          renderScale,
                                          c.xa_fov_unit,
                                          c.ya_fov_unit,
                                          c.xb_fov_unit,
                                          c.yb_fov_unit,
                                          c.fl_cm,
                                          c.fd_cm,
                                          c.w_fb_cm,
                                          c.h_fb_cm,
                                          c.x_lco_cm,
                                          c.y_lco_cm,
                                          c.pa,
                                          c2,
                                          u1,
                                          v1,
                                          c4,
                                          u3,
                                          v3,
                                          phi,
                                          b);
}

// LensDistortion: the 3DE Anamorphic Rotate Squeeze degree 4 model, on format (pixels) at time
DistortionModel*
DistortionPlugin::newModel3DEAnamorphic4(const OfxRectD& format,
                                         const OfxPointD& renderScale,
                                         double time)
{
    const Distortion3DEParams c = get3DEParams(time);
    double cx02 = _cx02->getValueAtTime(time);
    double cy02 = _cy02->getValueAtTime(time);
    double cx22 = _cx22->getValueAtTime(time);
    double cy22 = _cy22->getValueAtTime(time);
    double cx04 = _cx04->getValueAtTime(time);
    double cy04 = _cy04->getValueAtTime(time);
    double cx24 = _cx24->getValueAtTime(time);
    double cy24 = _cy24->getValueAtTime(time);
    double cx44 = _cx44->getValueAtTime(time);
    double cy44 = _cy44->getValueAtTime(time);
    double phi = _a4phi->getValueAtTime(time);
    double sqx = _a4sqx->getValueAtTime(time);
    double sqy = _a4sqy->getValueAtTime(time);
    return new DistortionModel3DEAnamorphic4(format,
                                             renderScale,
                                             c.xa_fov_unit,
                                             c.ya_fov_unit,
                                             c.xb_fov_unit,
                                             c.yb_fov_unit,
                                             c.fl_cm,
                                             c.fd_cm,
                                             c.w_fb_cm,
                                             c.h_fb_cm,
                                             c.x_lco_cm,
                                             c.y_lco_cm,
                                             c.pa,
                                             cx02,
                                             cy02,
                                             cx22,
                                             cy22,
                                             cx04,
                                             cy04,
                                             cx24,
                                             cy24,
                                             cx44,
                                             cy44,
                                             phi,
                                             sqx,
                                             sqy);
}

// LensDistortion: the PanoTools model (the radial polynomial a, b, c and the shifts d, e, with the shears g, t), on format (pixels) at time
DistortionModel*
DistortionPlugin::newModelPanoTools(const OfxRectD& format,
                                    const OfxPointD& renderScale,
                                    double time)
{
    double par = 1.;
    if (_srcClip) {
        par = _srcClip->getPixelAspectRatio();
    }
    double a = _pta->getValueAtTime(time);
    double b = _ptb->getValueAtTime(time);
    double c = _ptc->getValueAtTime(time);
    double d = _ptd->getValueAtTime(time);
    double e = _pte->getValueAtTime(time);
    double g = _ptg->getValueAtTime(time);
    double t = _ptt->getValueAtTime(time);
    return new DistortionModelPanoTools(format,
                                        renderScale,
                                        par,
                                        a, b, c,
                                        d, e,
                                        g, t);
}

// The distortion model of LensDistortion at time, on format (in pixels, maybe not integer; renderScale when called
// from render), one function per model; NULL for the other plug-ins
DistortionModel*
DistortionPlugin::getDistortionModel(const OfxRectD& format, const OfxPointD& renderScale, double time)
{
    if (_plugin != eDistortionPluginLensDistortion) {
        return NULL;
    }
    // a value that is not an option (a corrupt project) is not cast: the render fails on it (#499), and the RoD
    // and RoI use the first model
    DistortionModelEnum distortionModelE = ofxsChoiceToEnum(_distortionModel->getValueAtTime(time), eDistortionModelPanoTools).value_or(eDistortionModelNuke);
    switch (distortionModelE) {
    case eDistortionModelNuke:
        return newModelNuke(format, renderScale, time);
    case eDistortionModelPFBarrel:
        return newModelPFBarrel(format, renderScale, time);
    case eDistortionModel3DEClassic:
        return newModel3DEClassic(format, renderScale, time);
    case eDistortionModel3DEAnamorphic6:
        return newModel3DEAnamorphic6(format, renderScale, time);
    case eDistortionModel3DEFishEye8:
        return newModel3DEFishEye8(format, renderScale, time);
    case eDistortionModel3DEStandard:
        return newModel3DEStandard(format, renderScale, time);
    case eDistortionModel3DEAnamorphic4:
        return newModel3DEAnamorphic4(format, renderScale, time);
    case eDistortionModelPanoTools:
        return newModelPanoTools(format, renderScale, time);
    }
    assert(false);
    return NULL;
}

// Which model getDistortionModel() makes: the analysis makes it itself, with the values that Solve tries
LensModels::Model
DistortionPlugin::getLensModel() const
{
    switch ( ofxsChoiceToEnum(_distortionModel->getValue(), eDistortionModelPanoTools).value_or(eDistortionModelNuke) ) {
    case eDistortionModelNuke:
        break;
    case eDistortionModelPFBarrel:
        return LensModels::Model::ePFBarrel;
    case eDistortionModel3DEClassic:
        return LensModels::Model::e3DEClassic;
    case eDistortionModel3DEAnamorphic6:
        return LensModels::Model::e3DEAnamorphic6;
    case eDistortionModel3DEFishEye8:
        return LensModels::Model::e3DEFishEye8;
    case eDistortionModel3DEStandard:
        return LensModels::Model::e3DEStandard;
    case eDistortionModel3DEAnamorphic4:
        return LensModels::Model::e3DEAnamorphic4;
    case eDistortionModelPanoTools:
        return LensModels::Model::ePanoTools;
    }

    // a value that is not an option is Anamorphic, as in newModelNuke()
    return (_lens->getValue() == (int)eLensTypeSpherical) ? LensModels::Model::eSpherical : LensModels::Model::eAnamorphic;
}

OfxRectD
DistortionPlugin::getLensFormat(double time,
                                double* par)
{
    constexpr OfxPointD kFullScale = {1., 1.};
    OfxRectD format;

    getLensDistortionFormat(time, kFullScale, &format, par);
    *par = Coords::parOrOne(*par);

    return format;
}

bool
DistortionPlugin::isLensUndistorted(double time) const
{
    return _direction->getValueAtTime(time) == (int)eDirectionUndistort;
}

// returns true if fixed format (i.e. not the input RoD) and setFormat can be called in getClipPrefs
bool
DistortionPlugin::getLensDistortionFormat(double time,
                                          const OfxPointD& renderScale,
                                          OfxRectD *format,
                                          double *par)
{
    assert(_plugin == eDistortionPluginLensDistortion);

    // a value that is not an option (a corrupt project, a buggy host) is the default, Default: the render
    // fails on it (#506)
    GeneratorExtentEnum extent = ofxsChoiceToEnum(_extent->getValue(), eGeneratorExtentDefault).value_or(eGeneratorExtentDefault);

    // LensDistortion does not support multiple clip PARs, so it can't set the output PAR: "the host will
    // transparently map all of an effect's input and output clips to a single pixel aspect ratio" ("the
    // smallest on all the inputs", ofxClipPreferences.rst; Natron: the first connected input's). Source
    // has that PAR, as the output; without Source, the output has the project's. A format or the project
    // keeps its size in canonical coordinates, in pixels of that PAR.
    const double outputPar = Coords::parOrOne( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->getPixelAspectRatio() : getProjectPixelAspectRatio() );

    switch (extent) {
        case eGeneratorExtentFormat: {
            int w, h;
            _formatSize->getValue(w, h);
            // the range of the hidden format PAR is [0,DBL_MAX]: 0 would be a division by zero
            // (toPixelEnclosing, canonical coordinates), and NaN undefined behaviour (the conversions
            // to int): use the default PAR, as the generators do
            const double formatPar = Coords::parOrOne( _formatPar->getValue() );
            *par = outputPar;
            format->x1 = format->y1 = 0;
            format->x2 = w * formatPar / *par * renderScale.x;
            format->y2 = h * renderScale.y;

            return true;
            break;
        }
        case eGeneratorExtentSize: {
            OfxRectD rod;
            _size->getValue(rod.x2, rod.y2);
            _btmLeft->getValue(rod.x1, rod.y1);
            rod.x2 += rod.x1;
            rod.y2 += rod.y1;
            *par = outputPar;
            // Coords::toPixelNearest(rod, renderScale, *par, format);
            format->x1 = rod.x1 * renderScale.x / *par;
            format->y1 = rod.y1 * renderScale.y;
            format->x2 = rod.x2 * renderScale.x / *par;
            format->y2 = rod.y2 * renderScale.y;

            return true;
            break;
        }
        case eGeneratorExtentProject: {
            OfxRectD rod;
            OfxPointD siz = getProjectSize();
            OfxPointD off = getProjectOffset();
            rod.x1 = off.x;
            rod.x2 = off.x + siz.x;
            rod.y1 = off.y;
            rod.y2 = off.y + siz.y;
            *par = outputPar;
            // Coords::toPixelNearest(rod, renderScale, *par, format);
            format->x1 = rod.x1 * renderScale.x / *par;
            format->y1 = rod.y1 * renderScale.y;
            format->x2 = rod.x2 * renderScale.x / *par;
            format->y2 = rod.y2 * renderScale.y;

            return true;
            break;
        }
        case eGeneratorExtentDefault:
            if ( _srcClip && _srcClip->isConnected() ) {
                OfxRectI formatI;
                formatI.x1 = formatI.y1 = formatI.x2 = formatI.y2 = 0; // default value
                if (_majorVersion >= 3) {
                    // before version 3, LensDistortion was only using RoD
                    getInputClipFormatI(_srcClip, time, par, &formatI);
                }
                if ( OFX::Coords::rectIsEmpty(formatI) ) {
                    *par = _srcClip->getPixelAspectRatio();
                    // no format is available, use the RoD instead
                    const OfxRectD& srcRod = _srcClip->getRegionOfDefinition(time);
                    // Coords::toPixelNearest(srcRod, renderScale, *par, format);
                    format->x1 = srcRod.x1 * renderScale.x / *par;
                    format->y1 = srcRod.y1 * renderScale.y;
                    format->x2 = srcRod.x2 * renderScale.x / *par;
                    format->y2 = srcRod.y2 * renderScale.y;
                } else {
                    format->x1 = formatI.x1 * renderScale.x;
                    format->y1 = formatI.y1 * renderScale.y;
                    format->x2 = formatI.x2 * renderScale.x;
                    format->y2 = formatI.y2 * renderScale.y;
                }
            } else {
                // default to Project Size
                OfxRectD srcRod;
                OfxPointD siz = getProjectSize();
                OfxPointD off = getProjectOffset();
                srcRod.x1 = off.x;
                srcRod.x2 = off.x + siz.x;
                srcRod.y1 = off.y;
                srcRod.y2 = off.y + siz.y;
                *par = getProjectPixelAspectRatio();
                // Coords::toPixelNearest(srcRod, renderScale, *par, format);
                format->x1 = srcRod.x1 * renderScale.x / *par;
                format->y1 = srcRod.y1 * renderScale.y;
                format->x2 = srcRod.x2 * renderScale.x / *par;
                format->y2 = srcRod.y2 * renderScale.y;
            }

            return false;
            break;
    }
    return false;
}

// recturn the input format in pixel units (we use a RectD in case the input format is the RoD)
void
DistortionPlugin::getInputClipFormat(Clip* clip,
                                     const double time,
                                     double* par,
                                     OfxRectD* rect) const
{
    *par = clip->getPixelAspectRatio();
#ifdef OFX_EXTENSIONS_NATRON
    if (gHostSupportsFormat && !_useRoD->getValueAtTime(time)) {
        OfxRectI format = {0, 0, 0, 0};
        clip->getFormat(format);
        if ( !Coords::rectIsEmpty(format) ) {
            // host returned a non-empty format
            rect->x1 = format.x1;
            rect->y1 = format.y1;
            rect->x2 = format.x2;
            rect->y2 = format.y2;
            return;
        }
    }
    // host does not support format
#endif
    OfxRectD rod = clip->getRegionOfDefinition(time);
    const OfxPointD rsOne = {1., 1.}; // format is with respect to unit renderscale
    Coords::toPixelSub(rod, rsOne, *par, rect);
}

// recturn the input format in pixel units
void
DistortionPlugin::getInputClipFormatI(Clip* clip,
                                      const double time,
                                      double* par,
                                      OfxRectI* rect) const
{
    OfxRectD rectD = {0., 0., 0., 0.};
    getInputClipFormat(clip, time, par, &rectD);
    rect->x1 = (int)std::floor(rectD.x1 + 0.5);
    rect->y1 = (int)std::floor(rectD.y1 + 0.5);
    rect->x2 = (int)std::ceil(rectD.x2 - 0.5);
    rect->y2 = (int)std::ceil(rectD.y2 - 0.5);
}

// The U, V, Alpha and Blur channels of the UV input (IDistort and STMap), on a multi-plane host: each from the plane
// and channel its parameter names (fetched once per plane), or a constant 0 or 1 (a missing channel is 1, opaque, for
// U, V and Alpha, but 0, no blur, for Blur)
void
DistortionPlugin::fetchUVPlanes(const RenderArguments &args,
                                InputImagesHolder_RAII* imagesHolder,
                                std::vector<InputPlaneChannel>* planeChannels)
{
    const double time = args.time;
    BitDepthEnum srcBitDepth = eBitDepthNone;
    std::map<Clip*, std::map<std::string, Image*> > fetchedPlanes;
    for (int i = 0; i < eUVChannelCount; ++i) {
        InputPlaneChannel p;
        p.channelIndex = i;
        // a missing channel is 1 (opaque) for U, V and Alpha, as before, but 0 (no blur) for Blur
        p.fillZero = (i == eUVChannelBlur);
        //if (_uvClip) {
        Clip* clip = 0;
        MultiPlane::ImagePlaneDesc plane;
        MultiPlane::MultiPlaneEffect::GetPlaneNeededRetCodeEnum stat = getPlaneNeeded(time, _uvChannels[i]->getName(), &clip, &plane, &p.channelIndex);
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeFailed) {
            setPersistentMessage(Message::eMessageError, "", kMultiPlaneMessageMissingChannels);
            throwSuiteStatusException(kOfxStatFailed);
        }

        p.img = 0;
        if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant0 ||
            (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedPlane && plane.getNumComponents() == 0)) {
            p.fillZero = true;
        } else if (stat == MultiPlane::MultiPlaneEffect::eGetPlaneNeededRetCodeReturnedConstant1) {
            p.fillZero = false;
        } else {
            std::map<std::string, Image*>& clipPlanes = fetchedPlanes[clip];
            // fetchImagePlane takes the OFX plane string (kFnOfxImagePlaneColour, or a
            // Natron custom plane string), not the plane ID (which is the OFX string
            // only for the color plane)
            const std::string ofxPlaneString = MultiPlane::ImagePlaneDesc::mapPlaneToOFXPlaneString(plane);
            std::map<std::string, Image*>::iterator foundPlane = clipPlanes.find(ofxPlaneString);
            if ( foundPlane != clipPlanes.end() ) {
                p.img = foundPlane->second;
            } else {
#ifdef OFX_EXTENSIONS_NUKE
                p.img = clip->fetchImagePlane( time, args.renderView, ofxPlaneString.c_str() );
#else
                p.img = ( clip && clip->isConnected() ) ? clip->fetchImage(time) : 0;
#endif
                if (p.img) {
                    clipPlanes.insert( std::make_pair(ofxPlaneString, p.img) );
                    imagesHolder->appendImage(p.img);
                }
            }
        }

        if (p.img) {
            checkBadRenderScaleOrField(p.img, args);
            if (srcBitDepth == eBitDepthNone) {
                srcBitDepth = p.img->getPixelDepth();
            } else {
                // both input must have the same bit depth and components
                if ( (srcBitDepth != eBitDepthNone) && ( srcBitDepth != p.img->getPixelDepth() ) ) {
                    throwSuiteStatusException(kOfxStatErrImageFormat);
                }
            }
            // If the channel is unavailabe in the image, fill with 0 (1 for Alpha)
            // This may happen if the user selected  the hard-coded Alpha channel and the input is RGB
            if (p.channelIndex >= p.img->getPixelComponentCount()) {
                p.img = 0;
                p.fillZero = (p.channelIndex != 3) || (i == eUVChannelBlur);
            }
        }


        //}
        planeChannels->push_back(p);
    }
}

// The U, V, Alpha and Blur channels of the UV input (IDistort and STMap), on a host without multi-plane: each one a
// channel of the UV image (which must be float), or a constant
void
DistortionPlugin::fetchUVChannels(const RenderArguments &args,
                                  InputImagesHolder_RAII* imagesHolder,
                                  std::vector<InputPlaneChannel>* planeChannels)
{
    const double time = args.time;
    InputChannelEnum uChannel = eInputChannelR;
    InputChannelEnum vChannel = eInputChannelG;
    InputChannelEnum aChannel = eInputChannelA;
    InputChannelEnum blurChannel = eInputChannel0;
    if (_uvChannels[eUVChannelU]) {
        uChannel = static_cast<InputChannelEnum>( _uvChannels[eUVChannelU]->getValueAtTime(time) );
    }
    if (_uvChannels[eUVChannelV]) {
        vChannel = static_cast<InputChannelEnum>( _uvChannels[eUVChannelV]->getValueAtTime(time) );
    }
    if (_uvChannels[eUVChannelAlpha]) {
        aChannel = static_cast<InputChannelEnum>( _uvChannels[eUVChannelAlpha]->getValueAtTime(time) );
    }
    if (_uvChannels[eUVChannelBlur]) {
        blurChannel = static_cast<InputChannelEnum>( _uvChannels[eUVChannelBlur]->getValueAtTime(time) );
    }

    Image* uv = NULL;
    if ( ( ( (uChannel != eInputChannel0) && (uChannel != eInputChannel1) ) ||
          ( (vChannel != eInputChannel0) && (vChannel != eInputChannel1) ) ||
          ( (aChannel != eInputChannel0) && (aChannel != eInputChannel1) ) ||
          ( (blurChannel != eInputChannel0) && (blurChannel != eInputChannel1) ) ) &&
        ( _uvClip && _uvClip->isConnected() ) ) {
        uv =  _uvClip->fetchImage(time);
    }

    PixelComponentEnum uvComponents = ePixelComponentNone;
    if (uv) {
        imagesHolder->appendImage(uv);
        checkBadRenderScaleOrField(uv, args);
        BitDepthEnum uvBitDepth      = uv->getPixelDepth();
        uvComponents = uv->getPixelComponents();
        // only eBitDepthFloat is supported for now (other types require special processing for uv values)
        if ( (uvBitDepth != eBitDepthFloat) /*|| (uvComponents != dstComponents)*/ ) {
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    // fillZero is only used when the channelIndex is -1 (i.e. it does not exist), and in this case:
    // - it is true if the inputchannel is 0, R, G or B
    // - it is false if the inputchannel is 1, A (images without alpha are considered opaque)
    {
        InputPlaneChannel u;
        u.channelIndex = getChannelIndex(uChannel, uvComponents);
        u.img = (u.channelIndex >= 0) ? uv : NULL;
        u.fillZero = (u.channelIndex >= 0) ? false : !(uChannel == eInputChannel1 || uChannel == eInputChannelA);
        planeChannels->push_back(u);
    }
    {
        InputPlaneChannel v;
        v.channelIndex = getChannelIndex(vChannel, uvComponents);
        v.img = (v.channelIndex >= 0) ? uv : NULL;
        v.fillZero = (v.channelIndex >= 0) ? false : !(vChannel == eInputChannel1 || vChannel == eInputChannelA);
        planeChannels->push_back(v);
    }
    {
        InputPlaneChannel a;
        a.channelIndex = getChannelIndex(aChannel, uvComponents);
        a.img = (a.channelIndex >= 0) ? uv : NULL;
        a.fillZero = (a.channelIndex >= 0) ? false : !(aChannel == eInputChannel1 || aChannel == eInputChannelA);
        planeChannels->push_back(a);
    }
    {
        InputPlaneChannel b;
        b.channelIndex = getChannelIndex(blurChannel, uvComponents);
        b.img = (b.channelIndex >= 0) ? uv : nullptr;
        // a missing channel (e.g. A of an RGB or disconnected UV input) is no blur; 1 only for the constant 1
        b.fillZero = (b.channelIndex >= 0) ? false : (blurChannel != eInputChannel1);
        planeChannels->push_back(b);
    }
}

// The inverse of the transform that the host attached to the source image (kFnOfxPropMatrix2D), in pixels: false (and
// no inverse) for none, or for one that is not invertible
static bool
distortionSourceTransformInverse(const Image* src,
                                 Matrix3x3* srcTransformInverse)
{
#ifdef OFX_EXTENSIONS_NUKE
    if ( !src || src->getTransformIsIdentity() ) {
        return false;
    }
    double srcTransform[9]; // transform to apply to the source image, in pixel coordinates, from source to destination
    src->getTransform(srcTransform);
    const Matrix3x3 srcTransformMat(srcTransform[0], srcTransform[1], srcTransform[2],
                                    srcTransform[3], srcTransform[4], srcTransform[5],
                                    srcTransform[6], srcTransform[7], srcTransform[8]);

    return srcTransformMat.inverse(srcTransformInverse);
#else
    unused(src);
    unused(srcTransformInverse);

    return false;
#endif
}

// Black Outside at time, replaced by the folded edge handling of src (ofxsFoldedBlackOutside())
bool
DistortionPlugin::getBlackOutside(double time,
                                  const Image* src) const
{
    return ofxsFoldedBlackOutside( src, _blackOutside->getValueAtTime(time) );
}

// The format that the maps refer to, in pixels at the render scale: LensDistortion's (getLensDistortionFormat), else
// the source's format (its RoD where it has none; STMap maps the UV range [0, 1] to it), else (0, 0, 1, 1)
OfxRectD
DistortionPlugin::getRenderFormat(double time,
                                  const OfxPointD& renderScale)
{
    OfxRectD format = {0, 0, 1, 1};
    if (_plugin == eDistortionPluginLensDistortion) {
        double par = 1.;
        getLensDistortionFormat(time, renderScale, &format, &par);
    } else if (_srcClip && _srcClip->isConnected()) {
        OfxRectI formatI;
        formatI.x1 = formatI.y1 = formatI.x2 = formatI.y2 = 0; // default value
        double par;
        getInputClipFormatI(_srcClip, time, &par, &formatI);
        if ( OFX::Coords::rectIsEmpty(formatI) ) {
            par = _srcClip->getPixelAspectRatio();
            // no format is available, use the RoD instead
            const OfxRectD& srcRod = _srcClip->getRegionOfDefinition(time);
            format.x1 = srcRod.x1 * renderScale.x / par;
            format.y1 = srcRod.y1 * renderScale.y;
            format.x2 = srcRod.x2 * renderScale.x / par;
            format.y2 = srcRod.y2 * renderScale.y;
        } else {
            format.x1 = formatI.x1 * renderScale.x;
            format.y1 = formatI.y1 * renderScale.y;
            format.x2 = formatI.x2 * renderScale.x;
            format.y2 = formatI.y2 * renderScale.y;
        }
    }

    return format;
}

/* set up and run a processor */
void
DistortionPlugin::setupAndProcess(DistortionProcessorBase &processor,
                                  const RenderArguments &args)
{
    const double time = args.time;

    // the Choice values the render uses: a value that is not an option (a corrupt project, a buggy host) fails
    // the render, rather than render another option, since casting it would be undefined (#499, #506; the
    // Filter is checked in renderInternalForBitDepth)
    // (the parameters a plug-in doesn't have take their default)
    const std::optional<OutputModeEnum> outputModeChoice = _outputMode ? ofxsChoiceToEnum(_outputMode->getValue(), eOutputModeSTMap) :
                                                           std::optional<OutputModeEnum>(eOutputModeImage);
    const std::optional<DirectionEnum> directionChoice = _direction ? ofxsChoiceToEnum(_direction->getValue(), eDirectionUndistort) :
                                                         std::optional<DirectionEnum>(eDirectionDistort);
    const bool lens = (_plugin == eDistortionPluginLensDistortion);
    const bool stmap = (_plugin == eDistortionPluginSTMap);
    const std::optional<WrapEnum> uWrapChoice = stmap ? ofxsChoiceToEnum(_uWrap->getValueAtTime(time), eWrapMirror) :
                                                std::optional<WrapEnum>(eWrapClamp);
    const std::optional<WrapEnum> vWrapChoice = stmap ? ofxsChoiceToEnum(_vWrap->getValueAtTime(time), eWrapMirror) :
                                                std::optional<WrapEnum>(eWrapClamp);
    {
        const char *error = !outputModeChoice ? "Unknown output mode" :
                            !directionChoice ? "Unknown direction" :
                            ( lens && !ofxsChoiceToEnum(_extent->getValue(), eGeneratorExtentDefault) ) ? "Unknown extent" :
                            ( lens && !ofxsChoiceToEnum(_distortionModel->getValueAtTime(time), eDistortionModelPanoTools) ) ? "Unknown model" :
                            (!uWrapChoice || !vWrapChoice) ? "Unknown wrap mode" :
                            nullptr;
        ofxsRenderFailsUnless(*this, error == nullptr, error);
    }
    const OutputModeEnum outputMode = *outputModeChoice;
    const DirectionEnum direction = *directionChoice;
    const WrapEnum uWrap = *uWrapChoice;
    const WrapEnum vWrap = *vWrapChoice;

    auto_ptr<Image> dst( _dstClip->fetchImage(time) );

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

    auto_ptr<const Image> src( ( (outputMode == eOutputModeImage) && _srcClip && _srcClip->isConnected() ) ?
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

    InputImagesHolder_RAII imagesHolder;
    std::vector<InputPlaneChannel> planeChannels;

    if (_uvClip) {
        if (gIsMultiPlaneV1 || gIsMultiPlaneV2) {
            fetchUVPlanes(args, &imagesHolder, &planeChannels);
        } else {
            fetchUVChannels(args, &imagesHolder, &planeChannels);
        }
    }


    // auto ptr for the mask.
    bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
    auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
    // do we do masking
    if (doMasking) {
        if ( mask.get() ) {
            checkBadRenderScaleOrField(mask, args);
        }
        bool maskInvert = _maskInvert->getValueAtTime(time);
        processor.doMasking(true);
        processor.setMaskImg(mask.get(), maskInvert, _maskClamp);
    }

    // set the images
    processor.setDstImg( dst.get() );
    processor.setSrcImgs( src.get() );
    // set the render window
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    bool processR = _processR->getValueAtTime(time);
    bool processG = _processG->getValueAtTime(time);
    bool processB = _processB->getValueAtTime(time);
    bool processA = _processA->getValueAtTime(time);
    bool unpremultUV = false;
    const UVBehaviourEnum uvBehaviour = (_majorVersion >= kPluginVersionUVSquarePixels) ? eUVBehaviourV3 : eUVBehaviourV2;
    double blurScaleX = 0., blurScaleY = 0.;
    double sourceSize = 1.;
    // the blur and the IDistort displacement are in Source pixels (STMap: Source may have another PAR
    // than UV and the output)
    const double srcPar = Coords::parOrOne( (_srcClip && _srcClip->isConnected()) ? _srcClip->getPixelAspectRatio() : _dstClip->getPixelAspectRatio() );
    double uScale = 1., vScale = 1.;
    double uPar = 1.;
    double uOffset = 0., vOffset = 0.;
    if ( (_plugin == eDistortionPluginIDistort) || (_plugin == eDistortionPluginSTMap) ) {
        unpremultUV = _unpremultUV->getValueAtTime(time);
        // the blur is in full-scale pixels, like the IDistort displacement: in square pixels in version 3
        // (divided by the pixel aspect ratio along x), in pixels along x in version 2 (which uses the x
        // render scale along both axes)
        const double blurScale = _blurScale->getValueAtTime(time);
        if (uvBehaviour == eUVBehaviourV3) {
            blurScaleX = blurScale * args.renderScale.x / srcPar;
            blurScaleY = blurScale * args.renderScale.y;
        } else {
            blurScaleX = blurScaleY = blurScale * args.renderScale.x;
        }
        _uvOffset->getValueAtTime(time, uOffset, vOffset);
        _uvScale->getValueAtTime(time, uScale, vScale);
    }
    // the size of the source RoD, in pixels at the render scale (at least 1, and finite for an infinite RoD), which
    // bounds the kernels (separableMaxWidth) and the blurs of IDistort and STMap (separableMaxBlur)
    if ( _srcClip && _srcClip->isConnected() ) {
        sourceSize = sourceSizePixels(_srcClip->getRegionOfDefinition(time), args.renderScale, srcPar);
    }
    const bool blackOutside = getBlackOutside( time, src.get() );
    double mix = _mix->getValueAtTime(time);
    Matrix3x3 srcTransformInverse;
    const bool transformIsIdentity = !distortionSourceTransformInverse(src.get(), &srcTransformInverse);
    if (_plugin == eDistortionPluginIDistort) {
        // in IDistort, displacement is given in full-scale pixels
        uScale *= args.renderScale.x;
        vScale *= args.renderScale.y;
        if (uvBehaviour == eUVBehaviourV3) {
            // U is in square pixels (as tall as a pixel): divided by the pixel aspect ratio to get pixels
            // along x (version 2 takes U in pixels along x)
            uPar = srcPar;
        }
    }
    const OfxRectD format = getRenderFormat(time, args.renderScale);

    auto_ptr<DistortionModel> distortionModel( getDistortionModel(format, args.renderScale, time) );
    // the new versions' Clamp sets the negative output values to 0 (the Deringing param's presence gives the mode)
    const bool clipNegative = clipsNegative(time);
    processor.setClipNegative(clipNegative);
    // a zero distortion with the new versions' Clamp (no identity then: isIdentity): the source passes through,
    // whatever the filter, and is clipped, as SupportExt's Transform3x3 does at its identity (FilterClampEnum)
    processor.setPassThrough( clipNegative && (_plugin == eDistortionPluginLensDistortion) && transformIsIdentity &&
                              (outputMode == eOutputModeImage) && lensModelIsIdentity(time) );
    processor.setLensBehaviour( ( (_plugin == eDistortionPluginLensDistortion) && (_majorVersion >= kPluginVersionLensDistortion5) ) ?
                                LensBehaviour::eV5 : LensBehaviour::eV4 );
    processor.setValues(processR, processG, processB, processA,
                        transformIsIdentity, srcTransformInverse,
                        format,
                        planeChannels,
                        unpremultUV,
                        uvBehaviour,
                        blurScaleX,
                        blurScaleY,
                        sourceSize,
                        uOffset, vOffset,
                        uScale, uPar, vScale,
                        uWrap, vWrap,
                        args.renderScale,
                        distortionModel.get(),
                        direction,
                        outputMode,
                        blackOutside, mix);

    // Call the base class process member, this will call the derived templated process code
    processor.process();
} // DistortionPlugin::setupAndProcess

template <class PIX, int nComponents, int maxValue, DistortionPluginEnum plugin>
void
DistortionPlugin::renderInternalForBitDepth(const RenderArguments &args)
{
    const double time = args.time;
    FilterEnum filter = args.renderQualityDraft ? eFilterImpulse : eFilterCubic;
    bool knownFilter = true;

    if (!args.renderQualityDraft && _filter) {
        const int value = _filter->getValueAtTime(time);
        knownFilter = ofxsFilterIsValid(value); // casting an int outside FilterEnum is undefined
        if (knownFilter) {
            filter = static_cast<FilterEnum>(value);
        }
    }
    bool clamp = false;
    if (_clamp) {
        clamp = _clamp->getValueAtTime(time);
    }
    // the range clamp of the filters: Clamp in the obsolete versions (eFilterClampSourceRange), Deringing in the new
    // ones, whose Clamp sets the negative output values to 0 (setupAndProcess)
    const bool deringing = _deringing && _deringing->getValueAtTime(time);
    const bool rangeClamp = ofxsFilterClampsRange( clamp, deringing, clampMode() );

    // the range clamp only for the filters that may overshoot (ofxsFilterUsesClamp); Lanczos4, Lanczos6 and Sinc4,
    // which this plug-in's Filter list doesn't have (eFilterSetCubic), render as Cubic
    const bool rendered = knownFilter && ofxsFilterDispatch<eFilterSetCubic>(filter, rangeClamp, [&](auto f, auto c) {
        DistortionProcessor<PIX, nComponents, maxValue, plugin, decltype(f)::value, decltype(c)::value> fred(*this);
        setupAndProcess(fred, args);
    });
    // a Filter value outside FilterEnum (a corrupt project, a buggy host): fail, rather than leave the output
    // unwritten (as Transform3x3, supportext#306)
    ofxsRenderFailsUnless(*this, rendered, "Unknown filter");
} // renderInternalForBitDepth

// the internal render function
template <int nComponents, DistortionPluginEnum plugin>
void
DistortionPlugin::renderInternal(const RenderArguments &args,
                                 BitDepthEnum dstBitDepth)
{
    switch (dstBitDepth) {
    case eBitDepthUByte:
        renderInternalForBitDepth<unsigned char, nComponents, 255, plugin>(args);
        break;
    case eBitDepthUShort:
        renderInternalForBitDepth<unsigned short, nComponents, 65535, plugin>(args);
        break;
    case eBitDepthFloat:
        renderInternalForBitDepth<float, nComponents, 1, plugin>(args);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

// the overridden render function
void
DistortionPlugin::render(const RenderArguments &args)
{
    // the error of a previous render or of getClipComponents(): this render sets it again if it still holds (the
    // layer may come back upstream, which changes no parameter or clip of this node)
    clearPersistentMessage();
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();

    assert( pluginSupportsMultipleClipPARs(_plugin) || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_srcClip || !_srcClip->isConnected() || _srcClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert(OFX_COMPONENTS_OK(dstComponents));
    if (dstComponents == ePixelComponentRGBA) {
        switch (_plugin) {
        case eDistortionPluginSTMap:
            renderInternal<4, eDistortionPluginSTMap>(args, dstBitDepth);
            break;
        case eDistortionPluginIDistort:
            renderInternal<4, eDistortionPluginIDistort>(args, dstBitDepth);
            break;
        case eDistortionPluginLensDistortion:
            renderInternal<4, eDistortionPluginLensDistortion>(args, dstBitDepth);
            break;
        case eDistortionPluginGridWarp:
            // GridWarp is its own effect (GridWarp.cpp), which calls gridWarpRender()
            assert(false);
            break;
        }
    } else if (dstComponents == ePixelComponentRGB) {
        switch (_plugin) {
        case eDistortionPluginSTMap:
            renderInternal<3, eDistortionPluginSTMap>(args, dstBitDepth);
            break;
        case eDistortionPluginIDistort:
            renderInternal<3, eDistortionPluginIDistort>(args, dstBitDepth);
            break;
        case eDistortionPluginLensDistortion:
            renderInternal<3, eDistortionPluginLensDistortion>(args, dstBitDepth);
            break;
        case eDistortionPluginGridWarp:
            // GridWarp is its own effect (GridWarp.cpp), which calls gridWarpRender()
            assert(false);
            break;
        }
#ifdef OFX_EXTENSIONS_NATRON
    } else if (dstComponents == ePixelComponentXY) {
        switch (_plugin) {
        case eDistortionPluginSTMap:
            renderInternal<2, eDistortionPluginSTMap>(args, dstBitDepth);
            break;
        case eDistortionPluginIDistort:
            renderInternal<2, eDistortionPluginIDistort>(args, dstBitDepth);
            break;
        case eDistortionPluginLensDistortion:
            renderInternal<2, eDistortionPluginLensDistortion>(args, dstBitDepth);
            break;
        case eDistortionPluginGridWarp:
            // GridWarp is its own effect (GridWarp.cpp), which calls gridWarpRender()
            assert(false);
            break;
        }
#endif
    } else {
        assert(dstComponents == ePixelComponentAlpha);
        switch (_plugin) {
        case eDistortionPluginSTMap:
            renderInternal<1, eDistortionPluginSTMap>(args, dstBitDepth);
            break;
        case eDistortionPluginIDistort:
            renderInternal<1, eDistortionPluginIDistort>(args, dstBitDepth);
            break;
        case eDistortionPluginLensDistortion:
            renderInternal<1, eDistortionPluginLensDistortion>(args, dstBitDepth);
            break;
        case eDistortionPluginGridWarp:
            // GridWarp is its own effect (GridWarp.cpp), which calls gridWarpRender()
            assert(false);
            break;
        }
    }
} // DistortionPlugin::render

// Whether LensDistortion's model, at time, is a zero distortion (the image output is the source)
bool
DistortionPlugin::lensModelIsIdentity(double time) const
{
    bool identity = false;
    const int distortionModel = _distortionModel->getValueAtTime(time); // not cast: see getDistortionModel()
    switch (distortionModel) {
    case eDistortionModelNuke: {
        double k1 = _k1->getValueAtTime(time);
        double k2 = _k2->getValueAtTime(time);
        double ax = 0., ay = 0.;
        double scaleX = 1., scaleY = 1.;
        // version 5: a spherical lens ignores the asymmetric distortion and the anamorphic scale
        // (getDistortionModel)
        if ( !_lens || (_lens->getValueAtTime(time) != (int)eLensTypeSpherical) ) {
            _asymmetric->getValueAtTime(time, ax, ay);
            if (_anamorphicScale) {
                _anamorphicScale->getValueAtTime(time, scaleX, scaleY);
            }
        }
        identity = (k1 == 0.) && (k2 == 0.) && (ax == 0.) && (ay == 0.) && (scaleX == 1.) && (scaleY == 1.);
        break;
    }
    case eDistortionModelPFBarrel: {
        double pfC3 = _pfC3->getValueAtTime(time);
        double pfC5 = _pfC5->getValueAtTime(time);
        identity = (pfC3 == 0.) && (pfC5 == 0.);
        break;
    }
    case eDistortionModel3DEClassic: {
        double ld = _ld->getValueAtTime(time);
        double cx = _cx->getValueAtTime(time);
        double cy = _cy->getValueAtTime(time);
        double qu = _qu->getValueAtTime(time);
        identity = (ld == 0.) && (cx == 0.) && (cy == 0.) && (qu == 0.);
        break;
    }
    case eDistortionModel3DEAnamorphic6: {
        double cx02 = _cx02->getValueAtTime(time);
        double cy02 = _cy02->getValueAtTime(time);
        double cx22 = _cx22->getValueAtTime(time);
        double cy22 = _cy22->getValueAtTime(time);
        double cx04 = _cx04->getValueAtTime(time);
        double cy04 = _cy04->getValueAtTime(time);
        double cx24 = _cx24->getValueAtTime(time);
        double cy24 = _cy24->getValueAtTime(time);
        double cx44 = _cx44->getValueAtTime(time);
        double cy44 = _cy44->getValueAtTime(time);
        double cx06 = _cx06->getValueAtTime(time);
        double cy06 = _cy06->getValueAtTime(time);
        double cx26 = _cx26->getValueAtTime(time);
        double cy26 = _cy26->getValueAtTime(time);
        double cx46 = _cx46->getValueAtTime(time);
        double cy46 = _cy46->getValueAtTime(time);
        double cx66 = _cx66->getValueAtTime(time);
        double cy66 = _cy66->getValueAtTime(time);
        identity = ( (cx02 == 0.) && (cy02 == 0.) && (cx22 == 0.) && (cy22 == 0.) &&
                     (cx04 == 0.) && (cy04 == 0.) && (cx24 == 0.) && (cy24 == 0.) && (cx44 == 0.) && (cy44 == 0.) &&
                     (cx06 == 0.) && (cy06 == 0.) && (cx26 == 0.) && (cy26 == 0.) && (cx46 == 0.) && (cy46 == 0.) && (cx66 == 0.) && (cy66 == 0.) );
        break;
    }
    case eDistortionModel3DEFishEye8: {
        // fisheye is never identity
        break;
    }
    case eDistortionModel3DEStandard: {
        double c2 = _c2->getValueAtTime(time);
        double u1 = _u1->getValueAtTime(time);
        double v1 = _v1->getValueAtTime(time);
        double c4 = _c4->getValueAtTime(time);
        double u3 = _u3->getValueAtTime(time);
        double v3 = _v3->getValueAtTime(time);
        double b = _b->getValueAtTime(time);
        identity = ( (c2 == 0.) && (u1 == 0.) && (v1 == 0.) && (c4 == 0.) &&
                     (u3 == 0.) && (v3 == 0.) && (b == 0.) );
        break;
    }
    case eDistortionModel3DEAnamorphic4: {
        double cx02 = _cx02->getValueAtTime(time);
        double cy02 = _cy02->getValueAtTime(time);
        double cx22 = _cx22->getValueAtTime(time);
        double cy22 = _cy22->getValueAtTime(time);
        double cx04 = _cx04->getValueAtTime(time);
        double cy04 = _cy04->getValueAtTime(time);
        double cx24 = _cx24->getValueAtTime(time);
        double cy24 = _cy24->getValueAtTime(time);
        double cx44 = _cx44->getValueAtTime(time);
        double cy44 = _cy44->getValueAtTime(time);
        double phi = _a4phi->getValueAtTime(time);
        double sqx = _a4sqx->getValueAtTime(time);
        double sqy = _a4sqy->getValueAtTime(time);
        identity = ( (cx02 == 0.) && (cy02 == 0.) && (cx22 == 0.) && (cy22 == 0.) &&
                     (cx04 == 0.) && (cy04 == 0.) && (cx24 == 0.) && (cy24 == 0.) && (cx44 == 0.) && (cy44 == 0.) &&
                     // the model multiplies by the squeeze (DistortionModel3DEAnamorphic4::undistort),
                     // so 1 (the default) is no squeeze; 0 collapses the image (issue #326)
                     (phi == 0.) && (sqx == 1.) && (sqy == 1.) );
        break;
    }
    case eDistortionModelPanoTools: {
        double a = _pta->getValueAtTime(time);
        double b = _ptb->getValueAtTime(time);
        double c = _ptc->getValueAtTime(time);
        double d = _ptd->getValueAtTime(time);
        double e = _pte->getValueAtTime(time);
        double g = _ptg->getValueAtTime(time);
        double t = _ptt->getValueAtTime(time);
        identity = (a == 0.) && (b == 0.) && (c == 0.) && (d == 0.) && (e == 0.) && (g == 0.) && (t == 0.);
        break;
    }
    } // switch (distortionModel) {

    return identity;
}

// The mode of Clamp: the Deringing param's presence (the new versions, FilterClampEnum)
FilterClampEnum
DistortionPlugin::clampMode() const
{
    return _deringing ? FilterClampEnum::eFilterClampNegative : FilterClampEnum::eFilterClampSourceRange;
}

// Whether the render sets the negative output values to 0 at time (Clamp in the new versions)
bool
DistortionPlugin::clipsNegative(double time) const
{
    return ofxsFilterClipsNegative(_clamp && _clamp->getValueAtTime(time), clampMode());
}

bool
DistortionPlugin::isIdentity(const IsIdentityArguments &args,
                             Clip * &identityClip,
                             double & /*identityTime*/
                             , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;

    if (_plugin == eDistortionPluginSTMap) {
        // output has geometry from UV and colors from srcClip.
        return false;
    }
    if (_plugin == eDistortionPluginLensDistortion) {
        OutputModeEnum outputMode = eOutputModeImage; // also for a value that is not an option: the render fails
        if (_outputMode) {
            outputMode = ofxsChoiceToEnum(_outputMode->getValue(), eOutputModeSTMap).value_or(outputMode);
        }
        if (outputMode == eOutputModeSTMap) {
            return false;
        }
        // the new versions' Clamp sets the negative values of a zero distortion to 0: the render passes the source
        // through and clips it (setupAndProcess); Mix 0, no channel and a mask outside the window still are identities
        if ( lensModelIsIdentity(time) && !clipsNegative(time) ) {
            identityClip = _srcClip;

            return true;
        }

    }
    double mix;
    _mix->getValueAtTime(time, mix);

    if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0. /*|| (!processR && !processG && !processB && !processA)*/) {
        identityClip = _srcClip;

        return true;
    }

    {
        bool processR, processG, processB, processA;
        _processR->getValueAtTime(time, processR);
        _processG->getValueAtTime(time, processG);
        _processB->getValueAtTime(time, processB);
        _processA->getValueAtTime(time, processA);
        if (!processR && !processG && !processB && !processA) {
            identityClip = _srcClip;

            return true;
        }
    }

    if ( ofxsMaskRoDExcludesRenderWindow(args, _maskClip, _maskApply, _maskInvert) ) {
        identityClip = _srcClip;

        return true;
    }

    return false;
} // DistortionPlugin::isIdentity

// Convert a region in pixel coordinates, computed by LensDistortion as the bounding box of
// distorted or undistorted sample points, to canonical coordinates, clamped to the OFX infinite
// region [kOfxFlagInfiniteMin, kOfxFlagInfiniteMax] (ofxCore.h: "Infinite regions are flagged by
// setting x1 = kOfxFlagInfiniteMin, y1 = kOfxFlagInfiniteMin, x2 = kOfxFlagInfiniteMax,
// y2 = kOfxFlagInfiniteMax"). For strong or degenerate distortions (e.g. Nuke k1=-1), the sample
// points can be 1e12 pixels away or more: such a region is meaningless, and a host could try to
// allocate it. A side that reaches the infinite flag in pixel coordinates (or beyond it in
// canonical coordinates, at a render scale below 1 or a PAR above 1) is exactly the flag, so that
// hosts see an infinite side. Regions within these bounds (all normal inputs) are unchanged. The
// result is empty if all the sample points are beyond the same infinite flag (nothing finite to see).
// Only comparisons and min/max: no NaN can be produced here.
static void
lensDistortionPixelToCanonicalClamped(const OfxRectD & rectPixel,
                                      const OfxPointD & renderScale,
                                      double par,
                                      OfxRectD *rect)
{
    const double infMin = (double)kOfxFlagInfiniteMin;
    const double infMax = (double)kOfxFlagInfiniteMax;
    OfxRectD r;
    r.x1 = (std::min)( (std::max)(rectPixel.x1, infMin), infMax );
    r.y1 = (std::min)( (std::max)(rectPixel.y1, infMin), infMax );
    r.x2 = (std::min)( (std::max)(rectPixel.x2, infMin), infMax );
    r.y2 = (std::min)( (std::max)(rectPixel.y2, infMin), infMax );
    OFX::Coords::toCanonical(r, renderScale, par, rect);
    if (OFX::Coords::rectIsEmpty(r)) {
        return; // toCanonical gave the empty rect (0,0,0,0)
    }
    rect->x1 = (r.x1 <= infMin) ? infMin : (std::min)( (std::max)(rect->x1, infMin), infMax );
    rect->y1 = (r.y1 <= infMin) ? infMin : (std::min)( (std::max)(rect->y1, infMin), infMax );
    rect->x2 = (r.x2 >= infMax) ? infMax : (std::min)( (std::max)(rect->x2, infMin), infMax );
    rect->y2 = (r.y2 >= infMax) ? infMax : (std::min)( (std::max)(rect->y2, infMin), infMax );
}

// override the roi call
// Required if the plugin requires a region from the inputs which is different from the rendered region of the output.
// (this is the case here)
// LensDistortion's RoI on the source: the bounding box of the images of points along the edges of the render window by
// the render map (undistort for Distort, distort for Undistort: the inverse of the RoD's), with a margin for the
// filter (version 5 with the Image output: the radius of the kernel stretched over the widest footprint there)
OfxRectD
DistortionPlugin::getLensDistortionRoI(const RegionsOfInterestArguments &args)
{
    const double time = args.time;
    OfxRectD format = {0, 1, 0, 1};
    double par = 1.;
    getLensDistortionFormat(time, args.renderScale, &format, &par);

    DirectionEnum direction = eDirectionDistort; // also for a value that is not an option: the render fails
    if (_direction) {
        direction = ofxsChoiceToEnum(_direction->getValue(), eDirectionUndistort).value_or(direction);
    }
    auto_ptr<DistortionModel> distortionModel( getDistortionModel(format, args.renderScale, time) );

    // empty, enlarged by each point below (+-DBL_MAX, since infinity is undefined behaviour with -ffinite-math-only)
    OfxRectD roiPixel = { DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX };
    assert( OFX::Coords::rectIsEmpty(roiPixel) );

    OfxRectI renderWinPixel;
    OFX::Coords::toPixelEnclosing(args.regionOfInterest, args.renderScale, par, &renderWinPixel);
    OfxRectD renderWin;
    renderWin.x1 = renderWinPixel.x1;
    renderWin.y1 = renderWinPixel.y1;
    renderWin.x2 = renderWinPixel.x2;
    renderWin.y2 = renderWinPixel.y2;

    // version 5 with the Image output: the filter's kernel is stretched over the source footprint where
    // the model minifies, so the margin grows with the widest footprint at the points below (in source
    // pixels, at most separableMaxWidth as in the render)
    OutputModeEnum outputMode = eOutputModeImage; // also for a value that is not an option: the render fails
    if (_outputMode) {
        outputMode = ofxsChoiceToEnum(_outputMode->getValue(), eOutputModeSTMap).value_or(outputMode);
    }
    FilterEnum filter = eFilterCubic; // also for an unknown value: the render then fails
    if (_filter) {
        const int value = _filter->getValueAtTime(time);
        if ( ofxsFilterIsValid(value) ) {
            filter = static_cast<FilterEnum>(value);
        }
    }
    const bool stretchable = (_majorVersion >= kPluginVersionLensDistortion5) && (outputMode == eOutputModeImage) &&
                             (filter != eFilterImpulse);
    double maxWidth = 1.;
    if (stretchable) {
        // as in setupAndProcess (the source's PAR)
        maxWidth = separableMaxWidth( sourceSizePixels( _srcClip->getRegionOfDefinition(time), args.renderScale,
                                                        Coords::parOrOne( _srcClip->getPixelAspectRatio() ) ) );
    }
    double widest = 1.; // the widest kernel (in source pixels) at the points below
    // undistort/distort take pixel coordinates, do not divide by renderScale
    auto toSource = [&](double x, double y, double *xi, double *yi) {
        if (direction == eDirectionDistort) {
            distortionModel->undistort(x, y, xi, yi); // inverse of getRoD
        } else {
            distortionModel->distort(x, y, xi, yi); // inverse of getRoD
        }
    };
    auto addPoint = [&](double x, double y) {
        double xi, yi;
        toSource(x, y, &xi, &yi);
        roiPixel.x1 = (std::min)(roiPixel.x1, xi);
        roiPixel.x2 = (std::max)(roiPixel.x2, xi);
        roiPixel.y1 = (std::min)(roiPixel.y1, yi);
        roiPixel.y2 = (std::max)(roiPixel.y2, yi);
        if (stretchable) {
            // the footprint by forward differences over one pixel, as in the render (a NaN width
            // is ignored by max)
            double x1, y1, x2, y2;
            toSource(x + 1., y, &x1, &y1);
            toSource(x, y + 1., &x2, &y2);
            widest = (std::max)( widest, separableKernelWidth(x1 - xi, x2 - xi, maxWidth) );
            widest = (std::max)( widest, separableKernelWidth(y2 - yi, y1 - yi, maxWidth) );
        }
    };
    const int step = 10;
    const double w= (renderWin.x2 - renderWin.x1);
    const double h= (renderWin.y2 - renderWin.y1);
    const double xstep = w / step;
    const double ystep= h / step;
    for (int i = 0; i <= step; ++i) {
        for (int j = 0; j < 2; ++j) {
            addPoint(renderWin.x1 + xstep * i, renderWin.y1 + h * j);
        }
    }
    for (int i = 0; i < 2; ++i) {
        for (int j = 1; j < step; ++j) {
            addPoint(renderWin.x1 + w * i, renderWin.y1 + ystep * j);
        }
    }
    // at least one point was added. The box may be zero-wide or zero-high (not empty): a
    // degenerate model, e.g. a squeeze of 0, maps the render window to a line (issue #336);
    // the margin below makes it non-empty
    assert(roiPixel.x1 <= roiPixel.x2 && roiPixel.y1 <= roiPixel.y2);
    // Slight extra margin, just in case (and the stretched kernel's radius, version 5).
    const double margin = stretchable ? (std::max)( 2., filterKernelRadius(filter) * widest + 1. ) : 2.;
    roiPixel.x1 -= margin;
    roiPixel.x2 += margin;
    roiPixel.y1 -= margin;
    roiPixel.y2 += margin;

    OfxRectD roi;
    lensDistortionPixelToCanonicalClamped(roiPixel, args.renderScale, par, &roi);
    /*
    printf("getRegionsOfInterest: rs=(%g,%g) rw=(%g,%g,%g,%g) rwp=(%d,%d,%d,%d) -> roiPixel(%g,%g,%g,%g) roiCanonical=(%g,%g,%g,%g)\n",
           args.renderScale.x, args.renderScale.y,
           renderWin.x1, renderWin.y1, renderWin.x2, renderWin.y2,
           renderWinPixel.x1, renderWinPixel.y1, renderWinPixel.x2, renderWinPixel.y2,
           roiPixel.x1, roiPixel.y1, roiPixel.x2, roiPixel.y2,
           roi.x1, roi.y1, roi.x2, roi.y2);
    */

    return roi;
}

void
DistortionPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                       RegionOfInterestSetter &rois)
{
    const double time = args.time;

    if (!_srcClip || !_srcClip->isConnected()) {
        return;
    }

    if (_plugin == eDistortionPluginLensDistortion) {
        rois.setRegionOfInterest( *_srcClip, getLensDistortionRoI(args) );

        return;
    }

    // ask for full RoD of srcClip
    const OfxRectD& srcRod = _srcClip->getRegionOfDefinition(time);
    rois.setRegionOfInterest(*_srcClip, srcRod);
    // from uvClip, only the render window, one pixel larger (the UV derivatives read the pixels at x+-1 and
    // y+-1), intersected with the RoD
    if (_uvClip) {
        const double uvPar = _uvClip->getPixelAspectRatio();
        OfxRectD window = args.regionOfInterest;
        if ( (args.renderScale.x > 0.) && (args.renderScale.y > 0.) ) {
            const double dx = Coords::parOrOne(uvPar) / args.renderScale.x; // one pixel, in canonical coordinates
            const double dy = 1. / args.renderScale.y;
            window.x1 -= dx;
            window.x2 += dx;
            window.y1 -= dy;
            window.y2 += dy;
        }
        OfxRectD uvRoI = _uvClip->getRegionOfDefinition(time);
        Coords::rectIntersection(uvRoI, window, &uvRoI);
        rois.setRegionOfInterest(*_uvClip, uvRoI);
    }
}

// LensDistortion RoD estimate (issue #189). The output is the source seen through the render map
// G, from output to source positions (undistort for the Distort direction, distort for
// Undistort), and the RoD is the bounding box of the source RoD boundary points mapped by its
// inverse F (distort for Distort, undistort for Undistort). One of F and G is computed numerically
// (Newton, see DistortionModel.cpp), and when that is F, it may not converge for some points:
// - beyond a fold of the model, where G is not invertible: e.g. for Nuke k1=0.1 k2=0.02, the
//   radial factor r/(1+k1*r^2+k2*r^4) has a maximum, and the source corners have no preimage;
// - or because the initial guess, the source point itself, is beyond a pole of G: e.g. for Nuke
//   k1=-1, G sends the unit circle to infinity, but the source corners are outside it.
// The non-converged results can be 1e12 pixels away even for ordinary parameters. A sample is
// converged if the render's solver converged, or else a more robust one (distortConverged), and G
// is on the image's branch there (lensMapOnImageBranch(): not a root on a mirrored or rotated
// branch). If all samples converged,
// the RoD is their bounding box, as before. Otherwise, the non-converged samples are not used:
// - the RoD contains the format and the source RoD: beyond a fold, the render, which maps the output
//   by G in closed form (only a solved map is checked for such roots, lensSourcePosition()),
//   shows a mirrored copy of the source, which may be visible inside the format (e.g. Nuke k1=1,
//   Distort), and must not be cropped (Natron clips an infinite RoD to the union of the inputs and
//   the format, so its output there is unchanged);
// - and the boundary of the distorted image is found by casting rays in the output from the
//   image of the source RoD center, with G only (in closed form). Along each ray, the image ends
//   where G maps the point outside of the source RoD, or where G leaves the image's branch
//   (det(J_G) <= 0, a fold, or trace(J_G) <= 0). The mirrored copy outside of the format is not in the
//   RoD (as on master for e.g. Nuke k1=0.1, whose sample points all converge).
//
// G is on the image's branch at (x,y), and maps it into the source RoD: (x,y) is in the image.
struct LensDistortionImageTest
{
    const DistortionModel& model;
    bool distort; // the direction is Distort: G = undistort
    const OfxRectD& srcRodPixel;

    bool operator()(double x, double y) const
    {
        double gx, gy;
        G(x, y, &gx, &gy);
        if (gx < srcRodPixel.x1 || srcRodPixel.x2 < gx || gy < srcRodPixel.y1 || srcRodPixel.y2 < gy) {
            return false;
        }

        return onImageBranch(x, y, gx, gy);
    }

    // G is on the image's branch at (x,y): det(J_G) > 0 and trace(J_G) > 0 (lensMapOnImageBranch())
    bool onImageBranch(double x, double y) const
    {
        double gx, gy;
        G(x, y, &gx, &gy);

        return onImageBranch(x, y, gx, gy);
    }

    // the same, where (gx,gy) = G(x,y)
    bool onImageBranch(double x, double y, double gx, double gy) const
    {
        return lensMapOnImageBranch(model, /*undistortMap=*/ distort, x, y, gx, gy);
    }

    void G(double x, double y, double* gx, double* gy) const
    {
        if (distort) {
            model.undistort(x, y, gx, gy);
        } else {
            model.distort(x, y, gx, gy);
        }
    }
};

// The end of the image along the ray from (ox,oy) at angle theta: a point outside the image,
// found by doubling the distance from 1 pixel, then by bisection to a quarter of a pixel, and
// such that the point a quarter of a pixel before it is in the image. The doubling may jump over
// a gap of the image along the ray (it then returns the end of a farther part, which is still in
// the image: the RoD can only be larger). If the image goes on for 2^32 pixels (more than
// kOfxFlagInfiniteMax), the last point is returned (the RoD is clamped to the infinite region
// afterwards). Every evaluated point is finite: at most 2^32 pixels from (ox,oy).
static OfxPointD
lensDistortionRayEnd(const LensDistortionImageTest& inImage,
                     double ox,
                     double oy,
                     double theta)
{
    const double ux = std::cos(theta);
    const double uy = std::sin(theta);
    double sa = 0.; // in the image (the origin, or a point found below)
    double sb = 1.; // outside the image, once found
    bool found = false;
    for (int k = 0; k <= 32; ++k, sb *= 2.) {
        if ( !inImage(ox + sb * ux, oy + sb * uy) ) {
            found = true;
            break;
        }
        sa = sb;
    }
    if (found) {
        while (sb - sa > 0.25) {
            const double s = (sa + sb) / 2.;
            if ( inImage(ox + s * ux, oy + s * uy) ) {
                sa = s;
            } else {
                sb = s;
            }
        }
    } else {
        sb = sa;
    }
    OfxPointD p = { ox + sb * ux, oy + sb * uy };

    return p;
}

static inline void
lensDistortionRectAddPoint(const OfxPointD& p,
                           OfxRectD* r)
{
    r->x1 = (std::min)(r->x1, p.x);
    r->x2 = (std::max)(r->x2, p.x);
    r->y1 = (std::min)(r->y1, p.y);
    r->y2 = (std::max)(r->y2, p.y);
}

// Enlarge rodPixel by the image boundary, cast from (ox,oy) (the image of the source RoD center):
// 256 rays, then, for each side of the box, around each of the (up to) 8 best local extremes of
// the ray ends, twice 16 rays over the two neighbouring intervals. Extremes may be at a corner of
// the image (e.g. where a fold meets the image of a source edge) or on a thin spike, which evenly
// spaced rays miss by a few pixels, and the global coarse extreme may not be the true one.
static void
lensDistortionRoDRays(const LensDistortionImageTest& inImage,
                      double ox,
                      double oy,
                      OfxRectD* rodPixel)
{
    const int n = 256;
    const int nExtremes = 8;
    const int nZoom = 16;
    const double dTheta = 2. * OFXS_PI / n;
    OfxPointD ends[n];
    for (int i = 0; i < n; ++i) {
        ends[i] = lensDistortionRayEnd(inImage, ox, oy, i * dTheta);
        lensDistortionRectAddPoint(ends[i], rodPixel);
    }
    for (int side = 0; side < 4; ++side) {
        // the extremal coordinate of a point for this side, to be maximized: -x, -y, x, y
        const double sign = (side < 2) ? -1. : 1.;
        const bool isX = (side % 2 == 0);
        double v[n];
        for (int i = 0; i < n; ++i) {
            v[i] = sign * (isX ? ends[i].x : ends[i].y);
        }
        // the local maxima (on the circle), best first
        int best[nExtremes];
        int nBest = 0;
        for (int i = 0; i < n; ++i) {
            const double vp = v[(i + n - 1) % n];
            const double vn = v[(i + 1) % n];
            if ( !(v[i] >= vp && v[i] > vn) ) { // a plateau counts once
                continue;
            }
            // insert i in best (sorted by decreasing v), keeping the nExtremes best
            int k = (nBest < nExtremes) ? nBest++ : nExtremes;
            while (k > 0 && v[best[k - 1]] < v[i]) {
                if (k < nExtremes) {
                    best[k] = best[k - 1];
                }
                --k;
            }
            if (k < nExtremes) {
                best[k] = i;
            }
        }
        for (int e = 0; e < nBest; ++e) {
            double theta = best[e] * dTheta;
            double half = dTheta; // search [theta - half, theta + half]
            for (int level = 0; level < 2; ++level) {
                const double step = 2. * half / nZoom;
                double thetaBest = theta;
                double vBest = -DBL_MAX;
                for (int j = 0; j <= nZoom; ++j) {
                    const double t = theta - half + j * step;
                    const OfxPointD p = lensDistortionRayEnd(inImage, ox, oy, t);
                    lensDistortionRectAddPoint(p, rodPixel);
                    const double vp = sign * (isX ? p.x : p.y);
                    if (vp > vBest) {
                        vBest = vp;
                        thetaBest = t;
                    }
                }
                theta = thetaBest;
                half = step;
            }
        }
    }
} // lensDistortionRoDRays


// LensDistortion's RoD, first stage: the images of points along the edges of the source RoD (srcRodPixel, in pixels) by
// the inverse of the render map (distort for Distort, undistort for Undistort), into *rodPixel where they converged
// (and, for a numerical inverse, are on the image's branch), else into *rodPixelNonConverged. Returns true if they
// all converged.
static bool
lensDistortionRoDEdges(const DistortionModel& model,
                       bool distort,
                       const OfxRectD& srcRodPixel,
                       OfxRectD* rodPixel,
                       OfxRectD* rodPixelNonConverged)
{
    const DistortionModel* distortionModel = &model;
    // (the non-converged sample points are used only if there is no reliable point to cast rays from:
    // lensDistortionRoDFallback)
    bool allConverged = true;
    // intervals on each edge: a multiple of 10 (so that the 10 intervals used before are a
    // subset, and the RoD can only grow), about one every 32 pixels, at most 60. The bounding
    // box of the samples misses the image of a curved edge by O(1/n^2) (e.g. 5.7 pixels with
    // 10 intervals per edge for Nuke k1=0.69 k2=-0.19 at 4x PAL, issue #189)
    const double w= (srcRodPixel.x2 - srcRodPixel.x1);
    const double h= (srcRodPixel.y2 - srcRodPixel.y1);
    const int xSteps = 10 * (int)(std::max)( 1., (std::min)( 6., std::ceil(w / 320.) ) );
    const int ySteps = 10 * (int)(std::max)( 1., (std::min)( 6., std::ceil(h / 320.) ) );
    // sample i is at x1 + (w / 10) * (i / k) + (w / xSteps) * (i % k), k = xSteps / 10: the
    // positions of the 10 intervals used before are exactly the same
    const int xk = xSteps / 10;
    const int yk = ySteps / 10;
    const double xstep10 = w / 10;
    const double ystep10 = h / 10;
    const double xstep = w / xSteps;
    const double ystep= h / ySteps;
    // F, the inverse of the render map, and G are described above lensDistortionRoDRays.
    // G is given in closed form (see lensDistortionRoDRays) only if F is computed numerically
    const bool fNumerical = distort ? distortionModel->distortIsNumerical() : distortionModel->undistortIsNumerical();
    const LensDistortionImageTest inImage = { *distortionModel, distort, srcRodPixel };
    auto addSample = [&](double x, double y) {
        double xo, yo;
        // if F is computed numerically: converged, and on the image's branch (G(xo,yo) is
        // (x,y), on the boundary of the source RoD, up to the residual: only test the
        // branch). A closed-form F gives the same points as before.
        const bool converged = ( distort ? distortionModel->distortConverged(x, y, &xo, &yo) : distortionModel->undistortConverged(x, y, &xo, &yo) ) &&
                               ( !fNumerical || inImage.onImageBranch(xo, yo) );
        OfxRectD& r = converged ? *rodPixel : *rodPixelNonConverged;
        allConverged = allConverged && converged;
        r.x1 = (std::min)(r.x1, xo);
        r.x2 = (std::max)(r.x2, xo);
        r.y1 = (std::min)(r.y1, yo);
        r.y2 = (std::max)(r.y2, yo);
    };
    for (int i = 0; i <= xSteps; ++i) {
        for (int j = 0; j < 2; ++j) {
            double x = srcRodPixel.x1 + xstep10 * (i / xk) + xstep * (i % xk);
            double y = srcRodPixel.y1 + h * j;
            addSample(x, y);
        }
    }
    for (int i = 0; i < 2; ++i) {
        for (int j = 1; j < ySteps; ++j) {
            double x = srcRodPixel.x1 + w * i;
            double y = srcRodPixel.y1 + ystep10 * (j / yk) + ystep * (j % yk);
            addSample(x, y);
        }
    }

    return allConverged;
}

// LensDistortion's RoD where an edge point did not converge: the RoD contains the format and the source RoD (a
// mirrored copy of the source, through the closed-form G, may be visible there), and the rays cast from the image
// of the source RoD center (lensDistortionRoDRays), if it is in the image; else the non-converged points
static void
lensDistortionRoDFallback(const DistortionModel& model,
                          bool distort,
                          const OfxRectD& format,
                          const OfxRectD& srcRodPixel,
                          const OfxRectD& rodPixelNonConverged,
                          OfxRectD* rodPixelOut)
{
    const DistortionModel* distortionModel = &model;
    OfxRectD& rodPixel = *rodPixelOut;
    const LensDistortionImageTest inImage = { *distortionModel, distort, srcRodPixel };
    rodPixel.x1 = (std::min)( rodPixel.x1, (std::min)(format.x1, srcRodPixel.x1) );
    rodPixel.x2 = (std::max)( rodPixel.x2, (std::max)(format.x2, srcRodPixel.x2) );
    rodPixel.y1 = (std::min)( rodPixel.y1, (std::min)(format.y1, srcRodPixel.y1) );
    rodPixel.y2 = (std::max)( rodPixel.y2, (std::max)(format.y2, srcRodPixel.y2) );
    double ox, oy;
    const double cx = (srcRodPixel.x1 + srcRodPixel.x2) / 2.;
    const double cy = (srcRodPixel.y1 + srcRodPixel.y2) / 2.;
    const bool converged = distort ? distortionModel->distortConverged(cx, cy, &ox, &oy) : distortionModel->undistortConverged(cx, cy, &ox, &oy);
    if ( converged && inImage(ox, oy) ) {
        lensDistortionRoDRays(inImage, ox, oy, &rodPixel);
    } else {
        // no reliable point to cast rays from: use the non-converged points, as before
        // (the RoD is then usually clamped to the infinite region)
        rodPixel.x1 = (std::min)(rodPixel.x1, rodPixelNonConverged.x1);
        rodPixel.x2 = (std::max)(rodPixel.x2, rodPixelNonConverged.x2);
        rodPixel.y1 = (std::min)(rodPixel.y1, rodPixelNonConverged.y1);
        rodPixel.y2 = (std::max)(rodPixel.y2, rodPixelNonConverged.y2);
    }
}

// LensDistortion's RoD with Crop To Format: the RoD (canonical) clamped to the source format on each side where the
// source RoD (srcRodPixel, in pixels) is within the format and the RoD in pixels (rodPixel) goes beyond it, so that
// a distortion that only moves the edges inwards or outwards doesn't change the format (unwanted crops are avoided).
// An empty RoD (all the sample points beyond the same infinite flag) stays empty: cropping it to the format would make
// a non-empty RoD out of nothing. Otherwise, the tests below on the unclamped rodPixel give the same results as on the
// clamped one (the format is within the int range).
void
DistortionPlugin::cropLensDistortionRoD(double time,
                                        const OfxPointD& renderScale,
                                        const OfxRectD& rodPixel,
                                        const OfxRectD& srcRodPixel,
                                        OfxRectD* rodOut)
{
    OfxRectD& rod = *rodOut;
    if ( OFX::Coords::rectIsEmpty(rod) || !_cropToFormat || !_cropToFormat->getValueAtTime(time) ) {
        return;
    }
    OfxRectI srcFormat;
    double par;
    getInputClipFormatI(_srcClip, time, &par, &srcFormat);
    OfxRectI srcFormatEnclosing;
    srcFormatEnclosing.x1 = std::floor(srcFormat.x1 * renderScale.x);
    srcFormatEnclosing.x2 = std::ceil(srcFormat.x2 * renderScale.x);
    srcFormatEnclosing.y1 = std::floor(srcFormat.y1 * renderScale.y);
    srcFormatEnclosing.y2 = std::ceil(srcFormat.y2 * renderScale.y);
    srcFormat.x1 = std::ceil(srcFormat.x1 * renderScale.x);
    srcFormat.x2 = std::floor(srcFormat.x2 * renderScale.x);
    srcFormat.y1 = std::ceil(srcFormat.y1 * renderScale.y);
    srcFormat.y2 = std::floor(srcFormat.y2 * renderScale.y);
    if (! Coords::rectIsEmpty(srcFormat) ) {
        if (rodPixel.x1 < srcFormat.x1 && srcRodPixel.x1 >= srcFormatEnclosing.x1) {
            rod.x1 = srcFormat.x1 / renderScale.x * par;
        }
        if (rodPixel.x2 > srcFormat.x2 && srcRodPixel.x2 <= srcFormatEnclosing.x2) {
            rod.x2 = srcFormat.x2 / renderScale.x * par;
        }
        if (rodPixel.y1 < srcFormat.y1 && srcRodPixel.y1 >= srcFormatEnclosing.y1) {
            rod.y1 = srcFormat.y1 / renderScale.y;
        }
        if (rodPixel.y2 > srcFormat.y2 && srcRodPixel.y2 <= srcFormatEnclosing.y2) {
            rod.y2 = srcFormat.y2 / renderScale.y;
        }
    }
}

// LensDistortion's RoD (version 3 and later; version 2 uses the source RoD): the bounding box of the images of the
// edges of the source RoD by the inverse of the render map (lensDistortionRoDEdges, lensDistortionRoDFallback), with
// a margin, cropped to the format (cropLensDistortionRoD)
bool
DistortionPlugin::getLensDistortionRoD(const RegionOfDefinitionArguments &args,
                                       OfxRectD &rod)
{
    const double time = args.time;
    if (_majorVersion < 3) {
        return false; // use source RoD
    }
    OfxRectD format = {0, 1, 0, 1};
    double par = 1.;
    getLensDistortionFormat(time, args.renderScale, &format, &par);

    DirectionEnum direction = eDirectionDistort; // also for a value that is not an option: the render fails
    if (_direction) {
        direction = ofxsChoiceToEnum(_direction->getValue(), eDirectionUndistort).value_or(direction);
    }
    auto_ptr<DistortionModel> distortionModel( getDistortionModel(format, args.renderScale, time) );

    // empty, enlarged by each point below (+-DBL_MAX, since infinity is undefined behaviour with -ffinite-math-only)
    OfxRectD rodPixel = { DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX };
    assert( OFX::Coords::rectIsEmpty(rodPixel) );

    OfxRectD srcRodPixel;
    if (_srcClip && _srcClip->isConnected()) {
        OfxRectD srcRod = _srcClip->getRegionOfDefinition(time);
        const double srcPar = Coords::parOrOne( _srcClip->getPixelAspectRatio() );
        srcRodPixel.x1 = srcRod.x1 * args.renderScale.x / srcPar;
        srcRodPixel.y1 = srcRod.y1 * args.renderScale.y;
        srcRodPixel.x2 = srcRod.x2 * args.renderScale.x / srcPar;
        srcRodPixel.y2 = srcRod.y2 * args.renderScale.y;
    } else {
        srcRodPixel.x1 = format.x1;
        srcRodPixel.y1 = format.y1;
        srcRodPixel.x2 = format.x2;
        srcRodPixel.y2 = format.y2;
    }
    if (OFX::Coords::rectIsEmpty(srcRodPixel)) {
        return false;
    }
    const bool distort = (direction == eDirectionDistort);
    // the non-converged sample points, used only if there is no reliable point to cast rays from
    OfxRectD rodPixelNonConverged = { DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX };
    if ( !lensDistortionRoDEdges(*distortionModel, distort, srcRodPixel, &rodPixel, &rodPixelNonConverged) ) {
        lensDistortionRoDFallback(*distortionModel, distort, format, srcRodPixel, rodPixelNonConverged, &rodPixel);
    }
    // at least one point was added. The box may be zero-wide or zero-high (not empty): a
    // degenerate model, e.g. a squeeze of 0, maps the source to a line (issue #336); the
    // margin below makes it non-empty
    assert(rodPixel.x1 <= rodPixel.x2 && rodPixel.y1 <= rodPixel.y2);
    // extra margin for blackOutside. On a host that folds the edge handling of transforms, the source image may
    // carry a folded Black Outside or Extend Edges that replaces this effect's own (#539, see setupAndProcess),
    // and this action can't see it (it is only on the fetched image): the margin is always there, black with
    // Black Outside, the edge pixels with Extend Edges (or Black Outside off)
    bool blackOutsideMargin = _blackOutside->getValueAtTime(time);
#ifdef OFXS_SUPPORT_HAS_TRANSFORM_EDGES
    blackOutsideMargin = blackOutsideMargin || getImageEffectHostDescription()->supportsTransformEdges;
#endif
    if (blackOutsideMargin) {
        rodPixel.x1 -= 1;
        rodPixel.x2 += 1;
        rodPixel.y1 -= 1;
        rodPixel.y2 += 1;
    }
    // Slight extra margin, just in case.
    rodPixel.x1 -= 2;
    rodPixel.x2 += 2;
    rodPixel.y1 -= 2;
    rodPixel.y2 += 2;

    lensDistortionPixelToCanonicalClamped(rodPixel, args.renderScale, par, &rod);
    /*
    printf("getRegionOfDefinition: rs=(%g,%g) srcrodp=(%g,%g,%g,%g) -> rodPixel(%g,%g,%g,%g) rodCanonical=(%g,%g,%g,%g)\n",
           args.renderScale.x, args.renderScale.y,
           srcRod.x1, srcRod.y1, srcRod.x2, srcRod.y2,
           rodPixel.x1, rodPixel.y1, rodPixel.x2, rodPixel.y2,
           rod.x1, rod.y1, rod.x2, rod.y2);
     */
    cropLensDistortionRoD(time, args.renderScale, rodPixel, srcRodPixel, &rod);

    return true;
}

// The OFX spec only calls kOfxImageEffectActionGetTimeDomain in the general context, where LensDistortion's inputs are all
// optional (its default would be infinite): there, the spec's rule applied to the connected non-mask inputs, the
// connected Source's frame range (the Mask never counts). IDistort and STMap, whose inputs are mandatory, keep the
// host's default
bool
DistortionPlugin::getTimeDomain(OfxRangeD &range)
{
    if ( (_plugin != eDistortionPluginLensDistortion) || (getContext() != eContextGeneral) ) {
        return false;
    }

    return ofxsTimeDomainUnionOfConnectedClips({ _srcClip }, range);
}

bool
DistortionPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                        OfxRectD &rod)
{
    const double time = args.time;

    switch (_plugin) {
    case eDistortionPluginSTMap: {
        // test the UV clip, not the source clip, as getClipPreferences() does: the RoD of a
        // disconnected UV clip is meaningless, and the source does not affect the geometry
        if ( _uvClip && _uvClip->isConnected() ) {
            // STMap: RoD is the same as uv map
            rod = _uvClip->getRegionOfDefinition(time);

            return true;
        }
        break;
    }
    case eDistortionPluginIDistort: {
        if (_srcClip && _srcClip->isConnected()) {
            // IDistort: RoD is the same as srcClip
            rod = _srcClip->getRegionOfDefinition(time);

            return true;
        }
        break;
    }
    case eDistortionPluginLensDistortion:

        return getLensDistortionRoD(args, rod);
    case eDistortionPluginGridWarp:
        // GridWarp is its own effect (GridWarp.cpp)
        assert(false);
        break;
    } // switch (_plugin)

    return false;
}

#ifdef OFX_EXTENSIONS_NUKE
OfxStatus
DistortionPlugin::getClipComponents(const ClipComponentsArguments& args,
                                    ClipComponentsSetter& clipComponents)
{
    // describe() makes the effect multi-planar on a multi-plane V1 host (no dynamic choices) as well as on a V2 one
    assert(gIsMultiPlaneV1 || gIsMultiPlaneV2);

    OfxStatus stat = kOfxStatReplyDefault;
    if (_uvClip) {
        // a UV channel menu that names a layer that the UV input lacks posts the render's error
        // (kMultiPlaneMessageMissingChannels), as soon as the layer goes missing
        stat = getClipComponentsWithMissingMessage(args, clipComponents, _srcClip);
    }
    return stat;
} // getClipComponents

#endif

void
DistortionPlugin::updateVisibility()
{
    if (_plugin == eDistortionPluginLensDistortion) {
        {
            GeneratorExtentEnum extent = ofxsChoiceToEnum(_extent->getValue(), eGeneratorExtentDefault).value_or(eGeneratorExtentDefault);
            bool hasFormat = (extent == eGeneratorExtentFormat);
            bool hasSize = (extent == eGeneratorExtentSize);

            _format->setIsSecretAndDisabled(!hasFormat);
            _size->setIsSecretAndDisabled(!hasSize);
            _recenter->setIsSecretAndDisabled(!hasSize);
            _btmLeft->setIsSecretAndDisabled(!hasSize);
        }

        const int distortionModel = _distortionModel->getValue(); // not cast: see getDistortionModel()

        _k1->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
        _k2->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
        _center->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
        // version 5: a spherical lens ignores the squeeze, twist, anamorphic scale and asymmetric distortion (as
        // getDistortionModel does), which are then disabled
        bool spherical = false;
        if (_lens) {
            _lens->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
            spherical = ( _lens->getValue() == (int)eLensTypeSpherical );
        }
        _squeeze->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
        _asymmetric->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
        _squeeze->setEnabled(distortionModel == eDistortionModelNuke && !spherical);
        _asymmetric->setEnabled(distortionModel == eDistortionModelNuke && !spherical);
        if (_twist) {
            _twist->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
            _anamorphicScale->setIsSecretAndDisabled(distortionModel != eDistortionModelNuke);
            _twist->setEnabled(distortionModel == eDistortionModelNuke && !spherical);
            _anamorphicScale->setEnabled(distortionModel == eDistortionModelNuke && !spherical);
        }

        _pfFile->setIsSecretAndDisabled(distortionModel != eDistortionModelPFBarrel);
        if (_pfReload) {
            _pfReload->setIsSecretAndDisabled(distortionModel != eDistortionModelPFBarrel);
        }
        _pfC3->setIsSecretAndDisabled(distortionModel != eDistortionModelPFBarrel);
        _pfC5->setIsSecretAndDisabled(distortionModel != eDistortionModelPFBarrel);
        _pfSqueeze->setIsSecretAndDisabled(distortionModel != eDistortionModelPFBarrel);
        _pfP->setIsSecretAndDisabled(distortionModel != eDistortionModelPFBarrel);

        bool distortionModel3DE = (distortionModel == eDistortionModel3DEClassic ||
                                   distortionModel == eDistortionModel3DEAnamorphic6 ||
                                   distortionModel == eDistortionModel3DEFishEye8 ||
                                   distortionModel == eDistortionModel3DEStandard ||
                                   distortionModel == eDistortionModel3DEAnamorphic4);
        _xa_fov_unit->setIsSecretAndDisabled(!distortionModel3DE);
        _ya_fov_unit->setIsSecretAndDisabled(!distortionModel3DE);
        _xb_fov_unit->setIsSecretAndDisabled(!distortionModel3DE);
        _yb_fov_unit->setIsSecretAndDisabled(!distortionModel3DE);
        _fl_cm->setIsSecretAndDisabled(!distortionModel3DE);
        _fd_cm->setIsSecretAndDisabled(!distortionModel3DE);
        _w_fb_cm->setIsSecretAndDisabled(!distortionModel3DE);
        _h_fb_cm->setIsSecretAndDisabled(!distortionModel3DE);
        _x_lco_cm->setIsSecretAndDisabled(!distortionModel3DE);
        _y_lco_cm->setIsSecretAndDisabled(!distortionModel3DE);
        _pa->setIsSecretAndDisabled(!distortionModel3DE);

        _ld->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEClassic);
        _sq->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEClassic);
        _cx->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEClassic);
        _cy->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEClassic);
        _qu->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEClassic);

        _c2->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard &&
                                    distortionModel != eDistortionModel3DEFishEye8);
        _u1->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard);
        _v1->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard);
        _c4->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard &&
                                    distortionModel != eDistortionModel3DEFishEye8);
        _u3->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard);
        _v3->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard);
        _phi->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard);
        _b->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEStandard);

        _cx02->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cy02->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cx22->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cy22->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cx04->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cy04->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cx24->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cy24->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cx44->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cy44->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4 &&
                                      distortionModel != eDistortionModel3DEAnamorphic6);
        _cx06->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _cy06->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _cx26->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _cy26->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _cx46->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _cy46->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _cx66->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _cy66->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic6);
        _a4phi->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4);
        _a4sqx->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4);
        _a4sqy->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEAnamorphic4);

        _c6->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEFishEye8);
        _c8->setIsSecretAndDisabled(distortionModel != eDistortionModel3DEFishEye8);

        _pta->setIsSecretAndDisabled(distortionModel != eDistortionModelPanoTools);
        _ptb->setIsSecretAndDisabled(distortionModel != eDistortionModelPanoTools);
        _ptc->setIsSecretAndDisabled(distortionModel != eDistortionModelPanoTools);
        _ptd->setIsSecretAndDisabled(distortionModel != eDistortionModelPanoTools);
        _pte->setIsSecretAndDisabled(distortionModel != eDistortionModelPanoTools);
        _ptg->setIsSecretAndDisabled(distortionModel != eDistortionModelPanoTools);
        _ptt->setIsSecretAndDisabled(distortionModel != eDistortionModelPanoTools);

        if (_analysis) {
            _analysis->updateEnabled(); // Solve depends on the model
        }
    }
}

void
DistortionPlugin::changedParam(const InstanceChangedArgs &args,
                               const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    if (_plugin == eDistortionPluginLensDistortion) {
        if ( _analysis && _analysis->changedParam(args, paramName) ) {
            return;
        }
        if ( ( (paramName == kParamDistortionModel) || (paramName == kParamLens) ) && (args.reason == eChangeUserEdit) ) {
            updateVisibility();
        } else if ( (paramName == kParamPFFileReload) ||
            ( (paramName == kParamPFFile) && (args.reason == eChangeUserEdit) ) ) {
            std::string filename;
            _pfFile->getValueAtTime(args.time, filename);
            PFBarrelCommon::FileReader f(filename);
            if ( !f.error_.empty() ) {
                // no persistent message, since this is triggered by a used action
                sendMessage(Message::eMessageError, "", "Error reading file \"" + filename + "\": " + f.error_);
                throwSuiteStatusException(kOfxStatFailed);
            }
            EditBlock eb(*this, kParamPFFile);
            _pfC3->deleteAllKeys();
            _pfC5->deleteAllKeys();
            _pfP->deleteAllKeys();
            if (f.model_ == 0) {
                _pfC5->setValue(0.);
            }
            if (f.nkeys_ == 1) {
                _pfC3->setValue(f.c3_[0]);
                _pfC5->setValue(f.c5_[0]);
                _pfP->setValue(f.xp_[0], f.yp_[0]);
            } else {
                for (int i = 0; i < f.nkeys_; ++i) {
                    _pfC3->setValueAtTime(f.frame_[i], f.c3_[0]);
                    if (f.model_ == 1) {
                        _pfC5->setValueAtTime(f.frame_[i], f.c5_[0]);
                    }
                    _pfP->setValueAtTime(f.frame_[i], f.xp_[0], f.yp_[0]);
                }
            }
        } else if (paramName == kParamGeneratorExtent) {
            updateVisibility();
        } else if (paramName == kParamGeneratorFormat) {
            //the host does not handle the format itself, do it ourselves; a Format value that is not one of its
            //options (a corrupt project, a buggy host or a script, #506) leaves the size and PAR as they are
            setFormatSizeAndPar(_format->getValue(), *_formatSize, *_formatPar);
        } else if (paramName == kParamGeneratorCenter) {
            Clip* srcClip = _srcClip;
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
            _size->getValue(rectangle.x2, rectangle.y2);
            _btmLeft->getValue(rectangle.x1, rectangle.y1);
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
        return;
    }
    if (_plugin == eDistortionPluginIDistort ||
        _plugin == eDistortionPluginSTMap) {
        if (gIsMultiPlaneV2) {
            MultiPlaneEffect::changedParam(args, paramName);
        }
    }
}

//mDeclarePluginFactory(DistortionPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<DistortionPluginEnum plugin, int majorVersion>
class DistortionPluginFactory
    : public PluginFactoryHelper<DistortionPluginFactory<plugin, majorVersion> >
{
public:
    DistortionPluginFactory(const std::string & id, unsigned int verMaj, unsigned int verMin)
    : PluginFactoryHelper<DistortionPluginFactory<plugin, majorVersion> >(id, verMaj, verMin)
    {
    }
    virtual void load() OVERRIDE FINAL {ofxsThreadSuiteCheck();}
    virtual void describe(ImageEffectDescriptor &desc) OVERRIDE FINAL;
    virtual void describeInContext(ImageEffectDescriptor &desc, ContextEnum context) OVERRIDE FINAL;
    virtual ImageEffect* createInstance(OfxImageEffectHandle handle, ContextEnum context) OVERRIDE FINAL;
};

// Whether the plug-in may read its Source at other frames than the current one: the buttons of LensDistortion's analysis
// do. "it is an error for a plugin to attempt random temporal image access" without saying so, or if the host doesn't
// support it (ofxImageClip.rst)
template<DistortionPluginEnum plugin>
static bool
readsOtherFrames(int majorVersion)
{
    return (plugin == eDistortionPluginLensDistortion) && (majorVersion >= kPluginVersionLensDistortion5) &&
           getImageEffectHostDescription()->temporalClipAccess;
}

template<DistortionPluginEnum plugin, int majorVersion>
void
DistortionPluginFactory<plugin, majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    switch (plugin) {
    case eDistortionPluginSTMap:
        desc.setLabel(kPluginSTMapName);
        desc.setPluginGrouping(kPluginSTMapGrouping);
        desc.setPluginDescription(kPluginSTMapDescription);
        break;
    case eDistortionPluginIDistort:
        desc.setLabel(kPluginIDistortName);
        desc.setPluginGrouping(kPluginIDistortGrouping);
        desc.setPluginDescription(kPluginIDistortDescription);
        break;
    case eDistortionPluginLensDistortion:
        desc.setLabel(kPluginLensDistortionName);
        desc.setPluginGrouping(kPluginLensDistortionGrouping);
        desc.setPluginDescription( (this->getMajorVersion() >= kPluginVersionLensDistortion5) ? kPluginLensDistortionDescription kPluginLensDistortionDescriptionAnalysis
                                   : kPluginLensDistortionDescription );
        break;
    }

    //desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    //desc.addSupportedContext(eContextPaint);
    switch (plugin) {
    case eDistortionPluginSTMap:
        //desc.addSupportedBitDepth(eBitDepthUByte); // not yet supported (requires special processing for uv clip values)
        //desc.addSupportedBitDepth(eBitDepthUShort);
        desc.addSupportedBitDepth(eBitDepthFloat);
        break;
    case eDistortionPluginIDistort:
        //desc.addSupportedBitDepth(eBitDepthUByte); // not yet supported (requires special processing for uv clip values)
        //desc.addSupportedBitDepth(eBitDepthUShort);
        desc.addSupportedBitDepth(eBitDepthFloat);
        break;
    case eDistortionPluginLensDistortion:
        desc.addSupportedBitDepth(eBitDepthUByte);
        desc.addSupportedBitDepth(eBitDepthUShort);
        desc.addSupportedBitDepth(eBitDepthFloat);
        break;
    }


    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess( readsOtherFrames<plugin>( this->getMajorVersion() ) );
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs( pluginSupportsMultipleClipPARs(plugin) );
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    desc.setSupportsRenderQuality(true);
#ifdef OFX_EXTENSIONS_NUKE
    // ask the host to render all planes
    desc.setPassThroughForNotProcessedPlanes(ePassThroughLevelRenderAllRequestedPlanes);
#endif

#ifdef OFX_EXTENSIONS_NATRON
    desc.setChannelSelector(ePixelComponentNone); // we have our own channel selector
#endif


    gIsMultiPlaneV1 = false;
    gIsMultiPlaneV2 = false;
#if defined(OFX_EXTENSIONS_NUKE)
    gIsMultiPlaneV1 = getImageEffectHostDescription()->isMultiPlanar;
#endif
#if defined(OFX_EXTENSIONS_NUKE) && defined(OFX_EXTENSIONS_NATRON)
    gIsMultiPlaneV2 = getImageEffectHostDescription()->supportsDynamicChoices && gIsMultiPlaneV1;
    if ((gIsMultiPlaneV1 || gIsMultiPlaneV2) && (plugin == eDistortionPluginSTMap || plugin == eDistortionPluginIDistort)) {
        // This enables fetching different planes from the input.
        // Generally the user will read a multi-layered EXR file in the Reader node and then use the shuffle
        // to redirect the plane's channels into RGBA color plane.

        desc.setIsMultiPlanar(true);
    }
#endif
    if (plugin == eDistortionPluginLensDistortion) {
        if (this->getMajorVersion() >= kPluginVersionLensDistortion5) {
            LensAnalysis::describeOverlay(desc);
        } else {
            ofxsSetOverlayInteractDescriptorV2(desc, new GeneratorOverlayDescriptorV2);
        }
    }
    if ( (plugin == eDistortionPluginLensDistortion && this->getMajorVersion() < kPluginVersionLensDistortionMajor) ||
         (plugin != eDistortionPluginLensDistortion && this->getMajorVersion() < kPluginVersionMajor) ) {
        desc.setIsObsolete(true);
    }
#ifdef OFX_EXTENSIONS_NATRON
    if (getImageEffectHostDescription()->isNatron) {
        gHostIsNatron = true;
        gHostSupportsFormat = true;
    }
#endif
} // >::describe

static void
addWrapOptions(ChoiceParamDescriptor* channel,
               WrapEnum def)
{
    assert(channel->getNOptions() == eWrapClamp);
    channel->appendOption(kParamWrapOptionClamp);
    assert(channel->getNOptions() == eWrapRepeat);
    channel->appendOption(kParamWrapOptionRepeat);
    assert(channel->getNOptions() == eWrapMirror);
    channel->appendOption(kParamWrapOptionMirror);
    channel->setDefault(def);
}

// The shared (Un)premult params, which the render never read: kept for saved projects, but secret.
// IDistort and STMap have Premultiplied (kParamChannelUnpremultUV) instead.
static void
describeUnusedPremultParams(ImageEffectDescriptor &desc,
                            PageParamDescriptor *page)
{
    ofxsPremultDescribeParams(desc, page);
    ParamDescriptor* premult = desc.getParamDescriptor(kParamPremult);
    assert(premult);
    if (premult) {
        premult->setIsSecret(true);
    }
}

template<DistortionPluginEnum plugin, int majorVersion>
void
DistortionPluginFactory<plugin, majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                                   ContextEnum context)
{
#ifdef OFX_EXTENSIONS_NUKE
    if ( gIsMultiPlaneV2 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 2, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    } else if (gIsMultiPlaneV1 && !fetchSuite(kFnOfxImageEffectPlaneSuite, 1, true) ) {
        throwHostMissingSuiteException(kFnOfxImageEffectPlaneSuite);
    }
#endif

    if (plugin ==  eDistortionPluginSTMap) {
        // create the uv clip
        // uv clip is defined first, because the output format is taken from the RoD of the first clip in Nuke
        ClipDescriptor *uvClip = desc.defineClip(kClipUV);
        uvClip->addSupportedComponent(ePixelComponentRGBA);
        uvClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NUKE
        uvClip->addSupportedComponent(ePixelComponentXY);
#endif
        uvClip->addSupportedComponent(ePixelComponentAlpha);
        uvClip->setTemporalClipAccess(false);
        uvClip->setSupportsTiles(kSupportsTiles);
        uvClip->setIsMask(false);
        uvClip->setOptional(false);
    }
    // create the mandated source clip
    ClipDescriptor *srcClip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    srcClip->addSupportedComponent(ePixelComponentRGBA);
    srcClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NUKE
    srcClip->addSupportedComponent(ePixelComponentXY);
#endif
    srcClip->addSupportedComponent(ePixelComponentAlpha);
    srcClip->setTemporalClipAccess( readsOtherFrames<plugin>( this->getMajorVersion() ) );
    srcClip->setSupportsTiles(kSupportsTiles);
#ifdef OFX_EXTENSIONS_NUKE
    srcClip->setCanTransform(true); // we can concatenate transforms upwards on srcClip only
#endif
    srcClip->setIsMask(false);
    if (plugin == eDistortionPluginLensDistortion) {
        // in LensDistortion, if Output Mode is set to STMap, the size is taken from the project size
        srcClip->setOptional(true);
    }
    if (plugin == eDistortionPluginIDistort) {
        // create the uv clip
        ClipDescriptor *uvClip = desc.defineClip(kClipUV);
        uvClip->addSupportedComponent(ePixelComponentRGBA);
        uvClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NUKE
        uvClip->addSupportedComponent(ePixelComponentXY);
#endif
        uvClip->addSupportedComponent(ePixelComponentAlpha);
        uvClip->setTemporalClipAccess(false);
        uvClip->setSupportsTiles(kSupportsTiles);
        uvClip->setIsMask(false);
    }

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);
    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->addSupportedComponent(ePixelComponentRGB);
#ifdef OFX_EXTENSIONS_NUKE
    dstClip->addSupportedComponent(ePixelComponentXY);
#endif
    dstClip->addSupportedComponent(ePixelComponentAlpha);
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

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessR);
        param->setLabelAndHint(kParamProcessRLabel);
        param->setDefault(true);
#ifdef OFX_EXTENSIONS_NUKE
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessG);
        param->setLabelAndHint(kParamProcessGLabel);
        param->setDefault(true);
#ifdef OFX_EXTENSIONS_NUKE
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessB);
        param->setLabelAndHint(kParamProcessBLabel);
        param->setDefault(true);
#ifdef OFX_EXTENSIONS_NUKE
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamProcessA);
        param->setLabelAndHint(kParamProcessALabel);
        param->setDefault(true);
        if (page) {
            page->addChild(*param);
        }
    }

    if ( (plugin == eDistortionPluginIDistort) ||
         ( plugin == eDistortionPluginSTMap) ) {
        std::vector<std::string> clipsForChannels(1);
        clipsForChannels[0] = kClipUV;

        // multi-plane V1 or V2: the Factory describes the menus (on V1, with the options of 2.5.0's hand-made ones) and
        // sets SupportExt's host flags, which MultiPlaneEffect::getClipComponents asserts. On V1 they stay animatable,
        // as in 2.5.0 (saved projects may have keys), although the Factory makes them non-animating.
        // (kParamChannel*Label are the label and the hint: the bools follow them)
        if (gIsMultiPlaneV1 || gIsMultiPlaneV2) {
            {
                ChoiceParamDescriptor* param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamChannelU, kParamChannelULabel,
                                                                                                           /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                           /*keepsMissingOption=*/ true); // a loaded one too
#ifdef OFX_EXTENSIONS_NUKE
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
                param->setDefault(eInputChannelR);
                if (!gIsMultiPlaneV2) {
                    param->setAnimates(true);
                }
            }
            {
                ChoiceParamDescriptor* param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamChannelV, kParamChannelVLabel,
                                                                                                           /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                           /*keepsMissingOption=*/ true);
                param->setDefault(eInputChannelG);
                if (!gIsMultiPlaneV2) {
                    param->setAnimates(true);
                }
            }
            {
                ChoiceParamDescriptor* param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamChannelA, kParamChannelALabel,
                                                                                                           /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                           /*keepsMissingOption=*/ true);
                param->setDefault(eInputChannelA);
                if (!gIsMultiPlaneV2) {
                    param->setAnimates(true);
                }
            }
        } else {
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamChannelU);
                param->setLabelAndHint(kParamChannelULabel);
#ifdef OFX_EXTENSIONS_NUKE
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*addOnlyColorPlane*/);
                param->setDefault(eInputChannelR);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamChannelV);
                param->setLabelAndHint(kParamChannelVLabel);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*addOnlyColorPlane*/);
                param->setDefault(eInputChannelG);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamChannelA);
                param->setLabelAndHint(kParamChannelALabel);
                MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*addOnlyColorPlane*/);
                param->setDefault(eInputChannelA);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamUVOffset);
            param->setLabelAndHint(kParamUVOffsetLabel);
            param->setDefault(0., 0.);
            param->setDoubleType(eDoubleTypePlain);
            param->setDisplayRange(0., 0., 1., 1.);
            param->setDimensionLabels("U", "V");
            param->setUseHostNativeOverlayHandle(false);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamUVScale);
            param->setLabelAndHint(kParamUVScaleLabel);
            param->setDoubleType(eDoubleTypeScale);
            param->setDefault(1., 1.);
            param->setDisplayRange(0., 0., 100., 100.);
            param->setDimensionLabels("U", "V");
            param->setUseHostNativeOverlayHandle(false);
            if (page) {
                page->addChild(*param);
            }
        }

        // added in version 2.1 (#303): no blur by default; after the UV offset and scale (#386)
        if (gIsMultiPlaneV1 || gIsMultiPlaneV2) {
            ChoiceParamDescriptor* param = MultiPlane::Factory::describeInContextAddPlaneChannelChoice(desc, page, clipsForChannels, kParamChannelBlur, kParamChannelBlurLabel,
                                                                                                       /*addConstants=*/ true, /*addNoneOption=*/ false,
                                                                                                       /*keepsMissingOption=*/ true); // a loaded one too
            param->setDefault(eInputChannel0);
            // animatable on V1, as the U, V and A Channel menus above
            if (!gIsMultiPlaneV2) {
                param->setAnimates(true);
            }
        } else {
            ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamChannelBlur);
            param->setLabelAndHint(kParamChannelBlurLabel);
            MultiPlane::Factory::addInputChannelOptionsRGBA(param, clipsForChannels, true /*addConstants*/, true /*addOnlyColorPlane*/);
            param->setDefault(eInputChannel0);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamBlurScale);
            param->setLabelAndHint(kParamBlurScaleLabel);
            param->setDefault(1.);
            param->setDisplayRange(0., 100.);
            if (page) {
                page->addChild(*param);
            }
        }

        if (plugin == eDistortionPluginSTMap) {
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamWrapU);
                param->setLabelAndHint(kParamWrapULabel);
#ifdef OFX_EXTENSIONS_NUKE
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
#endif
                addWrapOptions(param, eWrapClamp);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamWrapV);
                param->setLabelAndHint(kParamWrapVLabel);
                addWrapOptions(param, eWrapClamp);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }

    if (plugin == eDistortionPluginLensDistortion) {
        {
            ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamDistortionModel);
            param->setLabelAndHint(kParamDistortionModelLabel);
            assert(param->getNOptions() == eDistortionModelNuke);
            param->appendOption(kParamDistortionModelOptionNuke);
            assert(param->getNOptions() == eDistortionModelPFBarrel);
            param->appendOption(kParamDistortionModelOptionPFBarrel);
            assert(param->getNOptions() == eDistortionModel3DEClassic);
            param->appendOption(kParamDistortionModelOption3DEClassic);
            assert(param->getNOptions() == eDistortionModel3DEAnamorphic6);
            param->appendOption(kParamDistortionModelOption3DEAnamorphic6);
            assert(param->getNOptions() == eDistortionModel3DEFishEye8);
            param->appendOption(kParamDistortionModelOption3DEFishEye8);
            assert(param->getNOptions() == eDistortionModel3DEStandard);
            param->appendOption(kParamDistortionModelOption3DEStandard);
            assert(param->getNOptions() == eDistortionModel3DEAnamorphic4);
            param->appendOption(kParamDistortionModelOption3DEAnamorphic4);
            assert(param->getNOptions() == eDistortionModelPanoTools);
            param->appendOption(kParamDistortionModelOptionPanoTools);
            if (page) {
                page->addChild(*param);
            }
        }
        // Nuke (Lens, Squeeze, Twist and Scale first, then K1, K2 and Center, as the tests/nuke reference)
        if (majorVersion >= kPluginVersionLensDistortion5) {
            ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamLens);
            param->setLabelAndHint(kParamLensLabel);
            assert(param->getNOptions() == eLensTypeSpherical);
            param->appendOption(kParamLensOptionSpherical);
            assert(param->getNOptions() == eLensTypeAnamorphic);
            param->appendOption(kParamLensOptionAnamorphic);
            param->setDefault( (int)eLensTypeSpherical );
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSqueeze);
            param->setLabelAndHint(kParamSqueezeLabel);
            param->setDefault(1.);
            if (majorVersion >= kPluginVersionLensDistortion5) {
                param->setRange(kLensSqueezeMin, kLensSqueezeMax);
            }
            param->setDisplayRange(kLensSqueezeMin, kLensSqueezeMax);
            if (page) {
                page->addChild(*param);
            }
        }
        if (majorVersion >= kPluginVersionLensDistortion5) {
            // version 5: Twist and Scale, after Squeeze as in the tests/nuke reference
            {
                DoubleParamDescriptor *param = desc.defineDoubleParam(kParamTwist);
                param->setLabelAndHint(kParamTwistLabel);
                param->setDefault(0.);
                param->setRange(-kLensTwistMax, kLensTwistMax);
                param->setDisplayRange(-kLensTwistMax, kLensTwistMax);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamAnamorphicScale);
                param->setLabelAndHint(kParamAnamorphicScaleLabel);
                param->setDefault(1., 1.);
                param->setRange(kLensScaleMin, kLensScaleMin, kLensScaleMax, kLensScaleMax); // positive (DistortionModel.h)
                param->setDisplayRange(kLensScaleMin, kLensScaleMin, kLensScaleMax, kLensScaleMax);
                param->setDoubleType(eDoubleTypeScale);
                param->setUseHostNativeOverlayHandle(false);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamK1);
            param->setLabelAndHint(kParamK1Label);
            param->setDisplayRange(-0.5, 0.5);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamK2);
            param->setLabelAndHint(kParamK2Label);
            param->setDisplayRange(-0.5, 0.5);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamCenter);
            param->setLabelAndHint(kParamCenterLabel);
            param->setUseHostNativeOverlayHandle(false);
            param->setDoubleType(eDoubleTypePlain);
            param->setDisplayRange(-1, -1, 1, 1);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamAsymmetric);
            param->setLabelAndHint(kParamAsymmetricLabel);
            param->setDoubleType(eDoubleTypePlain);
            param->setDisplayRange(-0.5, -0.5, 0.5, 0.5);
            param->setUseHostNativeOverlayHandle(false);
            if (page) {
                page->addChild(*param);
            }
        }

        ////////////
        // PFBarrel
        {
            StringParamDescriptor *param = desc.defineStringParam(kParamPFFile);
            param->setLabelAndHint(kParamPFFileLabel);
            param->setStringType(eStringTypeFilePath);
            param->setFilePathExists(true);
#ifdef OFX_EXTENSIONS_NUKE
            if (!getImageEffectHostDescription()->isNatron) {
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
            }
#endif
            if (page) {
                page->addChild(*param);
            }
        }
        if (!getImageEffectHostDescription()->isNatron) {
            // Natron has its own reload button
            PushButtonParamDescriptor *param = desc.definePushButtonParam(kParamPFFileReload);
            param->setLabelAndHint(kParamPFFileReloadLabel);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPFC3);
            param->setLabelAndHint(kParamPFC3Label);
            param->setDisplayRange(-0.5, 0.5);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPFC5);
            param->setLabelAndHint(kParamPFC5Label);
            param->setDisplayRange(-0.5, 0.5);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamPFP);
            param->setLabelAndHint(kParamPFPLabel);
            param->setDisplayRange(0., 0., 1., 1.);
            param->setDefault(0.5, 0.5);
            param->setDoubleType(eDoubleTypePlain);
            param->setUseHostNativeOverlayHandle(false);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPFSqueeze);
            param->setLabelAndHint(kParamPFSqueezeLabel);
            param->setRange(0.0, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.1, 3.);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }

        ////////////////
        // 3DEqualizer
        // fov parameters
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_xa_fov_unit);
            param->setLabelAndHint(kParam3DE4_xa_fov_unitLabel);
            param->setDisplayRange(0., 1.);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_ya_fov_unit);
            param->setLabelAndHint(kParam3DE4_ya_fov_unitLabel);
            param->setDisplayRange(0., 1.);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_xb_fov_unit);
            param->setLabelAndHint(kParam3DE4_xb_fov_unitLabel);
            param->setDisplayRange(0., 1.);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_yb_fov_unit);
            param->setLabelAndHint(kParam3DE4_yb_fov_unitLabel);
            param->setDisplayRange(0., 1.);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }
        // seven builtin parameters
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_focal_length_cm);
            param->setLabelAndHint(kParam3DE4_focal_length_cmLabel);
            param->setRange(0, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.5, 50.);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_custom_focus_distance_cm);
            param->setLabelAndHint(kParam3DE4_custom_focus_distance_cmLabel);
            param->setRange(0, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(10, 1000.);
            param->setDefault(100.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_filmback_width_cm);
            param->setLabelAndHint(kParam3DE4_filmback_width_cmLabel);
            param->setRange(0, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.1, 10.);
            param->setDefault(0.8);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_filmback_height_cm);
            param->setLabelAndHint(kParam3DE4_filmback_height_cmLabel);
            param->setRange(0, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.1, 10.);
            param->setDefault(0.6);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_lens_center_offset_x_cm);
            param->setLabelAndHint(kParam3DE4_lens_center_offset_x_cmLabel);
            param->setDisplayRange(-5., 5.);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_lens_center_offset_y_cm);
            param->setLabelAndHint(kParam3DE4_lens_center_offset_y_cmLabel);
            param->setDisplayRange(-5., 5.);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DE4_pixel_aspect);
            param->setLabelAndHint(kParam3DE4_pixel_aspectLabel);
            param->setRange(0., DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.25, 4.);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }
        // 3DE Classic model
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEDistortion);
            param->setLabelAndHint(kParam3DEDistortionLabel);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEAnamorphicSqueeze);
            param->setLabelAndHint(kParam3DEAnamorphicSqueezeLabel);
            param->setRange(0., DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.25, 4.);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECurvatureX);
            param->setLabelAndHint(kParam3DECurvatureXLabel);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECurvatureY);
            param->setLabelAndHint(kParam3DECurvatureYLabel);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEQuarticDistortion);
            param->setLabelAndHint(kParam3DEQuarticDistortionLabel);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        // 3DE Radial Standard Degree 4
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEDistortionDegree2);
            param->setLabelAndHint(kParam3DEDistortionDegree2Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEUDegree2);
            param->setLabelAndHint(kParam3DEUDegree2Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEVDegree2);
            param->setLabelAndHint(kParam3DEVDegree2Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEQuarticDistortionDegree4);
            param->setLabelAndHint(kParam3DEQuarticDistortionDegree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEUDegree4);
            param->setLabelAndHint(kParam3DEUDegree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEVDegree4);
            param->setLabelAndHint(kParam3DEVDegree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEPhiCylindricDirection);
            param->setLabelAndHint(kParam3DEPhiCylindricDirectionLabel);
            param->setDisplayRange(-90., 90.);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEBCylindricBending);
            param->setLabelAndHint(kParam3DEBCylindricBendingLabel);
            param->setDisplayRange(-0.1, 0.1);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        // 3DE4_Anamorphic_Standard_Degree_4 and 3DE4_Anamorphic_Degree_6
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx02Degree2);
            param->setLabelAndHint(kParam3DECx02Degree2Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy02Degree2);
            param->setLabelAndHint(kParam3DECy02Degree2Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx22Degree2);
            param->setLabelAndHint(kParam3DECx22Degree2Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy22Degree2);
            param->setLabelAndHint(kParam3DECy22Degree2Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx04Degree4);
            param->setLabelAndHint(kParam3DECx04Degree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy04Degree4);
            param->setLabelAndHint(kParam3DECy04Degree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx24Degree4);
            param->setLabelAndHint(kParam3DECx24Degree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy24Degree4);
            param->setLabelAndHint(kParam3DECy24Degree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx44Degree4);
            param->setLabelAndHint(kParam3DECx44Degree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy44Degree4);
            param->setLabelAndHint(kParam3DECy44Degree4Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx06Degree6);
            param->setLabelAndHint(kParam3DECx06Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy06Degree6);
            param->setLabelAndHint(kParam3DECy06Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx26Degree6);
            param->setLabelAndHint(kParam3DECx26Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy26Degree6);
            param->setLabelAndHint(kParam3DECy26Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx46Degree6);
            param->setLabelAndHint(kParam3DECx46Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy46Degree6);
            param->setLabelAndHint(kParam3DECy46Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECx66Degree6);
            param->setLabelAndHint(kParam3DECx66Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DECy66Degree6);
            param->setLabelAndHint(kParam3DECy66Degree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DELensRotation);
            param->setLabelAndHint(kParam3DELensRotationLabel);
            param->setDisplayRange(-2., 2.);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DESqueezeX);
            param->setLabelAndHint(kParam3DESqueezeXLabel);
            param->setRange(0, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.9, 1.1);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DESqueezeY);
            param->setLabelAndHint(kParam3DESqueezeYLabel);
            param->setRange(0, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
            param->setDisplayRange(0.9, 1.1);
            param->setDefault(1.);
            if (page) {
                page->addChild(*param);
            }
        }
        // 3DEFishEye8
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEDegree6);
            param->setLabelAndHint(kParam3DEDegree6Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParam3DEDegree8);
            param->setLabelAndHint(kParam3DEDegree8Label);
            param->setDisplayRange(-0.5, 0.5);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }

        // PanoTools
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPanoToolsA);
            param->setLabelAndHint(kParamPanoToolsALabel);
            param->setDisplayRange(-0.2, 0.2);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPanoToolsB);
            param->setLabelAndHint(kParamPanoToolsBLabel);
            param->setDisplayRange(-0.2, 0.2);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPanoToolsC);
            param->setLabelAndHint(kParamPanoToolsCLabel);
            param->setDisplayRange(-0.2, 0.2);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPanoToolsD);
            param->setLabelAndHint(kParamPanoToolsDLabel);
            param->setDisplayRange(-1000., 1000.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPanoToolsE);
            param->setLabelAndHint(kParamPanoToolsELabel);
            param->setDisplayRange(-1000., 1000.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPanoToolsG);
            param->setLabelAndHint(kParamPanoToolsGLabel);
            param->setDisplayRange(-1000., 1000.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamPanoToolsT);
            param->setLabelAndHint(kParamPanoToolsTLabel);
            param->setDisplayRange(-1000., 1000.);
            if (page) {
                page->addChild(*param);
            }
        }

        // Direction and Output Mode after the model's parameters, as the tests/nuke reference's Mode
        {
            ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamDistortionDirection);
            param->setLabelAndHint(kParamDistortionDirectionLabel);
            assert(param->getNOptions() == eDirectionDistort);
            param->appendOption(kParamDistortionDirectionOptionDistort);
            assert(param->getNOptions() == eDirectionUndistort);
            param->appendOption(kParamDistortionDirectionOptionUndistort);
            // version 5: Undistort, as in the tests/nuke reference; before: Distort, the most straightforward
            // (non-iterative) transform for most models
            param->setDefault( (int)( (majorVersion >= kPluginVersionLensDistortion5) ? eDirectionUndistort : eDirectionDistort ) );
            if (page) {
                page->addChild(*param);
            }
        }
        {
            ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamDistortionOutputMode);
            param->setLabelAndHint(kParamDistortionOutputModeLabel);
            assert(param->getNOptions() == eOutputModeImage);
            param->appendOption(kParamDistortionOutputModeOptionImage);
            assert(param->getNOptions() == eOutputModeSTMap);
            param->appendOption(kParamDistortionOutputModeOptionSTMap);
            if (page) {
                page->addChild(*param);
            }
        }
    }

    if (plugin != eDistortionPluginLensDistortion) {
        // IDistort, STMap: the mask controls and Premultiplied come before the filter (#386), as the
        // reference's premultiplied knob
        ofxsMaskDescribeParams(desc, page);
        {
            BooleanParamDescriptor* param = desc.defineBooleanParam(kParamChannelUnpremultUV);
            param->setLabelAndHint(kParamChannelUnpremultUVLabel);
            param->setDefault(false);
            if (page) {
                page->addChild(*param);
            }
        }
        describeUnusedPremultParams(desc, page);
    }
    // Black Outside: off by default, but on for the obsolete STMap 2. STMap 3 repeats the edge pixels outside
    // the source, as the tests/nuke reference renders show (also at a UV of exactly 0 or 1, where black
    // outside took a half or a quarter of the edge pixel). The default changed with the other version-3
    // behaviours, so it is keyed on the first version-3 major (kPluginVersionUVSquarePixels).
    // Clamp and Deringing (FilterClampEnum): eFilterClampNegative in IDistort and STMap 3 and LensDistortion 5
    ofxsFilterDescribeParamsInterpolate2D( desc, page, (plugin == eDistortionPluginSTMap) && (majorVersion < kPluginVersionUVSquarePixels),
                                           eFilterSetCubic,
                                           ofxsFilterClampFromMajor(majorVersion,
                                                                    (plugin == eDistortionPluginLensDistortion) ? kPluginVersionLensDistortionMajorClamp :
                                                                    kPluginVersionMajorClamp) );
#ifdef OFX_EXTENSIONS_NATRON
    if (plugin == eDistortionPluginLensDistortion && majorVersion >= 4 && getImageEffectHostDescription()->isNatron) {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamCropToFormat);
        param->setLabel(kParamCropToFormatLabel);
        param->setHint(kParamCropToFormatHint);
        param->setDefault(true);
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamUseRoD);
        param->setLabel(kParamUseRoDLabel);
        param->setHint(kParamUseRoDHint);
        // for now, only Natron supports OFX format extension
        param->setEnabled(gHostSupportsFormat);
        param->setDefault(!gHostSupportsFormat);
        param->setAnimates(false);
        if (page) {
            page->addChild(*param);
        }
    }
#endif
    if (plugin == eDistortionPluginLensDistortion) {
        // the output extent and format come after the filter (#387)
        { // Frame format
            // extent
            {
                ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamFormat);
                param->setLabelAndHint(kParamFormatLabel);
                assert(param->getNOptions() == eGeneratorExtentFormat);
                param->appendOption(kParamGeneratorExtentOptionFormat);
                assert(param->getNOptions() == eGeneratorExtentSize);
                param->appendOption(kParamGeneratorExtentOptionSize);
                assert(param->getNOptions() == eGeneratorExtentProject);
                param->appendOption(kParamGeneratorExtentOptionProject);
                assert(param->getNOptions() == eGeneratorExtentDefault);
                param->appendOption(kParamGeneratorExtentOptionDefault);
                param->setDefault(eGeneratorExtentDefault);
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
                param->setAnimates(false);
                desc.addClipPreferencesSlaveParam(*param);
                if (page) {
                    page->addChild(*param);
                }
            }

            // recenter
            {
                PushButtonParamDescriptor* param = desc.definePushButtonParam(kParamGeneratorCenter);
                param->setLabel(kParamGeneratorCenterLabel);
                param->setHint(kParamGeneratorCenterHint);
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
                if (page) {
                    page->addChild(*param);
                }
            }

            // format
            {
                ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamGeneratorFormat);
                param->setLabel(kParamGeneratorFormatLabel);
                assert(param->getNOptions() == eParamFormatPCVideo);
                param->appendOption(kParamFormatPCVideoLabel, "", kParamFormatPCVideo);
                assert(param->getNOptions() == eParamFormatNTSC);
                param->appendOption(kParamFormatNTSCLabel, "", kParamFormatNTSC);
                assert(param->getNOptions() == eParamFormatPAL);
                param->appendOption(kParamFormatPALLabel, "", kParamFormatPAL);
                assert(param->getNOptions() == eParamFormatNTSC169);
                param->appendOption(kParamFormatNTSC169Label, "", kParamFormatNTSC169);
                assert(param->getNOptions() == eParamFormatPAL169);
                param->appendOption(kParamFormatPAL169Label, "", kParamFormatPAL169);
                assert(param->getNOptions() == eParamFormatHD720);
                param->appendOption(kParamFormatHD720Label, "", kParamFormatHD720);
                assert(param->getNOptions() == eParamFormatHD);
                param->appendOption(kParamFormatHDLabel, "", kParamFormatHD);
                assert(param->getNOptions() == eParamFormatUHD4K);
                param->appendOption(kParamFormatUHD4KLabel, "", kParamFormatUHD4K);
                assert(param->getNOptions() == eParamFormat1kSuper35);
                param->appendOption(kParamFormat1kSuper35Label, "", kParamFormat1kSuper35);
                assert(param->getNOptions() == eParamFormat1kCinemascope);
                param->appendOption(kParamFormat1kCinemascopeLabel, "", kParamFormat1kCinemascope);
                assert(param->getNOptions() == eParamFormat2kSuper35);
                param->appendOption(kParamFormat2kSuper35Label, "", kParamFormat2kSuper35);
                assert(param->getNOptions() == eParamFormat2kCinemascope);
                param->appendOption(kParamFormat2kCinemascopeLabel, "", kParamFormat2kCinemascope);
                assert(param->getNOptions() == eParamFormat2kDCP);
                param->appendOption(kParamFormat2kDCPLabel, "", kParamFormat2kDCP);
                assert(param->getNOptions() == eParamFormat4kSuper35);
                param->appendOption(kParamFormat4kSuper35Label, "", kParamFormat4kSuper35);
                assert(param->getNOptions() == eParamFormat4kCinemascope);
                param->appendOption(kParamFormat4kCinemascopeLabel, "", kParamFormat4kCinemascope);
                assert(param->getNOptions() == eParamFormat4kDCP);
                param->appendOption(kParamFormat4kDCPLabel, "", kParamFormat4kDCP);
                assert(param->getNOptions() == eParamFormatSquare256);
                param->appendOption(kParamFormatSquare256Label, "", kParamFormatSquare256);
                assert(param->getNOptions() == eParamFormatSquare512);
                param->appendOption(kParamFormatSquare512Label, "", kParamFormatSquare512);
                assert(param->getNOptions() == eParamFormatSquare1k);
                param->appendOption(kParamFormatSquare1kLabel, "", kParamFormatSquare1k);
                assert(param->getNOptions() == eParamFormatSquare2k);
                param->appendOption(kParamFormatSquare2kLabel, "", kParamFormatSquare2k);
                param->setDefault(eParamFormatPCVideo);
                param->setHint(kParamGeneratorFormatHint);
                param->setAnimates(false);
                desc.addClipPreferencesSlaveParam(*param);
                if (page) {
                    page->addChild(*param);
                }
            }

            {
                int w = 0, h = 0;
                double par = -1.;
                getFormatResolution(eParamFormatPCVideo, &w, &h, &par);
                assert(par != -1);
                {
                    Int2DParamDescriptor* param = desc.defineInt2DParam(kParamGeneratorSize);
                    param->setLabelAndHint(kParamGeneratorSizeLabel, kParamGeneratorSizeHint);
                    param->setIsSecretAndDisabled(true);
                    param->setDefault(w, h);
                    if (page) {
                        page->addChild(*param);
                    }
                }

                {
                    DoubleParamDescriptor* param = desc.defineDoubleParam(kParamGeneratorPAR);
                    param->setLabelAndHint(kParamGeneratorPARLabel, kParamGeneratorPARHint);
                    param->setIsSecretAndDisabled(true);
                    param->setRange(0., DBL_MAX);
                    param->setDisplayRange(0.5, 2.);
                    param->setDefault(par);
                    if (page) {
                        page->addChild(*param);
                    }
                }
            }

            // btmLeft
            {
                Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractBtmLeft);
                param->setLabelAndHint(kParamRectangleInteractBtmLeftLabel, "Coordinates of the bottom left corner of the size rectangle.");
                param->setDoubleType(eDoubleTypeXYAbsolute);
                ofxsSetDefaultCoordinateSystemNormalised(*param); // see ofxsParamHelpers.h (#236)
                param->setDefault(0., 0.);
                param->setDisplayRange(-10000, -10000, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
                param->setIncrement(1.);
                param->setLayoutHint(eLayoutHintNoNewLine, 1);
                param->setDigits(0);
                if (page) {
                    page->addChild(*param);
                }
            }

            // size
            {
                Double2DParamDescriptor* param = desc.defineDouble2DParam(kParamRectangleInteractSize);
                param->setLabelAndHint(kParamRectangleInteractSizeLabel, "Width and height of the size rectangle.");
                param->setDoubleType(eDoubleTypeXY);
                ofxsSetDefaultCoordinateSystemNormalised(*param); // see ofxsParamHelpers.h (#236)
                param->setDefault(1., 1.);
                param->setRange(0., 0., DBL_MAX, DBL_MAX); // Resolve requires range and display range or values are clamped to (-1,1)
                param->setDisplayRange(0, 0, 10000, 10000); // Resolve requires display range or values are clamped to (-1,1)
                param->setIncrement(1.);
                param->setDimensionLabels(kParamRectangleInteractSizeDim1, kParamRectangleInteractSizeDim2);
                param->setIncrement(1.);
                param->setDigits(0);
                if (page) {
                    page->addChild(*param);
                }
            }

        }

        ofxsMaskDescribeParams(desc, page);
        describeUnusedPremultParams(desc, page);
    }
    ofxsMixDescribeParams(desc, page);
    if ( (plugin == eDistortionPluginLensDistortion) && (majorVersion >= kPluginVersionLensDistortion5) ) {
        LensAnalysis::describeInContext(desc); // a second page
    }
} // >::describeInContext

template<DistortionPluginEnum plugin, int majorVersion>
ImageEffect*
DistortionPluginFactory<plugin, majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                ContextEnum /*context*/)
{
    return new DistortionPlugin(handle, this->getMajorVersion(), plugin);
}

// version 2 of IDistort and STMap is obsolete (describe() marks it), and keeps its behaviour for old
// projects: the instance's major version selects it. Each version is a distinct factory class.
static DistortionPluginFactory<eDistortionPluginIDistort,2> pIDistort2(kPluginIDistortIdentifier, 2, kPluginVersionMinorV2);
static DistortionPluginFactory<eDistortionPluginIDistort,kPluginVersionMajor> pIDistort(kPluginIDistortIdentifier, kPluginVersionMajor, kPluginVersionMinor);
static DistortionPluginFactory<eDistortionPluginSTMap,2> pSTMap2(kPluginSTMapIdentifier, 2, kPluginVersionMinorV2);
static DistortionPluginFactory<eDistortionPluginSTMap,kPluginVersionMajor> pSTMap(kPluginSTMapIdentifier, kPluginVersionMajor, kPluginVersionMinor);
static DistortionPluginFactory<eDistortionPluginLensDistortion,2> pLensDistortion2(kPluginLensDistortionIdentifier, 2, kPluginVersionLensDistortionMinorV4);
static DistortionPluginFactory<eDistortionPluginLensDistortion,3> pLensDistortion3(kPluginLensDistortionIdentifier, 3, kPluginVersionLensDistortionMinorV4);
static DistortionPluginFactory<eDistortionPluginLensDistortion,4> pLensDistortion4(kPluginLensDistortionIdentifier, 4, kPluginVersionLensDistortionMinorV4);
static DistortionPluginFactory<eDistortionPluginLensDistortion,kPluginVersionLensDistortionMajor> pLensDistortion5(kPluginLensDistortionIdentifier, kPluginVersionLensDistortionMajor, kPluginVersionLensDistortionMinor);
mRegisterPluginFactoryInstance(pIDistort2)
mRegisterPluginFactoryInstance(pIDistort)
mRegisterPluginFactoryInstance(pSTMap2)
mRegisterPluginFactoryInstance(pSTMap)
mRegisterPluginFactoryInstance(pLensDistortion2)
mRegisterPluginFactoryInstance(pLensDistortion3)
mRegisterPluginFactoryInstance(pLensDistortion4)
mRegisterPluginFactoryInstance(pLensDistortion5)

OFXS_NAMESPACE_ANONYMOUS_EXIT

// GridWarp's render (GridWarpRender.h): the processor above, with the sampler of IDistort, STMap and LensDistortion,
// at the output's depth and component count, and the filter and Deringing as template parameters
template <class PIX, int nComponents, int maxValue>
static void
gridWarpRenderForBitDepth(ImageEffect& effect,
                          const GridWarpRenderArgs& args)
{
    const bool rendered = ofxsFilterDispatch<eFilterSetSinc>(args.filter, args.rangeClamp, [&](auto f, auto c) {
        DistortionProcessor<PIX, nComponents, maxValue, eDistortionPluginGridWarp, decltype(f)::value, decltype(c)::value> fred(effect);
        fred.setDstImg(args.dstImg);
        fred.setSrcImgs(args.sampled[0]);
        fred.setRenderWindow(args.renderWindow, args.renderScale);
        fred.setClipNegative(args.clipNegative);
        fred.setGridWarp(&args);
        const OfxRectD format = {0., 0., 1., 1.}; // unused by GridWarp
        fred.setValues(args.processR, args.processG, args.processB, args.processA,
                       /*transformIsIdentity=*/ true, Matrix3x3(), format, std::vector<InputPlaneChannel>(),
                       /*unpremultUV=*/ false, eUVBehaviourV3, /*blurScaleX=*/ 0., /*blurScaleY=*/ 0.,
                       args.sourceSize[0], 0., 0., 1., 1., 1., eWrapClamp, eWrapClamp, args.renderScale,
                       /*distortionModel=*/ nullptr, eDirectionDistort, eOutputModeImage, args.blackOutside, /*mix=*/ 1.);
        fred.process();
    });
    ofxsRenderFailsUnless(effect, rendered, "Unknown filter");
}

template <int nComponents>
static void
gridWarpRenderForComponents(ImageEffect& effect,
                            const GridWarpRenderArgs& args)
{
    switch ( args.dstImg->getPixelDepth() ) {
    case eBitDepthUByte:
        gridWarpRenderForBitDepth<unsigned char, nComponents, 255>(effect, args);
        break;
    case eBitDepthUShort:
        gridWarpRenderForBitDepth<unsigned short, nComponents, 65535>(effect, args);
        break;
    case eBitDepthFloat:
        gridWarpRenderForBitDepth<float, nComponents, 1>(effect, args);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

double
gridWarpSourceSize(const OfxRectD& rod,
                   const OfxPointD& renderScale,
                   double par)
{
    return sourceSizePixels(rod, renderScale, par);
}

double
gridWarpMaxKernelWidth(double sourceSize)
{
    return separableMaxWidth(sourceSize);
}

void
gridWarpRender(ImageEffect& effect,
               const GridWarpRenderArgs& args)
{
    assert(args.dstImg && args.map);
    switch ( args.dstImg->getPixelComponentCount() ) {
    case 4:
        gridWarpRenderForComponents<4>(effect, args);
        break;
    case 3:
        gridWarpRenderForComponents<3>(effect, args);
        break;
    case 1:
        gridWarpRenderForComponents<1>(effect, args);
        break;
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}
